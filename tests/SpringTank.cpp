// The real spring tank (source/library/rumination-lab/sound/SpringTank.h): both springs land where they were measured, turned over each time
// there and back, the highs come later and stop, it dies away as measured, and none of it depends on the host's rate. How near it sounds to the
// recordings isn't tested here: sketch/spring.html is for that.

#include "../source/library/rumination-lab/sound/SpringTank.h"
#include <functional>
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
    tank.set ({ .leak = leak });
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

// When a pitch is loudest between two times, in ms, not counting how late the tank says it is, or the 2 ms its filters take.
double loudestAt (const std::vector<double>& x, double rate, double hz, double from, double to)
{
    auto best = -400.0, at = 0.0;
    const auto late = 2.0 + 1000.0 * SpringTank::latencySamples / rate;
    for (auto ms = from + late; ms < to + late; ms += 0.25)
        if (const auto v = heard (x, rate, hz, (ms - 2.0) / 1000.0, (ms + 2.0) / 1000.0); v > best)
        {
            best = v;
            at = ms;
        }
    return at - late;
}
}

TEST_CASE ("Spring tank: the two springs land where they were measured, at every rate", "[springtank]")
{
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
    {
        CAPTURE (rate);
        const auto x = click (rate, 0.3);
        CHECK (heard (x, rate, 1000.0, 0.0, 0.028) < heard (x, rate, 1000.0, 0.030, 0.050) - 30.0);   // nothing before the springs answer
        // Three pitches together, as any one can be in a dip. The figures are the real tank's, measured this same way.
        const auto lands = [&] (double from, double to) {
            return (loudestAt (x, rate, 800.0, from, to) + loudestAt (x, rate, 1000.0, from, to) + loudestAt (x, rate, 1250.0, from, to)) / 3.0;
        };
        CHECK (std::abs (lands (25.0, 38.5) - 32.7) < 1.0);
        CHECK (std::abs (lands (39.0, 52.0) - 41.4) < 1.0);
        CHECK (std::abs (lands (90.0, 112.0) - 98.1) < 1.0);     // there and back once more
        CHECK (std::abs (lands (114.0, 140.0) - 124.3) < 1.0);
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
    // The real tank, measured this same way: 7.35 and 4.03 seconds.
    CHECK (std::abs (low - 7.35) < 1.5);
    CHECK (std::abs (middle - 4.03) < 0.8);
    CHECK (high > 1.6);
    CHECK (high < 3.2);
}

TEST_CASE ("Spring tank: Mix at 0 is the sound untouched, only late, the leak is at once, and bad samples don't stay", "[springtank]")
{
    SpringTank tank;
    tank.set ({ .mix = 0.0f });
    tank.prepare (48000.0);
    for (int i = 0; i < 4000; ++i)
    {
        const auto at = [] (int k) { return k < 0 ? 0.0f : static_cast<float> (std::sin (0.05 * k)); };
        const auto out = tank.tick ({ at (i), -at (i) });
        const std::equal_to<float> same; // to the last bit, on purpose
        REQUIRE (same (out.left, at (i - SpringTank::latencySamples)));
        REQUIRE (same (out.right, -out.left));
    }
    const auto with = click (48000.0, 0.01, 1.0f), without = click (48000.0, 0.01, 0.0f);
    constexpr auto now = static_cast<std::size_t> (SpringTank::latencySamples);
    CHECK (std::abs (with[now]) > 0.02);
    CHECK (std::abs (without[now]) < 0.002);

    tank.set ({});
    tank.tick ({ std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() });
    auto most = 0.0f;
    for (int i = 0; i < 48000; ++i)
        most = std::max (most, std::abs (tank.tick ({ 0.5f, 0.5f }).left));
    CHECK (most < 10.0f);
    tank.clear();
    CHECK (tank.tick ({}).left == 0.0f);
}

namespace
{
// How loud (RMS) each second is. A plucked sound goes in for the first few.
std::vector<double> seconds (const SpringTank::Settings& settings, int plucked, int all, float knock = -1.0f, float size = 0.4f)
{
    SpringTank tank;
    tank.set (settings);
    tank.prepare (48000.0);
    if (knock >= 0.0f)
        tank.kick (knock);
    std::vector<double> out;
    for (int s = 0; s < all; ++s)
    {
        auto sum = 0.0;
        for (int i = 0; i < 48000; ++i)
        {
            const auto t = static_cast<double> (i % 12000) / 48000.0;
            const auto v = s < plucked ? size * static_cast<float> (std::exp (-14.0 * t) * std::sin (2.0 * std::numbers::pi * 220.0 * t)) : 0.0f;
            const auto y = static_cast<double> (tank.tick ({ v, v }).left);
            REQUIRE (std::abs (y) < 1.6);
            sum += y * y;
        }
        out.push_back (std::sqrt (sum / 48000.0));
    }
    return out;
}
}

TEST_CASE ("Spring tank: Drive at 0 is clean, and turning it up never makes it quieter", "[springtank]")
{
    const auto clean = seconds ({}, 3, 3), half = seconds ({}, 3, 3, -1.0f, 0.2f);
    CHECK (std::abs (clean[2] / half[2] - 2.0) < 0.02);
    // It used to get quieter past the middle, which nobody expects of a Drive knob: louder or the same, all the way, for plucks and for a lone click.
    auto before = 0.0, beforeClick = 0.0;
    for (int k = 0; k <= 10; ++k)
    {
        const auto drive = 0.1f * static_cast<float> (k);
        CAPTURE (drive);
        const auto now = seconds ({ .drive = drive }, 3, 3)[2];
        CHECK (now > 0.97 * before);
        CHECK (now < 2.5 * clean[2]);
        before = now;

        SpringTank tank;
        tank.set ({ .drive = drive });
        tank.prepare (48000.0);
        auto sum = 0.0;
        for (int i = 0; i < 4 * 48000; ++i)
        {
            const auto v = i % 96000 < 24 ? 0.9f : 0.0f;
            const auto y = static_cast<double> (tank.tick ({ v, v }).left);
            if (i >= 96000)
                sum += y * y;
        }
        CHECK (std::sqrt (sum) > 0.94 * beforeClick);
        beforeClick = std::sqrt (sum);
    }
}

TEST_CASE ("Spring tank: Feedback rings longer, hangs near 0.8 and howls past it, within bounds", "[springtank]")
{
    for (const auto drive : { 0.0f, 0.5f, 1.0f })
    {
        CAPTURE (drive);
        const auto none = seconds ({ .drive = drive }, 1, 8), some = seconds ({ .drive = drive, .feedback = 0.5f }, 1, 8);
        CHECK (some[5] > 3.0 * none[5]);
        CHECK (some[7] < 0.3 * some[2]);
        const auto howl = seconds ({ .drive = drive, .feedback = 1.0f }, 1, 14);
        CHECK (howl[13] > 0.8 * howl[2]);
        CHECK (howl[13] > 0.05);
    }
}

TEST_CASE ("Spring tank: a knock is heard at once, a hard one is much more than a soft one, and it settles", "[springtank]")
{
    const auto still = seconds ({}, 0, 1), soft = seconds ({}, 0, 7, 0.3f), hard = seconds ({}, 0, 7, 1.0f);
    CHECK (still[0] == 0.0);
    CHECK (soft[0] > 0.0005);
    CHECK (hard[0] > 5.0 * soft[0]);
    CHECK (hard[6] < 0.05 * hard[0]);
    const auto driven = seconds ({ .drive = 1.0f }, 0, 7, 1.0f);
    CHECK (std::abs (driven[0] / hard[0] - 1.0) < 0.01);   // Drive is how hard the sound goes in, and has nothing to do with a knock
    auto before = 0.0;
    for (int k = 0; k <= 10; ++k)
    {
        const auto now = seconds ({}, 0, 1, 0.1f * static_cast<float> (k))[0];
        CHECK (now > before);
        before = now;
    }
}
