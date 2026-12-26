#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

namespace rumination
{
// A short delay line that can be read anywhere between samples and moved while it plays, with the highs intact: a windowed
// sinc, 12 samples wide. For choruses and flangers, where a dull read would fill in the notches. An exact whole number of
// samples back is that sample, exactly.
class FineLine
{
public:
    static constexpr double nearest = 5.0;   // samples back, at the least

    void prepare (int longest)
    {
        auto size = std::size_t { 32 };
        while (size < static_cast<std::size_t> (longest) + 16)
            size *= 2;
        line.assign (size, 0.0f);
        mask = size - 1;
        at = 0;
        table = &weights();
    }

    void write (float v) noexcept
    {
        at = (at + 1) & mask;
        line[at] = v;
    }

    // `back` samples before the last one written, from `nearest` to the longest.
    float read (double back) const noexcept
    {
        const auto whole = static_cast<std::size_t> (back);
        const auto place = (back - static_cast<double> (whole)) * places;
        const auto k = static_cast<std::size_t> (place);
        const auto between = static_cast<float> (place - static_cast<double> (k));
        const auto &a = (*table)[k], &b = (*table)[k + 1];
        const auto from = at - whole + 5;
        auto sum = 0.0f;
        for (std::size_t i = 0; i < taps; ++i)
            sum += line[(from - i) & mask] * (a[i] + (b[i] - a[i]) * between);
        return sum;
    }

private:
    static constexpr std::size_t taps = 12;
    static constexpr int places = 256;
    using Weights = std::array<std::array<float, taps>, places + 1>;

    static const Weights& weights()
    {
        static const auto made = [] {
            Weights w {};
            for (std::size_t k = 0; k < w.size(); ++k)
            {
                std::array<double, taps> exact {};
                auto sum = 0.0;
                for (std::size_t i = 0; i < taps; ++i)
                {
                    const auto x = static_cast<double> (i) - 5.0 - static_cast<double> (k) / places;
                    const auto turn = std::numbers::pi * x;
                    exact[i] = std::abs (x) < 1.0e-9 ? 1.0 : std::sin (turn) / turn * (0.5 + 0.5 * std::cos (turn / 6.5));
                    if (k % places == 0 && std::abs (x) > 1.0e-9)
                        exact[i] = 0.0;
                    sum += exact[i];
                }
                for (std::size_t i = 0; i < taps; ++i)
                    w[k][i] = static_cast<float> (exact[i] / sum);
            }
            return w;
        }();
        return made;
    }

    std::vector<float> line = std::vector<float> (32, 0.0f);
    std::size_t mask = 31, at = 0;
    const Weights* table = &weights();
};
}
