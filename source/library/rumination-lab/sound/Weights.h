#pragma once

#include "Glide.h"
#include "Seed.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// Four weights round a heavy hub, each on a spring to it, as four movements that belong together. Nothing joins the weights to each
// other: hit one and it drags the hub, and the hub pulls on the rest. They move about on a plane, so a spring swings round as well
// as stretching, and what goes out is how far out or in each has gone. Only hits and Restless put energy in, so it always comes to rest.
namespace rumination
{
class Weights
{
public:
    static constexpr std::size_t count = 4;
    struct Point
    {
        double x = 0.0, y = 0.0;   // y is up
    };
    struct Settings
    {
        double hz = 1.0;          // about how often a weight swings
        double springs = 0.4;     // 0, nothing joins them, to 1, stiff: all go together
        double swing = 0.5;       // how long it goes on: 0 a thud, 1 for nearly a minute at 1 Hz
        double uneven = 0.5;      // 0, four the same, to 1, from light, the first, to heavy, the last
        double restless = 0.0;    // small knocks at random, so it moves with nothing hitting it
    };

    explicit Weights (std::uint32_t seed = 1) noexcept : random (seed) {}
    void prepare (double blocksASecond) noexcept
    {
        seconds = 1.0 / blocksASecond;
        weights = {};
        hub = {};
    }
    void set (const Settings& s) noexcept { settings = s; }

    // Knocks a weight, or the hub, 0 to 1 as hard as it goes, towards a direction.
    void hit (std::size_t which, double howHard, Point towards) noexcept { push (weights[which % count], heavy (which % count), 1.7 * std::clamp (howHard, 0.0, 1.0), towards); }
    void hitHub (double howHard, Point towards) noexcept { push (hub, 1.0, 1.2 * std::clamp (howHard, 0.0, 1.0), towards); }
    // Outwards and a little to one side, so it swings round as well.
    void hit (std::size_t which, double howHard) noexcept
    {
        const auto out = home (which % count);
        hit (which, howHard, { out.x - 0.7 * out.y, out.y + 0.7 * out.x });
    }

    // Once a block.
    void tick() noexcept
    {
        // Springs make it stiffer, so quicker: that is taken back out, and hz stays hz.
        const auto turn = 6.283185307179586 * std::clamp (settings.hz, 0.001, 60.0) * seconds / std::sqrt (1.0 + 0.6 * stiff());
        const auto steps = 1 + static_cast<int> (turn / 0.05);
        for (int i = 0; i < steps; ++i)
            step (turn / steps);
    }

    // How far it is out from its own place, up to 1, or in towards the middle, down to -1. 0 at rest.
    double level (std::size_t which) const noexcept
    {
        const auto out = home (which);
        return std::clamp ((weights[which].at.x * out.x + weights[which].at.y * out.y) / length, -1.0, 1.0);
    }
    // Where they are, with the hub's own place at 0. At rest each weight is 2 from it.
    Point where (std::size_t which) const noexcept { return { home (which).x + weights[which].at.x, home (which).y + weights[which].at.y }; }
    Point middle() const noexcept { return hub.at; }

private:
    static constexpr double length = 2.0, hubWeight = 2.2;   // a spring's at rest, and the hub's
    struct Body
    {
        Point at, speed;   // from its own place
    };

    static constexpr Point home (std::size_t i) noexcept
    {
        constexpr auto side = length * 0.7071067811865476;
        return { i % 2 == 0 ? -side : side, i < 2 ? side : -side };   // 1 and 2 above, 3 and 4 below
    }
    Point fromHub (std::size_t i) const noexcept { return { where (i).x - hub.at.x, where (i).y - hub.at.y }; }
    double stiff() const noexcept { return 6.0 * std::pow (std::clamp (settings.springs, 0.0, 1.0), 1.5); }
    double heavy (std::size_t i) const noexcept
    {
        constexpr std::array<double, count> octaves { -1.1, -0.45, 0.35, 1.2 };
        return std::exp2 (std::clamp (settings.uneven, 0.0, 1.0) * octaves[i]);
    }
    // The same knock swings a light one and a heavy one as far.
    static void push (Body& body, double weight, double much, Point towards) noexcept
    {
        const auto far = std::max (1.0e-9, std::hypot (towards.x, towards.y));
        body.speed.x += much / std::sqrt (weight) * towards.x / far;
        body.speed.y += much / std::sqrt (weight) * towards.y / far;
    }
    static void move (Body& body, Point force, double weight, double dt, double dies, double most) noexcept
    {
        body.speed.x = (body.speed.x + force.x / weight * dt) * dies;
        body.speed.y = (body.speed.y + force.y / weight * dt) * dies;
        body.at.x += body.speed.x * dt;
        body.at.y += body.speed.y * dt;
        // It can go no further than this from its own place, and bounces off.
        const auto far = std::hypot (body.at.x, body.at.y);
        if (far <= most)
            return;
        const Point out { body.at.x / far, body.at.y / far };
        const auto outwards = body.speed.x * out.x + body.speed.y * out.y;
        body.at = { out.x * most, out.y * most };
        if (outwards > 0.0)
        {
            body.speed.x -= 1.6 * outwards * out.x;
            body.speed.y -= 1.6 * outwards * out.y;
        }
    }
    void step (double dt) noexcept
    {
        const auto pull = stiff(), knocks = std::clamp (settings.restless, 0.0, 1.0);
        const auto dies = std::exp (-1.2 * std::pow (0.004, std::clamp (settings.swing, 0.0, 1.0)) * dt);
        Point onHub { -0.3 * hub.at.x, -0.3 * hub.at.y };
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto to = fromHub (i);
            const auto far = std::max (1.0e-6, std::hypot (to.x, to.y)), force = pull * (far - length) / far;
            onHub.x += force * to.x;
            onHub.y += force * to.y;
            if (knocks > 0.0 && random.next() < 0.35 * dt)   // now and then, about twice a swing for each weight
            {
                const auto turn = random.between (0.0, 6.283185307179586);
                push (weights[i], heavy (i), 1.4 * knocks * random.next(), { std::cos (turn), std::sin (turn) });
            }
            move (weights[i], { -weights[i].at.x - force * to.x, -weights[i].at.y - force * to.y }, heavy (i), dt, dies, 1.0);
        }
        move (hub, onHub, hubWeight, dt, dies, 0.7);
    }

    Settings settings;
    std::array<Body, count> weights {};
    Body hub;
    double seconds = 1.0 / 1500.0;
    Chance random;
};
}
