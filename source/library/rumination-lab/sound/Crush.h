#pragma once

#include "Biquad.h"
#include "Frame.h"
#include "Glide.h"
#include "Random.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace rumination
{
// An early sampler: the sound measured only so many times a second, and only so finely. Grown from the LoFi effect in Noise
// Engine (github.com/thegdyne/noise-engine, MIT, copyright (c) 2025 Gareth Millar) by way of the Gloop firmware's Crush.
//
// What makes it that and not just rough:
//  - it is recorded hot, into a converter that flattens the tops, so it uses all the bits there are
//  - nothing above half the sample rate is taken out first, so what is up there folds back down: the aliasing is the sound
//  - the steps are finer for quiet sounds than loud ones, as in the 8-bit keyboards, so the ends of words don't fall
//    through the floor, however few bits there are
//  - it samples between the host's own samples, so the only fizz is the machine's
//
// At Bits 4 with no Hiss, Tone open and Mix full it is the Gloop's, sample for sample: that sound is settled, so leave it.
// Hiss goes in before the converter, so it is chewed up with the rest and gives the quiet parts something to stand on.
class Crush
{
public:
    static constexpr double lowestHz = 500.0, highestHz = 44100.0;

    struct Settings
    {
        float hz = 8000.0f;    // lowestHz to highestHz
        float bits = 4.0f;     // 2 to 12, and between
        float hiss = 0.0f;     // 0 to 1
        float tone = 1.0f;     // 0 dark to 1, open: no filter at all
        float mix = 1.0f;      // 0 to 1
    };

    // Its own random numbers (Random.h), so two of these never move alike. Call it whenever they should begin again.
    // Never called, it is as it always was: every one the same.
    void start (Random from) noexcept { random = from.bits(); }

    void prepare (double newRate)
    {
        rate = newRate;
        ease = glideOver (0.01, rate);
        easeTick = glideOver (0.015, rate / tickSamples);
        phase = 0.0;
        sides = {};
        for (auto* g : { &hiss, &tone, &mix })
            g->jump();
        at = 0;
    }

    void set (const Settings& s) noexcept
    {
        step = std::min (1.0, std::clamp (static_cast<double> (s.hz), lowestHz, highestHz) / rate);
        const auto bits = std::clamp (s.bits, 2.0f, 12.0f);
        levels = std::exp2 (bits - 1.0f) - 1.0f;                          // each way: 7 up, 7 down and nothing is 4 bits
        bend = bits < 4.0f ? 8.0f * std::exp2 (3.0f * (4.0f - bits)) : 8.0f;   // with fewer, finer still where it is quiet
        // Very few bits come out louder, as everything is rounded up: this takes that off again.
        trim = bits < 4.0f ? std::pow (10.0f, -0.3f * std::pow ((4.0f - bits) / 2.0f, 1.6f)) : 1.0f;
        hiss.to = std::clamp (static_cast<double> (s.hiss), 0.0, 1.0);
        tone.to = std::clamp (static_cast<double> (s.tone), 0.0, 1.0);
        mix.to = std::clamp (static_cast<double> (s.mix), 0.0, 1.0);
    }

    Frame tick (Frame in) noexcept
    {
        if (at == 0)
        {
            tone.tick (easeTick);
            if (std::abs (tone.now - tone.to) < 1.0e-4)
                tone.jump();
            if (tone.now < 1.0)
                for (auto& s : sides)
                    s.top.lowPass (rate, 500.0 * std::pow (36.0, tone.now), 0.75);
        }
        at = at + 1 == tickSamples ? 0 : at + 1;
        for (auto* g : { &hiss, &mix })
        {
            g->tick (ease);
            if (std::abs (g->now - g->to) < 1.0e-5)
                g->jump();
        }

        phase += step;
        const auto due = phase >= 1.0;
        if (due)
            phase -= 1.0;
        const auto since = due ? static_cast<float> (phase / step) : 0.0f;   // how long ago, in host samples: 0 to 1
        return { one (sides[0], in.left, due, since), one (sides[1], in.right, due, since) };
    }

private:
    struct Side
    {
        float last = 0.0f, held = 0.0f;
        Biquad top;
    };
    static constexpr float hot = 2.8f;

    float one (Side& s, float in, bool due, float since) noexcept
    {
        auto x = in;
        if (hiss.now > 0.0)
            x += static_cast<float> (hiss.now * hiss.now * 0.035) * noise();
        auto out = s.held;
        if (due)
        {
            const auto now = convert (hot * (x + (s.last - x) * since));
            out = s.held + (now - s.held) * since;   // the step falls part of the way through this sample
            s.held = now;
        }
        s.last = x;
        out = out / hot * trim;
        if (tone.now < 1.0)
        {
            // The last little bit of the knob fades the filter out, so there is no jump to open.
            const auto filtered = static_cast<float> (s.top.tick (static_cast<double> (out)));
            out += (filtered - out) * static_cast<float> (std::min (1.0, (1.0 - tone.now) * 20.0));
        }
        return mix.now >= 1.0 ? out : in + (out - in) * static_cast<float> (mix.now);
    }

    float convert (float x) const noexcept
    {
        const auto a = std::abs (x), top = a < 0.7f ? a : 0.7f + 0.3f * std::tanh ((a - 0.7f) / 0.3f);
        const auto code = std::floor (std::log1p (bend * top) / std::log1p (bend) * levels + 0.5f) / levels;
        return std::copysign ((std::pow (1.0f + bend, code) - 1.0f) / bend, x);
    }

    float noise() noexcept
    {
        random = random * 1664525u + 1013904223u;
        return static_cast<float> (random >> 8) / 8388608.0f - 1.0f;
    }

    double rate = 48000.0, phase = 0.0, step = 1.0 / 6.0, ease = 0.002, easeTick = 0.04;
    float levels = 7.0f, bend = 8.0f, trim = 1.0f;
    Glide hiss, tone { 1.0, 1.0 }, mix { 1.0, 1.0 };
    int at = 0;
    std::uint32_t random = 7;
    std::array<Side, 2> sides;
};
}
