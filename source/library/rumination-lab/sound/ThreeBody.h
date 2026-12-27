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
        std::array<double, knobs> knob { 0.5, 0.5, 0.5, 0.5, 0.49, 0.25 };   // 0 to 1
        std::array<double, knobs> amount {};                                 // the attenuverters, -1 to 1
    };
    struct Body { double x = 0.0, y = 0.0, vx = 0.0, vy = 0.0; };

    void set (const Settings& s) noexcept { settings = s; }

    void advance (double seconds) noexcept
    {
        for (std::size_t k = 0; k < knobs; ++k)
            at[k] = moveTravel (settings.knob[k], settings.amount[k], heardBy (k));
        pull = 0.32 * std::exp2 (1.6 * (at[gravity] - 0.5));
        const auto apart = 1.6 * at[uneven];
        weigh = { std::exp2 (0.7 * apart), 1.0, std::exp2 (-apart) };
        rim = 4.0 * std::exp2 (3.0 * (at[edge] - 0.5));
        keeps = 0.35 + 0.9 * at[lively];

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
            return std::tanh (1.6 - 5.5 * nearest);
        return std::tanh (3.0 * (std::hypot (bodies[which].x, bodies[which].y) - 0.55));
    }
    double heardBy (std::size_t k) const noexcept { return phaseOf ({ bodies[listensTo[k]].x, bodies[listensTo[k]].y }, k, knobs); }   // -1 to 1
    double moved (std::size_t k) const noexcept { return at[k]; }                                                                      // 0 to 1
    double hz() const noexcept { return 0.05 * std::exp2 (7.32 * at[speed]); }                                                          // 0.05 to 8
    double push() const noexcept { return at[hits]; }   // how hard a hit should push it now
    double weight (std::size_t i) const noexcept { return weigh[i]; }
    const std::array<Body, 3>& where() const noexcept { return bodies; }

private:
    static constexpr double dish = 0.5, soft = 0.07, fastest = 9.0;   // how steep it is, how near two can get before the pull stops growing, and a top speed that only hard knocks one after another get near

    void step (double dt) noexcept
    {
        std::array<double, 3> fx {}, fy {};
        auto wants = keeps, has = 0.0;   // all the energy, falling and moving, so two can't pair up and sit there
        nearest = 9.0;
        for (std::size_t i = 0; i < 3; ++i)
        {
            const auto& a = bodies[i];
            const auto out = std::hypot (a.x, a.y), over = std::max (0.0, out - 0.9);
            has += weigh[i] * 0.5 * (a.vx * a.vx + a.vy * a.vy + dish * out * out + rim * over * over);
            const auto back = dish + rim * over / std::max (0.01, out);   // a gentle slope to the middle, then the ring
            fx[i] -= back * a.x;
            fy[i] -= back * a.y;
            for (std::size_t j = 0; j < 3; ++j)
                if (j != i)
                {
                    const auto dx = bodies[j].x - a.x, dy = bodies[j].y - a.y, d = dx * dx + dy * dy, near = d + soft;
                    nearest = std::min (nearest, std::sqrt (d));
                    const auto pulls = pull * weigh[j] / (near * std::sqrt (near));
                    has -= 0.5 * pull * weigh[i] * weigh[j] / std::sqrt (near);
                    wants -= 0.55 * pull * weigh[i] * weigh[j];
                    fx[i] += pulls * dx;
                    fy[i] += pulls * dy;
                }
        }
        // Tired, it is helped the way it is going. Wild, it is held back.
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
    std::array<Body, 3> bodies { { { 0.55, 0.1, -0.2, 0.7 }, { -0.5, 0.35, -0.3, -0.6 }, { -0.1, -0.6, 0.8, 0.1 } } };
    std::array<double, 3> weigh { 1.47, 1.0, 0.57 };
    std::array<double, knobs> at { 0.5, 0.5, 0.5, 0.5, 0.49, 0.25 };
    double pull = 0.32, rim = 4.0, keeps = 0.8, nearest = 1.0;

};
}
