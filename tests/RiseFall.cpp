// The envelope that takes a trigger or cycles (source/library/rumination-lab/sound/RiseFall.h), and the follower with a gate
// (LevelFollower.h).

#include "../source/library/rumination-lab/sound/LevelFollower.h"
#include "../source/library/rumination-lab/sound/RiseFall.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>

namespace
{
constexpr double rate = 48000.0;
using rumination::LevelFollower;
using rumination::RiseFall;
using rumination::Trigger;

bool near (double a, double b, double by) { return std::abs (a - b) < by; }

RiseFall slopes (double rise, double fall, double curve, bool cycle = false)
{
    RiseFall s;
    s.prepare (rate);
    s.set ({ rise, fall, curve, cycle });
    return s;
}
void run (RiseFall& s, double seconds)
{
    for (int i = 0; i < static_cast<int> (seconds * rate); ++i)
        s.tick();
}
}

TEST_CASE ("RiseFall: a trigger goes up in Rise and down in Fall, whatever the curve", "[library][modulation]")
{
    for (const auto curve : { -1.0, -0.4, 0.0, 0.4, 1.0 })
    {
        auto s = slopes (0.5, 1.0, curve);
        run (s, 0.2);
        REQUIRE (s.level() == 0.0);
        s.trigger();
        run (s, 0.501);
        REQUIRE (s.level() > 0.98);
        run (s, 0.5);
        const auto half = s.level();
        REQUIRE ((curve < 0.0 ? half > 0.6 : curve > 0.0 ? half < 0.4 : near (half, 0.5, 0.01)));
        run (s, 0.51);
        REQUIRE (s.level() == 0.0);
    }
}

TEST_CASE ("RiseFall: triggered again on its way down, it climbs from where it is", "[library][modulation]")
{
    auto s = slopes (0.01, 0.2, 0.5);
    s.trigger();
    run (s, 0.1);
    auto was = s.level(), jump = 0.0;
    s.trigger();
    for (int i = 0; i < 4800; ++i)
    {
        s.tick();
        jump = std::max (jump, std::abs (s.level() - was));
        was = s.level();
    }
    REQUIRE (jump < 0.01);
}

TEST_CASE ("RiseFall: on Cycle it goes round once in Rise and Fall together, from 0 to 1", "[library][modulation]")
{
    auto s = slopes (0.1, 0.3, 0.7, true);
    auto turns = 0;
    auto low = 1.0, high = 0.0;
    auto up = false;
    for (int i = 0; i < static_cast<int> (10.0 * rate); ++i)
    {
        s.tick();
        low = std::min (low, s.level());
        high = std::max (high, s.level());
        if (! up && s.level() > 0.5)
            ++turns;
        up = s.level() > 0.5;
    }
    REQUIRE (turns == 25);
    REQUIRE ((low == 0.0 && high == 1.0));
}

TEST_CASE ("RiseFall: on Cycle a trigger changes nothing", "[library][modulation]")
{
    auto moved = 0;
    auto alone = slopes (0.33, 0.41, 0.0, true), other = alone;
    for (int i = 0; i < static_cast<int> (5.0 * rate); ++i)
    {
        if (i % 7001 == 0)
            other.trigger();
        alone.tick();
        other.tick();
        if (! near (alone.level(), other.level(), 1.0e-12))
            ++moved;
    }
    REQUIRE (moved == 0);
}

TEST_CASE ("Trigger: once each time a movement comes up through 0", "[library][modulation]")
{
    const auto count = [] (auto wave, int samples) {
        Trigger t;
        auto n = 0;
        for (int i = 0; i < samples; ++i)
            n += t.tick (wave (i)) ? 1 : 0;
        return n;
    };
    REQUIRE (count ([] (int i) { return std::sin (6.283185307 * i / 1000.0 + 3.2); }, 10000) == 10);
    REQUIRE (count ([] (int i) { return i % 1000 < 500 ? 0.0 : 1.0; }, 10000) == 10);   // a gate
    REQUIRE (count ([] (int) { return 1.0; }, 10000) == 0);                                  // up all the time isn't a rise
    REQUIRE (count ([] (int i) { return 0.5 + 0.3 * std::sin (i * 0.01); }, 10000) == 0);   // never back to 0
}

TEST_CASE ("LevelFollower: a quiet sound swings as far as a loud one, and silence is 0", "[library][modulation]")
{
    for (const auto size : { 0.05, 0.8 })
    {
        LevelFollower f;
        f.prepare (rate);
        const auto play = [&] (double much, double seconds) {
            for (int i = 0; i < static_cast<int> (seconds * rate); ++i)
                f.tick (much * std::sin (i * 0.05));
        };
        play (size, 0.5);
        REQUIRE ((f.level() > 0.9 && f.gate()));
        play (size * 0.1, 0.5);   // 20 dB less
        REQUIRE ((f.level() < 0.1 && ! f.gate()));
        play (0.0, 1.0);
        REQUIRE (f.level() == 0.0);
        f.tick (std::numeric_limits<double>::quiet_NaN());
        REQUIRE (f.level() == 0.0);
    }
}

TEST_CASE ("LevelFollower: Rise and Fall slow it, and the gate opens once for each note", "[library][modulation]")
{
    LevelFollower f;
    f.prepare (rate);
    f.set ({ 0.1, 0.2, 0.5 });
    auto opened = 0;
    auto was = false;
    for (int i = 0; i < static_cast<int> (4.0 * rate); ++i)
    {
        const auto into = i % 24000;   // a note every half second, dying away
        f.tick (0.5 * std::exp (-into / 6000.0) * std::sin (i * 0.02));
        if (! was && f.gate())
            ++opened;
        was = f.gate();
    }
    REQUIRE (opened == 8);

    // A tone that starts: all the way up takes Rise.
    f.prepare (rate);
    f.set ({ 0.1, 0.2, 0.5 });
    auto taken = 0;
    while (f.level() < 0.99 && taken < 48000)
        f.tick (0.5 * std::sin (0.05 * taken++));
    REQUIRE (near (taken / rate, 0.1, 0.01));
}
