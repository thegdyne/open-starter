#pragma once

#include "Frame.h"
#include "Glide.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace rumination
{
// A DJ's isolator: lows, middle and highs, each from gone to 12 dB up, with a kill for each. Grown from the master EQ in Noise
// Engine (github.com/thegdyne/noise-engine, MIT, copyright (c) 2025 Gareth Millar).
//
// The splits are 24 dB an octave each way and add back up flat, wherever the two crossovers are put. A knob's middle is as it
// came, half way down is 12 dB less, and the bottom is nothing at all. Lo Cut comes after, 24 dB an octave.
// No delay. With everything in the middle only the phase is changed, so don't mix it with the sound as it came.
class Isolator
{
public:
    static constexpr double offHz = 20.0;   // Lo Cut here or below is none

    struct Settings
    {
        float low = 0.0f, mid = 0.0f, high = 0.0f;   // -1 (nothing) to 1 (12 dB up); decibels() says how much
        bool killLow = false, killMid = false, killHigh = false;
        float lowHz = 250.0f, highHz = 2500.0f;      // where they meet: 60 to 1000, 1000 to 10000
        float cutHz = 20.0f;                         // Lo Cut: 20 is off, to 200
    };

    static double gainOf (double knob) noexcept
    {
        const auto k = std::clamp (knob, -1.0, 1.0);
        return k > 0.0 ? std::pow (10.0, 0.6 * k) : (1.0 + k) * (1.0 + k);
    }
    static double decibels (double knob) noexcept { return 20.0 * std::log10 (std::max (1.0e-5, gainOf (knob))); }

    void prepare (double newRate)
    {
        rate = newRate;
        step = glideOver (0.008, rate);
        move = glideOver (0.03, rate / tickSamples);
        for (auto& g : gains)
            g.jump();
        for (auto* g : { &lowPlace, &highPlace, &cutPlace })
            g->jump();
        cutting.jump();
        sides = {};
        at = 0;
    }

    void set (const Settings& s) noexcept
    {
        gains[0].to = s.killLow ? 0.0 : gainOf (static_cast<double> (s.low));
        gains[1].to = s.killMid ? 0.0 : gainOf (static_cast<double> (s.mid));
        gains[2].to = s.killHigh ? 0.0 : gainOf (static_cast<double> (s.high));
        lowPlace.to = std::log2 (std::clamp (static_cast<double> (s.lowHz), 60.0, 1000.0));
        highPlace.to = std::log2 (std::clamp (static_cast<double> (s.highHz), 1000.0, 10000.0));
        const auto from = std::clamp (static_cast<double> (s.cutHz), offHz, 200.0);
        cutting.to = from > offHz + 0.01 ? 1.0 : 0.0;
        cutPlace.to = std::log2 (from);
    }

    Frame tick (Frame in) noexcept
    {
        if (at == 0)
        {
            for (auto* g : { &lowPlace, &highPlace, &cutPlace })
                g->tick (move);
            one = placeAt (lowPlace.now);
            two = placeAt (highPlace.now);
            cut = placeAt (cutPlace.now);
        }
        at = at + 1 == tickSamples ? 0 : at + 1;
        for (auto& g : gains)
            g.tick (step);
        cutting.tick (step);
        return { side (sides[0], in.left), side (sides[1], in.right) };
    }

private:
    // One second order filter, giving its low-pass, high-pass and band at once.
    struct Two
    {
        struct Out
        {
            double low, band, high;
        };
        Out tick (double x, double g, double k) noexcept
        {
            const auto high = (x - (k + g) * a - b) / (1.0 + g * (k + g));
            const auto band = a + g * high, low = b + g * band;
            a = 2.0 * band - a;
            b = 2.0 * low - b;
            return { low, band, high };
        }
        double a = 0.0, b = 0.0;
    };
    // Linkwitz and Riley's: two Butterworths in a row each way.
    struct Split
    {
        struct Out
        {
            double low, high;
        };
        Out tick (double x, double g) noexcept
        {
            const auto first = both.tick (x, g, root);
            return { lower.tick (first.low, g, root).low, upper.tick (first.high, g, root).high };
        }
        Two both, lower, upper;
    };
    struct Side
    {
        Split first, second;
        Two turn, cut1, cut2;
    };
    static constexpr double root = std::numbers::sqrt2;

    double placeAt (double octave) const noexcept { return std::tan (std::numbers::pi * std::min (std::exp2 (octave), 0.45 * rate) / rate); }

    float side (Side& s, float in) noexcept
    {
        const auto [low, rest] = s.first.tick (static_cast<double> (in), one);
        const auto [mid, high] = s.second.tick (rest, two);
        // The lows skip the second split, so they are turned as far as it turns the rest: then all three add up flat.
        const auto turned = low - 2.0 * root * s.turn.tick (low, two, root).band;
        const auto out = turned * gains[0].now + mid * gains[1].now + high * gains[2].now;
        const auto less = s.cut2.tick (s.cut1.tick (out, cut, 1.8478).high, cut, 0.7654).high;
        return static_cast<float> (out + (less - out) * cutting.now);
    }

    double rate = 48000.0, step = 0.003, move = 0.02, one = 0.016, two = 0.16, cut = 0.001;
    std::array<Glide, 3> gains { Glide { 1.0, 1.0 }, Glide { 1.0, 1.0 }, Glide { 1.0, 1.0 } };
    Glide lowPlace { 7.97, 7.97 }, highPlace { 11.29, 11.29 }, cutPlace { 4.32, 4.32 }, cutting;
    std::array<Side, 2> sides;
    int at = 0;
};
}
