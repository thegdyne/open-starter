// The plain modulation sources (source/library/rumination-lab/sound/Lfo.h, Envelope.h) and what a grid does to a source before
// it is sent: amount, upside down, offset.

#include "../source/library/rumination-lab/sound/Envelope.h"
#include "../source/library/rumination-lab/sound/Lfo.h"
#include "../source/library/rumination-lab/sound/PatchGrid.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>

namespace
{
constexpr double rate = 48000.0;
using rumination::Lfo;
using rumination::tickSamples;

bool near (double a, double b, double by = 1.0e-9) { return std::abs (a - b) < by; }

rumination::Clock songAt (double bpm)
{
    rumination::Clock clock;
    clock.prepare (rate);
    clock.alone (bpm);
    clock.block ({}, true);
    return clock;
}
}

TEST_CASE ("Lfo: free, it goes round as often as it is set, and every shape spans -1 to 1", "[library][modulation]")
{
    auto clock = songAt (120.0);
    for (int shape = 0; shape < Lfo::shapeCount; ++shape)
    {
        Lfo lfo;
        lfo.prepare (rate);
        lfo.set (2.0, Lfo::isFree, shape);
        auto low = 9.0, high = -9.0, was = lfo.at (0.0);
        auto rises = 0;
        for (int i = 0; i < 100 * 1500; ++i)
        {
            lfo.time (clock.tick (tickSamples));
            const auto now = lfo.at (0.0);
            rises += was < 0.0 && now >= 0.0 ? 1 : 0;
            low = std::min (low, now);
            high = std::max (high, now);
            was = now;
        }
        CAPTURE (shape, low, high, rises);
        CHECK (low >= -1.0);
        CHECK (high <= 1.0);
        CHECK (low < -0.8);
        CHECK (high > 0.8);
        if (shape != Lfo::random)
            CHECK (std::abs (rises - 200) <= 1);
    }
}

TEST_CASE ("Lfo: in time, it starts on the bar and keeps to its length", "[library][modulation]")
{
    auto clock = songAt (120.0);
    Lfo lfo;
    lfo.prepare (rate);
    lfo.set (7.0, rumination::Division::quarter, Lfo::ramp);
    for (int i = 0; i < 6000; ++i)
    {
        const auto& now = clock.tick (tickSamples);
        lfo.time (now);
        REQUIRE (near (lfo.at (0.0), 2.0 * rumination::Division::turn (now, rumination::Division::quarter) - 1.0, 1.0e-6));
    }
}

TEST_CASE ("Lfo: random holds one level a turn, and a column part of a turn behind reads the same ones", "[library][modulation]")
{
    auto clock = songAt (120.0);
    Lfo lfo;
    lfo.prepare (rate, 7);
    lfo.set (1.5, rumination::Division::quarter, Lfo::random);   // a quarter note at 120 is 750 ticks
    auto changes = 0;
    auto was = 9.0, before = 9.0;
    for (int i = 0; i < 7500; ++i)
    {
        lfo.time (clock.tick (tickSamples));
        const auto now = lfo.at (0.0);
        if (i > 0 && ! near (now, was))
        {
            ++changes;
            before = was;
        }
        was = now;
        if (changes > 0)
            REQUIRE (near (lfo.at (1.0), before));
    }
    CHECK (changes >= 9);
    CHECK (changes <= 10);
}

TEST_CASE ("Envelope: fired, it climbs for Rise, falls for Fall, and never jumps", "[library][modulation]")
{
    rumination::Envelope envelope;
    envelope.prepare (rate);
    envelope.set (0.1, 0.5);
    CHECK (near (envelope.tick(), 0.0));
    envelope.fire();
    auto top = 0;
    for (int i = 1; i <= 6000 && top == 0; ++i)
        if (envelope.tick() >= 1.0)
            top = i;
    CHECK (std::abs (top - 4800) <= 2);
    auto was = 1.0, jump = 0.0;
    for (int i = 0; i < 24000; ++i)
    {
        if (i == 12000)
            envelope.fire();   // again, on its way down
        const auto now = envelope.tick();
        jump = std::max (jump, std::abs (now - was));
        was = now;
    }
    CHECK (jump < 0.001);
    for (int i = 0; i < 30000; ++i)
        envelope.tick();
    CHECK (envelope.level() < 0.011);
}

TEST_CASE ("EnvelopeFollower: it goes by how loud a sound is, evenly in dB, as quickly as it is told", "[library][modulation]")
{
    const auto settled = [] (double loud) {
        rumination::EnvelopeFollower follower;
        follower.prepare (rate);
        follower.set (0.01, 0.2);
        for (int i = 0; i < 48000; ++i)
            follower.tick (loud);
        return follower.level();
    };
    CHECK (near (settled (0.0), 0.0));
    CHECK (near (settled (std::pow (10.0, -27.0 / 20.0)), 0.5, 0.001));
    CHECK (near (settled (std::pow (10.0, -6.0 / 20.0)), 1.0, 0.001));
    CHECK (near (settled (std::numeric_limits<double>::quiet_NaN()), 0.0));

    // How long it takes to come down to half, after a loud sound stops.
    const auto down = [] (double fall) {
        rumination::EnvelopeFollower follower;
        follower.prepare (rate);
        follower.set (0.01, fall);
        for (int i = 0; i < 48000; ++i)
            follower.tick (0.5);
        auto took = 0;
        while (follower.level() > 0.5 && took < 480000)
        {
            follower.tick (0.0);
            ++took;
        }
        return took / rate;
    };
    CHECK (near (down (1.0) / down (0.1), 10.0, 0.2));
}

TEST_CASE ("PatchGrid: a source's amount turns it down or upside down, and its offset moves the whole swing", "[library][modulation][grid]")
{
    constexpr std::array<rumination::Travel, 1> travels { { { 0.0, 1.0, 1.0, 0.0, 1.0, 0.0, 1.0 } } };
    using Grid = rumination::PatchGrid<1, 1, 2, 1>;
    using Shape = rumination::Signal::Shape;
    Grid grid { travels };
    grid.prepare (1500.0);
    Grid::Settings s;
    s.sends[0][0] = 1.0;
    const auto sent = [&] (double now, double amount, double offset) {
        grid.follow (s, { { { now, 0.0, Shape::circle, amount, offset } } });
        return grid.sending()[0];
    };
    CHECK (near (sent (0.6, 1.0, 0.0), 0.6));
    CHECK (near (sent (0.6, 0.5, 0.0), 0.3));
    CHECK (near (sent (0.6, -1.0, 0.0), -0.6));
    CHECK (near (sent (0.6, 0.5, 0.2), 0.5));
    CHECK (near (sent (0.6, 0.0, -0.4), -0.4));   // an offset alone is a steady push
    CHECK (near (sent (0.9, 1.0, 0.9), 1.0));     // and it stops at the end

    // Of two columns on it one swings the other way, round the same offset.
    grid.follow (s, { { { 0.4, 0.0, Shape::circle, 1.0, 0.3 } } });
    CHECK (near (grid.sending()[0], 0.7));
    CHECK (near (grid.sending()[1], -0.1));
}
