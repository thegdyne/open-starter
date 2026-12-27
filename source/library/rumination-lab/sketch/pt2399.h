#pragma once

#include "../sound/Pt2399.h"

// Three PT2399s with nothing else round them, for pt2399.html, the page the chip was judged on.
namespace rumination
{
// Three of them, wired as DelayNoMore3.h, with the links into 2 and 3 upside down as they are on the module.
class Pt2399Ring
{
public:
    static constexpr std::size_t count = 3;
    using Three = std::array<double, count>;

    void prepare (double newRate)
    {
        rate = newRate;
        for (auto& chip : chips)
            chip.prepare (rate);
        out = low = lastLow = {};
        dull = 1.0 - std::exp (-2.0 * std::numbers::pi * 16000.0 / rate);
        blocker = 1.0 - 2.0 * std::numbers::pi * 20.0 / rate;
    }

    // comparator (k) is a bit's noise for chip k, in volts. hiss is what each adds to what comes out of it.
    template <typename Comparator>
    Three tick (const Three& in, const Three& seconds, const Three& feedback, const Three& pass, const Three& pace, const Three& hiss, Comparator&& comparator) noexcept
    {
        constexpr Three way { -1.0, -1.0, 1.0 };
        Three into;
        for (std::size_t k = 0; k < count; ++k)
        {
            const auto before = (k + 2) % count;
            into[k] = in[k] + out[k] * feedback[k] + out[before] * pass[before] * way[before];
        }
        for (std::size_t k = 0; k < count; ++k)
        {
            const auto heard = chips[k].tick (Pt2399::full * std::tanh (into[k]), seconds[k], pace[k], [&] { return comparator (k); }) / Pt2399::full + hiss[k];
            low[k] += (heard - low[k]) * dull;
            out[k] = low[k] - lastLow[k] + blocker * out[k];
            lastLow[k] = low[k];
        }
        return out;
    }

private:
    double rate = 48000.0, dull = 1.0, blocker = 0.997;
    std::array<Pt2399, count> chips;
    Three out {}, low {}, lastLow {};
};
}
