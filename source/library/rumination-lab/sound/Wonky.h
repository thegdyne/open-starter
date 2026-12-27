#pragma once

#include "Glide.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>

// Four movements that are chaotic but belong together. A hub hangs between four fixed posts on four elastics, each at its own tension,
// with a bar through it, loose on a pin and heavier at one end. The hub throws the heavy end about, the heavy end throws the hub, and
// neither can settle: it is two pendulums in one, which is the simplest thing that never does the same twice. What goes out is how far
// each elastic is stretched. Elastic only pulls: it goes slack, and takes up again gently, so everything that comes out is smooth.
//
// Load is how wonky it is. At 0 the bar is balanced and does nothing, and the hub swings plainly.
// Restless keeps it going: pushed the way it is already moving when it slows, held back when it goes too fast. There is no beat in it.
namespace rumination
{
class Wonky
{
public:
    static constexpr std::size_t count = 4;
    struct Point
    {
        double x = 0.0, y = 0.0;   // y is up
    };
    struct Settings
    {
        double hz = 1.0;                                              // about how often it swings. Everything goes with it
        std::array<double, count> tension { 0.3, 0.6, 0.45, 0.75 };   // 0 to 1: top left, top right, bottom left, bottom right
        double load = 0.6;                                            // 0, the bar is balanced, to 1, nearly all at the long end
        double gravity = 0.5;                                         // 0, the bar floats over, to 1, it hangs and swings hard
        double swing = 0.6;                                           // how long it goes on after a knock, and how far it wanders between lively and calm
        double restless = 0.55;                                       // how lively it keeps itself. At 0 only knocks move it
    };

    void prepare (double blocksASecond) noexcept
    {
        seconds = 1.0 / blocksASecond;
        live = rest = push = {};
        live.w = 0.01;   // never quite still, so Restless has something to push
    }
    void set (const Settings& s) noexcept
    {
        settings = s;
        auto all = 0.0;
        for (std::size_t i = 0; i < count; ++i)
            all += pull[i] = std::exp2 (4.0 * std::clamp (s.tension[i], 0.0, 1.0) - 2.0);
        // A stiffer lot swings quicker: that is taken out here, and hz stays hz.
        for (auto& p : pull)
            p *= count / all;
        const auto load = std::clamp (s.load, 0.0, 1.0);
        lean = barWeight * 1.1 * load;
        turnsLike = 0.35 + 1.1 * load * lean;
        gravity = 0.35 + 1.45 * std::clamp (s.gravity, 0.0, 1.0);   // never none: weightless, it only spins
        drag = 1.2 * std::pow (0.02, std::clamp (s.swing, 0.0, 1.0));
    }

    // Knocks the hub, or, along the bar from it, up to longEnd or down to -shortEnd, the bar: 0 to 1 as hard as it goes, towards a direction.
    void knock (double howHard, Point towards, double along = 0.0) noexcept
    {
        const auto far = std::max (1.0e-9, std::hypot (towards.x, towards.y)), much = 2.4 * std::clamp (howHard, 0.0, 1.0);
        const Point hit { much * towards.x / far, much * towards.y / far };
        const auto onBar = std::min (1.0, std::abs (along));
        push.vx += (1.0 - 0.6 * onBar) * hit.x;
        push.vy += (1.0 - 0.6 * onBar) * hit.y;
        push.w -= 1.4 * along * (std::cos (live.a) * hit.x + std::sin (live.a) * hit.y);
    }

    // Once a block.
    void tick() noexcept
    {
        const auto time = 3.4 * std::clamp (settings.hz, 0.001, 60.0) * seconds;
        const auto steps = 1 + static_cast<int> (time / 0.02);
        for (int i = 0; i < steps; ++i)
        {
            // A knock arrives over about a tenth of a swing, so it bends the movement and never jolts it.
            const auto arrives = 1.0 - std::exp (-6.0 * time / steps);
            for (const auto part : { &Body::vx, &Body::vy, &Body::w })
            {
                live.*part += push.*part * arrives;
                push.*part *= 1.0 - arrives;
            }
            step (live, time / steps, slowing());
            step (rest, time / steps, 1.5);   // the same, hardly able to swing: where it would hang
        }
    }

    // How far an elastic is stretched past where it would hang, up to 1, or how far it has come in, down to -1.
    double level (std::size_t which) const noexcept { return std::tanh (0.8 * (across (live, which).far - across (rest, which).far)); }
    bool slack (std::size_t which) const noexcept { return across (live, which).far <= length; }

    static constexpr double longEnd = 1.5, shortEnd = 0.8, rim = 0.32;
    static constexpr Point post (std::size_t i) noexcept { return { i % 2 == 0 ? -2.0 : 2.0, i < 2 ? 1.6 : -1.6 }; }
    Point hub() const noexcept { return { live.x, live.y }; }
    double tipped() const noexcept { return live.a; }   // which way the long, heavy end points: 0 up, more is to the left. It hangs down
    static constexpr Point tie (std::size_t i) noexcept { return { i % 2 == 0 ? -rim : rim, i < 2 ? rim : -rim }; }   // from the hub's middle

private:
    static constexpr double length = 1.2, barWeight = 0.8, weight = 1.0 + barWeight;   // length: an elastic's, unstretched
    struct Body
    {
        double x = 0.0, y = 0.0, a = 3.141592653589793, vx = 0.0, vy = 0.0, w = 0.0;
    };
    struct Elastic
    {
        double far, x, y;   // how long, and which way it goes from the hub to its post
    };

    static Elastic across (const Body& b, std::size_t i) noexcept
    {
        const auto x = post (i).x - tie (i).x - b.x, y = post (i).y - tie (i).y - b.y;
        return { std::max (1.0e-6, std::hypot (x, y)), x, y };
    }
    // How fast it loses speed. Below 0 it gains.
    double slowing() const noexcept
    {
        const auto wants = 2.5 * std::clamp (settings.restless, 0.0, 1.0);
        if (wants < 0.02)
            return drag;
        const auto has = live.vx * live.vx + live.vy * live.vy + turnsLike * live.w * live.w;
        const auto calm = 1.0 - std::clamp (settings.swing, 0.0, 1.0), firmly = 0.04 + 0.5 * calm * calm;
        return firmly * std::clamp (has / (wants * wants) - 1.0, -1.0, 2.0);
    }
    void step (Body& b, double dt, double slows) const noexcept
    {
        auto fx = 0.0, fy = -weight * gravity;
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto e = across (b, i);
            const auto past = 0.5 * (e.far - length + std::sqrt ((e.far - length) * (e.far - length) + 0.06));   // nothing when slack, without a corner
            const auto force = 1.3 * pull[i] * past * (1.0 + 0.15 * past * past) / e.far;   // the further, the tighter
            fx += force * e.x;
            fy += force * e.y;
        }
        // The hub, and the bar on its pin, each pulling on the other.
        const auto c = std::cos (b.a), s = std::sin (b.a);
        const auto turns = lean * (gravity * s + (c * fx + s * fy) / weight) / (turnsLike - lean * lean / weight);
        const auto out = lean * b.w * b.w, side = lean * turns;
        const auto dies = std::exp (-slows * dt);
        b.vx = (b.vx + (fx - out * s + side * c) / weight * dt) * dies;
        b.vy = (b.vy + (fy + out * c + side * s) / weight * dt) * dies;
        b.w = (b.w + turns * dt) * dies;
        b.x += b.vx * dt;
        b.y += b.vy * dt;
        b.a += b.w * dt;
    }

    Settings settings;
    std::array<double, count> pull { 1.0, 1.0, 1.0, 1.0 };
    Body live, rest, push;   // push: what is left to arrive of the knocks
    double gravity = 0.9, lean = 0.0, turnsLike = 0.35, drag = 0.1, seconds = 1.0 / 1500.0;   // lean and turnsLike: the bar's weight times how far off, and that again
};
}
