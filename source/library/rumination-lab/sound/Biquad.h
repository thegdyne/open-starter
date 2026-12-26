#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rumination
{
// One filter for one channel: low-pass, high-pass, shelves and a bell (Robert Bristow-Johnson's cookbook). From Bad Channel.
// Safe to set again while it runs: do it every tickSamples, from a gliding value.
class Biquad
{
public:
    double tick (double in) noexcept
    {
        const auto out = b0 * in + z1;
        z1 = b1 * in - a1 * out + z2;
        z2 = b2 * in - a2 * out;
        return out;
    }
    void reset() noexcept { z1 = z2 = 0.0; }

    void lowPass (double rate, double hz, double q) noexcept
    {
        const auto [cs, al] = turn (rate, hz, q);
        set ((1.0 - cs) * 0.5, 1.0 - cs, (1.0 - cs) * 0.5, 1.0 + al, -2.0 * cs, 1.0 - al);
    }
    void highPass (double rate, double hz, double q) noexcept
    {
        const auto [cs, al] = turn (rate, hz, q);
        set ((1.0 + cs) * 0.5, -(1.0 + cs), (1.0 + cs) * 0.5, 1.0 + al, -2.0 * cs, 1.0 - al);
    }
    void lowShelf (double rate, double hz, double db) noexcept
    {
        const auto a = std::pow (10.0, db / 40.0);
        const auto [cs, al] = turn (rate, hz, std::numbers::sqrt2 * 0.5);
        const auto sq = 2.0 * std::sqrt (a) * al;
        set (a * ((a + 1.0) - (a - 1.0) * cs + sq), 2.0 * a * ((a - 1.0) - (a + 1.0) * cs), a * ((a + 1.0) - (a - 1.0) * cs - sq),
             (a + 1.0) + (a - 1.0) * cs + sq, -2.0 * ((a - 1.0) + (a + 1.0) * cs), (a + 1.0) + (a - 1.0) * cs - sq);
    }
    void highShelf (double rate, double hz, double db) noexcept
    {
        const auto a = std::pow (10.0, db / 40.0);
        const auto [cs, al] = turn (rate, hz, std::numbers::sqrt2 * 0.5);
        const auto sq = 2.0 * std::sqrt (a) * al;
        set (a * ((a + 1.0) + (a - 1.0) * cs + sq), -2.0 * a * ((a - 1.0) + (a + 1.0) * cs), a * ((a + 1.0) + (a - 1.0) * cs - sq),
             (a + 1.0) - (a - 1.0) * cs + sq, 2.0 * ((a - 1.0) - (a + 1.0) * cs), (a + 1.0) - (a - 1.0) * cs - sq);
    }
    void bell (double rate, double hz, double db, double q) noexcept
    {
        const auto a = std::pow (10.0, db / 40.0);
        const auto [cs, al] = turn (rate, hz, q);
        set (1.0 + al * a, -2.0 * cs, 1.0 - al * a, 1.0 + al / a, -2.0 * cs, 1.0 - al / a);
    }

private:
    struct Turn
    {
        double cosine, alpha;
    };
    static Turn turn (double rate, double hz, double q) noexcept
    {
        const auto w = 2.0 * std::numbers::pi * std::clamp (hz, 5.0, rate * 0.45) / rate;
        return { std::cos (w), std::sin (w) / (2.0 * q) };
    }
    void set (double nb0, double nb1, double nb2, double na0, double na1, double na2) noexcept
    {
        b0 = nb0 / na0;
        b1 = nb1 / na0;
        b2 = nb2 / na0;
        a1 = na1 / na0;
        a2 = na2 / na0;
    }

    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0, z1 = 0.0, z2 = 0.0;
};
}
