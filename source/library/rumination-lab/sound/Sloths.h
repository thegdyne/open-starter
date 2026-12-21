#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

// Three sloths: slow chaotic double scrolls, dx = y, dy = z, dz = -0.6 z - y + 2 tanh (3 x) - x. They run in audio
// time, the second and third slower than the first, and none of them ever repeats.
namespace rumination
{
class Sloths
{
public:
    static constexpr std::size_t count = 3;
    using Three = std::array<double, count>;

    // Each sloth seen from three sides, -1 to 1.
    struct Signals
    {
        Three x {}, y {}, z {};
    };

    // Two copies of the plugin get different seeds, so they never move together.
    void start (std::uint32_t seed) noexcept
    {
        sloths = { Sloth { 0.18, -0.11, 0.06 }, Sloth { -0.24, 0.14, -0.05 }, Sloth { 0.31, 0.07, -0.09 } };
        for (auto& sloth : sloths)
        {
            seed = seed * 1664525u + 1013904223u;
            sloth.x += 0.1 * (static_cast<double> (seed >> 8) / 16777216.0 - 0.5);
            // Out to its usual path before anyone hears it.
            for (int i = 0; i < 4000; ++i)
                sloth.crawl (longestStep);
        }
        look();
    }

    void advance (double seconds, double speed) noexcept
    {
        for (std::size_t k = 0; k < count; ++k)
        {
            const auto pace = seconds * speed * speeds[k];
            const auto steps = std::max (1, static_cast<int> (std::ceil (pace / longestStep)));
            for (int i = 0; i < steps; ++i)
                sloths[k].crawl (pace / static_cast<double> (steps));
        }
        look();
    }

    // Throws them all to the other side.
    void kick() noexcept
    {
        for (auto& s : sloths)
            s = { -s.x, -s.y, -s.z };
        look();
    }

    const Signals& signals() const noexcept { return seen; }

private:
    static constexpr Three speeds { 1.0, 0.73, 0.54 };
    static constexpr double longestStep = 0.02;

    struct Sloth
    {
        double x = 0.0, y = 0.0, z = 0.0;

        // A midpoint step.
        void crawl (double h) noexcept
        {
            const auto pull = [] (double px, double py, double pz) { return -0.6 * pz - py + 2.0 * std::tanh (3.0 * px) - px; };
            const auto mx = x + 0.5 * h * y, my = y + 0.5 * h * z, mz = z + 0.5 * h * pull (x, y, z);
            x = std::clamp (x + h * my, -8.0, 8.0);   // it stays well inside these
            y = std::clamp (y + h * mz, -8.0, 8.0);
            z = std::clamp (z + h * pull (mx, my, mz), -8.0, 8.0);
        }
    };

    void look() noexcept
    {
        for (std::size_t k = 0; k < count; ++k)
        {
            seen.x[k] = std::clamp (sloths[k].x * 0.26, -1.0, 1.0);
            seen.y[k] = std::clamp (sloths[k].y * 0.42, -1.0, 1.0);
            seen.z[k] = std::clamp (sloths[k].z * 0.42, -1.0, 1.0);
        }
    }

    std::array<Sloth, count> sloths;
    Signals seen;
};
}
