#pragma once

#include "Glide.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace rumination
{
// The Rossler attractor, a = 0.2, b = 0.2, c = 5.7: one smooth loop with no side switching, so what it moves drifts
// fluidly where the Lorenz jumps between its two wings. A modulation source (Modulation.h, planeOf): x and y, folded to
// -1 to 1, are its pair of signals. Runs in audio time. From Hold Music.
class Rossler
{
public:
    // At its own place on the loop for each seed (Seed.h), so two copies of a plugin don't move together.
    void start (std::uint32_t seed) noexcept
    {
        x = 1.0;
        y = z = 0.0;
        // Up to about 40 s of its own time, in steps small enough to stay on the loop.
        for (auto left = seed % 4000u; left > 0; --left)
            step (0.01);
    }

    // speed is roughly turns a second: one turn of the loop is about 5.9 of its own time.
    void advance (double seconds, double speed) noexcept
    {
        const auto pace = seconds * speed * 5.9;
        const auto steps = std::max (1, static_cast<int> (std::ceil (pace / 0.02)));
        for (int i = 0; i < steps; ++i)
            step (pace / steps);
    }

    // Each -1 to 1, smooth at the ends.
    double outX() const noexcept { return std::sin (std::clamp (x / 11.0, -1.5, 1.5)); }
    double outY() const noexcept { return std::sin (std::clamp (y / 11.0, -1.5, 1.5)); }

private:
    // A midpoint step.
    void step (double h) noexcept
    {
        constexpr auto a = 0.2, b = 0.2, c = 5.7;
        const auto mx = x + 0.5 * h * (-y - z), my = y + 0.5 * h * (x + a * y), mz = z + 0.5 * h * (b + z * (x - c));
        x += h * (-my - mz);
        y += h * (mx + a * my);
        z += h * (b + mz * (mx - c));
        // The loop stays well inside these. They bring a bad step back to the start.
        if (! (isSane (x) && isSane (y) && isSane (z) && std::abs (x) < 40.0 && std::abs (y) < 40.0 && std::abs (z) < 60.0))
        {
            x = 1.0;
            y = z = 0.0;
        }
    }

    double x = 1.0, y = 0.0, z = 0.0;
};
}
