#pragma once

#include "Frame.h"
#include "Glide.h"
#include "Onset.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

// Always recording the last few seconds, mono or stereo. Frozen, it loops a part of them, and carries on recording,
// so the next freeze has what was played since. From Sloth No More (4 s, mono); Hold Music wants 30 s, stereo.
// It hears the hits in what it records (Onset.h): takeHit() says one came, and with snap on the loop starts on the hit
// nearest where Position puts it. restart() sends the playhead back to the loop's start, joined like the loop's end.
// fromNewest measures from the newest sound instead: Position 0 is the loop ending at the moment of the freeze, and
// turning it reaches further back, only as far as the loop can go, so the knob never squeezes the loop. zoom() shows
// a close-up of any part of the buffer, for a loop that is a small slice of it. clear() empties it: a loop playing fades
// out first, and it stays unfrozen until set() is called with on false. sizeOfRoom makes Size a part (0 to 1) of what
// lies between Position and the newest sound, so the knob is never dead. peaks() draws any part of the buffer from the
// sound itself, for a close-up where you can see the beats.
namespace rumination
{
class Freeze
{
public:
    static constexpr double shortest = 0.04, spare = 1.0;   // seconds
    static constexpr std::size_t columns = 200;            // of the page's waveform
    static constexpr std::size_t fineColumns = 4000;       // for zoom(): 7.5 ms each at 30 s

    struct Settings
    {
        bool on = false;
        double position = 0.0;   // where the loop starts: 0 the oldest, 1 the newest
        double length = 4.0;     // seconds
        double semitones = 0.0;
        bool snap = false;          // the loop starts on the nearest hit, within a quarter of a second
        double sensitivity = 0.5;   // to hits, 0 to 1 (Onset.h)
        bool fromNewest = false;    // Position 0 is the newest sound, 1 the oldest the loop can reach
        bool sizeOfRoom = false;    // length is 0 to 1: the part of what lies from Position to the newest sound
    };
    // Modulation, added to the settings. Octaves are of the length: 1 is twice as long.
    struct Moves
    {
        double position = 0.0, octaves = 0.0, semitones = 0.0;
    };
    // Where modulation has taken each control.
    struct Now
    {
        double position = 0.0, length = 4.0, semitones = 0.0;
    };

    // channels is 1 or 2. Mono records the left and plays it on both sides.
    void prepare (double newRate, double newSeconds = 4.0, int newChannels = 1)
    {
        const auto wanted = static_cast<std::size_t> (std::clamp (newChannels, 1, 2));
        // Prepared again the same way, by a host's buffer change or restart: what was recorded and frozen stays.
        if (std::abs (newRate - rate) < 0.5 && std::abs (newSeconds - seconds) < 1e-9 && wanted == channels && keep > 1)
            return;
        rate = newRate;
        seconds = std::max (newSeconds, 2.0 * shortest);
        channels = wanted;
        keep = static_cast<std::size_t> (seconds * rate);
        // The spare is for copying a frozen part out before it is recorded over. The copy takes a quarter of it at most.
        size = keep + static_cast<std::size_t> (spare * rate);
        copySpeed = std::max<std::size_t> (32, static_cast<std::size_t> (std::ceil (4.0 * seconds / spare)));
        ring.assign (size * channels, 0.0f);
        loop.assign (keep * channels, 0.0f);
        at = filled = oldest = have = 0;
        recorded = frozeAt = 0;
        hits = {};
        hitCount = 0;
        heard = again = clearing = wiped = false;
        onset.prepare (rate);
        sensitivity = 0.5;
        copied = keep;
        on = false;
        frozen = {};
        now = { 0.0, seconds, 0.0 };
        fadeIn = glideOver (0.015, rate);
        slide = glideOver (0.03, rate);
        toBegin = 0.0;
        toLength = 1.0;
        begin = head = 0.0;
        old = -1.0;
        length = join = fade = 1.0;
        step = 1.0;
        columnLength = std::max (std::size_t { 1 }, keep / columns);
        columnIn = columnLength;
        loudest = 0.0;
        columnAt.store (0, std::memory_order_relaxed);
        for (auto* shown : { &shownTape, &shownLoop })
            for (auto& value : *shown)
                value.store (0.0f, std::memory_order_relaxed);
        fineLength = std::max (std::size_t { 1 }, keep / fineColumns);
        fineIn = fineLength;
        fineLoudest = 0.0;
        fineAt.store (0, std::memory_order_relaxed);
        for (auto* shown : { &fineTape, &fineLoop })
            for (auto& value : *shown)
                value.store (0.0f, std::memory_order_relaxed);
    }

    // Every tickSamples, or as often as the controls change.
    void set (const Settings& s) noexcept { set (s, Moves {}); }
    void set (const Settings& s, const Moves& m) noexcept
    {
        if (clearing || wiped)
        {
            wiped = wiped && s.on;   // a freeze still held when Clear came waits for its release
            frozen.to = 0.0;
            on = false;
            return;
        }
        const auto starting = s.on && ! on;
        sensitivity = s.sensitivity;
        if (starting)
        {
            frozeAt = recorded;
            oldest = (at + size - keep) % size;
            have = std::min (filled, keep);
            copied = 0;
            const auto first = columnAt.load (std::memory_order_relaxed);
            for (std::size_t i = 0; i < columns; ++i)
                shownLoop[i].store (shownTape[(first + i) % columns].load (std::memory_order_relaxed), std::memory_order_relaxed);
            const auto fineFirst = fineAt.load (std::memory_order_relaxed);
            for (std::size_t i = 0; i < fineColumns; ++i)
                fineLoop[i].store (fineTape[(fineFirst + i) % fineColumns].load (std::memory_order_relaxed), std::memory_order_relaxed);
        }
        on = s.on;
        frozen.to = on ? 1.0 : 0.0;

        now.position = turnBack (s.position + m.position, 0.0, 1.0);
        now.length = s.sizeOfRoom ? std::clamp (s.length * std::exp2 (m.octaves), 0.0, 1.0) : turnBackTime (s.length * std::exp2 (m.octaves), shortest, seconds);
        now.semitones = std::round (turnBack (s.semitones + m.semitones, -24.0, 24.0));
        step = std::exp2 (now.semitones / 12.0);

        // Position is where the loop starts, across what has been recorded, oldest on the left. Size is how long it is,
        // but it never runs past the newest sound: with Size at full, moving Position right squeezes the loop.
        const auto whole = static_cast<double> (keep), first = whole - static_cast<double> (on ? have : keep);
        const auto least = std::round (shortest * rate);
        if (s.fromNewest)
        {
            // The loop's length first, then where it ends: Position 0 at the newest sound, 1 as far back as it fits.
            const auto room = std::max (whole - first, least);
            toLength = std::clamp (std::round (now.length * rate), least, room);
            toBegin = std::clamp (whole - toLength - std::round (now.position * (room - toLength)), 0.0, whole - least);
        }
        else
            toBegin = std::min (std::round (first + now.position * (whole - first)), whole - least);
        if (s.snap)
            toBegin = nearestHit (toBegin, first, whole - least);
        if (s.sizeOfRoom)
            toLength = std::round (least + now.length * std::max (0.0, whole - toBegin - least));
        else
            toLength = s.fromNewest ? std::clamp (toLength, least, whole - toBegin) : std::clamp (std::round (now.length * rate), least, whole - toBegin);
        if (starting)
        {
            begin = head = toBegin;
            length = toLength;
            join = joinNow (length);
            fade = 0.0;
            old = -1.0;   // nothing to fade from
        }
    }

    // Records one frame of what came in, and gives the loop's: nothing when it isn't frozen.
    Frame tick (Frame live) noexcept
    {
        if (clearing && frozen.now <= 0.0001)
            wipe();
        record (live);
        Frame looped;
        if (on || frozen.now > 0.0001)
        {
            // The loop moves on its own and the play head carries on through the sound under it, so moving it never
            // bends the pitch. The head goes back to the start, with a crossfade, when it reaches the end or falls behind.
            begin += (toBegin - begin) * slide;
            length += (toLength - length) * slide;
            head += step;
            if (old >= 0.0)
                old += step;
            if (fade < 1.0)
                fade = std::min (1.0, fade + step / join);
            if (fade >= 1.0 && (again || head >= begin + length - join - step || head < begin))
            {
                again = false;
                old = head;
                head = begin;
                fade = 0.0;
                join = joinNow (length);
            }
            const auto angle = fade * quarterTurn, in = std::sin (angle), out = std::cos (angle);
            const auto gain = frozen.tick (fadeIn);
            const auto side = [&] (std::size_t ch) {
                auto v = pick (head, ch) * in;
                if (fade < 1.0 && old >= 0.0)
                    v += pick (old, ch) * out;
                return static_cast<float> (v * gain);
            };
            looped.left = side (0);
            looped.right = channels == 2 ? side (1) : looped.left;
            return looped;
        }
        frozen.tick (fadeIn);
        return looped;
    }

    // Empties the buffer. A loop playing fades out first (15 ms), then everything recorded and frozen is gone.
    void clear() noexcept
    {
        clearing = wiped = true;
        on = false;
        frozen.to = 0.0;
    }
    bool isClearing() const noexcept { return clearing; }

    // Back to the loop's start, crossfaded as at its end: for a loop kept in time by a clock.
    void restart() noexcept { again = on; }
    // Whether a hit has been heard since the last call.
    bool takeHit() noexcept { return std::exchange (heard, false); }

    const Now& where() const noexcept { return now; }
    bool isOn() const noexcept { return on; }
    double bufferSeconds() const noexcept { return seconds; }
    // As parts of the whole buffer.
    double shownBegin() const noexcept { return (on ? begin : toBegin) / static_cast<double> (keep); }
    double shownLength() const noexcept { return (on ? length : toLength) / static_cast<double> (keep); }
    double shownHead() const noexcept { return head / static_cast<double> (keep); }

    // The peaks of the buffer, oldest first, from the message thread. ofLoop: what was frozen.
    void wave (std::array<float, columns>& out, bool ofLoop) const noexcept
    {
        const auto first = ofLoop ? 0 : columnAt.load (std::memory_order_acquire);
        const auto& shown = ofLoop ? shownLoop : shownTape;
        for (std::size_t i = 0; i < columns; ++i)
            out[i] = shown[(first + i) % columns].load (std::memory_order_relaxed);
    }

    // A close-up of the buffer between from and to (parts of the whole, 0 the oldest), in as many peaks as wave(),
    // from the message thread. ofLoop: what was frozen.
    void zoom (std::array<float, columns>& out, double from, double to, bool ofLoop) const noexcept
    {
        const auto first = ofLoop ? 0 : fineAt.load (std::memory_order_acquire);
        const auto& shown = ofLoop ? fineLoop : fineTape;
        from = std::clamp (from, 0.0, 1.0);
        to = std::clamp (to, from, 1.0);
        for (std::size_t i = 0; i < columns; ++i)
        {
            const auto a = from + (to - from) * static_cast<double> (i) / static_cast<double> (columns);
            const auto b = from + (to - from) * static_cast<double> (i + 1) / static_cast<double> (columns);
            auto j = std::min (static_cast<std::size_t> (a * static_cast<double> (fineColumns)), fineColumns - 1);
            const auto last = std::min (std::max (j, static_cast<std::size_t> (b * static_cast<double> (fineColumns))), fineColumns - 1);
            auto peak = 0.0f;
            for (; j <= last; ++j)
                peak = std::max (peak, shown[(first + j) % fineColumns].load (std::memory_order_relaxed));
            out[i] = peak;
        }
    }

    // The peaks of the buffer between from and to (parts of the whole, 0 the oldest), as many as out holds. Where a
    // column is a fine column or less, from the sound itself, so a close-up shows every hit; else from the fine tape.
    // Reads the buffer: call it between ticks (the sketch does), not from another thread. ofLoop: what was frozen.
    void peaks (std::span<float> out, double from, double to, bool ofLoop) const noexcept
    {
        if (out.empty())
            return;
        from = std::clamp (from, 0.0, 1.0);
        to = std::clamp (to, from, 1.0);
        const auto whole = static_cast<double> (keep), count = static_cast<double> (out.size());
        if ((to - from) * whole / count > static_cast<double> (fineLength))
        {
            const auto first = ofLoop ? 0 : fineAt.load (std::memory_order_acquire);
            const auto& shown = ofLoop ? fineLoop : fineTape;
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
        const auto start = (at + size - keep) % size;   // the oldest sample recorded, live
        for (std::size_t i = 0; i < out.size(); ++i)
        {
            auto j = static_cast<std::size_t> ((from + (to - from) * static_cast<double> (i) / count) * whole);
            const auto last = std::max (j + 1, std::min (keep, static_cast<std::size_t> ((from + (to - from) * static_cast<double> (i + 1) / count) * whole)));
            auto peak = 0.0;
            for (; j < last && j < keep; ++j)
                for (std::size_t ch = 0; ch < channels; ++ch)
                    peak = std::max (peak, std::abs (ofLoop ? held (j, ch) : static_cast<double> (ring[((start + j) % size) * channels + ch])));
            out[i] = static_cast<float> (peak);
        }
    }

    // The part of the buffer a close-up of the loop shows: the loop, a quarter of its length either side.
    std::pair<double, double> zoomAround() const noexcept
    {
        const auto begin = shownBegin(), length = shownLength();
        return { std::max (0.0, begin - 0.25 * length), std::min (1.0, begin + 1.25 * length) };
    }

private:
    static constexpr double quarterTurn = 1.5707963267948966;

    // Joins overlap by 20 ms of listening, or a quarter of a short loop.
    double joinNow (double ofLength) const noexcept { return std::min (0.02 * rate * step, ofLength * 0.25); }

    // The hit nearest a place in the buffer (as set() counts it), within a quarter of a second, between from and to.
    double nearestHit (double place, double from, double to) const noexcept
    {
        const auto reference = on ? frozeAt : recorded;
        const auto whole = static_cast<double> (keep), reach = 0.25 * rate;
        auto best = place, bestBy = reach;
        for (std::size_t k = 0; k < std::min (hitCount, hits.size()); ++k)
        {
            if (hits[k] > reference)
                continue;
            const auto spot = whole - static_cast<double> (reference - hits[k]);
            const auto by = std::abs (spot - place);
            if (spot >= from && spot <= to && by < bestBy)
            {
                best = spot;
                bestBy = by;
            }
        }
        return best;
    }

    void wipe() noexcept
    {
        std::fill (ring.begin(), ring.end(), 0.0f);
        std::fill (loop.begin(), loop.end(), 0.0f);
        filled = have = 0;
        copied = keep;
        hits = {};
        hitCount = 0;
        heard = again = false;
        loudest = fineLoudest = 0.0;
        for (auto* shown : { &shownTape, &shownLoop })
            for (auto& value : *shown)
                value.store (0.0f, std::memory_order_relaxed);
        for (auto* shown : { &fineTape, &fineLoop })
            for (auto& value : *shown)
                value.store (0.0f, std::memory_order_relaxed);
        old = -1.0;
        clearing = false;
    }

    void record (Frame live) noexcept
    {
        ring[at * channels] = live.left;
        if (channels == 2)
            ring[at * 2 + 1] = live.right;
        at = at + 1 < size ? at + 1 : 0;
        filled = std::min (filled + 1, keep);
        for (std::size_t i = 0; i < copySpeed && copied < keep; ++i, ++copied)
            for (std::size_t ch = 0; ch < channels; ++ch)
                loop[copied * channels + ch] = ring[((oldest + copied) % size) * channels + ch];

        const auto peak = channels == 2 ? std::max (std::abs (live.left), std::abs (live.right)) : std::abs (live.left);
        fineLoudest = std::max (fineLoudest, static_cast<double> (peak));
        if (--fineIn == 0)
        {
            const auto f = fineAt.load (std::memory_order_relaxed);
            fineTape[f].store (static_cast<float> (fineLoudest), std::memory_order_relaxed);
            fineAt.store ((f + 1) % fineColumns, std::memory_order_release);
            fineIn = fineLength;
            fineLoudest = 0.0;
        }
        ++recorded;
        if (onset.tick (static_cast<double> (peak), sensitivity))
        {
            const auto early = static_cast<std::uint64_t> (Onset::reactsWithin * rate);
            hits[hitCount % hits.size()] = recorded > early ? recorded - early : 0;
            ++hitCount;
            heard = true;
        }
        loudest = std::max (loudest, static_cast<double> (peak));
        if (--columnIn > 0)
            return;
        const auto k = columnAt.load (std::memory_order_relaxed);
        shownTape[k].store (static_cast<float> (loudest), std::memory_order_relaxed);
        columnAt.store ((k + 1) % columns, std::memory_order_release);
        columnIn = columnLength;
        loudest = 0.0;
    }

    // The frozen sound at a place, between samples. Nothing outside it.
    double pick (double place, std::size_t ch) const noexcept
    {
        place = std::min (place, static_cast<double> (keep) - 2.0);
        if (place < 0.0)
            return 0.0;
        const auto i = static_cast<std::size_t> (place);
        const auto a = held (i, ch), b = held (i + 1, ch);
        return a + (b - a) * (place - static_cast<double> (i));
    }
    double held (std::size_t i, std::size_t ch) const noexcept
    {
        return static_cast<double> (copied == keep ? loop[i * channels + ch] : ring[((oldest + i) % size) * channels + ch]);
    }

    double rate = 48000.0, seconds = 4.0;
    std::size_t channels = 1, copySpeed = 32;
    std::vector<float> ring { 0.0f }, loop { 0.0f };
    std::size_t keep = 1, size = 1, at = 0, filled = 0, oldest = 0, have = 0, copied = 1;

    Now now;
    bool on = false, heard = false, again = false, clearing = false, wiped = false;
    Onset onset;
    double sensitivity = 0.5;
    // Hits, as counts of samples recorded, the last 512 of them: a few a second for the whole buffer.
    std::array<std::uint64_t, 512> hits {};
    std::size_t hitCount = 0;
    std::uint64_t recorded = 0, frozeAt = 0;
    Glide frozen;
    double fadeIn = 0.001, slide = 0.001, step = 1.0, toBegin = 0.0, toLength = 1.0;
    double begin = 0.0, length = 1.0, join = 1.0, head = 0.0, old = -1.0, fade = 1.0;

    std::size_t columnLength = 960, columnIn = 960;
    double loudest = 0.0;
    std::array<std::atomic<float>, columns> shownTape {}, shownLoop {};
    std::atomic<std::size_t> columnAt { 0 };
    std::size_t fineLength = 72, fineIn = 72;
    double fineLoudest = 0.0;
    std::array<std::atomic<float>, fineColumns> fineTape {}, fineLoop {};
    std::atomic<std::size_t> fineAt { 0 };
};
}
