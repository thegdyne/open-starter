#pragma once

#include "Modulation.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// A heavy body rolls round a dish, and two lighter ones go round it as it goes. All three roll down the same dish and pull on each other by
// weight, so the light two tug each other's orbits out of shape and the heavy one off its path, and it never quite repeats.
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

        pull  = 0.2 * std::exp2 (1.6 * (at[gravity] - 0.5));
        reach = { 0.42 + 0.26 * at[energy], 0.2 + 0.16 * at[energy], 0.34 + 0.28 * at[energy] };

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
            return std::tanh (1.9 - 6.0 * nearest);
        const auto& b = bodies[which];
        const auto middle = which == heavy ? Body {} : bodies[heavy];   // the heavy one goes round the middle, the others round it
        return std::tanh (2.2 * (std::hypot (b.x - middle.x, b.y - middle.y) / reach[which] - 1.0));   // how far out it is, against its usual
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
        { 0.55, 0.0, 0.0, 0.3 },
        { 0.80, 0.12, -0.55, 1.45 },
        { 0.08, -0.05, 0.1, -0.8 }
    } };
    static constexpr std::array<double, 3> weigh { 4.0, 1.0, 0.4 };
    static constexpr double dish = 0.9, rim = 4.0, soft = 0.05, fastest = 9.0;
    static constexpr double lopsided = 0.06;              // the dish is a little steeper one way than the other, so the path they take together keeps turning
    static constexpr double guide = 0.3, oval = 0.3, roll = 0.12;     // how firmly the light two are kept in orbit, how far from round, and how firmly all three are kept going round the dish

    void step (double dt) noexcept
    {
        std::array<double, 3> fx {}, fy {};
        nearest = 9.0;

        for (std::size_t i = 0; i < 3; ++i)
        {
            const auto& a = bodies[i];
            const auto out = std::hypot (a.x, a.y);
            const auto over = std::max (0.0, out - 0.9);

            const auto back = dish + rim * over / std::max (0.01, out);
            fx[i] -= (back + lopsided) * a.x;
            fy[i] -= (back - lopsided) * a.y;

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
            }
        }

        for (std::size_t i = 0; i < 3; ++i)
        {
            bodies[i].vx += fx[i] * dt;
            bodies[i].vy += fy[i] * dt;
        }
        keepRolling (dt);
        keepInOrbit (medium, dt);
        keepInOrbit (light, dt);

        for (auto& a : bodies)
        {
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

    // All three as one, going round the dish: helped when slow, held back when fast, and leaned towards going round. Everyone gets the
    // same nudge, so how the light two go round the heavy one isn't touched.
    void keepRolling (double dt) noexcept
    {
        Body all;
        for (std::size_t i = 0; i < 3; ++i)
        {
            const auto part = weigh[i] / (weigh[heavy] + weigh[medium] + weigh[light]);
            all.x += part * bodies[i].x;
            all.y += part * bodies[i].y;
            all.vx += part * bodies[i].vx;
            all.vy += part * bodies[i].vy;
        }
        const auto far2 = all.x * all.x + all.y * all.y, round2 = reach[heavy] * reach[heavy], wants = dish * round2;
        const auto has = 0.5 * (all.vx * all.vx + all.vy * all.vy + (dish + lopsided) * all.x * all.x + (dish - lopsided) * all.y * all.y);
        const auto slow = std::expm1 (-0.35 * std::clamp ((has - wants) / wants, -1.0, 1.0) * dt);
        const auto spin = roll * dt * (round2 * std::sqrt (dish) - (all.x * all.vy - all.y * all.vx)) / (far2 + 0.05);
        for (auto& b : bodies)
        {
            b.vx += slow * all.vx - spin * all.y;
            b.vy += slow * all.vy + spin * all.x;
        }
    }

    // Leans one gently back towards going round the heavy one, at its own reach. Weak enough that the others can pull it well out of shape.
    void keepInOrbit (std::size_t i, double dt) noexcept
    {
        auto& a = bodies[i];
        const auto& big = bodies[heavy];
        const auto x = a.x - big.x, y = a.y - big.y, vx = a.vx - big.vx, vy = a.vy - big.vy;
        const auto far2 = x * x + y * y, round2 = reach[i] * reach[i], held = pull * (weigh[heavy] + weigh[i]);
        const auto turning2 = dish + held / std::pow (round2 + soft, 1.5);   // how fast a round orbit there turns, squared
        const auto share = guide * dt / (far2 + 0.01);

        // Going round: too slow is helped, too fast is held back.
        const auto spin = share * (round2 * std::sqrt (turning2) - (x * vy - y * vx));
        // In and out: the same, by how much energy it has.
        const auto has = 0.5 * (vx * vx + vy * vy + dish * far2) - held / std::sqrt (far2 + soft);
        const auto wants = 0.5 * round2 * (turning2 * (1.0 + oval) + dish) - held / std::sqrt (round2 + soft);
        const auto push = -share * std::clamp ((has - wants) / (round2 * turning2), -1.0, 1.0) * (x * vx + y * vy);
        const auto px = push * x - spin * y, py = push * y + spin * x, back = weigh[i] / weigh[heavy];
        a.vx += px;
        a.vy += py;
        bodies[heavy].vx -= back * px;   // and the heavy one is pushed back, as by any pull
        bodies[heavy].vy -= back * py;
    }

    Settings settings;
    std::array<Body, 3> bodies = initialBodies;
    std::array<double, knobs> at { 0.5, 0.5, 0.5 };
    std::array<double, 3> reach { 0.55, 0.28, 0.48 };
    double pull = 0.2, nearest = 1.0;
};
}