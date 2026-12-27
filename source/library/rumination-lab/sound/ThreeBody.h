#pragma once

#include "Modulation.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// A heavy body cruises round a ring in the dish, and two light ones orbit it as it goes, tugging each other's orbits out of shape.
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
        keeps = 0.35 + 0.9 * at[energy];
        reach = { 0.0, 0.2 + 0.16 * at[energy], 0.34 + 0.28 * at[energy] };

        const auto time  = std::min (2.6 * hz() * std::max (0.0, seconds), 0.25);
        const auto parts = 1 + static_cast<int> (time / 0.004);
        const auto dt    = time / parts;

        for (int i = 0; i < parts; ++i)
            step (dt);
    }

    // Raw modulation signal (-1 to 1) for any of the 4 outputs.
    double level (std::size_t which) const noexcept
    {
        const auto& b = bodies[which >= close ? heavy : which];
        const auto& ship = bodies[heavy];
        if (which >= close)
            return std::tanh (1.9 - 6.0 * nearest);
        if (which == heavy)   // from side to side as it goes round, as it is always about as far out
            return std::tanh (1.5 * b.x);
        return std::tanh (2.2 * (std::hypot (b.x - ship.x, b.y - ship.y) / reach[which] - 1.0));   // how far it is from the heavy one, against its usual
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
    static constexpr double ringR = 0.58;   // track radius for the heavy body
    static constexpr double dishRim = 0.92;
    static constexpr double rim = 4.0, soft = 0.05, fastest = 9.0;
    static constexpr std::array<double, 3> weigh { 4.5, 0.5, 0.35 };

    // Body 0 on the ring moving CCW; Bodies 1 & 2 initialized in local orbit around Body 0
    static constexpr std::array<Body, 3> initialBodies { {
        {  ringR,        0.00,  0.00,  0.76 },   // heavy ship on outer ring
        {  ringR + 0.20, 0.00,  0.00,  2.45 },   // pod 1 orbiting ship (CCW)
        {  ringR - 0.24, 0.05,  0.10, -0.80 }    // pod 2 orbiting ship (opposite side)
    } };

    void step (double dt) noexcept
    {
        std::array<double, 3> fx {}, fy {};
        nearest = 9.0;

        // 1. Heavy body (0): circular groove at ringR + smooth tangential cruise
        {
            const auto& ship = bodies[0];
            const auto out = std::hypot (ship.x, ship.y);
            const auto invOut = 1.0 / std::max (0.01, out);
            const auto rx = ship.x * invOut, ry = ship.y * invOut;   // radial unit
            const auto tx = -ry,             ty = rx;                // tangent unit (CCW)

            const auto vr = ship.vx * rx + ship.vy * ry;
            const auto vt = ship.vx * tx + ship.vy * ty;

            // Groove pulls toward ringR; light radial damping keeps it fluid. Its own speed carries it out to about 0.85
            const auto radial = -3.0 * (out - ringR) - 0.65 * vr;
            // Cruise control maintains steady lap speed (scaled by energy)
            const auto vCruise = 0.85 * std::sqrt (keeps);
            const auto tangent = 1.4 * (vCruise - vt);

            fx[0] += radial * rx + tangent * tx;
            fy[0] += radial * ry + tangent * ty;
        }

        // 2. Soft outer rim for all bodies so nothing leaves the dish
        for (std::size_t i = 0; i < 3; ++i)
        {
            const auto& a = bodies[i];
            const auto out = std::hypot (a.x, a.y);
            const auto over = std::max (0.0, out - dishRim);
            if (over > 0.0)
            {
                const auto back = rim * over / std::max (0.01, out);
                fx[i] -= back * a.x;
                fy[i] -= back * a.y;
            }
        }

        // 3. Pairwise gravity (ship <-> pods, plus pod <-> pod for chaotic lane-swapping)
        for (std::size_t i = 0; i < 3; ++i)
        {
            for (std::size_t j = i + 1; j < 3; ++j)
            {
                const auto dx = bodies[j].x - bodies[i].x;
                const auto dy = bodies[j].y - bodies[i].y;
                const auto d2 = dx * dx + dy * dy;
                const auto d  = std::sqrt (d2);
                const auto near = d2 + soft;
                const auto invSqrtNear = 1.0 / std::sqrt (near);

                nearest = std::min (nearest, d);

                // Boost pod-to-pod interaction slightly so they perturb each other
                const auto boost = (i > 0) ? 2.2 : 1.0;
                const auto pairPull = pull * boost * invSqrtNear / near;

                fx[i] += pairPull * weigh[j] * dx;
                fy[i] += pairPull * weigh[j] * dy;
                fx[j] -= pairPull * weigh[i] * dx;
                fy[j] -= pairPull * weigh[i] * dy;

                // Soft local leash so pods don't escape Body 0, well past their own orbits
                if (const auto longest = 1.6 * reach[j]; i == 0 && d > longest)
                {
                    const auto leash = 3.5 * (d - longest) / d;
                    fx[j] -= leash * dx;
                    fy[j] -= leash * dy;
                }
            }
        }

        // 4. Integrate Body 0 (ship)
        {
            auto& ship = bodies[0];
            ship.vx += fx[0] * dt;
            ship.vy += fy[0] * dt;
            const auto fast = std::hypot (ship.vx, ship.vy);
            if (fast > fastest) { ship.vx *= fastest / fast; ship.vy *= fastest / fast; }
            ship.x += ship.vx * dt;
            ship.y += ship.vy * dt;
        }

        // 5. Integrate Pods (1 & 2) with energy regulated relative to Body 0
        const auto& ship = bodies[0];
        for (std::size_t i = 1; i < 3; ++i)
        {
            auto& p = bodies[i];
            p.vx += fx[i] * dt;
            p.vy += fy[i] * dt;

            // Lean it gently back towards its own orbit round the ship: how fast it goes round, then how much energy it has.
            const auto x = p.x - ship.x, y = p.y - ship.y, vx = p.vx - ship.vx, vy = p.vy - ship.vy;
            const auto far2 = x * x + y * y, round2 = reach[i] * reach[i], held = pull * weigh[0];
            const auto turning2 = held / std::pow (round2 + soft, 1.5), share = 0.3 * dt / (far2 + 0.01);
            const auto spin = share * (round2 * std::sqrt (turning2) - (x * vy - y * vx));
            const auto has = 0.5 * (vx * vx + vy * vy) - held / std::sqrt (far2 + soft);
            const auto wants = 0.65 * round2 * turning2 - held / std::sqrt (round2 + soft);
            const auto lean = -share * std::clamp ((has - wants) / (round2 * turning2), -1.0, 1.0) * (x * vx + y * vy);
            p.vx += lean * x - spin * y;
            p.vy += lean * y + spin * x;

            const auto fast = std::hypot (p.vx, p.vy);
            if (fast > fastest) { p.vx *= fastest / fast; p.vy *= fastest / fast; }

            p.x += p.vx * dt;
            p.y += p.vy * dt;
        }
    }

    Settings settings;
    std::array<Body, 3> bodies = initialBodies;
    std::array<double, 3> reach { 0.0, 0.28, 0.48 };
    std::array<double, knobs> at { 0.5, 0.5, 0.5 };
    double pull = 0.32, keeps = 0.8, nearest = 1.0;
};
}