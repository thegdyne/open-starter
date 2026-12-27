#pragma once

#include "Modulation.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace rumination
{
class ThreeBody
{
public:
    enum Knob : std::size_t { speed, gravity, energy, knobs };
    enum Output : std::size_t { heavy, medium, light, close, outputs };

    struct Settings
    {
        std::array<double, knobs> knob { 0.5, 0.5, 0.5 };   // speed, gravity, energy (0 to 1)
        double interact = 0.0;                              // global self-modulation depth (-1 to 1)
    };

    struct Body { double x = 0.0, y = 0.0, vx = 0.0, vy = 0.0; };

    void set (const Settings& s) noexcept { settings = s; }

    void reset() noexcept
    {
        bodies = initialBodies;
        at = settings.knob;
        nearest = 1.0;
    }

    void advance (double seconds) noexcept
    {
        for (std::size_t k = 0; k < knobs; ++k)
            at[k] = k == speed ? settings.knob[k] : moveTravel (settings.knob[k], settings.interact, heardBy (k));

        pull  = 0.32 * std::exp2 (1.6 * (at[gravity] - 0.5));
        keeps = 0.35 + 0.9 * at[energy];

        const auto time  = std::min (2.6 * hz() * std::max (0.0, seconds), 0.25);
        const auto parts = 1 + static_cast<int> (time / 0.004);
        const auto dt    = time / parts;

        for (int i = 0; i < parts; ++i)
            step (dt);
    }

    // Raw modulation signal (-1 to 1) for any of the 4 outputs.
    double level (std::size_t which) const noexcept
    {
        if (which >= close)
            return std::tanh (1.6 - 5.5 * nearest);
        return std::tanh (3.0 * (std::hypot (bodies[which].x, bodies[which].y) - 0.55));
    }

    // Apply an output directly to any target control (base: 0 to 1, amount: -1 to 1).
    double modulate (std::size_t which, double base, double amount) const noexcept
    {
        return moveTravel (base, amount, level (which));
    }

    double heardBy (std::size_t k) const noexcept { return phaseOf ({ bodies[k].x, bodies[k].y }, k, knobs); }
    double moved (std::size_t k) const noexcept { return at[k]; }
    double hz() const noexcept { return 0.05 * std::exp2 (7.32 * at[speed]); }
    const std::array<Body, 3>& where() const noexcept { return bodies; }

private:
    static constexpr std::array<Body, 3> initialBodies { {
        {  0.55,  0.10, -0.2,  0.7 },
        { -0.50,  0.35, -0.3, -0.6 },
        { -0.10, -0.60,  0.8,  0.1 }
    } };
    static constexpr std::array<double, 3> weigh { 1.5, 1.0, 0.5 };
    static constexpr double dish = 0.5, rim = 4.0, soft = 0.07, fastest = 9.0;

    void step (double dt) noexcept
    {
        std::array<double, 3> fx {}, fy {};
        auto wants = keeps;
        auto has = 0.0;
        nearest = 9.0;

        for (std::size_t i = 0; i < 3; ++i)
        {
            const auto& a = bodies[i];
            const auto out = std::hypot (a.x, a.y);
            const auto over = std::max (0.0, out - 0.9);

            has += weigh[i] * 0.5 * (a.vx * a.vx + a.vy * a.vy + dish * out * out + rim * over * over);

            const auto back = dish + rim * over / std::max (0.01, out);
            fx[i] -= back * a.x;
            fy[i] -= back * a.y;

            for (std::size_t j = i + 1; j < 3; ++j)
            {
                const auto dx = bodies[j].x - a.x;
                const auto dy = bodies[j].y - a.y;
                const auto d2 = dx * dx + dy * dy;
                const auto near = d2 + soft;
                const auto invSqrtNear = 1.0 / std::sqrt (near);

                nearest = std::min (nearest, std::sqrt (d2));

                const auto pairPull = pull * invSqrtNear / near;
                fx[i] += pairPull * weigh[j] * dx;
                fy[i] += pairPull * weigh[j] * dy;
                fx[j] -= pairPull * weigh[i] * dx;
                fy[j] -= pairPull * weigh[i] * dy;

                has -= pull * weigh[i] * weigh[j] * invSqrtNear;
                wants -= 1.1 * pull * weigh[i] * weigh[j];
            }
        }

        const auto keep = std::exp (-0.35 * std::clamp ((has - wants) / keeps, -1.0, 1.0) * dt);

        for (std::size_t i = 0; i < 3; ++i)
        {
            auto& a = bodies[i];
            a.vx = (a.vx + fx[i] * dt) * keep;
            a.vy = (a.vy + fy[i] * dt) * keep;

            const auto fast = std::hypot (a.vx, a.vy);
            if (fast > fastest)
            {
                a.vx *= fastest / fast;
                a.vy *= fastest / fast;
            }

            a.x += a.vx * dt;
            a.y += a.vy * dt;
        }
    }

    Settings settings;
    std::array<Body, 3> bodies = initialBodies;
    std::array<double, knobs> at { 0.5, 0.5, 0.5 };
    double pull = 0.32, keeps = 0.8, nearest = 1.0;
};
}