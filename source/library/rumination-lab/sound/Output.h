#pragma once

#include "Frame.h"
#include "Glide.h"
#include <cmath>
#include <utility>

// The standard output stage, the last thing before the host: a ceiling, and a check that nothing broken gets out.
// The ceiling is the sketch's, and Sloth No More's and Sine of Our Times'. The check is Bad Channel's.
namespace rumination
{
// Leaves anything up to 0.7 alone, then rounds off and never passes 0.98. It needs a sane value: Output checks first.
inline double ceiling (double value) noexcept
{
    const auto size = std::abs (value);
    return size <= 0.7 ? value : std::copysign (0.7 + 0.28 * std::tanh ((size - 0.7) / 0.28), value);
}

class Output
{
public:
    // The last step for each sample. If either side is broken (NaN or infinite), both are silent.
    Frame tick (double left, double right) noexcept
    {
        if (! (isSane (left) && isSane (right)))
        {
            broken = true;
            return {};
        }
        return { static_cast<float> (ceiling (left)), static_cast<float> (ceiling (right)) };
    }
    Frame tick (Frame out) noexcept { return tick (static_cast<double> (out.left), static_cast<double> (out.right)); }

    // After each block: whether anything broken was stopped, once. A broken value goes round for ever in a delay, a filter
    // or a reverb, so the capsule then clears everything that feeds back, or it stays silent. Preparing again is enough
    // only for parts that start empty when they are: some keep their sound at the same rate.
    bool takeBroken() noexcept { return std::exchange (broken, false); }

private:
    bool broken = false;
};
}
