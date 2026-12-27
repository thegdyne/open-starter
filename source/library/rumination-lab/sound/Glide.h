#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

// Small things the parts share.
namespace rumination
{
// Controls and modulation are worked out this often, counted from the start, so the host's buffer size doesn't matter.
inline constexpr int tickSamples = 32;

// Not infinite and not NaN. It looks at the bits, because fast maths (on in release builds) lets the compiler
// assume that std::isfinite is always true.
inline bool isSane (double value) noexcept
{
    constexpr auto exponent = std::uint64_t { 0x7ff0000000000000 };
    return (std::bit_cast<std::uint64_t> (value) & exponent) != exponent;
}

// A value that eases to a new one, a sample at a time.
struct Glide
{
    double now = 0.0, to = 0.0;

    double tick (double step) noexcept { return now += (to - now) * step; }
    void jump() noexcept { now = to; }
};

// Sends a glide to a new setting, kept in its range. A bad number from outside changes nothing, or it would stay for good.
inline void aim (Glide& glide, double value, double lowest, double highest) noexcept
{
    if (isSane (value))
        glide.to = std::clamp (value, lowest, highest);
}

// A control modulation has pushed past an end turns back, so one set at its end still moves, as in ForeHead Looper.
inline double turnBack (double value, double lowest, double highest) noexcept
{
    if (value < lowest)
        value = 2.0 * lowest - value;
    else if (value > highest)
        value = 2.0 * highest - value;
    return std::clamp (value, lowest, highest);
}
// The same, for a time, in octaves.
inline double turnBackTime (double value, double lowest, double highest) noexcept
{
    return std::exp2 (turnBack (std::log2 (value), std::log2 (lowest), std::log2 (highest)));
}

// The step for one that takes this long.
inline double glideOver (double seconds, double rate) noexcept { return 1.0 - std::exp (-1.0 / (seconds * rate)); }

// The step of a one-pole filter at hz.
inline double filterAt (double hz, double rate) noexcept { return 1.0 - std::exp (-6.283185307179586 * hz / rate); }

// An exciter and its resonator (Reed.h, Tube.h) are worked out this many times for each sample.
inline constexpr int fastSteps = 2;
}
