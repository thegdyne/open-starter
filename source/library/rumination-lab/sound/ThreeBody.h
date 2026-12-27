#pragma once

#include "Modulation.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// Three bodies in a round dish, each pulling on the other two. They drift, fall together and sling each other out, and never do the same
// thing twice. Where they are turns the knobs that drive them, so it plays itself.
//
//   ThreeBody bodies;
//   every tickSamples:  bodies.set (settings);
//                       bodies.advance (tickSamples / rate);
//   then level (0 to 3) is what moves other things, -1 to 1: how far out each body is, and how close two of them are.
//
// The feedback is the standard modulation, with the dish as its plane: each knob listens to one body, in its own direction round the dish,
// a sixth of a turn on from the knob before. The body going that way turns the knob up, going the other way turns it down, by its
// attenuverter. moved() is where that has taken each knob, for the page.
namespace rumination
{
class ThreeBody
{
public:
    enum Knob : std::size_t { gravity, uneven, edge, lively, speed, hits, knobs };
    static constexpr std::array<std::size_t, knobs> listensTo { 0, 1, 2, 1, 2, 0 };   // two knobs to a body, neither pair in line
    struct Settings
    {
        std::array<double, knobs> knob { 0.5, 0.5, 0.5, 0.5, 0.4, 0.25 };   // 0 to 1
        std::array<double, knobs> amount {};                                 // the attenuverters, -1 to 1
    };
    struct Body { double x = 0.0, y = 0.0, vx = 0.0, vy = 0.0; };

    void set (const Settings& s) noexcept { settings = s; }

    void advance (double seconds) noexcept
    {
        for (std::size_t k = 0; k < knobs; ++k)
            at[k] = moveTravel (settings.knob[k], settings.amount[k], heardBy (k));
        pull = 0.32 * std::exp2 (3.0 * (at[gravity] - 0.5));
        const auto apart = 1.6 * at[uneven];
        weigh = { std::exp2 (0.7 * apart), 1.0, std::exp2 (-apart) };
        rim = 14.0 * std::exp2 (3.0 * (at[edge] - 0.5));
        keeps = 0.25 + 0.75 * at[lively];

        // A long gap is cut short, never taken in big steps: those would throw them out of the dish.
        const auto time = std::min (2.6 * hz() * std::max (0.0, seconds), 0.25);
        const auto parts = 1 + static_cast<int> (time / 0.004);
        for (int i = 0; i < parts; ++i)
            step (time / parts);
    }

    // Knocks the nearest one sideways, 0 to 1 as hard as it goes.
    void push (double howHard, double x, double y) noexcept
    {
        auto* one = &bodies[0];
        for (auto& b : bodies)
            if (std::hypot (b.x - x, b.y - y) < std::hypot (one->x - x, one->y - y))
                one = &b;
        const auto out = std::max (0.05, std::hypot (one->x, one->y));
        one->vx -= 1.6 * howHard * one->y / out;
        one->vy += 1.6 * howHard * one->x / out;
    }

    // 0 to 2: how far out each is, big, middle and small. 3: up as two pass close by.
    double level (std::size_t which) const noexcept
    {
        if (which > 2)
            return std::tanh (1.6 - 5.5 * nearest());
        return std::tanh (3.0 * (std::hypot (bodies[which].x, bodies[which].y) - 0.55));
    }
    double heardBy (std::size_t k) const noexcept { return phaseOf ({ bodies[listensTo[k]].x, bodies[listensTo[k]].y }, k, knobs); }   // -1 to 1
    double moved (std::size_t k) const noexcept { return at[k]; }                                                                      // 0 to 1
    double hz() const noexcept { return 0.05 * std::exp2 (7.32 * at[speed]); }                                                          // 0.05 to 8
    double push() const noexcept { return at[hits]; }   // how hard a hit should push it now
    double weight (std::size_t i) const noexcept { return weigh[i]; }
    const std::array<Body, 3>& where() const noexcept { return bodies; }
    // All it has, falling and moving. The pulls and moves in step() keep it to a few
    // parts in ten thousand over ten minutes. Only what follows them there, the knobs and pushes change it.
    double energy() const noexcept
    {
        auto has = 0.0;
        for (std::size_t i = 0; i < 3; ++i)
        {
            const auto& b = bodies[i];
            const auto out = std::hypot (b.x, b.y), over = std::max (0.0, out - 0.9);
            has += 0.5 * weigh[i] * (b.vx * b.vx + b.vy * b.vy + dishX * b.x * b.x + dishY * b.y * b.y + rim * over * over * (1.0 + 4.0 * over * over));
            for (std::size_t j = i + 1; j < 3; ++j)
                has -= pull * weigh[i] * weigh[j] / std::sqrt (apartSquared (i, j) + soft);
        }
        return has;
    }

private:
    static constexpr double dishX = 0.62, dishY = 0.38;   // how steep it is each way. Not quite round, or they could settle into a ring and just go round
    static constexpr double fastest = 9.0;                 // nothing but hard knocks one after another gets near it
    static constexpr double soft = 0.03;   // how near two can get before the pull stops growing

    double apartSquared (std::size_t i, std::size_t j) const noexcept
    {
        const auto x = bodies[j].x - bodies[i].x, y = bodies[j].y - bodies[i].y;
        return x * x + y * y;
    }
    // The nearest two, easing over from one pair to the next, so level (3) has no corners.
    double nearest() const noexcept
    {
        auto near = 0.0;
        for (std::size_t i = 0; i < 3; ++i)
            for (std::size_t j = i + 1; j < 3; ++j)
            {
                const auto d = 1.0 / (apartSquared (i, j) + 1.0e-4);
                near += d * d * d;
            }
        return std::pow (near, -1.0 / 6.0);
    }

    using Pulls = std::array<std::array<double, 2>, 3>;
    Pulls pulls() const noexcept
    {
        Pulls f {};
        for (std::size_t i = 0; i < 3; ++i)
        {
            const auto& a = bodies[i];
            const auto out = std::hypot (a.x, a.y), over = std::max (0.0, out - 0.9), back = rim * over * (1.0 + 8.0 * std::min (0.5, over * over)) / std::max (0.01, out);
            f[i][0] -= (dishX + back) * a.x;
            f[i][1] -= (dishY + back) * a.y;
            for (std::size_t j = i + 1; j < 3; ++j)
            {
                const auto x = bodies[j].x - a.x, y = bodies[j].y - a.y, d = x * x + y * y + soft, g = pull / (d * std::sqrt (d));
                f[i][0] += g * weigh[j] * x;
                f[i][1] += g * weigh[j] * y;
                f[j][0] -= g * weigh[i] * x;
                f[j][1] -= g * weigh[i] * y;
            }
        }
        return f;
    }
    // Half the pull, the move, the other half: over a close pass it gives back what it took.
    void step (double dt) noexcept
    {
        const auto pushed = [this, dt] {
            const auto f = pulls();
            for (std::size_t i = 0; i < 3; ++i)
            {
                bodies[i].vx += 0.5 * dt * f[i][0];
                bodies[i].vy += 0.5 * dt * f[i][1];
            }
        };
        pushed();
        for (auto& b : bodies)
        {
            b.x += dt * b.vx;
            b.y += dt * b.vy;
        }
        pushed();
        // Two that have been going round each other too long are wound up until they fly apart, as the third would do in the end.
        auto pair = 0U;
        for (std::size_t i = 0; i < 3; ++i)
            for (std::size_t j = i + 1; j < 3; ++j, ++pair)
            {
                auto& since = together[pair];
                const auto near = 1.0 / (1.0 + std::pow (apartSquared (i, j) / 0.2, 3.0));   // 1 when close, half at 0.45 apart
                since += (near - since) * dt / 2.5;
                const auto wind = std::expm1 (5.0 * std::max (0.0, since - 0.45) * near * dt), all = weigh[i] + weigh[j];
                const auto vx = wind * (bodies[j].vx - bodies[i].vx) / all, vy = wind * (bodies[j].vy - bodies[i].vy) / all;
                bodies[i].vx -= weigh[j] * vx;
                bodies[i].vy -= weigh[j] * vy;
                bodies[j].vx += weigh[i] * vx;
                bodies[j].vy += weigh[i] * vy;
            }
        // Tired, it is helped the way it is going. Wild, it is held back. How much it should have goes down with how hard they pull.
        const auto wants = keeps - 1.1 * pull * (weigh[0] * weigh[1] + weigh[0] * weigh[2] + weigh[1] * weigh[2]);
        const auto keep = std::exp (-0.35 * std::clamp ((energy() - wants) / keeps, -1.0, 1.0) * dt);
        for (auto& b : bodies)
        {
            const auto held = keep / std::max (1.0, std::hypot (b.vx, b.vy) / fastest);
            b.vx *= held;
            b.vy *= held;
        }
    }

    Settings settings;
    std::array<Body, 3> bodies { { { 0.55, 0.1, -0.2, 0.7 }, { -0.5, 0.35, -0.3, -0.6 }, { -0.1, -0.6, 0.8, 0.1 } } };
    std::array<double, 3> weigh { 1.47, 1.0, 0.57 };
    std::array<double, knobs> at { 0.5, 0.5, 0.5, 0.5, 0.4, 0.25 };
    std::array<double, 3> together {};
    double pull = 0.32, rim = 6.0, keeps = 0.85;

};
}
