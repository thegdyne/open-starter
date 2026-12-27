#pragma once

#include "Frame.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// Runs something that only works at 48 kHz inside a plugin at any rate, so it sounds the same at all of them.
//
//   OneRate bridge;
//   bridge.prepare (rate);
//   out = bridge.tick (in, [&] (Frame x) { return engine.tick (x); });    // the engine is called at 48 kHz, whatever the rate
//
// At 48 kHz it does nothing at all. At any other rate the sound goes in and comes out through a long, clean filter (flat to
// 19 kHz), which takes lateBy() samples: about 1.3 ms at 44.1 and 96 kHz. It never allocates, locks or throws.
namespace rumination
{
class OneRate
{
public:
    static constexpr double inside = 48000.0;

    void prepare (double newRate) noexcept
    {
        rate = std::clamp (newRate, 8000.0, 384000.0);
        same = std::abs (rate - inside) < 1.0;
        perSample = inside / rate;
        due = 0.0;
        arriving.empty();
        leaving.empty();
        // A sinc, faded out by a Kaiser window so what it lets through where it shouldn't is 80 dB down.
        const auto bessel = [] (double x) {
            auto sum = 1.0, term = 1.0;
            for (int k = 1; k < 40; ++k)
            {
                term *= x * x / (4.0 * k * k);
                sum += term;
            }
            return sum;
        };
        for (std::size_t i = 0; i < shape.size(); ++i)
        {
            const auto x = static_cast<double> (i) / steps, side = std::min (1.0, x / reach);
            const auto wave = i == 0 ? 1.0 : std::sin (3.141592653589793 * x) / (3.141592653589793 * x);
            shape[i] = static_cast<float> (wave * bessel (7.86 * std::sqrt (1.0 - side * side)) / bessel (7.86));
        }
    }

    // How late what comes out is, in the plugin's own samples, not counting the engine's own lateness.
    double lateBy() const noexcept { return same ? 0.0 : 2.0 * reach * std::max (1.0, 1.0 / perSample); }

    template <typename Engine>
    Frame tick (Frame in, Engine&& engine) noexcept
    {
        if (same)
            return engine (in);
        arriving.put (in);
        due += perSample;
        while (due >= 1.0)
        {
            due -= 1.0;
            leaving.put (engine (read (arriving, due / perSample, 1.0 / perSample)));
        }
        return read (leaving, 1.0 - due, perSample);
    }

private:
    static constexpr int reach = 32, steps = 256;
    static constexpr std::size_t kept = 1024;

    struct Past
    {
        void empty() noexcept
        {
            frames.fill ({});
            at = 0;
        }
        void put (Frame x) noexcept
        {
            at = (at + 1) % kept;
            frames[at] = x;
        }
        std::array<Frame, kept> frames {};
        std::size_t at = 0;
    };

    // What it was this long ago, on top of the filter's own lateness. wide: how many samples come in for each that is wanted.
    Frame read (const Past& past, double ago, double wide) const noexcept
    {
        wide = std::max (1.0, wide);
        const auto half = reach * wide, centre = half + ago;
        const auto first = std::max (0, static_cast<int> (std::ceil (ago)));
        const auto last = std::min (static_cast<int> (kept) - 1, static_cast<int> (centre + half));
        auto left = 0.0f, right = 0.0f;
        for (int k = first; k <= last; ++k)
        {
            const auto place = std::abs (k - centre) / wide * steps;
            const auto i = static_cast<std::size_t> (place);
            if (i + 1 >= shape.size())
                continue;
            const auto weight = shape[i] + (shape[i + 1] - shape[i]) * static_cast<float> (place - static_cast<double> (i));
            const auto& frame = past.frames[(past.at + kept - static_cast<std::size_t> (k)) % kept];
            left += weight * frame.left;
            right += weight * frame.right;
        }
        const auto scale = static_cast<float> (1.0 / wide);
        return { left * scale, right * scale };
    }

    std::array<float, reach * steps + 1> shape {};
    Past arriving, leaving;
    double rate = inside, perSample = 1.0, due = 0.0;
    bool same = true;
};
}
