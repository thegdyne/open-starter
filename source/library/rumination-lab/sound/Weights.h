#pragma once

#include "Glide.h"
#include "Seed.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// Four weights on springs, as four movements that belong together. Each is pulled back to the middle, tied to its two neighbours,
// and tied to a heavier hub that they drag about between them. Hit one and it swings, bounces off its ends and sets the others going,
// a little later and by less. Nothing puts energy in but hits and Restless, so it can't run away, and it always comes to rest.
namespace rumination
{
class Weights
{
public:
    static constexpr std::size_t count = 4;
    struct Settings
    {
        double hz = 1.0;          // about how often a weight swings
        double ties = 0.4;        // 0, each by itself, to 1, one pulls all
        double swing = 0.6;       // how long it goes on: 0 a thud, 1 for nearly a minute at 1 Hz
        double uneven = 0.5;      // 0, four the same, to 1, light to heavy, so they never fall into step
        double restless = 0.0;    // small knocks at random, so it moves with nothing hitting it
    };

    explicit Weights (std::uint32_t seed = 1) noexcept : random (seed) {}
    void prepare (double blocksASecond) noexcept
    {
        seconds = 1.0 / blocksASecond;
        at = speed = {};
        hub = hubSpeed = 0.0;
        next = 0;
    }
    void set (const Settings& s) noexcept { settings = s; }

    // Pushes one weight up, 0 to 1 as hard as it goes, or down below 0.
    void hit (std::size_t which, double howHard) noexcept { push (which % count, 1.6 * std::clamp (howHard, -1.0, 1.0)); }
    // Each hit goes to the next weight along.
    void hit (double howHard) noexcept { hit (next++ % count, howHard); }

    // Once a block.
    void tick() noexcept
    {
        // Time goes in swings, a part of a radian at a time, small enough to stay true at any speed.
        // Ties make it stiffer, so quicker: that is taken back out, and hz stays hz.
        const auto turn = 6.283185307179586 * std::clamp (settings.hz, 0.001, 60.0) * seconds / std::sqrt (1.0 + 1.4 * tied());
        const auto steps = 1 + static_cast<int> (turn / 0.05);
        for (int i = 0; i < steps; ++i)
            step (turn / steps);
    }

    double level (std::size_t which) const noexcept { return at[which]; }   // -1 to 1, 0 at rest
    double middle() const noexcept { return hub; }

private:
    double tied() const noexcept { return 3.5 * std::pow (std::clamp (settings.ties, 0.0, 1.0), 1.5); }
    void step (double dt) noexcept
    {
        const auto pull = tied();
        const auto drag = 1.2 * std::pow (0.004, std::clamp (settings.swing, 0.0, 1.0));
        const auto dies = std::exp (-drag * dt), knocks = std::clamp (settings.restless, 0.0, 1.0);
        auto onHub = -0.25 * hub;
        std::array<double, count> force {};
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto toHub = pull * (hub - at[i]);
            force[i] = -at[i] + toHub + 0.6 * pull * (at[(i + 1) % count] + at[(i + count - 1) % count] - 2.0 * at[i]);
            onHub -= toHub;
        }
        for (std::size_t i = 0; i < count; ++i)
        {
            if (knocks > 0.0 && random.next() < 0.35 * dt)   // now and then, about twice a swing for each weight
                push (i, 1.3 * knocks * (2.0 * random.next() - 1.0));
            speed[i] = (speed[i] + force[i] / heavy (i) * dt) * dies;
            at[i] += speed[i] * dt;
            bounce (at[i], speed[i]);
        }
        hubSpeed = (hubSpeed + onHub / 5.0 * dt) * dies;
        hub += hubSpeed * dt;
        bounce (hub, hubSpeed);
    }
    // Off the ends, at -1 and 1.
    static void bounce (double& where, double& moving) noexcept
    {
        if (std::abs (where) <= 1.0)
            return;
        where = std::copysign (2.0 - std::min (2.0, std::abs (where)), where);
        moving *= -0.6;
    }
    // The same knock swings a light one and a heavy one as far.
    void push (std::size_t i, double much) noexcept { speed[i] += much / std::sqrt (heavy (i)); }
    double heavy (std::size_t i) const noexcept
    {
        static constexpr std::array<double, count> octaves { -1.0, 0.45, -0.35, 1.1 };
        return std::exp2 (std::clamp (settings.uneven, 0.0, 1.0) * octaves[i]);
    }

    Settings settings;
    std::array<double, count> at {}, speed {};
    double hub = 0.0, hubSpeed = 0.0, seconds = 1.0 / 1500.0;
    std::size_t next = 0;
    Chance random;
};
}
