// The real spring tank (source/library/rumination-lab/sound/SpringTank.h): both springs land where they were measured, turned over each time
// there and back, the highs come later and stop, it dies away as measured, and none of it depends on the host's rate. How near it sounds to the
// recordings isn't tested here: sketch/spring.html is for that.

#include "../source/library/rumination-lab/sound/SpringTank.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <vector>

namespace
{
using rumination::Frame;
using rumination::SpringTank;

std::vector<double> click (double rate, double seconds, float leak = 0.0f)
{
    SpringTank tank;
    tank.set ({ 1.0f, leak });
    tank.prepare (rate);
    std::vector<double> out (static_cast<std::size_t> (seconds * rate));
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = static_cast<double> (tank.tick (i == 0 ? Frame { 1.0f, 1.0f } : Frame {}).left) * rate / 48000.0;
    return out;
}

// How much there is near one pitch between two times, in dB.
double heard (const std::vector<double>& x, double rate, double hz, double from, double to)
{
    const auto first = static_cast<std::size_t> (from * rate), last = std::min (x.size(), static_cast<std::size_t> (to * rate));
    auto along = 0.0, across = 0.0;
    for (auto i = first; i < last; ++i)
    {
        const auto turn = 2.0 * std::numbers::pi * hz * static_cast<double> (i) / rate;
        const auto window = 1.0 - std::cos (2.0 * std::numbers::pi * static_cast<double> (i - first) / static_cast<double> (last - first));
        along += window * x[i] * std::cos (turn);
        across += window * x[i] * std::sin (turn);
    }
    return 20.0 * std::log10 (std::hypot (along, across) + 1.0e-15);
}

// When a pitch is loudest between two times, in ms. The filters inside make everything 2 ms late.
double loudestAt (const std::vector<double>& x, double rate, double hz, double from, double to)
{
    auto best = -400.0, at = 0.0;
    for (auto ms = from; ms < to; ms += 0.25)
        if (const auto v = heard (x, rate, hz, (ms - 2.0) / 1000.0, (ms + 2.0) / 1000.0); v > best)
        {
            best = v;
            at = ms;
        }
    return at - 2.0;
}
}

TEST_CASE ("Spring tank: the two springs land where they were measured, at every rate", "[springtank]")
{
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
    {
        CAPTURE (rate);
        const auto x = click (rate, 0.3);
        CHECK (heard (x, rate, 1000.0, 0.0, 0.028) < heard (x, rate, 1000.0, 0.030, 0.050) - 30.0);   // nothing before the springs answer
        CHECK (std::abs (loudestAt (x, rate, 1000.0, 25.0, 38.5) - 32.4) < 1.0);
        CHECK (std::abs (loudestAt (x, rate, 1000.0, 39.0, 52.0) - 41.8) < 1.0);
        CHECK (std::abs (loudestAt (x, rate, 1000.0, 90.0, 112.0) - 98.0) < 1.5);     // there and back once more
        CHECK (std::abs (loudestAt (x, rate, 1000.0, 114.0, 140.0) - 124.0) < 1.5);
    }
}

TEST_CASE ("Spring tank: the highs come later, and stop", "[springtank]")
{
    const auto x = click (48000.0, 1.0);
    const auto low = loudestAt (x, 48000.0, 1000.0, 25.0, 38.5), high = loudestAt (x, 48000.0, 4000.0, 38.0, 50.0);
    CHECK (high - low > 8.0);
    CHECK (high - low < 14.0);
    CHECK (heard (x, 48000.0, 7500.0, 0.02, 1.0) < heard (x, 48000.0, 3000.0, 0.02, 1.0) - 40.0);
}

TEST_CASE ("Spring tank: it dies away as long as it should, the lows longest", "[springtank]")
{
    const auto x = click (48000.0, 3.2);
    const auto rings = [&] (double hz) {
        auto early = 0.0, late = 0.0;   // several pitches close together, as any one can be in a dip
        for (int k = -8; k <= 8; ++k)
        {
            early += heard (x, 48000.0, hz * (1.0 + 0.012 * k), 0.4, 1.0) / 17.0;
            late += heard (x, 48000.0, hz * (1.0 + 0.012 * k), 2.0, 2.6) / 17.0;
        }
        return 60.0 * 1.6 / (early - late);
    };
    const auto low = rings (300.0), middle = rings (1000.0), high = rings (3000.0);
    CAPTURE (low, middle, high);
    CHECK (low > 3.5);
    CHECK (low < 6.0);
    CHECK (middle > 2.8);
    CHECK (middle < 4.8);
    CHECK (high > 1.6);
    CHECK (high < 3.2);
}

TEST_CASE ("Spring tank: Mix at 0 is the sound untouched, the leak is at once, and bad samples don't stay", "[springtank]")
{
    SpringTank tank;
    tank.set ({ 0.0f, 1.0f });
    tank.prepare (48000.0);
    for (int i = 0; i < 4000; ++i)
    {
        const auto v = static_cast<float> (std::sin (0.05 * i));
        const auto out = tank.tick ({ v, -v });
        REQUIRE (out.left == v);
        REQUIRE (out.right == -v);
    }
    const auto with = click (48000.0, 0.01, 1.0f), without = click (48000.0, 0.01, 0.0f);
    CHECK (std::abs (with[0]) > 0.05);
    CHECK (std::abs (without[0]) < 0.001);

    tank.set ({ 1.0f, 1.0f });
    tank.tick ({ std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() });
    auto most = 0.0f;
    for (int i = 0; i < 48000; ++i)
        most = std::max (most, std::abs (tank.tick ({ 0.5f, 0.5f }).left));
    CHECK (most < 10.0f);
    tank.clear();
    CHECK (tank.tick ({}).left == 0.0f);
}
