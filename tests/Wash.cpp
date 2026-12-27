// The playable reverb (source/library/rumination-lab/sound/Wash.h): what each control does, that 100% stays, that past it the
// tail runs away and is still held, at every rate. Its sound was approved by ear on sketch/wash.html.

#include "../source/library/rumination-lab/sound/Wash.h"
#include <algorithm>
#include <array>
#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <numbers>
#include <vector>

namespace
{
using rumination::Frame;
using rumination::Random;
using rumination::Wash;

double decibels (double ratio) { return 20.0 * std::log10 (std::max (1.0e-9, ratio)); }

struct Player
{
    explicit Player (double r, const Wash::Settings& s, std::uint32_t seed = 1) : rate (r), noise (99u)
    {
        wash.set (s);
        wash.prepare (rate, Random (seed));
    }
    Frame tick (Frame in)
    {
        const auto out = wash.tick (in);
        most = std::max ({ most, std::abs (out.left), std::abs (out.right) });
        sane = sane && rumination::isSane (out.left) && rumination::isSane (out.right);
        return out;
    }
    // How loud it is (RMS) over so many seconds of a sound.
    template <typename Sound>
    double run (double seconds, Sound sound)
    {
        const auto count = static_cast<int> (seconds * rate);
        auto sum = 0.0;
        for (int i = 0; i < count; ++i, ++at)
        {
            const auto out = tick (sound (static_cast<double> (at) / rate));
            sum += 0.5 * (static_cast<double> (out.left) * out.left + static_cast<double> (out.right) * out.right);
        }
        return std::sqrt (sum / count);
    }
    double silence (double seconds) { return run (seconds, [] (double) { return Frame {}; }); }
    // Plucked notes, four a second.
    double plucks (double seconds)
    {
        return run (seconds, [] (double t) {
            const auto in = std::fmod (t, 0.25);
            const auto v = 0.3 * std::exp (-10.0 * in) * (std::sin (2.0 * std::numbers::pi * 110.0 * t) + 0.5 * std::sin (2.0 * std::numbers::pi * 660.0 * t)
                                                          + 0.3 * std::sin (2.0 * std::numbers::pi * 3300.0 * t));
            return Frame { static_cast<float> (v), static_cast<float> (v) };
        });
    }
    double hiss (double seconds, double level)
    {
        return run (seconds, [&] (double) {
            const auto v = static_cast<float> (level * noise.bell());
            return Frame { v, v };
        });
    }
    // How much of one pitch there is in the next so many seconds of the tail.
    double heard (double hz, double seconds)
    {
        const auto count = static_cast<int> (seconds * rate);
        auto along = 0.0, across = 0.0;
        for (int i = 0; i < count; ++i, ++at)
        {
            const auto turn = 2.0 * std::numbers::pi * hz * i / rate, v = static_cast<double> (tick ({}).left);
            const auto window = 1.0 - std::cos (2.0 * std::numbers::pi * i / count);
            along += window * v * std::cos (turn);
            across += window * v * std::sin (turn);
        }
        return 2.0 * std::hypot (along, across) / count;
    }
    std::vector<double> click (double seconds, Frame hit)
    {
        std::vector<double> out;
        const auto count = static_cast<std::size_t> (seconds * rate);
        out.reserve (count);
        for (std::size_t i = 0; i < count; ++i)
            out.push_back (tick (i == 0 ? hit : Frame {}).left);
        return out;
    }
    double rate;
    Wash wash;
    Random noise;
    long at = 0;
    float most = 0.0f;
    bool sane = true;
};

constexpr std::array rates { 44100.0, 48000.0, 96000.0 };
constexpr std::array tails { Wash::clean, Wash::dirty, Wash::octave };
}

TEST_CASE ("Wash: with Dense down it is a plain echo, each repeat as much quieter as Regen says", "[library][wash]")
{
    for (const auto rate : rates)
        for (const auto size : { 0.0, 0.5, 1.0 })
        {
            INFO (rate << " Hz, size " << size);
            const auto regen = 0.25;
            Player p { rate, { .size = size, .dense = 0.0, .regen = regen, .mix = 1.0 } };
            const auto every = Wash::secondsOf (size) * rate;
            const auto out = p.click (3.5 * every / rate, { 0.5f, 0.5f });
            auto between = 0.0, expected = 0.5;
            for (int k = 1; k <= 3; ++k)
            {
                const auto middle = static_cast<std::size_t> (std::lround (k * every));
                auto peak = 0.0;
                for (auto i = middle - 6; i <= middle + 6; ++i)
                    peak = std::max (peak, std::abs (out[i]));
                CHECK (std::abs (decibels (peak / expected)) < 0.2);
                expected *= Wash::feedbackOf (regen);
            }
            for (std::size_t i = 0; i < out.size(); ++i)
                if (std::abs (std::remainder (static_cast<double> (i), every)) > 6.0)
                    between = std::max (between, std::abs (out[i]));
            CHECK (between < 0.002);
        }
}

TEST_CASE ("Wash: Dense turns echoes into a wash", "[library][wash]")
{
    // In a smooth wash about a third of the samples are over the RMS, as in noise. In echoes hardly any are.
    const auto smooth = [] (double dense) {
        Player p { 48000.0, { .size = 0.5, .dense = dense, .regen = 0.35, .mix = 1.0 } };
        const auto out = p.click (2.0, { 1.0f, 1.0f });
        const auto from = out.begin() + 48000, to = from + 12000;
        auto sum = 0.0;
        for (auto v = from; v != to; ++v)
            sum += *v * *v;
        const auto rms = std::sqrt (sum / 12000.0);
        return static_cast<double> (std::count_if (from, to, [&] (double v) { return std::abs (v) > rms; })) / 12000.0 / 0.317;
    };
    CHECK (smooth (0.0) < 0.05);
    CHECK (smooth (0.6) > 0.8);
    CHECK (smooth (1.0) > 0.85);
}

TEST_CASE ("Wash: at 100% the tail stays, still or moving, clean or not", "[library][wash]")
{
    for (const auto tail : tails)
        for (const auto move : { 0.0, 1.0, -1.0 })
            for (const auto size : { 0.0, 0.6 })
            {
                INFO ("tail " << tail << ", move " << move << ", size " << size);
                Player p { 48000.0, { .size = size, .dense = 0.8, .regen = 0.5, .move = move, .mix = 1.0, .tail = tail } };
                p.plucks (2.0);
                p.silence (8.0);
                const auto early = p.silence (4.0);
                p.silence (40.0);
                const auto late = p.silence (4.0);
                CHECK (early > 0.02);
                CHECK (std::abs (decibels (late / early)) < 3.0);
                CHECK (p.sane);
            }
}

TEST_CASE ("Wash: below 100% it fades to nothing", "[library][wash]")
{
    for (const auto tail : tails)
    {
        Player p { 48000.0, { .size = 0.3, .dense = 0.8, .regen = 0.3, .mix = 1.0, .tail = tail } };
        CHECK (p.plucks (2.0) > 0.02);
        p.silence (20.0);
        CHECK (p.silence (1.0) < 1.0e-5);
    }
}

TEST_CASE ("Wash: with Regen up it runs away from what is left of the tail, loud and never settling, and is still held", "[library][wash]")
{
    for (const auto rate : rates)
        for (const auto tail : tails)
            for (const auto size : { 0.0, 0.5, 1.0 })
            {
                INFO (rate << " Hz, tail " << tail << ", size " << size);
                Wash::Settings s { .size = size, .dense = 0.6, .regen = 0.3, .mix = 1.0, .tail = tail };
                Player p { rate, s };
                p.plucks (2.0);
                s.regen = 1.0;
                p.wash.set (s);
                p.silence (size > 0.9 ? 8.0 : 2.0);
                const auto loud = p.silence (2.0);
                CHECK (decibels (loud) > -11.0);
                CHECK (decibels (loud) < 0.0);
                // It bends and fights, so no one note holds for long.
                const auto first = p.silence (3.0);
                CHECK (std::abs (decibels (p.silence (3.0) / first)) < 3.0);
                CHECK (p.most < 4.0f);
                CHECK (p.sane);
                // And it can be rescued.
                s.regen = 0.2;
                p.wash.set (s);
                p.silence (size > 0.9 ? 28.0 : 12.0);
                CHECK (p.silence (1.0) < 0.001);
            }
}

TEST_CASE ("Wash: further is more, and 100% has a place of its own in the middle", "[library][wash]")
{
    auto last = -1.0;
    for (int i = 0; i <= 200; ++i)
    {
        const auto now = Wash::feedbackOf (i / 200.0);
        CHECK (now >= last);
        last = now;
    }
    CHECK (Wash::feedbackOf (0.0) == 0.0);
    CHECK (Wash::feedbackOf (0.49) == 1.0);
    CHECK (Wash::feedbackOf (0.51) == 1.0);
    CHECK (Wash::feedbackOf (0.6) > 1.05);
    CHECK (std::abs (Wash::feedbackOf (1.0) - 2.5) < 1.0e-9);
}

TEST_CASE ("Wash: past 3 o'clock new sound knocks the tail down, and it roars back", "[library][wash]")
{
    Player p { 48000.0, { .size = 0.4, .dense = 0.6, .regen = 0.95, .mix = 1.0 } };
    p.plucks (2.0);
    p.silence (3.0);
    const auto before = p.silence (2.0);
    p.hiss (0.05, 0.1);
    CHECK (decibels (p.hiss (0.06, 0.1) / before) < -3.5);   // at once, not a trip later
    p.hiss (1.0, 0.1);
    const auto during = p.hiss (1.0, 0.1);
    p.silence (3.0);
    const auto after = p.silence (2.0);
    CHECK (decibels (during / before) < -5.0);
    CHECK (std::abs (decibels (after / before)) < 3.0);
}

TEST_CASE ("Wash: Hold keeps the tail and lets nothing in, then lets go", "[library][wash]")
{
    Wash::Settings s { .size = 0.4, .dense = 0.7, .regen = 0.2, .mix = 1.0, .hold = true };
    Player fed { 48000.0, s }, quiet { 48000.0, s };
    for (auto* p : { &fed, &quiet })
    {
        s.hold = false;
        p->wash.set (s);
        p->plucks (2.0);
        s.hold = true;
        p->wash.set (s);
        p->silence (3.0);
    }
    auto apart = 0.0;
    for (int i = 0; i < 48000; ++i)
    {
        const auto in = static_cast<float> (0.5 * fed.noise.swing());
        apart = std::max (apart, std::abs (static_cast<double> (fed.tick ({ in, in }).left - quiet.tick ({}).left)));
    }
    CHECK (apart < 1.0e-5);
    const auto early = quiet.silence (3.0);
    quiet.silence (30.0);
    CHECK (early > 0.01);
    CHECK (std::abs (decibels (quiet.silence (3.0) / early)) < 1.5);
    s.hold = false;
    quiet.wash.set (s);
    quiet.silence (10.0);
    CHECK (quiet.silence (1.0) < 1.0e-4);
}

TEST_CASE ("Wash: Tone takes the highs or the lows out of the tail, and nothing in the middle", "[library][wash]")
{
    const auto left = [] (double tone, double hz) {
        Player p { 48000.0, { .size = 0.3, .dense = 0.5, .regen = 0.4, .tone = tone, .mix = 1.0 } };
        p.run (1.0, [hz] (double t) {
            const auto v = static_cast<float> (0.2 * std::sin (2.0 * std::numbers::pi * hz * t));
            return Frame { v, v };
        });
        p.silence (0.7);
        return p.silence (0.3);
    };
    CHECK (decibels (left (-0.6, 5000.0) / left (0.0, 5000.0)) < -20.0);
    CHECK (decibels (left (-0.6, 100.0) / left (0.0, 100.0)) > -3.0);
    CHECK (decibels (left (0.6, 100.0) / left (0.0, 100.0)) < -20.0);
    CHECK (decibels (left (0.6, 5000.0) / left (0.0, 5000.0)) > -3.0);
}

TEST_CASE ("Wash: Octave climbs and Dirty distorts, and neither takes the tail over", "[library][wash]")
{
    const auto note = [] (int tail, double hz) {
        Player p { 48000.0, { .size = 0.4, .dense = 0.5, .regen = 0.5, .mix = 1.0, .tail = tail } };
        p.run (1.0, [] (double t) {
            const auto v = static_cast<float> (0.3 * std::sin (2.0 * std::numbers::pi * 400.0 * t));
            return Frame { v, v };
        });
        p.silence (1.0);
        return p.heard (hz, 1.0);
    };
    CHECK (decibels (note (Wash::octave, 800.0) / note (Wash::clean, 800.0)) > 20.0);
    CHECK (decibels (note (Wash::dirty, 1200.0) / note (Wash::clean, 1200.0)) > 20.0);

    // After a minute there is still something under 1 kHz.
    for (const auto tail : { Wash::dirty, Wash::octave })
        for (const auto move : { 0.0, 1.0 })
        {
            Player p { 48000.0, { .size = 0.0, .dense = 0.8, .regen = 0.5, .move = move, .mix = 1.0, .tail = tail } };
            p.plucks (2.0);
            p.silence (60.0);
            auto low = 0.0, lows = 0.0, all = 0.0;
            for (int i = 0; i < 96000; ++i)
            {
                const auto v = static_cast<double> (p.tick ({}).left);
                low += (v - low) * rumination::filterAt (1000.0, 48000.0);
                lows += low * low;
                all += v * v;
            }
            INFO ("tail " << tail << ", move " << move);
            CHECK (10.0 * std::log10 (lows / all) > -14.0);
        }
}

TEST_CASE ("Wash: Move bends the tail, and still leaves it alone", "[library][wash]")
{
    const auto pure = [] (double move) {
        Player p { 48000.0, { .size = 0.4, .dense = 0.5, .regen = 0.5, .move = move, .mix = 1.0 } };
        p.run (2.0, [] (double t) {
            const auto v = static_cast<float> (0.2 * std::sin (2.0 * std::numbers::pi * 1000.0 * t));
            return Frame { v, v };
        });
        p.silence (3.0);
        const auto note = p.heard (1000.0, 2.0);
        return note / (std::numbers::sqrt2 * p.silence (2.0));
    };
    const auto still = pure (0.0);
    CHECK (pure (0.8) < 0.5 * still);
    CHECK (pure (-0.8) < 0.5 * still);
}

TEST_CASE ("Wash: nothing clicks when a control is thrown", "[library][wash]")
{
    const Wash::Settings start { .size = 0.5, .dense = 0.6, .regen = 0.3, .mix = 1.0 };
    auto thrown = std::vector<Wash::Settings> (8, start);
    thrown[0].size = 0.1;
    thrown[1].size = 0.95;
    thrown[2].dense = 0.0;
    thrown[3].regen = 0.5;
    thrown[4].tone = -1.0;
    thrown[5].move = 1.0;
    thrown[6].tail = Wash::dirty;
    thrown[7].hold = true;
    for (std::size_t k = 0; k < thrown.size(); ++k)
    {
        INFO ("control " << k);
        Player p { 48000.0, start };
        auto one = 0.0, two = 0.0, corner = 0.0;
        for (int i = 0; i < 4 * 48000; ++i)
        {
            if (i == 2 * 48000)
                p.wash.set (thrown[k]);
            const auto in = static_cast<float> (0.2 * std::sin (2.0 * std::numbers::pi * 220.0 * i / 48000.0));
            const auto v = static_cast<double> (p.tick ({ in, in }).left);
            if (i > 48000)
                corner = std::max (corner, std::abs (v - 2.0 * one + two));
            two = one;
            one = v;
        }
        CHECK (corner < 0.01);   // a step of the tail's own level would be 0.3
    }
}

TEST_CASE ("Wash: turning Size down bends the tail up, by little more than an octave", "[library][wash]")
{
    Wash::Settings s { .size = 0.9, .dense = 0.0, .regen = 0.0, .mix = 1.0 };
    Player p { 48000.0, s };
    auto highest = 0.0;
    auto crossings = 0;
    auto last = 0.0f;
    for (int i = 0; i < 6 * 48000; ++i)
    {
        if (i == 3 * 48000)
        {
            s.size = 0.2;
            p.wash.set (s);
        }
        const auto in = static_cast<float> (0.2 * std::sin (2.0 * std::numbers::pi * 400.0 * i / 48000.0));
        const auto v = p.tick ({ in, in }).left;
        crossings += (v > 0.0f) != (last > 0.0f);
        last = v;
        if (i % 2400 == 0)
        {
            if (i > 2 * 48000)
                highest = std::max (highest, crossings * 10.0);
            crossings = 0;
        }
    }
    CHECK (highest > 700.0);
    CHECK (highest < 1100.0);
}

TEST_CASE ("Wash: a side goes across and back", "[library][wash]")
{
    Player p { 48000.0, { .size = 0.5, .dense = 0.0, .regen = 0.35, .mix = 1.0 } };
    const auto every = static_cast<std::size_t> (std::lround (Wash::secondsOf (0.5) * 48000.0));
    std::vector<Frame> out;
    for (std::size_t i = 0; i < 3 * every; ++i)
        out.push_back (p.tick (i == 0 ? Frame { 1.0f, 0.0f } : Frame {}));
    const auto most = [&] (std::size_t trip, bool isLeft) {
        auto peak = 0.0f;
        for (auto i = trip * every - 6; i < std::min (out.size(), trip * every + 6); ++i)
            peak = std::max (peak, std::abs (isLeft ? out[i].left : out[i].right));
        return peak;
    };
    CHECK (most (1, true) > 0.9f);
    CHECK (most (1, false) < 0.01f);
    CHECK (most (2, false) > 0.5f);
    CHECK (most (2, true) < 0.01f);
}

TEST_CASE ("Wash: the same seed moves the same, another differs, and bad numbers do no lasting harm", "[library][wash]")
{
    const Wash::Settings s { .size = 0.3, .dense = 0.6, .regen = 0.45, .move = -0.8, .mix = 1.0 };
    Player a { 48000.0, s, 1 }, b { 48000.0, s, 1 }, other { 48000.0, s, 2 };
    auto same = 0.0, differ = 0.0;
    for (int i = 0; i < 96000; ++i)
    {
        const auto in = static_cast<float> (0.2 * std::sin (i * 0.05));
        const auto x = a.tick ({ in, in }).left;
        same = std::max (same, std::abs (static_cast<double> (x - b.tick ({ in, in }).left)));
        differ = std::max (differ, std::abs (static_cast<double> (x - other.tick ({ in, in }).left)));
    }
    CHECK (same == 0.0);
    CHECK (differ > 0.01);

    const auto nan = std::bit_cast<double> (0x7ff8000000000000ull), endless = std::bit_cast<double> (0x7ff0000000000000ull);
    a.wash.set ({ .size = nan, .dense = nan, .regen = nan, .tone = endless, .move = nan, .mix = nan });
    a.tick ({ static_cast<float> (nan), static_cast<float> (endless) });
    a.sane = true;
    CHECK (a.plucks (2.0) > 0.001);
    CHECK (a.sane);

    Wash unprepared;
    CHECK (unprepared.tick ({ 0.5f, 0.25f }).left == 0.5f);
}

// Takes minutes: ./Tests "[.wash-hours]"
TEST_CASE ("Wash: an hour at the worst settings", "[.wash-hours]")
{
    for (const auto rate : rates)
        for (const auto tail : tails)
            for (const auto& [size, regen, move] : { std::array { 0.0, 0.5, 1.0 }, std::array { 0.6, 0.5, 0.0 }, std::array { 0.0, 1.0, 1.0 }, std::array { 0.6, 1.0, -1.0 } })
            {
                INFO (rate << " Hz, tail " << tail << ", size " << size << ", regen " << regen << ", move " << move);
                Player p { rate, { .size = size, .dense = 0.8, .regen = regen, .move = move, .mix = 1.0, .tail = tail } };
                p.plucks (3.0);
                p.silence (10.0);
                const auto early = p.silence (10.0);
                p.silence (3600.0);
                CHECK (std::abs (decibels (p.silence (10.0) / early)) < 4.0);
                CHECK (p.most < 4.0f);
                CHECK (p.sane);
            }
}
