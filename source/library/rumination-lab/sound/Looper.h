#pragma once

#include "Frame.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <memory>
#include <mutex>
#include <numbers>
#include <span>
#include <vector>

// The loop buffer and its four playback heads. Mono, up to five minutes.
//
// REC on with no loop records one; REC off ends it there, and that is the loop: every head whose
// Loop is on starts. REC on after that overdubs, adding to what is there; with
// overdubFade, each pass also turns down what was there. At five minutes the loop closes by
// itself. Clear empties it; with REC still on, a new recording starts at once.
//
// Hands free (Auto), REC on with no loop waits instead, and the recording starts when the input
// reaches the threshold, a moment before it so the attack is kept. With Auto::startStop it also
// ends by itself, after quietSeconds below the threshold, and the loop ends where the sound did.
// REC is then still on but nothing is recorded: Clear waits for the next one, and REC off and on
// again overdubs.
//
// A head plays a window of the loop, forwards or backwards, at its own pitch. Position is where the
// window starts, across the loop; Size grows it to the right from there, never past the loop's end
// (as Rumination Lab's Freeze does). The window plays round and round (Loop) or once (Trig).
// Where it goes round, the end is crossfaded with what comes just before the start, so a note on
// the first beat keeps its attack. For the window that is the whole loop, "just before the start"
// is the input from just before REC was pressed: the buffer keeps a margin of real audio on both
// sides of the loop.
namespace rumination
{
class Looper
{
public:
    static constexpr int headCount = 4;
    static constexpr double maxSeconds = 300.0;
    static constexpr double minSeconds = 0.1;      // anything shorter is a mis-press: no loop
    static constexpr double minWindow = 256.0;     // samples, at Size 0
    static constexpr std::size_t waveBins = 280;

    static constexpr double leadSeconds = 0.01;    // kept from before the threshold was reached
    static constexpr double quietSeconds = 2.0;

    enum class State { empty, recording, playing, overdubbing, waiting };
    enum class Auto { off, start, startStop };

    struct HeadSettings
    {
        float position = 0.0f;   // 0 the window is at the loop's start, 1 at its end
        float size = 1.0f;       // -1 to 1; negative plays backwards
        float semitones = 0.0f;
        float volume = 0.5f;
        bool loop = false;
        bool trigger = false;
        float pan = 0.0f;        // -1 left to 1 right
    };
    struct Settings
    {
        bool record = false;
        bool clear = false;
        Auto automatic = Auto::off;
        float threshold = 0.016f;   // a level, not dB
        std::array<HeadSettings, headCount> heads;
        float overdubFade = 0.0f;   // how much of the loop a pass of overdubbing takes away: 0 none, 1 all of it
    };

    // Keeps the loop when the sample rate is the same: hosts call this at odd moments.
    void prepare (double newRate)
    {
        if (sameRate (newRate, rate))
            return;
        const std::scoped_lock lock (storage);
        rate = newRate;
        shownRate.store (rate, std::memory_order_relaxed);
        margin = static_cast<int> (0.04 * rate);
        maxLength = static_cast<int> (maxSeconds * rate);
        // Joins as Rumination Lab's Freeze: 20 ms, equal power; a head fades in over 15 ms.
        fadeSamples = std::max (1, static_cast<int> (0.020 * rate));
        startFade = std::max (1, static_cast<int> (0.015 * rate));
        dubStep = static_cast<float> (1.0 / (0.005 * rate));
        glide = static_cast<float> (1.0 - std::exp (-1.0 / (0.01 * rate)));
        buffer.assign (static_cast<std::size_t> (maxLength + 2 * margin), 0.0f);
        lead = static_cast<int> (leadSeconds * rate);
        before.assign (static_cast<std::size_t> (margin + lead), 0.0f);
        peakCount = static_cast<std::size_t> (maxLength / peakSamples + 1);
        peaks = std::make_unique<std::atomic<float>[]> (peakCount);
        beforeIndex = 0;
        empty();
    }

    // The controls, before the samples they apply to. Call it every few samples while they move.
    void update (const Settings& now) noexcept
    {
        for (std::size_t h = 0; h < heads.size(); ++h)
            setWindow (h, now.heads[h]);

        if (now.clear && !was.clear)
        {
            empty();
            if (now.record)
                begin (now);
        }
        if (now.record && !was.record)
        {
            if (length == 0)
            {
                if (!recording)
                    begin (now);
            }
            else if (heads[0].active)
                // What is played now goes where head 1 is, so it lands on what is being heard.
                writeAt = wrap (static_cast<int> (std::lround (heads[0].at)));
        }
        else if (!now.record && recording)
            finishRecording (now);
        if (!now.record)
            waiting = resting = false;
        else if (waiting && now.automatic == Auto::off)
            startRecording (0);

        if (length > 0)
            for (std::size_t h = 0; h < heads.size(); ++h)
            {
                const auto& n = now.heads[h];
                const auto& w = was.heads[h];
                if ((n.trigger && !w.trigger) || (n.loop && !w.loop))
                    start (heads[h]);
            }
        was = now;
        shown.store (static_cast<int> (recording                   ? State::recording
                                           : waiting                ? State::waiting
                                           : length == 0            ? State::empty
                                           : now.record && !resting ? State::overdubbing
                                                                    : State::playing),
                     std::memory_order_relaxed);
    }

    // Each sample: play, then record. The sum of the heads, each put through
    // shape (head's number, sample, whether it has just reached the end of its window)...
    template <typename Shape>
    Frame play (Shape&& shape) noexcept
    {
        Frame out;
        if (length > 0)
            for (std::size_t h = 0; h < heads.size(); ++h)
            {
                auto& head = heads[h];
                head.wentRound = false;
                const auto played = render (head);
                const auto sample = shape (h, played, head.wentRound);
                head.left += (head.leftTarget - head.left) * glide;
                head.right += (head.rightTarget - head.right) * glide;
                out.left += sample * head.left;
                out.right += sample * head.right;
            }
        return out;
    }

    // ...and what goes into the loop, if REC is on. `level` is what the threshold listens to.
    void record (float in, float level) noexcept
    {
        if (waiting && level >= was.threshold)
            startRecording (lead);
        write (in);
        before[static_cast<std::size_t> (beforeIndex)] = in;
        if (++beforeIndex == static_cast<int> (before.size()))
            beforeIndex = 0;
    }

    // After a block's samples: what the page draws.
    void publish() noexcept
    {
        const auto total = recording ? recorded : length;
        shownLength.store (total, std::memory_order_relaxed);
        for (std::size_t h = 0; h < heads.size(); ++h)
        {
            const auto at = length > 0 ? std::clamp (heads[h].at / length, 0.0, 1.0) : 0.0;
            shownAt[h].store (static_cast<float> (at), std::memory_order_relaxed);
            shownOn[h].store (length > 0 && heads[h].active, std::memory_order_relaxed);
        }
    }

    //==============================================================================
    // For the page, from the message thread.
    State state() const noexcept { return static_cast<State> (shown.load (std::memory_order_relaxed)); }
    double sampleRate() const noexcept { return shownRate.load (std::memory_order_relaxed); }
    double seconds() const noexcept { return shownLength.load (std::memory_order_relaxed) / sampleRate(); }
    float headAt (std::size_t h) const noexcept { return shownAt[h].load (std::memory_order_relaxed); }
    bool headOn (std::size_t h) const noexcept { return shownOn[h].load (std::memory_order_relaxed); }

    // The loop's peaks, over its whole length. Only when they have changed since the last call.
    bool takeWave (std::span<float, waveBins> out)
    {
        const auto revision = waveRevision.load (std::memory_order_acquire);
        if (revision == waveTaken)
            return false;
        waveTaken = revision;
        const std::scoped_lock lock (storage);
        std::ranges::fill (out, 0.0f);
        const auto total = static_cast<std::size_t> (shownLength.load (std::memory_order_relaxed));
        const auto chunks = std::min (peakCount, (total + peakSamples - 1) / peakSamples);
        for (std::size_t bin = 0; bin < out.size() && chunks > 0; ++bin)
        {
            const auto first = bin * chunks / out.size();
            const auto last = std::max (first + 1, (bin + 1) * chunks / out.size());
            for (auto i = first; i < last; ++i)
                out[bin] = std::max (out[bin], peaks[i].load (std::memory_order_relaxed));
        }
        return true;
    }

private:
    static constexpr int peakSamples = 128;

    struct Head
    {
        bool active = false;
        double at = 0.0;          // where it is reading, in samples from the loop's start
        double start = 0.0, end = 0.0;
        double step = 1.0;        // samples per sample, negative backwards
        int fade = 1;             // samples a crossfade takes with this window and pitch
        float target = 0.0f, gain = 0.0f;
        float leftTarget = 1.0f, rightTarget = 1.0f, left = 1.0f, right = 1.0f;
        bool loops = false;
        bool whole = true;        // the window is the whole loop
        bool wentRound = false;
        // The place it is fading away from.
        bool leaving = false;
        double leavingAt = 0.0;
        int fadeLeft = 0, fadeLength = 1;
    };

    static bool sameRate (double a, double b) noexcept { return std::abs (a - b) < 1e-6; }
    int wrap (int i) const noexcept { return ((i % length) + length) % length; }

    void empty() noexcept
    {
        recording = waiting = resting = false;
        length = recorded = writeAt = afterLeft = 0;
        dub = 0.0f;
        for (auto& head : heads)
        {
            head.active = head.leaving = false;
            head.fadeLeft = 0;
        }
        shownLength.store (0, std::memory_order_relaxed);
        waveRevision.fetch_add (1, std::memory_order_release);
    }

    void begin (const Settings& now) noexcept
    {
        if (now.automatic == Auto::off)
            startRecording (0);
        else
            waiting = true;
    }

    // The loop starts `early` samples ago, up to `lead`.
    void startRecording (int early) noexcept
    {
        // The margin before the loop, then the loop's first samples: the input just before now.
        const auto oldest = beforeIndex + lead - early;
        for (int i = 0; i < margin + early; ++i)
            buffer[static_cast<std::size_t> (i)] = before[static_cast<std::size_t> (oldest + i) % before.size()];
        for (int i = 0; i < early; ++i)
            notePeak (i, std::abs (buffer[static_cast<std::size_t> (margin + i)]), i % peakSamples == 0);
        recorded = early;
        quiet = 0;
        waiting = false;
        recording = true;
    }

    // It has gone quiet: the loop ends where the sound did. What was recorded after that is the
    // margin. Too short to be a loop (a knock), and it waits for the next sound.
    void finishQuiet() noexcept
    {
        recorded -= quiet;
        finishRecording (was, true);
        waiting = length == 0;
        resting = length > 0;
    }

    void finishRecording (const Settings& now, bool ranOn = false) noexcept
    {
        recording = false;
        if (recorded < static_cast<int> (minSeconds * rate))
        {
            empty();
            return;
        }
        length = recorded;
        writeAt = 0;
        // The margin after the loop: the input from here on fills it (write), unless the recording
        // ran on past the loop's end and it is there already.
        if (!ranOn)
            std::fill_n (buffer.begin() + margin + length, margin, 0.0f);
        afterLeft = ranOn ? 0 : margin;
        waveRevision.fetch_add (1, std::memory_order_release);
        for (std::size_t h = 0; h < heads.size(); ++h)
        {
            setWindow (h, now.heads[h]);
            heads[h].gain = heads[h].target;
            if (now.heads[h].loop)
                start (heads[h]);
        }
    }

    void setWindow (std::size_t h, const HeadSettings& s) noexcept
    {
        auto& head = heads[h];
        head.target = s.volume;
        head.loops = s.loop;
        // Constant power, with the centre at full level on both sides.
        head.leftTarget = head.rightTarget = 1.0f;
        if (std::abs (s.pan) > 0.001f)
        {
            const auto angle = (std::clamp (s.pan, -1.0f, 1.0f) + 1.0f) * 0.25f * std::numbers::pi_v<float>;
            head.leftTarget = std::cos (angle) * std::numbers::sqrt2_v<float>;
            head.rightTarget = std::sin (angle) * std::numbers::sqrt2_v<float>;
        }
        if (length == 0)
            return;
        // Size is exponential, from 256 samples to the whole loop.
        const auto total = static_cast<double> (length);
        const auto smallest = std::min (0.5, minWindow / total);
        const auto amount = std::min (1.0, std::abs (static_cast<double> (s.size)));
        const auto size = amount > 0.9999 ? 1.0 : smallest * std::pow (1.0 / smallest, amount);
        // The start stays where Position puts it; near the end, the window is squeezed.
        head.start = std::min (std::clamp (static_cast<double> (s.position), 0.0, 1.0) * total, (1.0 - smallest) * total);
        head.end = std::min (head.start + size * total, total);
        const auto speed = std::pow (2.0, static_cast<double> (s.semitones) / 12.0);
        head.step = s.size < 0.0f ? -speed : speed;
        // The window that results, not Size: Size full with Position moved on is a smaller window.
        head.whole = head.start <= 0.0 && head.end >= total;
        head.fade = std::clamp (static_cast<int> ((head.end - head.start) / (2.0 * speed)), 1, fadeSamples);
    }

    void start (Head& head) noexcept
    {
        // A fresh head fades in over 15 ms, or less on a window too short for that.
        moveTo (head, head.step < 0.0 ? head.end - 1.0 : head.start, true, head.active ? head.fade : std::min (startFade, head.fade));
    }

    // Crossfades from where the head is (or silence) to `to`, or to silence.
    static void moveTo (Head& head, double to, bool playing, int fade) noexcept
    {
        head.leaving = head.active;
        head.leavingAt = head.at;
        head.fadeLength = head.fadeLeft = fade;
        head.active = playing;
        head.at = to;
    }

    float render (Head& head) noexcept
    {
        head.gain += (head.target - head.gain) * glide;
        if (!head.active && head.fadeLeft == 0)
            return 0.0f;

        if (head.active && head.fadeLeft == 0)
            turn (head);

        // A smaller window's join is between different sound, so it is equal power. The whole loop's
        // is the loop running into its own continuation (the margin: an overdub writes on into it),
        // the same sound on both sides, so it is straight: equal power would swell every pass.
        float in = 1.0f, away = 0.0f;
        if (head.fadeLeft > 0)
        {
            const auto along = 1.0f - static_cast<float> (head.fadeLeft) / static_cast<float> (head.fadeLength);
            in = head.whole ? along : std::sin (along * 0.5f * std::numbers::pi_v<float>);
            away = head.whole ? 1.0f - along : std::cos (along * 0.5f * std::numbers::pi_v<float>);
        }
        float out = 0.0f;
        if (head.active)
        {
            out += read (head.at) * in;
            head.at += head.step;
        }
        if (head.fadeLeft > 0)
        {
            if (head.leaving)
            {
                out += read (head.leavingAt) * away;
                head.leavingAt += head.step;
            }
            --head.fadeLeft;
        }
        return out * head.gain;
    }

    // Goes round, or stops, as the head comes within a crossfade of the window's edge. Moving
    // the window (Position, Size) can also leave the head outside it: then it goes to the start.
    void turn (Head& head) noexcept
    {
        const auto reach = head.fade * std::abs (head.step);
        const auto size = head.end - head.start;
        const bool backwards = head.step < 0.0;
        const bool past = backwards ? head.at <= head.start + reach - 1.0 : head.at >= head.end - reach;
        const bool outside = backwards ? head.at > head.end + reach : head.at < head.start - reach;
        head.wentRound = past;
        if (past && !head.loops)
            moveTo (head, head.at, false, head.fade);
        else if (past)
        {
            const auto round = head.at + (backwards ? size : -size);
            const bool lands = round >= head.start - reach - 1.0 && round <= head.end + reach;
            moveTo (head, lands ? round : backwards ? head.end - 1.0 : head.start, true, head.fade);
        }
        else if (outside)
            moveTo (head, backwards ? head.end - 1.0 : head.start, true, head.fade);
    }

    // Four-point interpolation; a whole number of samples reads the sample itself.
    float read (double at) const noexcept
    {
        auto i = static_cast<int> (std::floor (at));
        const auto f = static_cast<float> (at - i);
        if (i < 1 - margin || i > length + margin - 3)
            i = wrap (i);   // beyond the margin
        const auto* p = buffer.data() + margin + i;
        if (f <= 0.0f)
            return p[0];
        const auto a = p[-1], b = p[0], c = p[1], d = p[2];
        const auto c1 = 0.5f * (c - a);
        const auto c2 = a - 2.5f * b + 2.0f * c - 0.5f * d;
        const auto c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * f + c2) * f + c1) * f + b;
    }

    void write (float in) noexcept
    {
        if (recording)
        {
            buffer[static_cast<std::size_t> (margin + recorded)] = in;
            notePeak (recorded, std::abs (in), recorded % peakSamples == 0);
            quiet = std::abs (in) < 0.5f * was.threshold ? quiet + 1 : 0;
            if (++recorded == maxLength)
                finishRecording (was);
            else if (was.automatic == Auto::startStop && quiet >= static_cast<int> (quietSeconds * rate))
                finishQuiet();
            return;
        }
        if (length == 0)
            return;
        if (afterLeft > 0)
            buffer[static_cast<std::size_t> (margin + length + margin - afterLeft--)] = in;

        dubFade += (std::clamp (was.overdubFade, 0.0f, 1.0f) - dubFade) * glide;
        // Overdubs fade in and out over 5 ms.
        dub = std::clamp (dub + (was.record && !resting ? dubStep : -dubStep), 0.0f, 1.0f);
        if (dub > 0.0f)
        {
            const auto add = in * dub, keep = 1.0f - dubFade * dub;
            auto& sample = buffer[static_cast<std::size_t> (margin + writeAt)];
            layer (sample, keep, add);
            notePeak (writeAt, std::abs (sample), keep < 0.9999f && writeAt % peakSamples == 0);   // a fade lowers the peaks
            // The margins are the loop going on past its ends.
            if (writeAt < margin)
                layer (buffer[static_cast<std::size_t> (margin + length + writeAt)], keep, add);
            if (writeAt >= length - margin)
                layer (buffer[static_cast<std::size_t> (margin + writeAt - length)], keep, add);
        }
        if (++writeAt == length)
            writeAt = 0;
    }

    // Adds to the loop. Untouched up to 0 dB, then bent so it never passes +6 dB: an overdub can
    // include the loop's own echoes, which would otherwise grow on every pass.
    static void layer (float& sample, float keep, float add) noexcept
    {
        sample = keep * sample + add;
        if (const auto size = std::abs (sample); size > 1.0f)
            sample = std::copysign (1.0f + std::tanh (size - 1.0f), sample);
    }

    void notePeak (int at, float value, bool fresh) noexcept
    {
        auto& peak = peaks[static_cast<std::size_t> (at / peakSamples)];
        if (fresh || value > peak.load (std::memory_order_relaxed))
            peak.store (value, std::memory_order_relaxed);
        if (at % peakSamples == peakSamples - 1)
            waveRevision.fetch_add (1, std::memory_order_release);
    }

    // Audio thread.
    double rate = 0.0;
    int margin = 0, lead = 0, maxLength = 0, fadeSamples = 1, startFade = 1;
    float dubStep = 1.0f, glide = 1.0f, dub = 0.0f, dubFade = 0.0f;
    std::vector<float> buffer;   // margin, loop, margin
    std::vector<float> before;   // the last margin + lead samples of input, round and round
    int beforeIndex = 0;
    bool recording = false;
    bool waiting = false;        // for the threshold
    bool resting = false;        // it ended by itself and REC is still on
    int quiet = 0;               // samples since the recording was last above half the threshold
    int recorded = 0, length = 0, writeAt = 0, afterLeft = 0;
    std::array<Head, headCount> heads;
    Settings was;

    // For the page. `storage` is held only while prepare() replaces the memory and while the
    // page reads the peaks, never on the audio thread.
    std::mutex storage;
    std::unique_ptr<std::atomic<float>[]> peaks;
    std::size_t peakCount = 0;
    std::atomic<unsigned> waveRevision { 0 };
    unsigned waveTaken = 0;
    std::atomic<double> shownRate { 48000.0 };
    std::atomic<int> shown { 0 }, shownLength { 0 };
    std::array<std::atomic<float>, headCount> shownAt {};
    std::array<std::atomic<bool>, headCount> shownOn {};
};
}
