#pragma once

#include "FineLine.h"
#include "Frame.h"
#include "Glide.h"
#include "Wheel.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace rumination
{
// One to four copies of the sound, each drifting up and down in pitch. Grown from the Chorus in Noise Engine
// (github.com/thegdyne/noise-engine, MIT, copyright (c) 2025 Gareth Millar), whose Spread was mono in the middle and whose
// Depth stuck in its upper third.
//
// Depth is how far out of tune, so it is as thick at any Rate. (Slow and deep together would need a very long delay: it gives as
// much as 40 ms will.) One voice at full Spread, Delay 1.7 ms, is the chorus of the synths of 1982: the left goes up as the right
// goes down. Fast adds the quick shiver of a string machine. Feedback makes it hollow and metallic.
// No delay to the sound as it came. The wheel can turn with the song: see Wheel.h.
class Chorus
{
public:
    static constexpr int mostVoices = 4;

    struct Settings
    {
        float hz = 0.5f;               // 0.05 to 8
        float cents = 15.0f;           // 0 to 60
        float spread = 1.0f;           // 0 mono to 1
        float mix = 0.5f;              // 0 to 1
        float delayMs = 8.0f;          // 1 to 30: where the copies begin
        int voices = 3;                // 1 to 4
        float feedback = 0.0f;         // 0 to 0.9
        float tone = 1.0f;             // 0 dark to 1 open
        float fast = 0.0f;             // 0 to 1
        int every = Wheel::isFree;     // into Division, or free
    };

    void prepare (double newRate)
    {
        rate = newRate;
        step = glideOver (0.03, rate);
        for (auto& s : sides)
        {
            s.line.prepare (static_cast<int> (0.085 * rate));
            s.low = s.back = 0.0;
        }
        wheel.prepare (rate);
        shiver = 0.0;
        for (auto& g : level)
            g.jump();
        for (auto* g : { &reach, &spread, &mix, &delay, &feedback, &tone, &fast })
            g->jump();
        set (settings);
        reach.jump();
        delay.jump();
        tone.jump();
    }

    void set (const Settings& s) noexcept
    {
        settings = s;
        const auto part = [] (float v) { return std::clamp (static_cast<double> (v), 0.0, 1.0); };
        const auto hz = std::clamp (static_cast<double> (s.hz), 0.05, 8.0);
        wheel.set (hz, s.every);
        turning = hz;
        voices = std::clamp (s.voices, 1, mostVoices);
        for (int k = 0; k < mostVoices; ++k)
            level[static_cast<std::size_t> (k)].to = k < voices ? 1.0 / std::sqrt (static_cast<double> (voices)) : 0.0;
        aim();
        spread.to = part (s.spread);
        mix.to = part (s.mix);
        delay.to = std::clamp (static_cast<double> (s.delayMs), 1.0, 30.0) * 0.001 * rate;
        feedback.to = std::clamp (static_cast<double> (s.feedback), 0.0, 0.9);
        tone.to = filterAt (1200.0 * std::pow (16.0, part (s.tone)), rate);
        fast.to = part (s.fast);
    }

    // What Clock::tick gave, every tickSamples, for `every`.
    void time (const Clock::Now& now) noexcept
    {
        wheel.time (now);
        if (settings.every != Wheel::isFree)
        {
            turning = rate / Division::samples (now, settings.every);
            aim();
        }
    }

    Frame tick (Frame in) noexcept
    {
        for (auto* g : { &reach, &spread, &mix, &delay, &feedback, &tone, &fast })
            g->tick (step);
        for (auto& g : level)
            g.tick (step);
        const auto turned = wheel.tick();
        shiver += 6.0 / rate;
        shiver -= std::floor (shiver);

        const std::array<float, 2> came { in.left, in.right };
        for (std::size_t c = 0; c < 2; ++c)
            sides[c].line.write (static_cast<float> (static_cast<double> (came[c]) + std::tanh (feedback.now * sides[c].back)));

        std::array<double, 2> wet {};
        const auto across = 0.5 / voices, quick = 0.00032 * rate * fast.now * fast.now;
        for (int k = 0; k < mostVoices; ++k)
        {
            const auto loud = level[static_cast<std::size_t> (k)].now;
            if (loud < 1.0e-4)
                continue;
            // Voices sit from left to right, and each is somewhere else on the wheel, in each ear.
            const auto seat = voices > 1 ? std::clamp (2.0 * k / (voices - 1) - 1.0, -1.0, 1.0) : 0.0;
            const auto angle = 0.25 * std::numbers::pi * (1.0 + 0.8 * seat * spread.now);
            const auto start = turned + static_cast<double> (k) / voices;
            for (std::size_t c = 0; c < 2; ++c)
            {
                const auto on = start + (c == 1 ? across * spread.now : 0.0);
                const auto wide = 0.5 + 0.5 * Wheel::swing (on);
                const auto third = static_cast<double> (k) / 3.0 + (c == 1 ? 0.25 * spread.now : 0.0);
                const auto back = delay.now * (1.0 + 0.13 * k) + reach.now * wide + quick * (1.0 + std::sin (2.0 * std::numbers::pi * (shiver + third)));
                const auto pan = std::numbers::sqrt2 * (c == 0 ? std::cos (angle) : std::sin (angle));
                wet[c] += loud * pan * static_cast<double> (sides[c].line.read (std::max (FineLine::nearest, back)));
            }
        }
        const auto dry = 1.0 - mix.now, even = 1.0 / std::sqrt (dry * dry + mix.now * mix.now);
        const auto out = [&] (std::size_t c) {
            auto& s = sides[c];
            s.low += (wet[c] - s.low) * tone.now;
            const auto heard = tone.now > 0.88 ? wet[c] : s.low;
            s.back = heard;
            return static_cast<float> (even * (static_cast<double> (came[c]) * dry + heard * mix.now));
        };
        return { out (0), out (1) };
    }

private:
    struct Side
    {
        FineLine line;
        double low = 0.0, back = 0.0;
    };

    // How far the delay has to swing to be this far out of tune, turning this fast. It bends over towards 40 ms.
    void aim() noexcept
    {
        const auto bend = std::exp2 (std::clamp (static_cast<double> (settings.cents), 0.0, 60.0) / 1200.0) - 1.0;
        const auto far = bend / (2.0 * turning), most = 0.04;
        reach.to = rate * far / std::sqrt (1.0 + (far / most) * (far / most));
    }

    double rate = 48000.0, step = 0.001, shiver = 0.0, turning = 0.5;
    int voices = 3;
    Settings settings;
    Wheel wheel;
    std::array<Glide, mostVoices> level { Glide { 0.577, 0.577 }, Glide { 0.577, 0.577 }, Glide { 0.577, 0.577 }, Glide {} };
    Glide reach, spread { 1.0, 1.0 }, mix { 0.5, 0.5 }, delay { 384.0, 384.0 }, feedback, tone { 1.0, 1.0 }, fast;
    std::array<Side, 2> sides;
};
}
