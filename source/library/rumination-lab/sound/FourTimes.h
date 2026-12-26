#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace rumination
{
// Runs a curve at 4 times the rate, so the harmonics it adds don't fold back as wrong notes. Whatever goes through
// comes out `latencySamples` late. The filters are shared by both sides and by every block that needs them.
class FourTimes
{
public:
    static constexpr int latencySamples = 48;

private:
    static constexpr std::size_t times = 4;
    static constexpr std::size_t slowTaps = static_cast<std::size_t> (latencySamples) + 1;
    static constexpr std::size_t fastTaps = static_cast<std::size_t> (latencySamples) * times + 1;

    // The last `length` samples. Each is written twice, so they are always in one piece.
    template <std::size_t length>
    struct Recent
    {
        std::array<float, 2 * length> line {};
        std::size_t at = 0;

        void push (float sample) noexcept
        {
            line[at] = line[at + length] = sample;
            at = at + 1 == length ? 0 : at + 1;
        }

        float oldest() const noexcept { return line[at]; }

        // Filtered: the taps are oldest first.
        float through (const std::array<float, length>& taps) const noexcept
        {
            auto sum = 0.0f;
            for (std::size_t i = 0; i < length; ++i)
                sum += taps[i] * line[at + i];
            return sum;
        }
    };

public:
    // One channel's sound on its way through.
    struct Side
    {
        // As it came in, as late as what tick() last gave back.
        float clean() const noexcept { return slow.oldest(); }

        Recent<slowTaps> slow;   // as it came in
        Recent<fastTaps> fast;   // at 4 times the rate, after the curve
    };

    FourTimes() { makeFilters(); }

    // `curve` takes and gives one sample, 4 times over, in order.
    template <typename Curve>
    float tick (Side& side, float sample, Curve&& curve) const noexcept
    {
        side.slow.push (sample);
        side.fast.push (curve (side.slow.through (up[0])));
        const auto shaped = side.fast.through (down);
        for (std::size_t phase = 1; phase < times; ++phase)
            side.fast.push (curve (side.slow.through (up[phase])));
        return shaped;
    }

private:
    // One low-pass at half the original rate (a Kaiser-windowed sinc, about 80 dB down), used both ways: whole on
    // the way down, and on the way up split into the four samples it makes of each one.
    void makeFilters()
    {
        constexpr auto middle = static_cast<double> (fastTaps / 2);
        std::array<double, fastTaps> taps {};
        auto total = 0.0;
        for (std::size_t i = 0; i < fastTaps; ++i)
        {
            const auto from = static_cast<double> (i) - middle;
            const auto angle = std::numbers::pi * from / static_cast<double> (times);
            const auto sinc = i == fastTaps / 2 ? 1.0 : std::sin (angle) / angle;
            const auto across = from / middle;
            taps[i] = sinc * bessel (7.86 * std::sqrt (std::max (0.0, 1.0 - across * across)));
            total += taps[i];
        }
        for (std::size_t i = 0; i < fastTaps; ++i)
            down[i] = static_cast<float> (taps[i] / total);
        for (std::size_t phase = 0; phase < times; ++phase)
        {
            for (std::size_t i = 0; i < slowTaps; ++i)
            {
                const auto tap = (slowTaps - 1 - i) * times + phase;
                up[phase][i] = tap < fastTaps ? static_cast<float> (static_cast<double> (times) * taps[tap] / total) : 0.0f;
            }
        }
    }

    // The zeroth modified Bessel function, for the Kaiser window.
    static double bessel (double x) noexcept
    {
        auto sum = 1.0, term = 1.0;
        for (int k = 1; k < 32; ++k)
        {
            const auto next = x / (2.0 * static_cast<double> (k));
            term *= next * next;
            sum += term;
        }
        return sum;
    }

    std::array<std::array<float, slowTaps>, times> up {};
    std::array<float, fastTaps> down {};
};

// A soft ceiling at 1, for Smoothed.
struct SoftCeiling
{
    static double shape (double u) noexcept { return std::tanh (u); }
    static double area (double u) noexcept
    {
        const auto a = std::abs (u);
        return a + std::log1p (std::exp (-2.0 * a)) - std::numbers::ln2;
    }
};

// A curve that is smoothed as it is drawn: each step gives the curve's average between the last value and this one,
// worked out from its area, so its corners fold back far less still. A Curve has shape (u) and area (u).
template <typename Curve>
class Smoothed
{
public:
    double tick (double u) noexcept
    {
        const auto area = Curve::area (u), step = u - last;
        const auto out = std::abs (step) > 1.0e-4 ? (area - lastArea) / step : Curve::shape (0.5 * (u + last));
        last = u;
        lastArea = area;
        return out;
    }

private:
    double last = 0.0, lastArea = Curve::area (0.0);
};
}
