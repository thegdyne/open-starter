#pragma once

#include "Frame.h"
#include "Glide.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Always recording the last few minutes, mono or stereo, up to 10 minutes. Frozen, it holds what it had for the
// windows (Window.h) to play, and carries on recording, so the next freeze has what was played since. From Hold Music.
// Kept as 16-bit samples, so 10 minutes of stereo is about 230 MB with the frozen copy.
//
// Freezing copies what was recorded aside, a little each sample, while recording carries on into a spare stretch of
// the ring; it is finished before the spare is used up. clear() forgets everything recorded; the frozen copy stays for a
// window still fading out, and it stays unfrozen until set() is given on false.
//
// Frozen, it can be saved with a project and come back as it was: saved() gives what was frozen (16-bit, oldest
// first, at the rate it was recorded), restore() puts it back frozen, at this buffer's rate, so the windows carry on.
namespace rumination
{
class Buffer
{
public:
    static constexpr double longest = 600.0;               // seconds
    static constexpr std::size_t fineColumns = 16000;      // of the picture: 37.5 ms each at 10 minutes

    // channels is 1 or 2. Mono records the left and plays it on both sides.
    void prepare (double newRate, double newSeconds, int newChannels)
    {
        const auto wanted = static_cast<std::size_t> (std::clamp (newChannels, 1, 2));
        newSeconds = std::clamp (newSeconds, 1.0, longest);
        // Prepared again the same way, by a host's buffer change or restart: what was recorded and frozen stays.
        if (std::abs (newRate - rate) < 0.5 && std::abs (newSeconds - seconds) < 1e-9 && wanted == channels && keep > 1)
            return;
        rate = newRate;
        seconds = newSeconds;
        channels = wanted;
        keep = static_cast<std::size_t> (seconds * rate);
        // The spare is a twentieth of the buffer, at least a second; the copy is done in half of it.
        spare = std::max (static_cast<std::size_t> (rate), keep / 20);
        size = keep + spare;
        copySpeed = std::max<std::size_t> (32, (keep + spare / 2 - 1) / (spare / 2));
        ring.assign (size * channels, 0);
        held.assign (keep * channels, 0);
        at = filled = oldest = have = 0;
        copied = keep;
        on = clearing = false;
        freezes.store (0, std::memory_order_relaxed);
        copyDone.store (true, std::memory_order_relaxed);
        fineLength = std::max (std::size_t { 1 }, keep / fineColumns);
        fineIn = fineLength;
        loudest = 0.0f;
        fineAt.store (0, std::memory_order_relaxed);
        for (auto* shown : { &fineTape, &fineHeld })
            for (auto& value : *shown)
                value.store (0.0f, std::memory_order_relaxed);
    }

    // Before each block, or as often as Freeze changes.
    void set (bool freeze) noexcept
    {
        if (clearing)
        {
            clearing = freeze;   // a freeze still held when Clear came waits for its release
            return;
        }
        if (freeze && ! on)
        {
            oldest = (at + size - keep) % size;
            have = std::min (filled, keep);
            copied = keep - have;   // only what was recorded needs keeping
            if (copied == keep)
                copyDone.store (true, std::memory_order_release);
            if (copied < keep)
                copyDone.store (false, std::memory_order_release);
            const auto first = fineAt.load (std::memory_order_relaxed);
            for (std::size_t i = 0; i < fineColumns; ++i)
                fineHeld[i].store (fineTape[(first + i) % fineColumns].load (std::memory_order_relaxed), std::memory_order_relaxed);
            freezes.fetch_add (1, std::memory_order_acq_rel);
        }
        on = freeze;
    }

    // Forgets what was recorded and lets go of the freeze. Nothing is wiped, so it costs nothing on the audio thread.
    void clear() noexcept
    {
        filled = 0;
        on = false;
        clearing = true;
        for (auto& value : fineTape)
            value.store (0.0f, std::memory_order_relaxed);
    }

    void record (Frame live) noexcept
    {
        ring[at * channels] = toShort (live.left);
        if (channels == 2)
            ring[at * 2 + 1] = toShort (live.right);
        at = at + 1 < size ? at + 1 : 0;
        filled = std::min (filled + 1, keep);
        if (copied < keep)
        {
            const auto n = std::min (copySpeed, keep - copied);
            for (std::size_t i = 0; i < n; ++i, ++copied)
                for (std::size_t ch = 0; ch < channels; ++ch)
                    held[copied * channels + ch] = ring[((oldest + copied) % size) * channels + ch];
            if (copied == keep)
                copyDone.store (true, std::memory_order_release);
        }
        const auto peak = channels == 2 ? std::max (std::abs (live.left), std::abs (live.right)) : std::abs (live.left);
        loudest = std::max (loudest, peak);
        if (--fineIn > 0)
            return;
        const auto f = fineAt.load (std::memory_order_relaxed);
        fineTape[f].store (loudest, std::memory_order_relaxed);
        fineAt.store ((f + 1) % fineColumns, std::memory_order_release);
        fineIn = fineLength;
        loudest = 0.0f;
    }

    bool isOn() const noexcept { return on; }
    // Counts freezes, so a window knows to start again from its beginning.
    std::uint32_t freezeCount() const noexcept { return freezes.load (std::memory_order_acquire); }
    double sampleRate() const noexcept { return rate; }
    double bufferSeconds() const noexcept { return seconds; }
    std::size_t length() const noexcept { return keep; }
    // Where what was frozen starts, in samples from the oldest place: before it there is nothing. Not frozen, where
    // what is recorded starts, so a window shows where it would be.
    std::size_t firstHeld() const noexcept { return keep - (on ? have : filled); }
    // Seconds recorded so far, up to the buffer's length; frozen, what was frozen.
    double recordedSeconds() const noexcept { return static_cast<double> (on ? have : filled) / rate; }

    // What was frozen, to save with a project.
    struct Saved
    {
        double rate = 48000.0;
        int channels = 1;
        std::vector<std::int16_t> samples;   // interleaved, oldest first
    };

    // What is frozen; false if it isn't frozen. At once after Freeze: what isn't copied aside yet is read where it was
    // recorded, which the ring doesn't reach again until the copy is done. Called from another thread than the
    // audio's: it checks that no freeze began while it read.
    bool saved (Saved& out) const
    {
        const auto before = freezes.load (std::memory_order_acquire);
        if (! on || have == 0)
            return false;
        const auto n = have;
        out.rate = rate;
        out.channels = static_cast<int> (channels);
        out.samples.resize (n * channels);
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t ch = 0; ch < channels; ++ch)
                out.samples[i * channels + ch] = toShort (sampleAt (keep - n + i, ch));
        return freezes.load (std::memory_order_acquire) == before && on;
    }

    // Puts saved audio back, frozen, after prepare(): at this buffer's rate (converted if it was saved at another),
    // mono or stereo as this buffer is, up to its length (the newest kept). The windows start again from their starts.
    // Not while the audio thread is using the buffer: hold it off first (suspendProcessing in a plugin).
    void restore (const Saved& in)
    {
        const auto inChannels = static_cast<std::size_t> (std::clamp (in.channels, 1, 2));
        const auto frames = in.samples.size() / inChannels;
        if (frames < 2 || in.rate <= 0.0)
            return;
        const auto ratio = in.rate / rate;
        const auto n = std::min (keep, static_cast<std::size_t> (static_cast<double> (frames - 1) / ratio));
        const auto read = [&] (std::size_t frame, std::size_t ch) {
            return static_cast<float> (in.samples[frame * inChannels + std::min (ch, inChannels - 1)]);
        };
        const auto skip = static_cast<double> (frames - 1) - static_cast<double> (n) * ratio;   // drop the oldest if too long
        for (std::size_t i = 0; i < n; ++i)
        {
            const auto place = skip + static_cast<double> (i) * ratio;
            const auto j = static_cast<std::size_t> (place);
            const auto k = std::min (j + 1, frames - 1);
            const auto x = static_cast<float> (place - static_cast<double> (j));
            for (std::size_t ch = 0; ch < channels; ++ch)
            {
                auto v = channels == 1 && inChannels == 2 ? 0.5f * (read (j, 0) + read (j, 1)) + x * 0.5f * (read (k, 0) + read (k, 1) - read (j, 0) - read (j, 1))
                                                          : read (j, ch) + x * (read (k, ch) - read (j, ch));
                held[(keep - n + i) * channels + ch] = static_cast<std::int16_t> (std::lround (std::clamp (v, -32767.0f, 32767.0f)));
            }
        }
        have = n;
        copied = keep;
        copyDone.store (true, std::memory_order_release);
        on = true;
        clearing = false;
        // The picture of what was frozen, from the sound.
        for (std::size_t c = 0; c < fineColumns; ++c)
        {
            auto peak = 0.0f;
            for (auto i = c * fineLength; i < std::min (keep, (c + 1) * fineLength); ++i)
                for (std::size_t ch = 0; ch < channels; ++ch)
                    peak = std::max (peak, std::abs (sampleAt (i, ch)));
            fineHeld[c].store (peak, std::memory_order_relaxed);
        }
        freezes.fetch_add (1, std::memory_order_acq_rel);
    }

    // The frozen sound at a place (samples from the oldest), between samples. Nothing outside what was frozen.
    float frozenAt (double place, std::size_t ch) const noexcept
    {
        const auto first = static_cast<double> (keep - have);
        if (place < first || place >= static_cast<double> (keep) - 1.0)
            return 0.0f;
        // Between samples, a cubic through the four around it (Hermite), so a grain played higher or lower stays clean.
        const auto i = static_cast<std::size_t> (place), firstAt = keep - have;
        const auto x = static_cast<float> (place - static_cast<double> (i));
        const auto y0 = sampleAt (i > firstAt ? i - 1 : i, ch), y1 = sampleAt (i, ch), y2 = sampleAt (i + 1, ch);
        const auto y3 = sampleAt (i + 2 < keep ? i + 2 : i + 1, ch);
        const auto c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * x + c2) * x + c1) * x + y1;
    }

    // The peaks between from and to (parts of the whole, 0 the oldest), as many as out holds: what was frozen while it
    // is on, else what is being recorded. Where a column is a fine column or less, from the sound itself, so a
    // close-up shows every hit; a long column reads every so many samples, at most 512 of them. Reads the buffer: call
    // it between blocks, not from another thread.
    void peaks (std::span<float> out, double from, double to) const noexcept
    {
        if (out.empty())
            return;
        from = std::clamp (from, 0.0, 1.0);
        to = std::clamp (to, from, 1.0);
        const auto whole = static_cast<double> (keep), count = static_cast<double> (out.size());
        if ((to - from) * whole / count > static_cast<double> (fineLength))
        {
            const auto first = on ? 0 : fineAt.load (std::memory_order_acquire);
            const auto& shown = on ? fineHeld : fineTape;
            for (std::size_t i = 0; i < out.size(); ++i)
            {
                auto j = std::min (static_cast<std::size_t> ((from + (to - from) * static_cast<double> (i) / count) * fineColumns), fineColumns - 1);
                const auto last = std::min (std::max (j, static_cast<std::size_t> ((from + (to - from) * static_cast<double> (i + 1) / count) * fineColumns)), fineColumns - 1);
                auto peak = 0.0f;
                for (; j <= last; ++j)
                    peak = std::max (peak, shown[(first + j) % fineColumns].load (std::memory_order_relaxed));
                out[i] = peak;
            }
            return;
        }
        const auto start = (at + size - keep) % size, empty = keep - (on ? have : filled);
        for (std::size_t i = 0; i < out.size(); ++i)
        {
            auto j = static_cast<std::size_t> ((from + (to - from) * static_cast<double> (i) / count) * whole);
            const auto last = std::max (j + 1, std::min (keep, static_cast<std::size_t> ((from + (to - from) * static_cast<double> (i + 1) / count) * whole)));
            auto peak = 0.0f;
            const auto stride = std::max<std::size_t> (1, (last - j) / 512);
            for (j = std::max (j, empty); j < last && j < keep; j += stride)
                for (std::size_t ch = 0; ch < channels; ++ch)
                    peak = std::max (peak, std::abs (on ? sampleAt (j, ch) : fromShort (ring[((start + j) % size) * channels + ch])));
            out[i] = peak;
        }
    }

private:
    static std::int16_t toShort (float v) noexcept
    {
        return static_cast<std::int16_t> (std::lround (std::clamp (isSane (static_cast<double> (v)) ? v : 0.0f, -1.0f, 1.0f) * 32767.0f));
    }
    static float fromShort (std::int16_t v) noexcept { return static_cast<float> (v) * (1.0f / 32767.0f); }

    // What was frozen, i samples from the oldest place: the copy once it is made, else the ring, not yet recorded over.
    float sampleAt (std::size_t i, std::size_t ch) const noexcept
    {
        const auto c = std::min (channels == 2 ? ch : 0, channels - 1);
        return fromShort (i < copied ? held[i * channels + c] : ring[((oldest + i) % size) * channels + c]);
    }

    double rate = 48000.0, seconds = 1.0;
    std::size_t channels = 1, copySpeed = 32;
    std::vector<std::int16_t> ring { 0 }, held { 0 };
    std::size_t keep = 1, spare = 1, size = 1, at = 0, filled = 0, oldest = 0, have = 0, copied = 1;
    bool on = false, clearing = false;
    std::atomic<std::uint32_t> freezes { 0 };
    std::atomic<bool> copyDone { true };

    std::size_t fineLength = 1, fineIn = 1;
    float loudest = 0.0f;
    std::atomic<std::size_t> fineAt { 0 };
    std::array<std::atomic<float>, fineColumns> fineTape {}, fineHeld {};
};
}
