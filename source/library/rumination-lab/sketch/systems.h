#pragma once

#include "../sound/Glide.h"
#include "../sound/Wonky.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// Six things that swing, slosh, orbit and snap, for systems.html. Each has four movements that belong together, from -1 to 1, four
// knobs from 0 to 1, and can be pushed. Time goes in its own units, and systems.html's Speed sets how fast.
namespace rumination
{
class System
{
public:
    static constexpr std::size_t movements = 4, knobCount = 4, most = 32;
    using Knobs = std::array<double, knobCount>;

    virtual ~System() = default;
    virtual void start() noexcept = 0;
    virtual void set (const Knobs&) noexcept = 0;
    virtual void step (double dt) noexcept = 0;
    // 0 to 1 as hard as it goes, at a place on the picture: -1 to 1 across, and up.
    virtual void push (double howHard, double x, double y) noexcept = 0;
    virtual double level (std::size_t which) const noexcept = 0;
    virtual int picture (double* out) const noexcept = 0;   // where everything is, for the page to draw. Gives back how many
    virtual double pace() const noexcept = 0;               // its units in a second at 1 Hz
    virtual double longest() const noexcept { return 0.02; }

protected:
    // Keeps something lively, with no beat of its own: how fast it loses speed. Below 0 it gains.
    static double slowing (double has, double wants, double firmly = 0.12) noexcept { return firmly * std::clamp (has / (wants * wants) - 1.0, -1.0, 2.0); }
    static double octaves (double knob, double each) noexcept { return std::exp2 (2.0 * each * (std::clamp (knob, 0.0, 1.0) - 0.5)); }   // 1 in the middle
};

// Leaky buckets round a wheel, filled at the top. One side gets heavy and it turns, overshoots, stalls and goes back: Lorenz's equations.
class Waterwheel final : public System
{
public:
    static constexpr std::size_t buckets = 12;
    void start() noexcept override
    {
        full.fill (1.5);
        full[1] = 2.0;
        angle = gulp = 0.0;
        spin = 1.0;
    }
    void set (const Knobs& k) noexcept override
    {
        pour = 28.0 * octaves (k[0], 0.35);
        leak = octaves (k[1], 0.35);
        tilt = octaves (k[2], 0.4);
        rub = 9.0 * octaves (k[3], 0.7);
    }
    void step (double dt) noexcept override
    {
        side = above = 0.0;
        for (std::size_t i = 0; i < buckets; ++i)
        {
            const auto at = angle + 6.283185307179586 * static_cast<double> (i) / buckets, under = std::max (0.0, std::cos (at));
            side += full[i] * std::sin (at);
            above += full[i] * std::cos (at);
            const auto spills = 3.0 * std::max (0.0, full[i] - brim);
            full[i] += (pour * (1.0 + gulp) * under * under / 2.546 - leak * full[i] - spills) * dt;
        }
        spin += rub * (tilt * side - spin) * dt;
        angle = std::remainder (angle + spin * dt, 6.283185307179586);
        gulp *= std::exp (-3.0 * dt);
    }
    void push (double howHard, double x, double) noexcept override
    {
        gulp += 2.5 * howHard;
        spin += (x < 0.0 ? -7.0 : 7.0) * howHard;
    }
    double level (std::size_t w) const noexcept override
    {
        const std::array<double, 4> out { spin / 10.0, side / 10.0, (above - 5.0) / 9.0, (tilt * side - spin) / 7.0 };   // the last: how hard it is being pushed round
        return std::tanh (out[w]);
    }
    int picture (double* out) const noexcept override
    {
        out[0] = angle;
        out[1] = 1.0 + gulp;
        for (std::size_t i = 0; i < buckets; ++i)
            out[2 + i] = full[i] / brim;
        return 2 + static_cast<int> (buckets);
    }
    double pace() const noexcept override { return 1.25; }
    double longest() const noexcept override { return 0.004; }

private:
    static constexpr double brim = 5.0;
    std::array<double, buckets> full {};
    double angle = 0.0, spin = 0.0, gulp = 0.0, pour = 30.0, leak = 1.0, tilt = 1.0, rub = 9.0, side = 0.0, above = 0.0;
};

// A bob on a string over four magnets. It circles one, peels off round another, and never makes up its mind.
class MagnetPendulum final : public System
{
public:
    void start() noexcept override
    {
        x = 0.35;
        y = 0.1;
        vx = 0.2;
        vy = 0.5;
        time = 0.0;
    }
    void set (const Knobs& k) noexcept override
    {
        strength = 0.5 * octaves (k[0], 1.0);
        height = 0.3 + 0.5 * std::clamp (k[1], 0.0, 1.0);
        flip = std::clamp (k[2], 0.0, 1.0);
        lively = 0.25 + 1.1 * std::clamp (k[3], 0.0, 1.0);
    }
    void step (double dt) noexcept override
    {
        time += dt;
        const auto far = x * x + y * y, back = 0.7 + 0.5 * std::max (0.0, far - 1.6);
        auto fx = -back * x, fy = -back * y;
        for (std::size_t i = 0; i < 4; ++i)
        {
            const auto [mx, my] = magnet (i);
            const auto dx = mx - x, dy = my - y, d = dx * dx + dy * dy + height * height, pulls = strength * pole (i) / (d * d);
            fx += pulls * dx;
            fy += pulls * dy;
        }
        const auto dies = std::exp (-slowing (vx * vx + vy * vy, lively) * dt);
        vx = (vx + fx * dt) * dies;
        vy = (vy + fy * dt) * dies;
        x += vx * dt;
        y += vy * dt;
    }
    void push (double howHard, double px, double py) noexcept override
    {
        const auto far = std::max (0.05, std::hypot (px, py));
        vx += 2.2 * howHard * px / far;
        vy += 2.2 * howHard * py / far;
    }
    double level (std::size_t w) const noexcept override   // how near each magnet
    {
        const auto [mx, my] = magnet (w);
        return std::tanh (1.6 - 1.25 * std::hypot (mx - x, my - y));
    }
    int picture (double* out) const noexcept override
    {
        out[0] = x;
        out[1] = y;
        for (std::size_t i = 0; i < 4; ++i)
            out[2 + i] = pole (i);
        out[6] = height;
        return 7;
    }
    double pace() const noexcept override { return 4.0; }

private:
    struct Place { double x, y; };
    static constexpr Place magnet (std::size_t i) noexcept { return { i % 2 == 0 ? -0.8 : 0.8, i < 2 ? 0.8 : -0.8 }; }
    // Which way round each magnet is: 1 pulls, -1 pushes. Flip has them turning over slowly, each in its own time.
    double pole (std::size_t i) const noexcept
    {
        constexpr std::array<double, 4> turns { 0.11, 0.083, 0.137, 0.061 };
        return 1.0 + flip * (std::sin (turns[i] * time + 1.7 * static_cast<double> (i)) - 1.0);
    }
    double x = 0.0, y = 0.0, vx = 0.0, vy = 0.0, time = 0.0, strength = 0.5, height = 0.5, flip = 0.0, lively = 1.0;
};

// Water in a tray on springs. It runs to the low corner, tips the tray further, and comes surging back.
class SloshTray final : public System
{
public:
    void start() noexcept override
    {
        deep = { 1.25, 0.9, 1.05, 0.8 };
        runs = {};
        holds = 0.0;
        tipX = 0.05;
        tipY = -0.03;
        vx = 0.4;
        vy = 0.3;
    }
    void set (const Knobs& k) noexcept override
    {
        thick = 0.05 + 0.3 * k[0] * k[0];
        weight = 0.26 * octaves (k[1], 0.4);
        springs = 0.9 * octaves (k[2], 0.45);
        lively = 0.2 + 1.3 * std::clamp (k[3], 0.0, 1.0);
    }
    void step (double dt) noexcept override
    {
        // What keeps it going answers late, so it comes in swells: it builds, goes too far, and is let down again.
        holds = std::clamp (holds + 0.15 * std::clamp ((vx * vx + vy * vy) / (lively * lively) - 1.0, -1.0, 3.0) * dt, -0.6, 0.6);
        const auto dies = std::exp (-holds * dt), slows = std::exp (-thick * dt);
        std::array<double, 4> goes {};
        for (std::size_t e = 0; e < 4; ++e)   // round the edge, from each corner to the next
        {
            const auto a = ring[e], b = ring[(e + 1) % 4];
            runs[e] = (runs[e] + channel[e] * (head (a) - head (b)) * dt) * slows;
            const auto moved = runs[e] * std::max (0.0, runs[e] > 0.0 ? deep[a] : deep[b]) * dt;   // an empty corner has none to give
            goes[a] -= moved;
            goes[b] += moved;
        }
        // The further it tips the harder they pull. They are stiffer along one line than across it, and that line is askew.
        const auto tips = 1.0 + 3.0 * (tipX * tipX + tipY * tipY), along = 0.9 * tipX + 0.436 * tipY, over = 0.6 * along;
        auto tx = -springs * tips * (tipX + 0.9 * over), ty = -springs * tips * (tipY + 0.436 * over);
        for (std::size_t i = 0; i < 4; ++i)
        {
            deep[i] = std::max (0.0, deep[i] + goes[i]);
            tx += weight * deep[i] * across (i);
            ty += weight * deep[i] * up (i);
        }
        vx = (vx + tx * dt) * dies;
        vy = (vy + ty * dt) * dies;
        tipX += vx * dt;
        tipY += vy * dt;
    }
    void push (double howHard, double x, double y) noexcept override
    {
        const auto far = std::max (0.05, std::hypot (x, y));
        vx += 1.6 * howHard * x / far;
        vy += 1.6 * howHard * y / far;
    }
    double level (std::size_t w) const noexcept override { return std::tanh (1.2 * (deep[w] - 1.0)); }
    int picture (double* out) const noexcept override
    {
        for (std::size_t i = 0; i < 4; ++i)
            out[i] = deep[i];
        out[4] = tipX;
        out[5] = tipY;
        return 6;
    }
    double pace() const noexcept override { return 4.0; }

private:
    static constexpr std::array<std::size_t, 4> ring { 0, 1, 3, 2 };   // the corners in order round the edge
    static constexpr double across (std::size_t i) noexcept { return i % 2 == 0 ? -1.0 : 1.0; }
    static constexpr double up (std::size_t i) noexcept { return i < 2 ? 1.0 : -1.0; }
    double head (std::size_t i) const noexcept { return deep[i] - tipX * across (i) - tipY * up (i); }   // the tray goes down towards where it tips
    static constexpr std::array<double, 4> channel { 1.2, 2.04, 0.84, 1.56 };   // no two sides let it through the same, so it can't rock one way for ever
    std::array<double, 4> deep {}, runs {};
    double tipX = 0.0, tipY = 0.0, vx = 0.0, vy = 0.0, holds = 0.0, thick = 0.1, weight = 0.3, springs = 1.1, lively = 0.8;
};

// Three masses falling round each other inside a soft ring: long glides, then a slingshot.
class ThreeBodies final : public System
{
public:
    void start() noexcept override { bodies = { { { 0.55, 0.1, -0.2, 0.7 }, { -0.5, 0.35, -0.3, -0.6 }, { -0.1, -0.6, 0.8, 0.1 } } }; }
    void set (const Knobs& k) noexcept override
    {
        gravity = 0.32 * octaves (k[0], 0.8);
        const auto uneven = 1.6 * std::clamp (k[1], 0.0, 1.0);
        weigh = { std::exp2 (uneven * 0.7), 1.0, std::exp2 (-uneven) };
        edge = 4.0 * octaves (k[2], 1.5);
        lively = 0.35 + 0.9 * std::clamp (k[3], 0.0, 1.0);
    }
    void step (double dt) noexcept override
    {
        std::array<double, 3> fx {}, fy {};
        auto wants = lively;
        auto has = 0.0;   // all its energy, falling and moving, so two can't pair up and sit there
        nearest = 9.0;
        for (std::size_t i = 0; i < 3; ++i)
        {
            const auto& a = bodies[i];
            const auto out = std::hypot (a.x, a.y), over = std::max (0.0, out - 0.9);
            has += weigh[i] * 0.5 * (a.vx * a.vx + a.vy * a.vy + 0.5 * out * out + edge * over * over);
            const auto back = 0.5 + edge * over / std::max (0.01, out);   // a gentle slope to the middle, then the ring
            fx[i] -= back * a.x;
            fy[i] -= back * a.y;
            for (std::size_t j = 0; j < 3; ++j)
                if (j != i)
                {
                    const auto dx = bodies[j].x - a.x, dy = bodies[j].y - a.y, d = dx * dx + dy * dy, soft = d + 0.07;
                    nearest = std::min (nearest, std::sqrt (d));
                    const auto pulls = gravity * weigh[j] / (soft * std::sqrt (soft));
                    has -= 0.5 * gravity * weigh[i] * weigh[j] / std::sqrt (soft);
                    wants -= 0.55 * gravity * weigh[i] * weigh[j];
                    fx[i] += pulls * dx;
                    fy[i] += pulls * dy;
                }
        }
        const auto dies = std::exp (-0.35 * std::clamp ((has - wants) / lively, -1.0, 1.0) * dt);
        for (std::size_t i = 0; i < 3; ++i)
        {
            auto& a = bodies[i];
            a.vx = (a.vx + fx[i] * dt) * dies;
            a.vy = (a.vy + fy[i] * dt) * dies;
            a.x += a.vx * dt;
            a.y += a.vy * dt;
        }
    }
    void push (double howHard, double x, double y) noexcept override   // the nearest one, sideways
    {
        auto* one = &bodies[0];
        for (auto& b : bodies)
            if (std::hypot (b.x - x, b.y - y) < std::hypot (one->x - x, one->y - y))
                one = &b;
        const auto out = std::max (0.05, std::hypot (one->x, one->y));
        one->vx -= 1.6 * howHard * one->y / out;
        one->vy += 1.6 * howHard * one->x / out;
    }
    double level (std::size_t w) const noexcept override
    {
        if (w == 3)   // up as two of them pass close by
            return std::tanh (1.6 - 5.5 * nearest);
        return std::tanh (3.0 * (std::hypot (bodies[w].x, bodies[w].y) - 0.55));
    }
    int picture (double* out) const noexcept override
    {
        for (std::size_t i = 0; i < 3; ++i)
        {
            out[3 * i] = bodies[i].x;
            out[3 * i + 1] = bodies[i].y;
            out[3 * i + 2] = weigh[i];
        }
        out[9] = nearest;
        return 10;
    }
    double pace() const noexcept override { return 2.6; }
    double longest() const noexcept override { return 0.004; }

private:
    struct Body { double x = 0.0, y = 0.0, vx = 0.0, vy = 0.0; };
    std::array<Body, 3> bodies {};
    std::array<double, 3> weigh { 1.0, 1.0, 1.0 };
    double gravity = 0.45, edge = 4.0, lively = 1.0, nearest = 1.0;
};

// A strip of steel held at both ends and squeezed till it bows. It strains, snaps across to the other side, and rings.
class SteelStrip final : public System
{
public:
    static constexpr std::size_t nodes = 7;   // and the two ends, which are clamped
    void start() noexcept override
    {
        for (std::size_t i = 0; i < nodes; ++i)
        {
            const auto t = static_cast<double> (i + 1) / (nodes + 1);
            bend[i] = 0.4 * (1.0 - std::cos (6.283185307179586 * t)) + 0.1 * std::sin (12.566370614359172 * t);
        }
        moving = {};
        moving[1] = 0.5;
    }
    void set (const Knobs& k) noexcept override
    {
        stiff = 8.0 * octaves (k[1], 0.5);
        squeeze = 0.617 * stiff * (0.6 + 2.6 * std::clamp (k[0], 0.0, 1.0));   // over 1 times 0.617 it bows
        ring = 0.1 * std::pow (0.03, std::clamp (k[2], 0.0, 1.0));
        const auto over = std::max (0.0, squeeze / (0.617 * stiff) - 1.0);
        lively = (0.35 + 0.9 * std::clamp (k[3], 0.0, 1.0)) * (0.35 + 0.75 * over) * std::sqrt (stiff / 8.0);   // tighter needs more to get it across
    }
    void step (double dt) noexcept override
    {
        auto stretch = 0.0, has = 0.0;
        for (std::size_t i = 0; i <= nodes; ++i)
            stretch += (at (static_cast<int> (i)) - at (static_cast<int> (i) - 1)) * (at (static_cast<int> (i)) - at (static_cast<int> (i) - 1));
        for (std::size_t i = 1; i < nodes - 1; ++i)   // the middle's, so the ringing doesn't use it all up
            has += moving[i] / (nodes - 2);
        has = 1.6 * has * has + 0.2 * (moving[1] - moving[5]) * (moving[1] - moving[5]);
        const auto across = squeeze - 8.0 * stretch, dies = std::exp (-slowing (has, lively, 0.25) * dt);
        std::array<double, nodes> force {};
        for (int i = 0; i < static_cast<int> (nodes); ++i)
        {
            const auto curve = at (i - 1) - 2.0 * at (i) + at (i + 1);
            const auto stiffness = at (i - 2) - 4.0 * at (i - 1) + 6.0 * at (i) - 4.0 * at (i + 1) + at (i + 2);
            const auto rubs = speed (i - 2) - 4.0 * speed (i - 1) + 6.0 * speed (i) - 4.0 * speed (i + 1) + speed (i + 2);
            force[static_cast<std::size_t> (i)] = -stiff * stiffness - across * curve - ring * rubs;
        }
        for (std::size_t i = 0; i < nodes; ++i)
        {
            moving[i] = (moving[i] + force[i] * dt) * dies;
            bend[i] += moving[i] * dt;
        }
    }
    void push (double howHard, double x, double y) noexcept override   // plucked there, up or down
    {
        const auto place = 0.5 * (std::clamp (x, -1.0, 1.0) + 1.0) * (nodes + 1) - 1.0;
        for (std::size_t i = 0; i < nodes; ++i)
            moving[i] += (y < 0.0 ? -1.7 : 1.7) * howHard * std::exp (-0.5 * (static_cast<double> (i) - place) * (static_cast<double> (i) - place));
    }
    double level (std::size_t w) const noexcept override
    {
        const std::array<double, 4> out { bend[1], bend[3], bend[5], 0.9 * moving[3] };   // the last is the snap: how fast the middle goes
        return std::tanh ((w == 1 ? 0.9 : 1.3) * out[w]);
    }
    int picture (double* out) const noexcept override
    {
        for (std::size_t i = 0; i < nodes; ++i)
            out[i] = bend[i];
        return static_cast<int> (nodes);
    }
    double pace() const noexcept override { return 5.0; }

private:
    // Clamped flat: past an end it is a mirror image.
    static double from (const std::array<double, nodes>& a, int i) noexcept
    {
        if (i == -1 || i == static_cast<int> (nodes))
            return 0.0;
        return a[static_cast<std::size_t> (i < -1 ? 0 : i > static_cast<int> (nodes) ? static_cast<int> (nodes) - 1 : i)];
    }
    double at (int i) const noexcept { return from (bend, i); }
    double speed (int i) const noexcept { return from (moving, i); }
    std::array<double, nodes> bend {}, moving {};
    double stiff = 8.0, squeeze = 10.0, ring = 0.01, lively = 0.5;
};

// Wonky.h, to play beside the others.
class WonkySystem final : public System
{
public:
    void start() noexcept override { wonky.prepare (1000.0); }
    void set (const Knobs& k) noexcept override
    {
        const auto apart = std::clamp (k[2], 0.0, 1.0);
        settings.load = k[0];
        settings.gravity = k[1];
        settings.tension = { 0.5 - 0.35 * apart, 0.5 + 0.15 * apart, 0.5 - 0.1 * apart, 0.5 + 0.4 * apart };
        settings.restless = 0.15 + 0.85 * k[3];
    }
    void step (double dt) noexcept override
    {
        settings.hz = 1000.0 * dt;
        wonky.set (settings);
        wonky.tick();
    }
    void push (double howHard, double x, double y) noexcept override { wonky.knock (howHard, { x, y }, 0.6); }
    double level (std::size_t w) const noexcept override { return std::tanh (1.6 * wonky.level (w)); }
    int picture (double* out) const noexcept override
    {
        out[0] = wonky.hub().x;
        out[1] = wonky.hub().y;
        out[2] = std::remainder (wonky.tipped(), 6.283185307179586);
        for (std::size_t i = 0; i < 4; ++i)
            out[3 + i] = settings.tension[i];
        return 7;
    }
    double pace() const noexcept override { return 1.0; }
    double longest() const noexcept override { return 0.01; }

private:
    Wonky wonky;
    Wonky::Settings settings;
};
}
