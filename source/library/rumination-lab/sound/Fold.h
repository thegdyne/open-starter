#pragma once

#include "Biquad.h"
#include "FourTimes.h"
#include "Frame.h"
#include "Glide.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace rumination
{
// A wavefolder. Where a clipper stops a loud wave at its ceiling, this turns it back down, again and again, so a note that
// swells or dies sweeps through its overtones. Grown from the Fold in Noise Engine's Analog Stage (MIT, copyright (c) 2025
// Gareth Millar).
//
// Amount is how many times over it can fold. Offset moves the wave off its centre first, so the two halves fold in different
// places: even overtones, and an octave that comes and goes. Mix 0 is the sound as it came. All of it is `latencySamples`
// late, the dry too.
class Fold
{
public:
    static constexpr int latencySamples = FourTimes::latencySamples;

    struct Settings
    {
        float amount = 0.5f;   // 0 to 1
        float offset = 0.0f;   // -1 to 1
        float mix = 1.0f;      // 0 to 1
    };

    void prepare (double newRate)
    {
        rate = newRate;
        step = glideOver (0.01, rate);
        for (auto* g : { &gain, &shift, &level, &mix })
            g->jump();
        for (auto& s : sides)
        {
            s = {};
            s.block.highPass (rate, 20.0, 0.7);
        }
        for (auto& line : dry)
            line = {};
        dryAt = 0;
    }

    void set (const Settings& s) noexcept
    {
        const auto amount = std::clamp (static_cast<double> (s.amount), 0.0, 1.0), place = std::min (3.999, amount * 4.0);
        const auto from = static_cast<std::size_t> (place);
        gain.to = std::pow (10.0, (quietest + (loudest - quietest) * amount) / 20.0);
        shift.to = std::clamp (static_cast<double> (s.offset), -1.0, 1.0);
        level.to = std::pow (10.0, (levels[from] + (levels[from + 1] - levels[from]) * (place - static_cast<double> (from))) / 20.0);
        mix.to = std::clamp (static_cast<double> (s.mix), 0.0, 1.0);
    }

    Frame tick (Frame in) noexcept
    {
        for (auto* g : { &gain, &shift, &level, &mix })
            g->tick (step);
        if (std::abs (mix.now - mix.to) < 1.0e-4)
            mix.jump();
        const Frame clean { dry[0][dryAt], dry[1][dryAt] };
        dry[0][dryAt] = in.left;
        dry[1][dryAt] = in.right;
        dryAt = dryAt + 1 == dry[0].size() ? 0 : dryAt + 1;
        const Frame wet { one (sides[0], in.left), one (sides[1], in.right) };
        const auto w = static_cast<float> (mix.now);
        return { clean.left + (wet.left - clean.left) * w, clean.right + (wet.right - clean.right) * w };
    }

private:
    // Up to 1 and back down to -1, for ever, with round corners.
    struct Wave
    {
        static double shape (double u) noexcept { return std::sin (0.5 * std::numbers::pi * u); }
        static double area (double u) noexcept { return -std::cos (0.5 * std::numbers::pi * u) * 2.0 * std::numbers::inv_pi; }
    };
    struct Side
    {
        FourTimes::Side four;
        Smoothed<Wave> curve;
        Biquad block;
    };

    static constexpr double quietest = 8.0, loudest = 30.0;   // dB of gain
    // What makes it as loud as what went in, on speech at -18 dB, at Amount 0, 25, 50, 75 and 100%. Measured.
    static constexpr std::array<double, 5> levels { -9.8, -12.8, -14.6, -15.8, -16.6 };

    float one (Side& s, float in) noexcept
    {
        const auto out = four.tick (s.four, in, [&] (float x) { return static_cast<float> (s.curve.tick (gain.now * x + shift.now)); });
        return static_cast<float> (s.block.tick (out) * level.now);
    }

    double rate = 48000.0, step = 0.002;
    Glide gain { 15.8, 15.8 }, shift, level { 1.0, 1.0 }, mix { 1.0, 1.0 };
    FourTimes four;
    std::array<Side, 2> sides;
    std::array<std::array<float, static_cast<std::size_t> (latencySamples)>, 2> dry {};
    std::size_t dryAt = 0;
};
}
