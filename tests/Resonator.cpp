// Resonator.h and OneRate.h (source/library/rumination-lab/sound).
#if defined (__clang__)
    #pragma float_control(precise, on)
    #pragma clang fp contract(off)
#endif

#include "../source/library/rumination-lab/sound/Resonator.h"
#include "../source/library/rumination-lab/sound/Seed.h"
#include "helpers/resonator_take.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <vector>

using namespace rumination;

namespace
{
using Sound = std::vector<Frame>;
constexpr std::array names { "bars", "strings", "string", "fm", "chords", "string in a room" };

double noteHz (double midi) { return 440.0 * std::exp2 ((midi - 69.0) / 12.0); }

Resonator::Settings plain (int type, int notes = 1)
{
    Resonator::Settings s;
    s.type = static_cast<Resonator::Type> (type);
    s.notes = notes;
    return s;
}

std::unique_ptr<Resonator> made (const Resonator::Settings& s, double rate = 48000.0, std::uint32_t seed = 5)
{
    auto r = std::make_unique<Resonator>();
    r->set (s);
    r->prepare (rate, Random { seed });
    return r;
}

Sound play (Resonator& r, double seconds, double rate = 48000.0)
{
    Sound out (static_cast<std::size_t> (seconds * rate));
    for (auto& x : out)
        x = r.tick ({});
    return out;
}

double power (const Sound& x, std::size_t from = 0, std::size_t to = ~std::size_t { 0 })
{
    auto sum = 0.0;
    to = std::min (to, x.size());
    for (auto i = from; i < to; ++i)
        sum += static_cast<double> (x[i].left) * x[i].left + static_cast<double> (x[i].right) * x[i].right;
    return sum / static_cast<double> (std::max<std::size_t> (1, to - from));
}
double decibels (double ratio) { return 10.0 * std::log10 (ratio + 1.0e-30); }

// How much of a sound is at hz, whatever the rate.
double at (const Sound& x, double hz, double rate)
{
    auto c = 0.0, s = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const auto turn = 6.283185307179586 * hz * static_cast<double> (i) / rate, fade = 0.5 - 0.5 * std::cos (6.283185307179586 * static_cast<double> (i) / static_cast<double> (x.size()));
        c += fade * std::cos (turn) * x[i].left;
        s += fade * std::sin (turn) * x[i].left;
    }
    return 4.0 * std::sqrt (c * c + s * s) / static_cast<double> (x.size());
}

// The same as in sketch/resonator-original.cc, which makes the take.
float bursts (int i)
{
    const auto t = i % 14000, u = i % 90000;
    return static_cast<float> (0.5 * std::exp (-t / 1500.0) * std::sin (i * 0.031) + (u > 60000 ? 0.1 * std::sin (i * 0.0171) : 0.0));
}
}

TEST_CASE ("Resonator: it is the original, held to a take of it", "[resonator]")
{
    std::size_t next = 0;
    for (int type = 0; type < Resonator::types; ++type)
        for (const auto fed : { false, true })
        {
            auto s = plain (type, 2);
            s.structure = 0.35;
            s.brightness = 0.6;
            s.damping = 0.5;
            s.position = type == 3 ? 0.5 : 0.3;
            s.fed = fed;
            const auto r = made (s);
            constexpr std::array tune { 0, 7, 3, 12, -5, 10, 5 };
            std::vector<double> ours;
            for (int i = 0; i < 48024; ++i)
            {
                if (i % 14880 == 0)
                    r->strike (noteHz (48.0 + tune[static_cast<std::size_t> (i / 14880 % 7)]));
                const auto x = bursts (i);
                const auto y = r->tick ({ x, x });
                // It is 24 samples late.
                if (i >= 24 && (i - 24) % resonatorTakeEvery == 0)
                    ours.insert (ours.end(), { static_cast<double> (y.left), static_cast<double> (y.right) });
            }
            auto apart = 0.0, all = 0.0;
            for (const auto x : ours)
            {
                const auto y = static_cast<double> (resonatorTake[next++]);
                apart += (x - y) * (x - y);
                all += y * y;
            }
            INFO (names[static_cast<std::size_t> (type)] << (fed ? ", fed" : ", plucked") << ": " << decibels (apart / all) << " dB apart");
            // Where the last digits differ from one machine to the next, what feeds back on itself drifts a little.
            CHECK (decibels (apart / all) < -30.0);
        }
    CHECK (next == resonatorTake.size());
}

TEST_CASE ("OneRate: the same at any rate, and flat", "[resonator]")
{
    for (const auto rate : { 22050.0, 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
    {
        const auto bridge = std::make_unique<OneRate>();
        const auto through = [&] (double hz) {
            bridge->prepare (rate);
            Sound out;
            for (int i = 0; i < static_cast<int> (0.4 * rate); ++i)
            {
                const auto x = static_cast<float> (std::sin (6.283185307179586 * hz * i / rate));
                const auto y = bridge->tick ({ x, -x }, [] (Frame f) { return f; });
                if (i > static_cast<int> (0.2 * rate))
                    out.push_back (y);
            }
            return out;
        };
        INFO (rate);
        for (const auto hz : { 50.0, 1000.0, 5000.0, std::min (18000.0, 0.36 * rate) })
            CHECK (std::abs (20.0 * std::log10 (at (through (hz), hz, rate))) < 0.1);
        // Above what 48 kHz can hold it is gone, not folded back.
        if (rate > 80000.0)
            CHECK (decibels (power (through (30000.0))) < -70.0);
    }
}

TEST_CASE ("Resonator: it sounds the same at 44.1, 48 and 96 kHz, and is as late as it says", "[resonator]")
{
    for (int type = 0; type < Resonator::types; ++type)
    {
        const auto sound = [&] (double rate) {
            const auto r = made (plain (type), rate);
            for (int i = 0; i < static_cast<int> (0.1 * rate); ++i)
                r->tick ({});
            r->strike (noteHz (57.0));
            return play (*r, 2.0, rate);
        };
        const auto base = sound (48000.0);
        for (const auto rate : { 44100.0, 96000.0 })
        {
            const auto other = sound (rate);
            INFO (names[static_cast<std::size_t> (type)] << " at " << rate);
            CHECK (std::abs (decibels (power (other) / power (base))) < 0.2);
            CHECK (std::abs (20.0 * std::log10 (at (other, 220.0, rate) / at (base, 220.0, 48000.0))) < 0.5);
        }
    }
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
    {
        auto s = plain (0);
        s.fed = true;
        s.brightness = 1.0;
        const auto r = made (s, rate);
        for (int i = 0; i < 24000; ++i)
            r->tick ({});
        auto loudest = 0.0f;
        std::vector<float> out;
        for (int i = 0; i < 600; ++i)
        {
            const auto x = i < 40 ? 1.0f : 0.0f, y = std::abs (r->tick ({ x, x }).left);
            out.push_back (y);
            loudest = std::max (loudest, y);
        }
        const auto began = std::find_if (out.begin(), out.end(), [&] (float x) { return x > 0.05f * loudest; }) - out.begin();
        INFO (rate << ": began at " << began << ", says " << r->lateBy());
        CHECK (began >= r->lateBy() - 6);
        CHECK (began <= r->lateBy() + 12);
    }
}

TEST_CASE ("Resonator: a note is the pitch it was struck at", "[resonator]")
{
    for (int type = 0; type < Resonator::types; ++type)
        for (const auto midi : { 45.0, 57.0, 69.0 })
        {
            auto s = plain (type);
            if (type == 3)
                s.brightness = 0.0;   // FM bends the pitch as it brightens, as on the module
            const auto r = made (s);
            r->strike (noteHz (midi));
            const auto x = play (*r, 1.0);
            INFO (names[static_cast<std::size_t> (type)] << ' ' << midi);
            const auto there = at (x, noteHz (midi), 48000.0);
            CHECK (there > 1.5 * at (x, noteHz (midi + 0.7), 48000.0));
            CHECK (there > 1.5 * at (x, noteHz (midi - 0.7), 48000.0));
        }
}

TEST_CASE ("Resonator: notes ring on under each other, and a chord struck at once is all heard", "[resonator]")
{
    for (const auto notes : { 1, 4 })
    {
        const auto r = made (plain (0, notes));
        play (*r, 0.1);
        for (const auto midi : { 48.0, 52.0, 55.0, 59.0 })
            r->strike (noteHz (midi));
        const auto x = play (*r, 1.0);
        auto all = x;
        for (auto& f : all)
            f.left += f.right;
        const auto loudest = std::max ({ at (all, noteHz (48.0), 48000.0), at (all, noteHz (52.0), 48000.0), at (all, noteHz (55.0), 48000.0), at (all, noteHz (59.0), 48000.0) });
        auto heard = 0;
        for (const auto midi : { 48.0, 52.0, 55.0, 59.0 })
            heard += at (all, noteHz (midi), 48000.0) > 0.15 * loudest;
        INFO (notes);
        CHECK (heard == notes);
    }
}

TEST_CASE ("Resonator: force is how hard, and nothing is plucked while it is fed", "[resonator]")
{
    for (int type = 0; type < Resonator::types; ++type)
    {
        const auto loud = [&] (double force, bool fed) {
            auto s = plain (type);
            s.fed = fed;
            const auto r = made (s);
            r->strike (noteHz (57.0), force);
            return power (play (*r, 0.5));
        };
        INFO (names[static_cast<std::size_t> (type)]);
        CHECK (decibels (loud (0.3, false) / loud (1.0, false)) < -4.0);
        CHECK (loud (0.3, false) > 1.0e-9);
        CHECK (loud (1.0, true) < 1.0e-9);
    }
}

TEST_CASE ("Resonator: sound sets it ringing, and its sharp starts take turns when asked", "[resonator]")
{
    for (int type = 0; type < Resonator::types; ++type)
        for (const auto hears : { false, true })
        {
            auto s = plain (type, 2);
            s.fed = true;
            s.hearsStarts = hears;
            const auto r = made (s);
            auto left = 0.0, right = 0.0;
            for (int i = 0; i < 96000; ++i)
            {
                const auto t = i % 14000;
                const auto x = static_cast<float> (0.5 * std::exp (-t / 400.0) * std::sin (i * 0.31));
                const auto y = r->tick ({ x, x });
                left += std::abs (y.left);
                right += std::abs (y.right);
            }
            INFO (names[static_cast<std::size_t> (type)] << (hears ? ", hears starts" : ""));
            CHECK (left + right > 100.0);
            CHECK ((std::min (left, right) > 0.05 * std::max (left, right)) == (hears || type == 5));
        }
}

TEST_CASE ("Resonator: the same seed is the same sound, another is another, and prepared again it is new", "[resonator]")
{
    const auto take = [] (Resonator& r) {
        r.strike (noteHz (50.0));
        return play (r, 0.5);
    };
    const auto apart = [] (const Sound& a, const Sound& b) {
        auto sum = 0.0;
        for (std::size_t i = 0; i < a.size(); ++i)
            sum += std::abs (a[i].left - b[i].left);
        return sum;
    };
    for (int type = 0; type < Resonator::types; ++type)
    {
        const auto one = made (plain (type), 48000.0, 1), other = made (plain (type), 48000.0, 2);
        const auto first = take (*one);
        INFO (names[static_cast<std::size_t> (type)]);
        if (type != 0 && type != 3)   // these have no noise in them
            CHECK (apart (first, take (*other)) > 1.0);
        one->prepare (48000.0, Random { 1 });
        CHECK (apart (first, take (*one)) == 0.0);
    }
}

TEST_CASE ("Resonator: whatever goes in, what comes out is sound and never past 1", "[resonator]")
{
    const auto nan = std::numeric_limits<double>::quiet_NaN(), infinity = std::numeric_limits<double>::infinity();
    const std::array nasty { nan, infinity, -infinity, 1.0e300, -1.0e300, 0.0, 1.0, -1.0, 0.5, 40.0, 127.0, 20000.0 };
    for (const auto rate : { 44100.0, 48000.0 })
        for (int type = 0; type < Resonator::types; ++type)
        {
            const auto r = made (plain (type), rate);
            Random random { static_cast<std::uint32_t> (type) };
            const auto any = [&] { return nasty[random.pick (nasty.size())]; };
            auto sane = true;
            auto peak = 0.0f;
            for (int i = 0; i < 200000; ++i)
            {
                if (i % 500 == 0)
                {
                    Resonator::Settings s { static_cast<Resonator::Type> (random.chance (0.05) ? random.pick (6) : static_cast<std::size_t> (type)),
                        random.chance (0.1) ? static_cast<int> (random.pick (7)) - 1 : 2, any(), any(), any(), any(), any(), random.chance (0.5), random.chance (0.5) };
                    r->set (s);
                    r->move ({ any(), any(), any(), any(), any() });
                    r->strike (any(), any());
                }
                const auto x = i % 97 == 0 ? static_cast<float> (std::clamp (any(), -1.0e30, 1.0e30)) : i % 3001 == 0 ? static_cast<float> (nan) : static_cast<float> (random.swing());
                const auto y = r->tick ({ x, -0.3f * x });
                sane = sane && isSane (static_cast<double> (y.left)) && isSane (static_cast<double> (y.right));
                peak = std::max (peak, std::max (std::abs (y.left), std::abs (y.right)));
            }
            INFO (names[static_cast<std::size_t> (type)] << " at " << rate << ", peak " << peak);
            CHECK (sane);
            CHECK (peak <= 1.0f);
            // And it still works, once the limiter has let go: that takes seconds after a blast, as on the module.
            r->set (plain (type));
            r->move ({});
            play (*r, 6.0, rate);
            r->strike (noteHz (60.0));
            CHECK (power (play (*r, 0.2, rate)) > 1.0e-6);
        }
}

TEST_CASE ("Resonator: what it takes of a processor core, ringing and long after", "[resonator][load]")
{
    for (int type = 0; type < Resonator::types; ++type)
        for (const auto notes : { 1, 4 })
        {
            auto s = plain (type, notes);
            s.damping = 0.4;
            const auto r = made (s);
            const auto weigh = [&] {
                const auto began = std::chrono::steady_clock::now();
                const auto x = play (*r, 5.0);
                CHECK (x.size() == 240000);
                return 20.0 * std::chrono::duration<double> (std::chrono::steady_clock::now() - began).count();
            };
            for (int n = 0; n < notes; ++n)
                r->strike (noteHz (48.0 + 5.0 * n));
            const auto ringing = weigh();
            weigh();
            weigh();
            const auto after = weigh();
            std::printf ("%-17s %d %.1f%% of a core, %.1f%% when it has died away\n", names[static_cast<std::size_t> (type)], notes, ringing, after);
            CHECK (after < 4.0 * ringing + 1.0);
        }
}
