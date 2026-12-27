#pragma once

#include "Glide.h"
#include "Random.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// Slow, unsteady drift, as a circuit warming and cooling: a movement, not a sound. It has no cycle, no pattern and no sides,
// unlike Lfo.h (a cycle), Lorenz.h and Sloths.h (two sides) and Rossler.h (one loop). For a clock, a pitch or anything that
// should never sit perfectly still.
//
//   Speed   how fast it drifts: 0 takes about a minute to get anywhere, 1 about a fifth of a second
//   Shake   quick flicker on top, 5 to 30 times a second. 0 is none
//
// It goes about 0.4 either way most of the time and never passes 1. How far that moves something is for what it moves.
// Drift in real oscillators is fast and slow at once, and the slow part goes further. So this is a few random walks, each three
// times quicker than the last and not as wide. The balance between them is by ear, not measured.
//
//   wander.set ({ speed, shake });                 // first, as start puts it already drifting at that speed
//   wander.start (random.stream ("drift"));
//   every tick:  wander.advance (seconds);     // then wander.now(). In a grid: Signal { wander.now() }
//
// The same seed drifts the same way at any sample rate, buffer size or length of tick up to a second.
namespace rumination
{
class Wander
{
public:
    struct Settings
    {
        double speed = 0.4;   // 0 to 1
        double shake = 0.0;   // 0 to 1
    };

    void start (Random newRandom) noexcept
    {
        random = newRandom;
        for (auto& walk : walks)
            walk = random.bell();
        left = 0.0;
        work();
        eased = eased2 = was = is = sum();
    }

    void set (const Settings& s) noexcept
    {
        const Settings to { isSane (s.speed) ? std::clamp (s.speed, 0.0, 1.0) : settings.speed, isSane (s.shake) ? std::clamp (s.shake, 0.0, 1.0) : settings.shake };
        if (std::abs (to.speed - settings.speed) + std::abs (to.shake - settings.shake) < 1.0e-9)
            return;
        settings = to;
        work();
    }

    void advance (double seconds) noexcept
    {
        // It walks in steps of its own, and is read between them.
        left += std::min (seconds, 1.0) * stepsPerSecond;
        while (left >= 1.0)
        {
            left -= 1.0;
            for (std::size_t k = 0; k < count; ++k)
                walks[k] = walks[k] * keeps[k] + random.bell() * kicks[k];
            // A walk is all corners. This rounds them.
            eased += (sum() - eased) * 0.4;
            eased2 += (eased - eased2) * 0.4;
            was = is;
            is = eased2;
        }
    }

    // -1 to 1.
    double now() const noexcept { return std::tanh (0.45 * (was + (is - was) * left)); }

private:
    static constexpr double stepsPerSecond = 500.0;
    static constexpr std::size_t slow = 3, count = 6;

    double sum() const noexcept
    {
        auto all = 0.0;
        for (std::size_t k = 0; k < count; ++k)
            all += walks[k] * levels[k];
        return all;
    }

    void work() noexcept
    {
        const auto base = 0.006 * std::exp2 (7.0 * settings.speed);
        const std::array<double, count> hz { base, base * 3.0, base * 9.0, 5.0, 12.0, 30.0 };
        const auto shake = 0.55 * settings.shake;
        levels = { 0.78, 0.5, 0.37, shake, shake, shake };
        for (std::size_t k = 0; k < count; ++k)
        {
            keeps[k] = std::exp (-6.283185307179586 * hz[k] / stepsPerSecond);
            kicks[k] = std::sqrt (1.0 - keeps[k] * keeps[k]);
        }
    }

    Random random;
    Settings settings;
    std::array<double, count> walks {}, keeps {}, kicks {}, levels {};
    double left = 0.0, eased = 0.0, eased2 = 0.0, was = 0.0, is = 0.0;
};
}
