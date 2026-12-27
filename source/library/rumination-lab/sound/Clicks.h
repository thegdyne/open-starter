#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// Clicks placed between the samples, with nothing above 20 kHz in them. A click put on the nearest sample instead sounds
// different at 44.1, 48 and 96 kHz, and a row of them rattles against the sample clock. For anything that pops: Velvet.h, Crackle.h.
//
//   clicks.prepare (rate);
//   each sample:  clicks.add (part, size);     // as many as you like: part of the way from this sample to the next, 0 to 1
//                 out = clicks.tick();         // a click of size 1 peaks at 1, at any rate
//
// It is latencySeconds late. It never allocates.
namespace rumination
{
class Clicks
{
public:
    static constexpr double latencySeconds = 12.0 / 48000.0;

    void prepare (double newRate) noexcept
    {
        // Past 384 kHz there is no more room, and clicks get shorter.
        half = std::clamp (static_cast<int> (std::ceil (latencySeconds * newRate)), 2, static_cast<int> (ring.size()) / 2 - 2);
        reach = 1.0 / (latencySeconds * newRate);
        for (std::size_t k = 0; k < shape.size(); ++k)
        {
            const auto away = static_cast<double> (k) / fine, t = away * latencySeconds;
            const auto turn = pi * 2.0 * top * t, fade = away < 1.0 ? std::cos (0.5 * pi * away) : 0.0;
            shape[k] = static_cast<float> ((turn < 1.0e-9 ? 1.0 : std::sin (turn) / turn) * fade * fade);
        }
        reset();
    }
    void reset() noexcept
    {
        ring.fill (0.0f);
        at = 0;
    }

    void add (double part, double size) noexcept
    {
        for (int k = 1 - half; k <= half; ++k)
        {
            const auto away = std::abs (k - part) * reach * fine;
            const auto i = static_cast<std::size_t> (away);
            if (i + 1 >= shape.size())
                continue;
            const auto between = static_cast<float> (away - static_cast<double> (i));
            ring[(at + static_cast<std::size_t> (k + half)) & (ring.size() - 1)] += static_cast<float> (size) * (shape[i] + (shape[i + 1] - shape[i]) * between);
        }
    }

    float tick() noexcept
    {
        const auto out = ring[at];
        ring[at] = 0.0f;
        at = (at + 1) & (ring.size() - 1);
        return out;
    }

private:
    static constexpr double pi = 3.141592653589793, top = 17000.0;
    static constexpr int fine = 512;

    std::array<float, fine + 2> shape {};
    std::array<float, 256> ring {};
    std::size_t at = 0;
    int half = 12;
    double reach = 1.0 / 12.0;
};

// Untouched up to 0.7, and never over 1. For a noise with rare tall peaks.
inline double underOne (double x) noexcept
{
    const auto size = std::abs (x);
    return size <= 0.7 ? x : std::copysign (0.7 + 0.3 * std::tanh ((size - 0.7) / 0.3), x);
}
}
