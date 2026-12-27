// Random.h, Clicks.h, Wander.h and the noise sources built on them (source/library/rumination-lab/sound).

#include "../source/library/rumination-lab/sound/Chip.h"
#include "../source/library/rumination-lab/sound/Crackle.h"
#include "../source/library/rumination-lab/sound/Hiss.h"
#include "../source/library/rumination-lab/sound/Hum.h"
#include "../source/library/rumination-lab/sound/NoiseSource.h"
#include "../source/library/rumination-lab/sound/Seed.h"
#include "../source/library/rumination-lab/sound/Velvet.h"
#include "../source/library/rumination-lab/sound/Wander.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

using namespace rumination;

static_assert (NoiseSource<Hiss> && NoiseSource<Velvet> && NoiseSource<Crackle> && NoiseSource<Hum> && NoiseSource<Chip>);

namespace
{
template <NoiseSource Source>
std::vector<double> play (typename Source::Settings settings, double seconds, double rate = 48000.0, std::uint32_t seed = 1)
{
    Source source;
    source.set (settings);
    source.prepare (rate, Random { seed });
    std::vector<double> out (static_cast<std::size_t> (seconds * rate));
    for (auto& x : out)
        x = static_cast<double> (source.tick());
    return out;
}

double alike (const std::vector<double>& a, const std::vector<double>& b)
{
    auto ab = 0.0, aa = 0.0, bb = 0.0;
    for (std::size_t i = 0; i < std::min (a.size(), b.size()); ++i)
    {
        ab += a[i] * b[i];
        aa += a[i] * a[i];
        bb += b[i] * b[i];
    }
    return ab / std::sqrt (aa * bb);
}

// Loudness as ITU-R BS.1770 weighs it, in LUFS. Its two filters from their analogue shapes, so it is right at any rate.
double loudness (const std::vector<double>& sound, double rate)
{
    struct Two
    {
        double b0, b1, b2, a1, a2, z1 = 0.0, z2 = 0.0;
        double tick (double x)
        {
            const auto y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    const auto pi = 3.141592653589793;
    const auto k = std::tan (pi * 1681.974450955533 / rate), q = 0.7071752369554196, high = std::pow (10.0, 3.999843853973347 / 20.0);
    const auto band = std::pow (high, 0.4996667741545416), n = 1.0 + k / q + k * k;
    Two shelf { (high + band * k / q + k * k) / n, 2.0 * (k * k - high) / n, (high - band * k / q + k * k) / n, 2.0 * (k * k - 1.0) / n, (1.0 - k / q + k * k) / n };
    const auto l = std::tan (pi * 38.13547087602444 / rate), p = 0.5003270373238773, m = 1.0 + l / p + l * l;
    Two pass { 1.0, -2.0, 1.0, 2.0 * (l * l - 1.0) / m, (1.0 - l / p + l * l) / m };
    auto sum = 0.0;
    std::size_t counted = 0;
    const auto skip = static_cast<std::size_t> (0.2 * rate);
    for (std::size_t i = 0; i < sound.size(); ++i)
        if (const auto y = pass.tick (shelf.tick (sound[i])); i >= skip)
        {
            sum += y * y;
            ++counted;
        }
    return -0.691 + 10.0 * std::log10 (sum / static_cast<double> (counted) + 1.0e-12);
}

// How much there is in an octave about hz, in dB for each Hz.
double inOctave (const std::vector<double>& sound, double hz, double rate)
{
    const auto w = 6.283185307179586 * hz / rate, al = std::sin (w) * 0.3535;
    const auto b = al / (1.0 + al), a1 = -2.0 * std::cos (w) / (1.0 + al), a2 = (1.0 - al) / (1.0 + al);
    auto x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0, sum = 0.0;
    for (const auto x : sound)
    {
        const auto y = b * (x - x2) - a1 * y1 - a2 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        sum += y * y;
    }
    return 10.0 * std::log10 (sum / static_cast<double> (sound.size()) / hz + 1.0e-20);
}
}

TEST_CASE ("Random: these numbers never change", "[random]")
{
    // Everything settled by ear stands on them. JavaScript gives the same.
    Random random { 1225u };
    auto left = random.stream ("hiss").stream ("left"), third = random.stream (std::size_t { 3 });
    for (const auto expected : { 1094492827u, 1409234429u, 36866601u, 454738169u })
        CHECK (random.bits() == expected);
    for (const auto expected : { 4059176156u, 3602672450u, 3940257009u, 524684202u })
        CHECK (left.bits() == expected);
    for (const auto expected : { 2941519796u, 2674474742u, 1045887787u, 2919324254u })
        CHECK (third.bits() == expected);
    random.bell();
    random.restart();
    CHECK (random.bits() == 1094492827u);
}

TEST_CASE ("Random: a stream is its own, whatever else is drawn", "[random]")
{
    Random random { 7u };
    auto before = random.stream ("pops");
    for (int i = 0; i < 1000; ++i)
        random.bits();
    auto after = random.stream ("pops");
    for (int i = 0; i < 100; ++i)
        CHECK (before.bits() == after.bits());

    // Seeds and names next to each other give nothing alike, from the first number on.
    std::set<std::uint32_t> firsts;
    for (std::uint32_t seed = 0; seed < 2000; ++seed)
    {
        firsts.insert (Random { seed }.bits());
        firsts.insert (random.stream (static_cast<std::size_t> (seed)).bits());
        firsts.insert (random.stream ("part " + std::to_string (seed)).bits());
    }
    CHECK (firsts.size() >= 5995);
    auto worst = 0.0;
    for (std::uint32_t seed = 0; seed < 200; ++seed)
    {
        Random a { seed }, b { seed + 1 };
        auto sum = 0.0;
        for (int i = 0; i < 10000; ++i)
            sum += a.swing() * b.swing();
        worst = std::max (worst, std::abs (sum * 3.0 / 10000.0));
    }
    CHECK (worst < 0.045);   // chance alone gives up to about 0.03
}

TEST_CASE ("Random: every shape is the shape it says", "[random]")
{
    Random random { 3u };
    constexpr int count = 400000;
    auto flat = 0.0, bell = 0.0, bellSquare = 0.0, bellFourth = 0.0, wait = 0.0;
    std::array<int, 6> picks {};
    auto yes = 0;
    for (int i = 0; i < count; ++i)
    {
        const auto x = random.next(), b = random.bell();
        REQUIRE ((x >= 0.0 && x < 1.0));
        flat += x;
        bell += b;
        bellSquare += b * b;
        bellFourth += b * b * b * b;
        wait += random.wait (0.25);
        ++picks[random.pick (picks.size())];
        yes += random.chance (0.2) ? 1 : 0;
        REQUIRE (! random.chance (0.0));
        REQUIRE (random.chance (1.0));
    }
    CHECK (std::abs (flat / count - 0.5) < 0.003);
    CHECK (std::abs (bell / count) < 0.01);
    CHECK (std::abs (bellSquare / count - 1.0) < 0.01);
    CHECK (std::abs (bellFourth / count - 3.0) < 0.08);
    CHECK (std::abs (wait / count - 0.25) < 0.003);
    CHECK (std::abs (static_cast<double> (yes) / count - 0.2) < 0.004);
    for (const auto n : picks)
        CHECK (std::abs (n * 6.0 / count - 1.0) < 0.03);
    CHECK (random.pick (1) == 0);
    CHECK (random.pick (0) == 0);
}

TEST_CASE ("Random: nothing in the library makes random numbers its own way", "[random]")
{
    // These did before Random.h, and their sounds were settled with it. Don't add to the list: use Random.
    const std::set<std::string> settled { "Breakup.h", "Capacitors.h", "Crush.h", "DualFilter.h", "Filter.h", "Flanger.h", "Lfo.h", "Seed.h",
        "Sloths.h", "Spaces.h", "SpectralNodes.h", "TapeEcho.h", "Window.h" };
    const auto folder = std::filesystem::path (__FILE__).parent_path().parent_path() / "source/library/rumination-lab/sound";
    REQUIRE (std::filesystem::exists (folder / "Random.h"));
    for (const auto& file : std::filesystem::directory_iterator (folder))
    {
        const auto name = file.path().filename().string();
        if (settled.contains (name) || name == "Random.h" || name == "NoiseSource.h")
            continue;
        std::ifstream in (file.path());
        const std::string text { std::istreambuf_iterator<char> (in), {} };
        for (const auto* own : { "1664525", "1103515245", "mt19937", "minstd", "random_device", "std::rand", "<random>", "<< 13", "juce::Random" })
        {
            INFO (name << " has " << own << ". Use Random.h");
            CHECK (text.find (own) == std::string::npos);
        }
    }
}

TEST_CASE ("Clicks: a click between samples is the same click at any rate", "[noise]")
{
    for (const auto rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (const auto part : { 0.0, 0.3, 0.5, 0.99 })
        {
            Clicks clicks;
            clicks.prepare (rate);
            clicks.add (part, 1.0);
            auto sum = 0.0, middle = 0.0;
            for (int i = 0; i < 200; ++i)
            {
                const auto x = static_cast<double> (clicks.tick());
                sum += x;
                middle += x * i;
            }
            CHECK (std::abs (sum / rate * 34000.0 - 1.0) < 0.02);                                         // as much of it
            CHECK (std::abs (middle / sum - part - std::ceil (Clicks::latencySeconds * rate)) < 0.02);   // where it was put
        }
}

TEST_CASE ("Wander: drifts the same way at any rate, never far, never round again", "[noise]")
{
    Wander a, b, other;
    for (auto* w : { &a, &b, &other })
        w->set ({ 0.7, 0.3 });
    a.start (Random { 5u });
    b.start (Random { 5u });
    other.start (Random { 6u });
    auto worst = 0.0, square = 0.0, most = 0.0, both = 0.0;
    constexpr int ticks = 200000;
    for (int i = 0; i < ticks; ++i)
    {
        a.advance (0.002);
        for (int k = 0; k < 4; ++k)
            b.advance (0.0005);
        other.advance (0.002);
        worst = std::max (worst, std::abs (a.now() - b.now()));
        most = std::max (most, std::abs (a.now()));
        square += a.now() * a.now();
        both += a.now() * other.now();
    }
    CHECK (worst < 0.05);
    CHECK (most <= 1.0);
    CHECK (std::sqrt (square / ticks) > 0.25);
    CHECK (std::sqrt (square / ticks) < 0.55);
    CHECK (std::abs (both / square) < 0.25);
}

TEST_CASE ("Noise: the same seed is the same noise, another is another, and none passes 1", "[noise]")
{
    const auto holds = []<NoiseSource Source> (typename Source::Settings settings) {
        const auto one = play<Source> (settings, 4.0), again = play<Source> (settings, 4.0), other = play<Source> (settings, 4.0, 48000.0, 2u);
        CHECK (one == again);
        CHECK (one != other);
        for (const auto x : one)
            REQUIRE (std::abs (x) <= 1.0);   // false for a NaN too
    };
    for (const auto a : { 0.0, 0.5, 1.0 })
        for (const auto b : { 0.0, 0.5, 1.0 })
        {
            holds.template operator()<Hiss> ({ a, b });
            holds.template operator()<Velvet> ({ a, b });
            holds.template operator()<Crackle> ({ a, b });
            holds.template operator()<Hum> ({ a < 0.7 ? 50.0 : 60.0, b });
            holds.template operator()<Chip> ({ a, b });
        }
    // Left and right.
    CHECK (std::abs (alike (play<Hiss> ({ Hiss::white, 0.0 }, 4.0, 48000.0, 1u), play<Hiss> ({ Hiss::white, 0.0 }, 4.0, 48000.0, 2u))) < 0.02);
    CHECK (std::abs (alike (play<Velvet> ({}, 4.0, 48000.0, 1u), play<Velvet> ({}, 4.0, 48000.0, 2u))) < 0.02);
}

TEST_CASE ("Noise: loudness stays put as the settings move", "[noise]")
{
    const auto level = [] (const std::vector<double>& x) { return loudness (x, 48000.0); };
    for (int k = 0; k <= 16; ++k)
    {
        const auto x = k / 16.0;
        CAPTURE (x);
        CHECK (std::abs (level (play<Hiss> ({ x, 0.0 }, 12.0)) + 22.0) < 1.0);
        CHECK (std::abs (level (play<Velvet> ({ 0.8, x }, 12.0)) + 22.0) < 1.0);
        CHECK (std::abs (level (play<Hum> ({ 50.0, x }, 12.0)) + 22.0) < 1.5);
        CHECK (std::abs (level (play<Chip> ({ x, 0.0 }, 12.0)) + 22.0) < 1.5);
    }
    CHECK (std::abs (level (play<Velvet> ({ 1.0, 0.0 }, 12.0)) + 22.0) < 0.5);
    for (const auto broken : { 0.25, 0.5, 0.75, 1.0 })
        CHECK (std::abs (level (play<Chip> ({ 0.5, broken }, 40.0)) + 22.0) < 3.0);
    for (const auto uneven : { 0.25, 0.5, 0.75, 1.0 })
        CHECK (std::abs (level (play<Hiss> ({ 0.5, uneven }, 60.0)) + 22.0) < 3.0);
    // More pops are louder, up to a ceiling.
    const auto few = level (play<Crackle> ({ 0.4, 0.3 }, 20.0)), many = level (play<Crackle> ({ 0.8, 0.3 }, 20.0)), most = level (play<Crackle> ({ 1.0, 0.3 }, 20.0));
    CHECK (many > few + 6.0);
    CHECK (most > many - 0.5);
    CHECK (most < many + 4.0);
}

TEST_CASE ("Noise: it sounds the same at 44.1, 48 and 96 kHz", "[noise]")
{
    const auto same = []<NoiseSource Source> (typename Source::Settings settings) {
        const auto at48 = play<Source> (settings, 20.0);
        for (const auto rate : { 44100.0, 96000.0 })
        {
            const auto there = play<Source> (settings, 20.0, rate);
            CHECK (std::abs (loudness (there, rate) - loudness (at48, 48000.0)) < 1.0);
            for (const auto hz : { 250.0, 1000.0, 4000.0, 12000.0 })
            {
                CAPTURE (rate, hz);
                CHECK (std::abs (inOctave (there, hz, rate) - inOctave (at48, hz, 48000.0)) < 2.0);
            }
        }
    };
    same.template operator()<Hiss> ({ Hiss::white, 0.0 });
    same.template operator()<Hiss> ({ Hiss::pink, 0.0 });
    same.template operator()<Velvet> ({ 0.8, 0.0 });
    same.template operator()<Crackle> ({ 0.9, 0.4 });
    same.template operator()<Hum> ({ 50.0, 0.8 });
}

TEST_CASE ("Hiss: white is flat, pink falls 3 dB an octave and brown 6", "[noise]")
{
    for (const auto& [colour, falls] : { std::array { Hiss::white, 0.0 }, std::array { Hiss::pink, 3.01 }, std::array { Hiss::brown, 6.02 } })
    {
        const auto sound = play<Hiss> ({ colour, 0.0 }, 20.0);
        for (const auto hz : { 125.0, 500.0, 1000.0 })
        {
            CAPTURE (colour, hz);
            CHECK (std::abs ((inOctave (sound, hz, 48000.0) - inOctave (sound, 4.0 * hz, 48000.0)) / 2.0 - falls) < 0.5);
        }
    }
}

TEST_CASE ("Velvet: one click in every slot, and as many up as down", "[noise]")
{
    // At 20 a second there is room to count them.
    const auto density = std::log (10.0) / std::log (6000.0);
    const auto sound = play<Velvet> ({ density, 0.0 }, 100.0);
    auto count = 0, up = 0;
    std::vector<int> slots (2001);
    for (std::size_t i = 12; i + 40 < sound.size(); ++i)
        if (const auto x = std::abs (sound[i]); x > 0.25 && x >= std::abs (sound[i - 1]) && x > std::abs (sound[i + 1]))
        {
            ++count;
            up += sound[i] > 0.0 ? 1 : 0;
            ++slots[static_cast<std::size_t> (std::max (0.0, (static_cast<double> (i) - 12.0) / 2400.0))];
            i += 6;
        }
    CHECK (std::abs (count - 2000) < 12);
    CHECK (std::abs (up - count / 2) < 110);
    CHECK (std::count (slots.begin(), slots.end() - 1, 1) > 1950);
}

TEST_CASE ("Crackle: the same pops at the same moments at any rate, as many as it says", "[noise]")
{
    for (const auto density : { 0.3, 0.6 })
    {
        const auto count = [density] (double rate) {
            Crackle crackle;
            crackle.set ({ density, 0.5 });
            crackle.prepare (rate, Random { 9u });
            // Where it is loudest in each fiftieth of a second.
            std::vector<double> peaks;
            for (int i = 0; i < 1500; ++i)
            {
                auto peak = 0.0;
                for (int k = 0; k < static_cast<int> (rate / 50.0); ++k)
                    peak = std::max (peak, std::abs (static_cast<double> (crackle.tick())));
                peaks.push_back (peak);
            }
            return peaks;
        };
        CHECK (alike (count (48000.0), count (96000.0)) > 0.97);
        CHECK (alike (count (48000.0), count (44100.0)) > 0.97);
    }
}

TEST_CASE ("Chip: the whine is where the clock puts it, and a stall holds", "[noise]")
{
    CHECK (std::abs (Chip::whineHz (1.0) - 11264.0) < 1.0);
    CHECK (std::abs (Chip::whineHz (0.0) - 375.5) < 1.0);
    const auto sound = play<Chip> ({ 0.4, 0.0 }, 10.0);
    const auto whine = Chip::whineHz (0.4);
    CHECK (inOctave (sound, whine, 48000.0) > inOctave (sound, whine * 4.0, 48000.0) + 6.0);
    CHECK (inOctave (sound, whine, 48000.0) > inOctave (sound, whine * 0.25, 48000.0) + 6.0);

    Chip chip;
    chip.set ({ 0.7, 1.0 });
    chip.prepare (48000.0, Random { 4u });
    auto stalled = 0, moved = 0;
    auto was = 0.0;
    for (int i = 0; i < 48000 * 20; ++i)
    {
        chip.tick();
        const auto now = chip.moves();
        if (chip.pace() < 1.0e-12)
        {
            ++stalled;
            moved += std::abs (was - now) > 1.0e-12 ? 1 : 0;
        }
        was = now;
    }
    CHECK (stalled > 48000);
    CHECK (moved < 60);   // only as each begins
    chip.set ({ 0.7, 0.0 });
    chip.prepare (48000.0, Random { 4u });
    for (int i = 0; i < 48000; ++i)
    {
        chip.tick();
        REQUIRE (std::abs (chip.pace() - 1.0) < 0.01);
    }
}

TEST_CASE ("Noise: what each takes of a processor core", "[noise][load]")
{
    const auto weigh = []<NoiseSource Source> (const char* name, typename Source::Settings settings) {
        const auto began = std::chrono::steady_clock::now();
        const auto sound = play<Source> (settings, 10.0);
        const auto took = std::chrono::duration<double> (std::chrono::steady_clock::now() - began).count();
        std::printf ("%-8s %.2f%% of a core\n", name, 10.0 * took);
        CHECK (sound.size() == 480000);
    };
    weigh.template operator()<Hiss> ("Hiss", { 0.5, 1.0 });
    weigh.template operator()<Velvet> ("Velvet", { 1.0, 0.5 });
    weigh.template operator()<Crackle> ("Crackle", { 1.0, 1.0 });
    weigh.template operator()<Hum> ("Hum", { 50.0, 1.0 });
    weigh.template operator()<Chip> ("Chip", { 1.0, 1.0 });
}
