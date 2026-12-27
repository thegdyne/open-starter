// The grain cloud (source/library/rumination-lab/sound/Grains.h). Its engine is Emilie Gillet's own code, so these hold what is
// round it, at every rate, and keep the sound where it is.

#include "../source/library/rumination-lab/sound/Glide.h"
#include "../source/library/rumination-lab/sound/Grains.h"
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
using rumination::Grains;
using rumination::Random;

// A plucked note twice a second, a little different each side.
Frame plucks (double seconds)
{
    const auto beat = std::floor (seconds * 2.0), in = seconds - beat * 0.5, hz = 220.0 * (1.0 + 0.25 * std::fmod (beat, 4.0));
    const auto note = [&] (double tuned) { return static_cast<float> (0.7 * std::sin (2.0 * std::numbers::pi * tuned * in) * std::exp (-5.0 * in)); };
    return { note (hz), note (hz * 1.004) };
}

double decibels (double ratio) { return 20.0 * std::log10 (std::max (1.0e-9, ratio)); }

struct Player
{
    explicit Player (double r, const Grains::Settings& s = {}, std::uint32_t seed = 1) : rate (r)
    {
        grains.set (s);
        grains.prepare (rate, Random (seed));
    }
    // How loud it is (RMS) over so many seconds.
    double run (double seconds, bool fed)
    {
        const auto count = static_cast<int> (seconds * rate);
        auto sum = 0.0;
        for (int i = 0; i < count; ++i, ++at)
        {
            const auto out = grains.tick (fed ? plucks (static_cast<double> (at) / rate) : Frame {});
            sum += 0.5 * (static_cast<double> (out.left) * out.left + static_cast<double> (out.right) * out.right);
            most = std::max ({ most, std::abs (out.left), std::abs (out.right) });
            sane = sane && rumination::isSane (out.left) && rumination::isSane (out.right);
        }
        return std::sqrt (sum / count);
    }
    double rate;
    Grains grains;
    long at = 0;
    float most = 0.0f;
    bool sane = true;
};
}

TEST_CASE ("Grains: the live sound comes through whole and exactly as late as it says, at any rate", "[library][grains]")
{
    for (const auto rate : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
        for (const auto hz : { 100.0, 1000.0, 15000.0 })
        {
            INFO (rate << " Hz, a tone of " << hz);
            Grains grains;
            grains.set ({ .mix = 0.0 });
            grains.prepare (rate);
            const auto late = grains.latencySamples();
            const auto step = 2.0 * std::numbers::pi * hz / rate;
            auto along = 0.0, across = 0.0;
            const auto count = static_cast<int> (rate);
            for (int i = 0; i < count; ++i)
            {
                const auto x = static_cast<float> (0.25 * std::sin (step * i));
                const auto y = static_cast<double> (grains.tick ({ x, x }).left);
                if (i < count / 10)
                    continue;
                along += y * std::sin (step * (i - late));
                across += y * std::cos (step * (i - late));
            }
            const auto level = 2.0 * std::hypot (along, across) / (0.9 * count) / 0.25;
            CHECK (std::abs (decibels (level / 0.75)) < 0.15);   // her live sound is at 0.75 with no grains
            if (hz < 2000.0)
                CHECK (std::abs (std::atan2 (across, along)) / step < 1.0);
        }
}

TEST_CASE ("Grains: freezing holds the recording for good, and letting go empties it", "[library][grains]")
{
    Player player (48000.0, { .mix = 1.0 });
    player.run (5.0, true);
    const auto playing = player.run (2.0, true);
    REQUIRE (playing > 0.01);
    Grains::Settings s { .mix = 1.0, .frozen = true };
    player.grains.set (s);
    player.run (20.0, false);
    CHECK (std::abs (decibels (player.run (10.0, false) / playing)) < 6.0);
    s.frozen = false;
    player.grains.set (s);
    player.run (6.0, false);
    CHECK (player.run (2.0, false) < 1.0e-4);
}

TEST_CASE ("Grains: frozen, the live sound carries on over the grains", "[library][grains]")
{
    Player player (48000.0, { .density = 0.5, .mix = 0.5, .frozen = true });   // no grains, so what is heard is live
    player.run (1.0, true);
    CHECK (player.run (2.0, true) > 0.05);
}

TEST_CASE ("Grains: with Density in the middle there are none, and Feedback keeps them going round", "[library][grains]")
{
    CHECK (Player (48000.0, { .density = 0.5, .mix = 1.0 }).run (6.0, true) < 1.0e-6);
    const auto after = [] (double feedback) {
        Player player (48000.0, { .density = 0.3, .size = 0.85, .feedback = feedback, .mix = 1.0 });
        player.run (6.0, true);
        player.run (8.0, false);
        return player.run (2.0, false);
    };
    CHECK (after (0.0) < 1.0e-4);
    CHECK (after (0.9) > 0.005);
}

TEST_CASE ("Grains: as loud at any rate, and as many of them", "[library][grains]")
{
    const auto measure = [] (double rate) {
        Player player (rate, { .density = 0.25, .time = 0.3, .size = 0.7, .mix = 1.0 });
        player.run (5.0, true);
        return player.run (8.0, true);
    };
    const auto usual = measure (48000.0);
    for (const auto rate : { 44100.0, 88200.0, 96000.0, 192000.0 })
    {
        INFO (rate);
        CHECK (std::abs (decibels (measure (rate) / usual)) < 0.3);
    }
}

TEST_CASE ("Grains: the sound stays where it is", "[library][grains]")
{
    // How loud her own code is, untouched, for the same plucks. Steady grains with nothing random, so chance has no say.
    struct Take { Grains::Settings settings; double decibels; };
    const std::array takes {
        Take { { .density = 0.05, .time = 0.1, .size = 0.6, .mix = 1.0 }, -10.977 },
        Take { { .density = 0.3, .time = 0.5, .size = 0.8, .shape = 0.0, .pitch = 0.9, .mix = 1.0 }, -10.649 },
        Take { { .density = 0.2, .time = 0.3, .size = 0.15, .shape = 1.0, .pitch = 0.2, .mix = 1.0 }, -16.207 },
        Take { { .density = 0.25, .time = 0.2, .size = 0.75, .feedback = 0.6, .mix = 0.6, .reverb = 0.7 }, -12.047 },
    };
    for (std::size_t k = 0; k < takes.size(); ++k)
    {
        Player player (48000.0, takes[k].settings);
        player.run (5.0, true);
        const auto now = decibels (player.run (6.0, true));
        INFO ("take " << k << " is " << now);
        CHECK (std::abs (now - takes[k].decibels) < 0.1);
    }
}

TEST_CASE ("Grains: each copy keeps its own chances, whatever another does", "[library][grains]")
{
    const Grains::Settings s { .density = 0.9, .timeRandom = 1.0, .pitchRandom = 0.5, .mix = 1.0 };
    const auto take = [&] (std::uint32_t seed, bool company) {
        Player player (48000.0, s, seed);
        Grains other;
        other.set (s);
        other.prepare (48000.0, Random (99));
        std::vector<float> all;
        for (int i = 0; i < 96000; ++i)
        {
            const auto in = plucks (i / 48000.0);
            all.push_back (player.grains.tick (in).left);
            if (company)
                other.tick (in);
        }
        return all;
    };
    const auto alone = take (1, false);
    CHECK (alone == take (1, true));
    CHECK (alone != take (2, false));
}

TEST_CASE ("Grains: nothing upsets it, and it never passes full level", "[library][grains]")
{
    Random dice (5);
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
    {
        Player player (rate);
        for (int go = 0; go < 60; ++go)
        {
            const auto small = [&] { return dice.swing() * 1.2; };
            player.grains.set ({ .density = dice.between (-0.1, 1.1), .time = dice.next(), .size = dice.between (-0.1, 1.1), .shape = dice.next(), .pitch = dice.next(),
                .timeRandom = small(), .sizeRandom = small(), .shapeRandom = small(), .pitchRandom = small(),
                .feedback = dice.between (0.0, 1.2), .mix = dice.next(), .reverb = dice.next(), .frozen = dice.chance (0.3) });
            player.grains.tick ({ std::bit_cast<float> (0x7fc00000u), std::bit_cast<float> (0x7f800000u) });
            for (int i = 0; i < 4000; ++i)
                player.grains.tick ({ static_cast<float> (dice.swing() * 3.0), static_cast<float> (dice.swing() * 3.0) });
            player.run (0.5, true);
            player.grains.look();
        }
        CHECK (player.sane);
        CHECK (player.most <= (rate == 48000.0 ? 1.0f : 1.3f));   // turned to another rate, the space between samples can show
    }
}

TEST_CASE ("Grains: the picture is of what was recorded, where it was", "[library][grains]")
{
    Player player (48000.0, { .density = 0.3, .time = 0.5, .size = 0.6, .mix = 1.0 });
    player.run (1.0, false);
    for (int i = 0; i < 4800; ++i)
        player.grains.tick ({ 0.8f, 0.8f });   // a tenth of a second of sound, then a second of nothing
    auto count = 0;
    for (int i = 0; i < 30; ++i)
    {
        player.run (1.0 / 30.0, false);
        for (const auto& g : player.grains.look().grains)
            if (g.loudness > 0.05f)
            {
                ++count;
                CHECK (std::abs (g.at - 0.5f) < 0.02f);
                CHECK (std::abs (g.speed - 1.0f) < 0.01f);
            }
    }
    CHECK (count > 0);
    const auto& view = player.grains.look();
    for (std::size_t c = 0; c < Grains::View::columns; ++c)
    {
        auto back = (static_cast<double> (c) + 0.5) / static_cast<double> (Grains::View::columns) - static_cast<double> (view.head);
        back = (back - std::floor (back)) * 4.0;
        INFO (back << " seconds ago");
        if (back > 1.02 && back < 1.08)
            CHECK (view.loudest[c] > 0.5f);
        else if (back < 0.98 || back > 1.12)
            CHECK (view.loudest[c] < 0.01f);
    }
}
