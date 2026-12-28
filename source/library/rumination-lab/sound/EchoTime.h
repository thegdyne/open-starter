#pragma once

#include "Clock.h"
#include "Division.h"
#include "Wheel.h"
#include <algorithm>
#include <cmath>

namespace rumination
{
// How long an echo should be: so many seconds, or a note length at the song's tempo. For the inside of a delay (Echo, TapeEcho),
// which slides to it in its own way. It has no tempo of its own: when the song stops, it keeps the last one it was told.
//
// A length too long for the delay is halved until it fits, and one too short doubled, so it stays on the beat; playing() says
// which one that is. Bend pulls it off the beat, or off its seconds, in octaves: 1 is twice as long, 0 exact.
class EchoTime
{
public:
    void prepare (double newRate, double shortestSeconds, double longestSeconds) noexcept
    {
        rate = newRate;
        shortest = shortestSeconds;
        longest = longestSeconds;
        note = 0.0;
        which = Wheel::isFree;
        untouched = true;
        aim();
    }

    void set (double newSeconds, int newEvery, double newBend) noexcept
    {
        seconds = newSeconds;
        every = newEvery;
        bend = isSane (newBend) ? std::clamp (newBend, -8.0, 8.0) : 0.0;
        if (! inTime())
        {
            note = 0.0;
            which = Wheel::isFree;
        }
        aim();
    }

    // What Clock::tick gave, every tickSamples.
    void time (const Clock::Now& now) noexcept
    {
        if (! inTime())
            return;
        auto beats = Division::beats (now, every);
        const auto lasts = [&] { return beats * now.samplesPerBeat / rate; };
        if (! isSane (lasts()) || lasts() <= 0.0)
            return;
        while (lasts() > longest * (1.0 + 1e-9))
            beats *= 0.5;
        while (lasts() < shortest * (1.0 - 1e-9))
            beats *= 2.0;
        note = beats * now.samplesPerBeat;
        which = Division::count;
        for (int k = 0; k < Division::count && which == Division::count; ++k)
            if (std::abs (Division::beats (now, k) - beats) < 1e-6)
                which = k;
        if (std::abs (Division::beats (now, every) - beats) <= 0.0)
            which = every;
        aim();
    }

    bool inTime() const noexcept { return every != Wheel::isFree; }

    // How long it should be, in samples.
    double samples() const noexcept { return wanted; }

    // The place in Division that is really playing, Division::count for a halved bar that has no name there, or free.
    int playing() const noexcept { return which; }

    // What goes in. In time, a delay starts on its note rather than sliding there, and nothing has been heard until sound goes in.
    void hear (float left, float right) noexcept { untouched = untouched && left == 0.0f && right == 0.0f; }
    bool startsHere() const noexcept { return untouched && note > 0.0; }

private:
    void aim() noexcept
    {
        const auto far = std::exp2 (bend);
        wanted = note > 0.0 ? std::clamp (note * far, shortest * rate, longest * rate) : std::clamp (seconds * far, shortest, longest) * rate;
    }

    double rate = 48000.0, shortest = 0.002, longest = 3.0, seconds = 0.3, bend = 0.0, note = 0.0, wanted = 14400.0;
    int every = Wheel::isFree, which = Wheel::isFree;
    bool untouched = true;
};
}
