#pragma once

#include "Clock.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace rumination
{
// The clock's tap for anything that turns once every so many notes or bars: a sweep, a tremolo, an echo's time. Give it what
// Clock::tick gave and which length; it says how far through one the song is.
//
// A length that fits the bar starts on the bar line, whatever the meter. One that doesn't (a dotted note in 4/4, a quarter in
// 7/8) runs on from the song's start. Bars are the meter's own bars. It holds nothing, so two parts on the same length are
// always in the same place, and a jump or a cycle needs no care.
struct Division
{
    struct Length
    {
        const char* name;
        double bars, beats;   // one or the other
    };

    // Longest first. Add to the end only: a saved project holds the number. The page's copy is Lab.DIVISIONS.
    static constexpr std::array<Length, 16> all { {
        { "8 bars", 8, 0 }, { "4 bars", 4, 0 }, { "2 bars", 2, 0 }, { "1 bar", 1, 0 }, { "1/2", 0, 2 }, { "1/4 dot", 0, 1.5 },
        { "1/4", 0, 1 }, { "1/8 dot", 0, 0.75 }, { "1/4 trip", 0, 2.0 / 3 }, { "1/8", 0, 0.5 }, { "1/8 trip", 0, 1.0 / 3 },
        { "1/16", 0, 0.25 }, { "1/16 trip", 0, 1.0 / 6 }, { "1/32", 0, 0.125 }, { "1/64", 0, 0.0625 }, { "1/128", 0, 0.03125 },
    } };
    static constexpr int count = static_cast<int> (all.size()), bar = 3, quarter = 6;

    static const Length& of (int which) noexcept { return all[static_cast<std::size_t> (std::clamp (which, 0, count - 1))]; }

    static double beats (const Clock::Now& now, int which) noexcept
    {
        const auto& l = of (which);
        return l.bars > 0.0 ? l.bars * now.barBeats : l.beats;
    }
    static double samples (const Clock::Now& now, int which) noexcept { return beats (now, which) * now.samplesPerBeat; }

    // How far through it the song is, 0 to just under 1.
    static double turn (const Clock::Now& now, int which) noexcept
    {
        const auto& l = of (which);
        const auto part = [] (double turns) { return turns - std::floor (turns); };
        if (l.bars > 0.0)
            return part ((std::round (now.barStart / now.barBeats) + (now.beat - now.barStart) / now.barBeats) / l.bars);
        const auto fits = now.barBeats / l.beats;
        return part ((std::abs (fits - std::round (fits)) < 1e-6 ? now.beat - now.barStart : now.beat) / l.beats);
    }
};
}
