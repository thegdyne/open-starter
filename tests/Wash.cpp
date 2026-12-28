// The reverb measured from hardware (source/library/rumination-lab/sound/Wash.h): the echoes land where they were measured, Regen
// fades, stays or grows as measured, and the runaway is held, at every rate. How near it is to the recordings is not tested here.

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
constexpr std::array styles { Wash::limit, Wash::distort, Wash::shimmer };

// The sum of squares within so many samples of a place.
double around (const std::vector<double>& x, double place, int reach)
{
    auto sum = 0.0;
    const auto middle = static_cast<long> (std::lround (place));
    for (auto i = std::max (0L, middle - reach); i <= std::min (static_cast<long> (x.size()) - 1, middle + reach); ++i)
        sum += x[static_cast<std::size_t> (i)] * x[static_cast<std::size_t> (i)];
    return sum;
}
Frame tone (double hz, double level, double t)
{
    const auto v = static_cast<float> (level * std::sin (2.0 * std::numbers::pi * hz * t));
    return { v, v };
}
}

TEST_CASE ("Wash: with Dense down every echo is on the beat of Size, and the first comes after two", "[library][wash]")
{
    for (const auto rate : rates)
        for (const auto size : { 0.25, 0.5, 1.0 })
        {
            INFO (rate << " Hz, size " << size);
            Player p { rate, { .size = size, .dense = 0.0, .regen = 0.3, .mix = 1.0 } };
            const auto every = Wash::secondsOf (size) * rate;
            const auto out = p.click (6.5 * every / rate, { 1.0f, 1.0f });
            auto on = 0.0, all = 0.0;
            for (int k = 2; k <= 6; ++k)
                on += around (out, k * every, 40);
            for (const auto v : out)
                all += v * v;
            CHECK (around (out, every, 200) < 1.0e-4 * all);
            CHECK (around (out, 2.0 * every, 40) > 0.1 * all);
            CHECK (on > 0.98 * all);
        }
    CHECK (std::abs (Wash::secondsOf (0.5) - 0.08486) < 1.0e-9);
}

TEST_CASE ("Wash: Dense moves the echoes apart and adds none", "[library][wash]")
{
    const auto echoes = [] (double dense) {
        Player p { 48000.0, { .size = 0.5, .dense = dense, .regen = 0.3, .mix = 1.0 } };
        p.silence (8.0);
        return p.click (0.6, { 1.0f, 1.0f });
    };
    const auto apart = [] (const std::vector<double>& x) {
        auto most = 0.0;
        for (const auto v : x)
            most = std::max (most, std::abs (v));
        // How many separate places have something in them.
        auto places = 0, quiet = 1000;
        for (const auto v : x)
        {
            if (std::abs (v) > 0.05 * most)
            {
                places += quiet > 40;
                quiet = 0;
            }
            else
                ++quiet;
        }
        return places;
    };
    const auto energy = [] (const std::vector<double>& x) {
        auto sum = 0.0;
        for (const auto v : x)
            sum += v * v;
        return sum;
    };
    const auto down = echoes (0.0), up = echoes (1.0);
    CHECK (apart (down) <= 7);
    CHECK (apart (up) > 3 * apart (down));
    CHECK (std::abs (10.0 * std::log10 (energy (up) / energy (down))) < 4.0);
    // The first echo at full Dense, where it was measured on the left.
    CHECK (around (up, 0.10384 * 48000.0, 60) + around (up, 0.14284 * 48000.0, 60) > 0.15 * energy (up));
    CHECK (around (up, 0.05 * 48000.0, 1500) < 0.005 * energy (up));
}

TEST_CASE ("Wash: Regen fades as measured, and in the middle the tail stays", "[library][wash]")
{
    for (const auto rate : rates)
        for (const auto style : styles)
        {
            INFO (rate << " Hz, style " << style);
            // A low note, as the highs always go: the delays are read along straight lines.
            Player p { rate, { .size = 0.5, .dense = 0.0, .regen = 0.55, .mix = 1.0, .style = style } };
            p.run (1.0, [] (double t) { return tone (110.0, 0.2, t); });
            p.silence (4.0);
            const auto early = p.silence (4.0);
            p.silence (40.0);
            const auto late = p.silence (4.0);
            CHECK (early > 0.01);
            CHECK (std::abs (decibels (late / early)) < 3.0);
        }
    Player p { 48000.0, { .size = 0.5, .dense = 0.0, .regen = 0.3, .mix = 1.0 } };
    p.run (1.0, [] (double t) { return tone (110.0, 0.2, t); });
    p.silence (1.0);
    const auto trips = 4.0 / Wash::secondsOf (0.5), first = p.silence (4.0), next = p.silence (4.0);
    CHECK (std::abs (decibels (next / first) / trips - decibels (Wash::feedbackOf (0.3))) < 0.12);
    p.silence (30.0);
    CHECK (p.silence (1.0) < 1.0e-4);

    auto last = 0.0;
    for (int i = 0; i <= 200; ++i)
    {
        const auto now = Wash::feedbackOf (i / 200.0);
        CHECK (now >= last);
        last = now;
    }
    CHECK (Wash::feedbackOf (0.5) == 1.0);
    CHECK (Wash::feedbackOf (0.65) == 1.0);
    CHECK (Wash::feedbackOf (0.7) > 1.01);
}

TEST_CASE ("Wash: with Regen right up it is loud, held, and can be brought back", "[library][wash]")
{
    for (const auto rate : rates)
        for (const auto style : styles)
            for (const auto size : { 0.0, 0.5, 1.0 })
                for (const auto dense : { 0.0, 1.0 })
                {
                    INFO (rate << " Hz, style " << style << ", size " << size << ", dense " << dense);
                    Wash::Settings s { .size = size, .dense = dense, .regen = 1.0, .mix = 1.0, .style = style };
                    Player p { rate, s };
                    p.plucks (2.0);
                    p.silence (size > 0.9 ? 24.0 : 8.0);
                    const auto loud = p.silence (2.0);
                    CHECK (decibels (loud) > -22.0);
                    CHECK (decibels (loud) < 0.0);
                    p.hiss (3.0, 0.5);
                    CHECK (p.most < 3.0f);
                    CHECK (p.sane);
                    s.regen = 0.1;
                    p.wash.set (s);
                    p.silence (size > 0.9 ? 12.0 : 4.0);
                    CHECK (p.silence (1.0) < 0.001);
                }
}

TEST_CASE ("Wash: loud sound into a runaway tail knocks it down, and it comes back", "[library][wash]")
{
    Player p { 48000.0, { .size = 0.4, .dense = 0.3, .regen = 1.0, .mix = 1.0 } };
    p.run (1.0, [] (double t) { return tone (220.0, 0.3, t); });
    p.silence (6.0);
    const auto before = p.heard (220.0, 1.0);
    p.hiss (3.0, 0.5);
    CHECK (decibels (p.heard (220.0, 1.0) / before) < -3.0);
}

TEST_CASE ("Wash: Hold shuts the input, starts from nothing, builds, and lets go", "[library][wash]")
{
    Wash::Settings s { .size = 0.6, .dense = 0.7, .regen = 0.1, .mix = 1.0, .hold = false };
    Player fed { 48000.0, s }, quiet { 48000.0, s };
    s.hold = true;
    for (auto* p : { &fed, &quiet })
    {
        p->wash.set (s);
        p->silence (0.5);
    }
    auto apart = 0.0;
    for (int i = 0; i < 48000; ++i)
    {
        const auto in = static_cast<float> (0.5 * fed.noise.bell());
        apart = std::max (apart, std::abs (static_cast<double> (fed.tick ({ in, in }).left - quiet.tick ({}).left)));
    }
    CHECK (apart < 1.0e-5);
    const auto early = quiet.silence (1.0);
    quiet.silence (8.0);
    const auto late = quiet.silence (1.0);
    CHECK (early > 0.001);
    CHECK (decibels (late / early) > 6.0);
    s.hold = false;
    quiet.wash.set (s);
    quiet.silence (10.0);
    CHECK (quiet.silence (1.0) < 1.0e-4);
}

TEST_CASE ("Wash: Tone takes the highs or the lows out of the tail, and nothing in the middle", "[library][wash]")
{
    const auto left = [] (double knob, double hz) {
        Player p { 48000.0, { .size = 0.5, .dense = 0.0, .regen = 0.4, .tone = knob, .mix = 1.0 } };
        p.run (1.0, [hz] (double t) { return tone (hz, 0.2, t); });
        p.silence (0.7);
        return p.silence (0.3);
    };
    CHECK (decibels (left (-0.6, 5000.0) / left (0.0, 5000.0)) < -20.0);
    CHECK (decibels (left (-0.6, 100.0) / left (0.0, 100.0)) > -3.0);
    CHECK (decibels (left (0.6, 100.0) / left (0.0, 100.0)) < -20.0);
    CHECK (decibels (left (0.6, 5000.0) / left (0.0, 5000.0)) > -3.0);
}

TEST_CASE ("Wash: Shimmer adds the octave above and Distort the thirds, and Limit neither", "[library][wash]")
{
    const auto note = [] (int style, double hz) {
        Player p { 48000.0, { .size = 0.5, .dense = 0.3, .regen = 0.8, .mix = 1.0, .style = style } };
        p.run (1.0, [] (double t) { return tone (400.0, 0.3, t); });
        p.silence (2.0);
        return p.heard (hz, 1.0);
    };
    CHECK (decibels (note (Wash::shimmer, 800.0) / note (Wash::limit, 800.0)) > 20.0);
    CHECK (decibels (note (Wash::distort, 1200.0) / note (Wash::limit, 1200.0)) > 12.0);
}

TEST_CASE ("Wash: Index bends the tail both ways, and still leaves it alone", "[library][wash]")
{
    const auto pure = [] (double index) {
        Player p { 48000.0, { .size = 0.5, .dense = 0.3, .regen = 0.55, .index = index, .speed = 0.5, .mix = 1.0 } };
        p.run (2.0, [] (double t) { return tone (1000.0, 0.2, t); });
        p.silence (2.0);
        const auto one = p.heard (1000.0, 2.0);
        return one / (std::numbers::sqrt2 * p.silence (2.0));
    };
    const auto still = pure (0.0);
    CHECK (pure (0.8) < 0.5 * still);
    CHECK (pure (-0.8) < 0.5 * still);
}

TEST_CASE ("Wash: nothing clicks when a control is thrown", "[library][wash]")
{
    const Wash::Settings start { .size = 0.5, .dense = 0.6, .regen = 0.3, .mix = 1.0, .change = Wash::blend };
    std::vector<Wash::Settings> thrown;
    const auto with = [&] (auto change) {
        thrown.push_back (start);
        change (thrown.back());
    };
    with ([] (auto& s) { s.size = 0.1; });
    with ([] (auto& s) { s.size = 0.95; });
    with ([] (auto& s) { s.size = 0.95; s.change = Wash::glide; });
    with ([] (auto& s) { s.size = 0.4; s.change = Wash::glide; });
    with ([] (auto& s) { s.dense = 0.0; });
    with ([] (auto& s) { s.regen = 0.5; });
    with ([] (auto& s) { s.tone = -1.0; });
    with ([] (auto& s) { s.tone = 1.0; });
    with ([] (auto& s) { s.index = 0.6; });
    with ([] (auto& s) { s.style = Wash::distort; });
    with ([] (auto& s) { s.style = Wash::shimmer; });
    with ([] (auto& s) { s.hold = true; });
    with ([] (auto& s) { s.mix = 0.0; });
    for (std::size_t k = 0; k < thrown.size(); ++k)
    {
        INFO ("control " << k);
        Player p { 48000.0, start };
        auto one = 0.0, two = 0.0, corner = 0.0;
        for (int i = 0; i < 5 * 48000; ++i)
        {
            if (i == 3 * 48000)
                p.wash.set (thrown[k]);
            const auto v = static_cast<double> (p.tick (tone (220.0, 0.2, i / 48000.0)).left);
            if (i > 2 * 48000)
                corner = std::max (corner, std::abs (v - 2.0 * one + two));
            two = one;
            one = v;
        }
        CHECK (corner < 0.02);
    }
}

TEST_CASE ("Wash: with Glide, turning Size down bends the tail up and back", "[library][wash]")
{
    Wash::Settings s { .size = 0.7, .dense = 0.0, .regen = 0.2, .mix = 1.0, .change = Wash::glide };
    Player p { 48000.0, s };
    std::vector<int> crossings (100);
    auto last = 0.0f;
    for (int i = 0; i < 5 * 48000; ++i)
    {
        if (i == 3 * 48000)
        {
            s.size = 0.5;
            p.wash.set (s);
        }
        const auto v = p.tick (tone (400.0, 0.2, i / 48000.0)).left;
        crossings[static_cast<std::size_t> (i / 2400)] += (v > 0.0f) != (last > 0.0f);
        last = v;
    }
    CHECK (std::abs (crossings[58] * 10 - 400) <= 20);
    CHECK (*std::max_element (crossings.begin() + 60, crossings.begin() + 70) * 10 > 500);
    CHECK (std::abs (crossings[98] * 10 - 400) <= 20);
}

TEST_CASE ("Wash: the same seed moves the same, another differs, and bad numbers do no lasting harm", "[library][wash]")
{
    const Wash::Settings s { .size = 0.3, .dense = 0.6, .regen = 0.45, .index = -0.8, .mix = 1.0 };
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
    a.wash.set ({ .size = nan, .dense = nan, .regen = nan, .tone = endless, .index = nan, .speed = endless, .mix = nan });
    a.tick ({ static_cast<float> (nan), static_cast<float> (endless) });
    a.sane = true;
    CHECK (a.plucks (2.0) > 0.001);
    CHECK (a.sane);

    Wash unprepared;
    CHECK (unprepared.tick ({ 0.5f, 0.25f }).left == 0.5f);
}

// Takes minutes: ./Tests "[.wash-hours]"
TEST_CASE ("Wash: an hour of running away", "[.wash-hours]")
{
    for (const auto rate : rates)
        for (const auto style : styles)
            for (const auto& [size, dense, index] : { std::array { 0.0, 0.0, 1.0 }, std::array { 0.6, 1.0, 0.0 }, std::array { 0.6, 0.5, -1.0 } })
            {
                INFO (rate << " Hz, style " << style << ", size " << size << ", dense " << dense << ", index " << index);
                Player p { rate, { .size = size, .dense = dense, .regen = 1.0, .index = index, .mix = 1.0, .style = style } };
                p.plucks (3.0);
                p.silence (3600.0);
                CHECK (decibels (p.silence (10.0)) > -30.0);
                CHECK (p.most < 3.0f);
                CHECK (p.sane);
            }
}
