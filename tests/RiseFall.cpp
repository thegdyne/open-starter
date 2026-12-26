// One pair of slopes as an envelope, an LFO and a slew, and how loud a sound is for it to follow
// (source/library/rumination-lab/sound/RiseFall.h).

#include "../source/library/rumination-lab/sound/RiseFall.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>

namespace
{
constexpr double rate = 48000.0;
using rumination::Loudness;
using rumination::RiseFall;

bool near (double a, double b, double by) { return std::abs (a - b) < by; }

RiseFall slopes (double rise, double fall, double curve, int mode)
{
    RiseFall s;
    s.prepare (rate);
    s.set ({ rise, fall, curve, mode });
    return s;
}
void run (RiseFall& s, double seconds, double to = 0.0)
{
    for (int i = 0; i < static_cast<int> (seconds * rate); ++i)
        s.tick (to);
}
}

TEST_CASE ("RiseFall: a hit goes up in Rise and down in Fall, whatever the curve", "[library][modulation]")
{
    for (const auto curve : { -1.0, -0.4, 0.0, 0.4, 1.0 })
    {
        auto s = slopes (0.5, 1.0, curve, RiseFall::hits);
        run (s, 0.2);
        REQUIRE (s.level() == 0.0);
        s.fire();
        run (s, 0.501);
        REQUIRE (s.level() > 0.98);
        run (s, 0.5);
        const auto half = s.level();
        REQUIRE ((curve < 0.0 ? half > 0.6 : curve > 0.0 ? half < 0.4 : near (half, 0.5, 0.01)));
        run (s, 0.51);
        REQUIRE (s.level() == 0.0);
    }
}

TEST_CASE ("RiseFall: fired again on its way down, it climbs from where it is", "[library][modulation]")
{
    auto s = slopes (0.01, 0.2, 0.5, RiseFall::hits);
    s.fire();
    run (s, 0.1);
    auto was = s.level(), jump = 0.0;
    s.fire();
    for (int i = 0; i < 4800; ++i)
    {
        s.tick (0.0);
        jump = std::max (jump, std::abs (s.level() - was));
        was = s.level();
    }
    REQUIRE (jump < 0.01);
}

TEST_CASE ("RiseFall: on Cycle it goes round once in Rise and Fall together, from 0 to 1", "[library][modulation]")
{
    auto s = slopes (0.1, 0.3, 0.7, RiseFall::cycle);
    auto turns = 0;
    auto low = 1.0, high = 0.0;
    auto up = false;
    for (int i = 0; i < static_cast<int> (10.0 * rate); ++i)
    {
        s.tick (0.0);
        low = std::min (low, s.level());
        high = std::max (high, s.level());
        if (! up && s.level() > 0.5)
            ++turns;
        up = s.level() > 0.5;
    }
    REQUIRE (turns == 25);
    REQUIRE ((low == 0.0 && high == 1.0));
}

TEST_CASE ("RiseFall: on Cycle a hit changes nothing", "[library][modulation]")
{
    auto moved = 0;
    auto alone = slopes (0.33, 0.41, 0.0, RiseFall::cycle), hit = alone;
    for (int i = 0; i < static_cast<int> (5.0 * rate); ++i)
    {
        if (i % 7001 == 0)
            hit.fire();
        alone.tick (0.0);
        hit.tick (0.0);
        if (alone.level() != hit.level())
            ++moved;
    }
    REQUIRE (moved == 0);
}

TEST_CASE ("RiseFall: on Follow a step is slowed to Rise and Fall, and it ends exactly there", "[library][modulation]")
{
    for (const auto curve : { -0.8, 0.0, 0.8 })
    {
        auto s = slopes (0.2, 0.4, curve, RiseFall::follow);
        run (s, 0.1, 1.0);
        REQUIRE (s.level() < 0.99);
        run (s, 0.11, 1.0);
        REQUIRE (near (s.level(), 1.0, 1.0e-9));
        run (s, 0.41, 0.3);
        REQUIRE (near (s.level(), 0.3, 1.0e-9));
        s.tick (std::numeric_limits<double>::quiet_NaN());
        REQUIRE ((s.level() >= 0.0 && s.level() <= 1.0));
    }
}

TEST_CASE ("Loudness: a quiet sound swings as far as a loud one, and silence is 0", "[library][modulation]")
{
    for (const auto size : { 0.05, 0.8 })
    {
        Loudness loud;
        loud.prepare (rate);
        const auto play = [&] (double much, double seconds) { for (int i = 0; i < static_cast<int> (seconds * rate); ++i) loud.tick (much * std::sin (i * 0.05)); };
        play (size, 0.5);
        REQUIRE (loud.level() > 0.9);
        play (size * 0.1, 0.5);   // 20 dB less
        REQUIRE (loud.level() < 0.1);
        play (0.0, 1.0);
        REQUIRE (loud.level() == 0.0);
    }
}
