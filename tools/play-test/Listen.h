#pragma once

#include "Song.h"
#include <algorithm>
#include <span>
#include <vector>

// Hears the beat sounds (Song.h) in what came out: when each starts, and which beat of the song it was.
namespace playtest
{
struct Hit
{
    std::size_t at = 0;   // the sample it starts on
    int beat = 0;         // which of the 64
};

inline double strength (std::span<const float> sound, double pitch, double rate) noexcept
{
    const auto w = juce::MathConstants<double>::twoPi * pitch / rate;
    const auto n = static_cast<double> (sound.size());
    double re = 0.0, im = 0.0;
    for (std::size_t i = 0; i < sound.size(); ++i)
    {
        const auto x = static_cast<double> (sound[i]) * (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (static_cast<double> (i) + 0.5) / n));
        re += x * std::cos (w * static_cast<double> (i));
        im += x * std::sin (w * static_cast<double> (i));
    }
    return re * re + im * im;
}

// Sudden jumps in a held tone. A tone's curve bends a little from one sample to the next, and a jump bends it at once by
// all its height: `height` is that, as a part of the tone's own.
struct Jump
{
    std::size_t at = 0;
    double height = 0.0;
};

// Those over `least`, the biggest within each 10 ms.
inline std::vector<Jump> jumpsIn (std::span<const float> sound, std::size_t from, std::size_t to, double rate, double least)
{
    std::vector<Jump> jumps;
    to = std::min (to, sound.size());
    from = std::max<std::size_t> (from, 2);
    auto loudest = 0.0;
    for (auto i = from; i < to; ++i)
        loudest = std::max (loudest, std::abs (static_cast<double> (sound[i])));
    if (loudest < 0.001)
        return jumps;
    const auto together = static_cast<std::size_t> (0.01 * rate);
    for (auto i = from; i < to; ++i)
    {
        const auto bend = std::abs (static_cast<double> (sound[i]) - 2.0 * static_cast<double> (sound[i - 1]) + static_cast<double> (sound[i - 2])) / loudest;
        if (bend < least)
            continue;
        if (jumps.empty() || i - jumps.back().at > together)
            jumps.push_back ({ i, bend });
        else if (bend > jumps.back().height)
            jumps.back() = { i, bend };
    }
    return jumps;
}

// The hits that start in [from, to). A hit is sound after 15 ms of next to none.
inline std::vector<Hit> hitsIn (std::span<const float> sound, std::size_t from, std::size_t to, double rate)
{
    std::vector<Hit> hits;
    to = std::min (to, sound.size());
    if (from >= to)
        return hits;
    auto loudest = 0.0f;
    for (auto i = from; i < to; ++i)
        loudest = std::max (loudest, std::abs (sound[i]));
    if (loudest < 0.001f)
        return hits;
    const auto quiet = 0.12f * loudest;
    const auto gap = static_cast<std::size_t> (0.015 * rate);
    const auto window = static_cast<std::size_t> (0.045 * rate);
    // How long it has been quiet, from before the start, so a sound already going isn't a hit.
    std::size_t quietFor = from > gap ? 0 : gap;
    for (auto i = from > gap ? from - gap : 0; i < to; ++i)
    {
        if (std::abs (sound[i]) < quiet)
        {
            ++quietFor;
            continue;
        }
        const auto starts = quietFor >= gap;
        quietFor = 0;
        if (! starts || i < from || i + window > sound.size())
            continue;
        const auto piece = sound.subspan (i, window);
        int low = 0, high = 0;
        double bestLow = -1.0, bestHigh = -1.0;
        for (int k = 0; k < 8; ++k)
        {
            if (const auto s = strength (piece, lowPitch (k * 8), rate); s > bestLow)
                bestLow = s, low = k;
            if (const auto s = strength (piece, highPitch (k), rate); s > bestHigh)
                bestHigh = s, high = k;
        }
        hits.push_back ({ i, low * 8 + high });
    }
    return hits;
}
}
