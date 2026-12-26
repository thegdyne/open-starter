#pragma once

#include "Clock.h"
#include "Division.h"
#include "Glide.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace rumination
{
// What turns a chorus or a flanger: free, at so many times a second, or in time with the song, once every Division. In time, it
// is always in the same place in the bar; when the song stops it turns on at the same speed.
class Wheel
{
public:
    static constexpr int isFree = -1;

    void prepare (double newRate) noexcept
    {
        rate = newRate;
        place = 0.0;
        catchUp = 0.0;
        ease = glideOver (0.02, rate);
        step = wanted / rate;
    }

    void set (double hz, int every) noexcept
    {
        wanted = std::clamp (hz, 0.001, 40.0);
        length = every;
        if (length == isFree)
            step = wanted / rate;
    }

    // What Clock::tick gave, every tickSamples.
    void time (const Clock::Now& now) noexcept
    {
        if (length == isFree)
            return;
        step = 1.0 / Division::samples (now, length);
        if (! now.following)
            return;
        // A jump in the song is eased over, so the delay doesn't tear.
        const auto due = Division::turn (now, length);
        const auto heard = place + catchUp;
        place = due;
        catchUp = heard - due;
        catchUp -= std::round (catchUp);
    }

    // Where it is, in turns.
    double tick() noexcept
    {
        place += step;
        place -= std::floor (place);
        catchUp -= catchUp * ease;
        return place + catchUp;
    }

    // -1 to 1, and even in between, so the pitch it makes is steady one way and then the other: a triangle, its corners rounded.
    static double swing (double turns) noexcept
    {
        const auto t = 2.0 * std::numbers::pi * turns;
        return (std::sin (t) - std::sin (3.0 * t) / 9.0 + std::sin (5.0 * t) / 25.0) / 1.1511;
    }

private:
    double rate = 48000.0, wanted = 0.5, place = 0.0, step = 0.00001, catchUp = 0.0, ease = 0.001;
    int length = isFree;
};
}
