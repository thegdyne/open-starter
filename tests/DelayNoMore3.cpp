// The three delays (source/library/rumination-lab/sound/DelayNoMore3.h), held to the ones they came from: Sloth No More's.

// No fast maths in this file. It lets the compiler add up in another order, which changes the last digit, and a delay that is
// breaking up is chaotic: from one digit its crackle falls differently, though it is the same crackle. Clean delays stay within a thousandth either way.
#if defined(__clang__) || defined(_MSC_VER)
 #pragma float_control(precise, on)
#endif

#include "../source/library/rumination-lab/sound/DelayNoMore3.h"
#include "helpers/SlothDelays.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <numbers>
#include <random>
#include <vector>

namespace
{
constexpr double rate = 48000.0;
using rumination::DelayNoMore3;
using rumination::tickSamples;
using Three = DelayNoMore3::Three;

double plucks (int i)
{
    const auto t = i / rate, in = std::fmod (t, 0.5);
    return 0.6 * std::sin (690.0 * t) * std::exp (-9.0 * in);
}

// The loudest each comes out while it runs, with only the first second of sound going into one of them.
Three loudest (const DelayNoMore3::Settings& s, std::size_t into, double from, double to)
{
    DelayNoMore3 three;
    three.set (s);
    three.prepare (rate);
    Three most {};
    for (int i = 0; i < static_cast<int> (to * rate); ++i)
    {
        Three in {};
        in[into] = i < static_cast<int> (rate) ? plucks (i) : 0.0;
        const auto out = three.tick (in);
        if (i >= static_cast<int> (from * rate))
            for (std::size_t k = 0; k < 3; ++k)
                most[k] = std::max (most[k], std::abs (out[k]));
    }
    return most;
}
}

TEST_CASE ("DelayNoMore3: set as Sloth No More, it is Sloth No More's delays", "[library][delay]")
{
    std::mt19937 dice (3);
    const auto chance = [&] { return static_cast<double> (dice() % 10000) / 10000.0; };
    auto worst = 0.0, heard = 0.0;
    for (int go = 0; go < 12; ++go)
    {
        sloth::Delays::Settings s;
        const auto pick = [&] {
            for (auto& ms : s.ms)
                ms = 20.0 * std::pow (130.0, chance());
            for (auto& level : s.level)
                level = chance();
            s.feedback = chance();
            s.cross = chance();
            s.grit = chance();
            s.width = chance();
        };
        if (go >= 2)
            pick();
        s.chain = go % 2 == 1;

        sloth::Delays old;
        DelayNoMore3 three;
        std::array<rumination::Glide, 3> level, left, right;   // Sloth's levels and pans, which aren't in the part
        const auto quick = rumination::glideOver (0.015, rate);
        const auto give = [&] {
            DelayNoMore3::Settings to;
            DelayNoMore3::together (to, s.feedback, s.cross, s.chain);
            to.grit = s.grit;
            for (std::size_t k = 0; k < 3; ++k)
            {
                to.ms[k] = rumination::turnBackTime (s.ms[k], DelayNoMore3::shortest, DelayNoMore3::longest);
                const auto place = rumination::turnBack ((static_cast<double> (k) - 1.0) * s.width, -1.0, 1.0);
                const auto angle = (place + 1.0) * std::numbers::pi / 4.0;
                level[k].to = s.level[k];
                left[k].to = std::cos (angle);
                right[k].to = std::sin (angle);
            }
            three.set (to);
        };
        give();
        three.prepare (rate);
        old.prepare (rate, s, {});
        for (auto* list : { &level, &left, &right })
            for (auto& glide : *list)
                glide.jump();

        for (int i = 0; i < static_cast<int> (rate) * 6; ++i)
        {
            if (i % tickSamples == 0)
            {
                if (go >= 6 && i % 9600 == 0)   // the knobs moved, five times a second
                    pick();
                old.set (s, {});
                give();
            }
            const auto in = plucks (i), rest = s.chain ? 0.0 : in;
            const auto was = old.tick (in);
            const auto out = three.tick ({ in, rest, rest });
            auto l = 0.0, r = 0.0;
            for (std::size_t k = 0; k < 3; ++k)
            {
                const auto one = out[k] * level[k].tick (quick);
                l += one * left[k].tick (quick);
                r += one * right[k].tick (quick);
            }
            worst = std::max ({ worst, std::abs (l - was.left), std::abs (r - was.right) });
            heard = std::max (heard, std::abs (was.left));
        }
    }
    INFO ("the most they differ by: " << worst);
    CHECK (heard > 0.1);
    CHECK (worst < 1.0e-6);
}

TEST_CASE ("DelayNoMore3: each way out goes where the module's does", "[library][delay]")
{
    DelayNoMore3::Settings alone;
    alone.ms = { 100.0, 150.0, 200.0 };
    for (std::size_t from = 0; from < 3; ++from)
    {
        const auto next = (from + 1) % 3, before = (from + 2) % 3;
        INFO ("from delay " << from + 1);

        const auto one = loudest (alone, from, 0.0, 2.0);
        CHECK (one[from] > 0.1);
        CHECK (one[next] < 0.001);
        CHECK (one[before] < 0.001);

        auto on = alone;
        on.pass[from] = 0.5;
        const auto passed = loudest (on, from, 0.0, 2.0);
        CHECK (passed[next] > 0.05);
        CHECK (passed[before] < 0.001);

        auto back = alone;
        back.back[from] = 0.5;
        const auto sent = loudest (back, from, 0.0, 2.0);
        CHECK (sent[before] > 0.05);
        CHECK (sent[next] < 0.001);

        // Round and round itself: still there long after, and alone it isn't.
        auto round = alone;
        round.feedback[from] = 0.9;
        CHECK (loudest (round, from, 1.8, 2.0)[from] > 0.02);
        CHECK (one[from] > loudest (alone, from, 1.8, 2.0)[from] * 20.0);
    }
}

TEST_CASE ("DelayNoMore3: its first repeat is on time, and it breaks up only past 1200 ms", "[library][delay]")
{
    // How far what comes out is from the same thing with a shorter delay: nothing until it breaks up.
    const auto roughness = [] (double ms) {
        DelayNoMore3 near, far;
        DelayNoMore3::Settings s;
        s.grit = 0.0;
        s.ms = { 1000.0, 1000.0, 1000.0 };
        near.set (s);
        near.prepare (rate);
        s.ms = { ms, ms, ms };
        far.set (s);
        far.prepare (rate);
        const auto later = static_cast<int> ((ms - 1000.0) * 0.001 * rate);
        std::vector<double> first;
        auto apart = 0.0, size = 0.0;
        for (int i = 0; i < static_cast<int> (rate) * 5; ++i)
        {
            const auto in = plucks (i);
            first.push_back (near.tick ({ in, 0.0, 0.0 })[0]);
            const auto out = far.tick ({ in, 0.0, 0.0 })[0];
            if (i < later)
                continue;
            const auto same = first[static_cast<std::size_t> (i - later)];
            apart += (out - same) * (out - same);
            size += same * same;
        }
        return std::sqrt (apart / size);
    };
    CHECK (roughness (1190.0) < 0.05);
    CHECK (roughness (2400.0) > 0.2);

    DelayNoMore3 three;
    three.prepare (rate);
    auto first = 0;
    for (int i = 0; i < 48000 && first == 0; ++i)
        if (std::abs (three.tick ({ i == 0 ? 1.0 : 0.0, 0.0, 0.0 })[0]) > 0.05)
            first = i;
    CHECK (std::abs (first - (11520 + rumination::Drive::latencySamples)) < 4);
}

TEST_CASE ("DelayNoMore3: wired as the module it howls by itself, and nothing makes it run away", "[library][delay]")
{
    DelayNoMore3 three;
    DelayNoMore3::Settings s;
    s.pass = DelayNoMore3::wiredPass;
    three.set (s);
    three.prepare (rate);
    auto most = 0.0;
    for (int i = 0; i < static_cast<int> (rate) * 16; ++i)
        for (auto v : three.tick ({}))
            most = std::max (most, std::abs (v));
    CHECK (most > 0.3);
    CHECK (most < 2.0);

    std::mt19937 dice (9);
    const auto chance = [&] { return static_cast<double> (dice() % 10000) / 10000.0; };
    auto sane = true;
    for (int i = 0; i < static_cast<int> (rate) * 60; ++i)
    {
        if (i % 4800 == 0)
        {
            for (std::size_t k = 0; k < 3; ++k)
            {
                s.ms[k] = 20.0 * std::pow (130.0, chance());
                s.feedback[k] = 2.0 * chance();
                s.back[k] = 2.0 * chance();
                s.pass[k] = 2.0 * chance();
            }
            s.grit = chance();
        }
        if (i % tickSamples == 0)
            three.set (s);
        const auto loud = [&] { return 2.0 * chance() - 1.0; };
        const auto a = loud(), b = loud(), c = loud();
        for (auto v : three.tick ({ a, b, c }))
        {
            sane = sane && rumination::isSane (v);
            most = std::max (most, std::abs (v));
        }
    }
    CHECK (sane);
    CHECK (most < 3.0);
}
