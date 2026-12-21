#pragma once

#include "Glide.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

// What a PT2399 does when it is pushed too far. It keeps its sound in a fixed number of single bits, so the longer the
// delay, the slower its clock and the fewer bits there are for each second. Up to a line the sound is left alone. Past it
// it goes through a 1-bit coder whose clock falls away fast: first rough, then noise with a shape. Loud sounds drag the
// clock down further, as a tired supply would.
namespace rumination
{
class Breakup
{
public:
    // Where it starts to go, in ms. Below it a delay is as clean as Grit lets it be.
    static constexpr double lineMs = 1200.0;

    void prepare (double newRate, std::uint32_t seed) noexcept
    {
        *this = {};
        rate = newRate;
        random = seed;
        quick = glideOver (0.015, rate);
        rise = glideOver (0.002, rate);
        fall = glideOver (0.03, rate);
        smooth = 1.0 - std::exp (-2.0 * std::numbers::pi * 4500.0 / rate);
    }

    void set (double ms) noexcept
    {
        const auto over = std::max (0.0, std::log2 (ms / lineMs));   // octaves past the line
        const auto in = std::min (1.0, over / 0.3);
        amount.to = in * in * (3.0 - 2.0 * in);
        clock = std::max (5000.0, 500000.0 * std::exp2 (-6.0 * over)) / rate;
        sag = std::min (1.0, over) * 0.6;
    }
    void jump() noexcept { amount.jump(); }

    double tick (double in) noexcept
    {
        // The chip's own noise, about -90 dB. Feedback at the top builds a howl out of it.
        random = random * 1664525u + 1013904223u;
        const auto sound = in + (static_cast<double> (random >> 8) / 8388608.0 - 1.0) * 0.00003;
        if (amount.tick (quick) < 0.0001)
            return sound;

        // The size of its steps follows the sound. The smallest is what is heard with nothing playing.
        const auto size = std::abs (sound);
        loud += (size - loud) * (size > loud ? rise : fall);
        const auto step = loud * 1.5 + 0.004;
        phase += clock * (1.0 - sag * std::min (1.0, loud * 2.0));
        auto sum = 0.0, count = 0.0;
        while (phase >= 1.0)
        {
            phase -= 1.0;
            bit = error >= 0.0 ? step : -step;
            error = std::clamp (error + sound - bit, -4.0 * step, 4.0 * step);
            sum += bit;
            count += 1.0;
        }
        const auto coded = count > 0.0 ? sum / count : bit;
        first += (coded - first) * smooth;
        second += (first - second) * smooth;
        return sound + (second - sound) * amount.now;
    }

    // After something that isn't a number.
    void clear() noexcept { loud = phase = error = bit = first = second = 0.0; }

private:
    Glide amount;
    double rate = 48000.0, quick = 0.001, rise = 0.01, fall = 0.001, smooth = 0.4;
    double clock = 10.0, sag = 0.0;   // bits a sample
    double loud = 0.0, phase = 0.0, error = 0.0, bit = 0.0, first = 0.0, second = 0.0;
    std::uint32_t random = 1;
};
}
