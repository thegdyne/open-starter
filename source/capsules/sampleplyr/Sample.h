#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

// One sample, whole in memory as 16 bits, and where its sound is. The file isn't changed.
namespace capsule
{
struct Sample
{
    std::string name;
    double rate = 48000.0;
    int channels = 1;
    std::vector<std::int16_t> data;              // the channels side by side
    double start = 0.0, seconds = 0.0;           // where its sound starts, and how long it plays
    double gain = 1.0, fade = 0.35;              // evens out the loudness; seconds to fade out at the end

    long frames() const noexcept { return static_cast<long> (data.size()) / channels; }
    float at (long frame, int channel) const noexcept
    {
        if (frame < 0 || frame >= frames())
            return 0.0f;
        return static_cast<float> (data[static_cast<std::size_t> (frame * channels + std::min (channel, channels - 1))]) / 32768.0f;
    }
};

// As the page has it (sketch/index.html, measure): skips silence and room noise before the sound, leaves off only real silence after it, and
// fades for longer unless it is cut off on a word. False if there is nothing in it.
inline bool measure (Sample& s)
{
    const auto step = std::max (1L, std::lround (s.rate * 0.01));
    const auto n = std::max (1L, s.frames() / step);
    std::vector<double> loud (static_cast<std::size_t> (n));
    double peak = 1.0e-9;
    for (long i = 0; i < n; ++i)
    {
        double sum = 0.0;
        for (int c = 0; c < s.channels; ++c)
            for (long k = i * step; k < (i + 1) * step; ++k)
            {
                const auto v = static_cast<double> (s.at (k, c));
                sum += v * v;
                peak = std::max (peak, std::abs (v));
            }
        loud[static_cast<std::size_t> (i)] = std::sqrt (sum / static_cast<double> (step) / s.channels);
    }
    auto sorted = loud;
    std::sort (sorted.begin(), sorted.end());
    const auto top = sorted.back(), quiet = sorted[static_cast<std::size_t> (static_cast<double> (n) * 0.1)];
    if (top < 1.0e-4)
        return false;
    const auto line = quiet < top * 0.04 ? std::max (top * 0.018, quiet * 2.5) : top * 0.018;
    auto first = std::find_if (loud.begin(), loud.end(), [&] (double v) { return v > line; }) - loud.begin();
    auto end = static_cast<std::ptrdiff_t> (n);
    while (end > first + 1 && loud[static_cast<std::size_t> (end - 1)] <= top * 0.0006)
        --end;
    const auto rms = [] (std::span<const double> v) {
        double sum = 0.0;
        for (const auto x : v)
            sum += x * x;
        return std::sqrt (sum / static_cast<double> (std::max<std::size_t> (1, v.size())));
    };
    std::vector<double> heard;
    std::copy_if (loud.begin(), loud.end(), std::back_inserter (heard), [&] (double v) { return v > top * 0.06; });
    const auto level = rms (heard);
    s.gain = std::min ({ 0.1 / level, 0.95 / peak, 16.0 });
    first = std::max<std::ptrdiff_t> (0, first - 1);
    s.start = static_cast<double> (first) * 0.01;
    s.seconds = std::min (static_cast<double> (s.frames()) / s.rate, static_cast<double> (end + 3) * 0.01) - s.start;
    const auto tail = std::max (first, end - 15);
    const auto ending = rms (std::span (loud).subspan (static_cast<std::size_t> (tail), static_cast<std::size_t> (end - tail)));
    s.fade = std::min (ending > level * 0.5 ? 0.12 : 0.35, s.seconds / 4.0);
    return true;
}
}
