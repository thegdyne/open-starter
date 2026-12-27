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
#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <regex>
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
    auto range = 0.0, wide = 0.0;
    for (int i = 0; i < count; ++i)
    {
        const auto x = random.between (2.0, 5.0), y = std::log (random.around (3.0, 0.5) / 3.0);
        REQUIRE ((x >= 2.0 && x < 5.0));
        range += (x - 3.5) * (x - 3.5);
        wide += y * y;
    }
    CHECK (std::abs (range / count - 0.75) < 0.01);
    CHECK (std::abs (std::sqrt (wide / count) - 0.5) < 0.005);
    CHECK (random.wait (-1.0) <= 0.0);
    CHECK (random.pick (1) == 0);
    CHECK (random.pick (0) == 0);
}

TEST_CASE ("Random: nothing in the library makes random numbers its own way", "[random]")
{
    // These did before Random.h, and their sounds were settled with it. Don't add to the list: use Random.
    // Hooks.h is MelodyMKR's melody maker: other dice would give every saved seed another tune.
    const std::set<std::string> settled { "Breakup.h", "Capacitors.h", "Crush.h", "DualFilter.h", "Filter.h", "Flanger.h", "Lfo.h", "Seed.h",
        "Sloths.h", "Spaces.h", "SpectralNodes.h", "TapeEcho.h", "Window.h", "Hooks.h", "Breath.h", "Reed.h", "Movement.h", "Noise.h" };
    // The usual ways: the C++ library's and JUCE's, Chance, a multiply and an add of big whole numbers, and shifts mixed with xor.
    const std::regex comment { "//[^\n]*" }, own { "\\b(rand|srand|drand48|arc4random|random_device|mt19937(_64)?|minstd_rand0?|default_random_engine|"
                                                  "uniform_\\w+_distribution|normal_distribution|juce::Random|Chance)\\b|<random>|"
                                                  "\\*\\s*(0x[0-9a-fA-F]{4,}|[0-9]{5,})[uUlL]*\\s*\\+\\s*[0-9a-fA-Fx]{1,}|"
                                                  "\\^=?\\s*\\(?\\s*\\w+\\s*(<<|>>)\\s*[0-9]+" };
    for (const auto* line : { "x = x * 1103515245u + 12345u;", "seed ^= seed << 5;", "auto y = x ^ (x >> 7);", "return rand();", "std::mt19937 g;", "Chance luck { 1 };" })
        CHECK (std::regex_search (line, own));
    const auto folder = std::filesystem::path (__FILE__).parent_path().parent_path() / "source/library/rumination-lab/sound";
    REQUIRE (std::filesystem::exists (folder / "Random.h"));
    for (const auto& file : std::filesystem::directory_iterator (folder))
    {
        const auto name = file.path().filename().string();
        if (! file.is_regular_file() || settled.contains (name) || name == "Random.h")
            continue;
        std::ifstream in (file.path());
        const std::string all { std::istreambuf_iterator<char> (in), {} };
        const auto text = std::regex_replace (all, comment, "");
        std::smatch found;
        const auto has = std::regex_search (text, found, own);
        INFO (name << " has \"" << (has ? found.str() : "") << "\". Use Random.h");
        CHECK (! has);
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
    for (const auto clock : { 0.0, 0.5, 1.0 })
        for (const auto broken : { 0.25, 0.5, 0.75, 1.0 })
        {
            CAPTURE (clock, broken);
            CHECK (std::abs (level (play<Chip> ({ clock, broken }, 40.0)) + 22.0) < 3.0);
        }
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

TEST_CASE ("Crackle: the same pops at the same moments at any rate", "[noise]")
{
    for (const auto& settings : { Crackle::Settings { 0.3, 0.5 }, Crackle::Settings { 0.6, 0.5 }, Crackle::Settings { 0.9, 0.8 }, Crackle::Settings { 1.0, 1.0 } })
    {
        const auto count = [&settings] (double rate) {
            Crackle crackle;
            crackle.set (settings);
            crackle.prepare (rate, Random { 9u });
            // Where it is loudest in each fiftieth of a second.
            std::vector<double> peaks;
            for (int i = 0; i < 3000; ++i)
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

TEST_CASE ("Crackle: a thick bed with thumps stays together at any rate", "[noise]")
{
    // How loud each fiftieth of a second is, about its average, in the last 20 seconds of 40. One draw out of step and they part.
    const auto shape = [] (double rate, std::uint32_t seed) {
        const auto sound = play<Crackle> ({ 1.0, 0.7 }, 40.0, rate, seed);
        const auto length = static_cast<std::size_t> (rate / 50.0);
        std::vector<double> out;
        auto sum = 0.0;
        for (auto at = sound.size() / 2; at + length <= sound.size(); at += length)
        {
            auto peak = 0.0;
            for (std::size_t i = at; i < at + length; ++i)
                peak = std::max (peak, std::abs (sound[i]));
            out.push_back (peak);
            sum += peak;
        }
        for (auto& x : out)
            x -= sum / static_cast<double> (out.size());
        return out;
    };
    for (std::uint32_t seed = 1; seed <= 6; ++seed)
        CHECK (alike (shape (48000.0, seed), shape (44100.0, seed)) > 0.8);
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

namespace
{
// moves(), read once every tickSamples, as an instrument would.
template <NoiseSource Source>
std::vector<double> watch (typename Source::Settings settings, double seconds, std::uint32_t seed = 1, double rate = 48000.0)
{
    Source source;
    source.set (settings);
    source.prepare (rate, Random { seed });
    std::vector<double> out;
    for (int i = 0; i < static_cast<int> (seconds * rate); ++i)
    {
        source.tick();
        if (i % tickSamples == 0)
            out.push_back (source.moves());
    }
    return out;
}

double spread (const std::vector<double>& x)
{
    auto sum = 0.0, square = 0.0;
    for (const auto v : x)
    {
        sum += v;
        square += v * v;
    }
    const auto n = static_cast<double> (x.size());
    return std::sqrt (std::max (0.0, square / n - sum / n * sum / n));
}

// What a sound has about hz in each stretch of it, in dB.
std::vector<double> through (const std::vector<double>& sound, double hz, double seconds)
{
    std::vector<double> out;
    const auto length = static_cast<std::ptrdiff_t> (seconds * 48000.0);
    for (auto from = sound.begin(); sound.end() - from >= length; from += length)
        out.push_back (inOctave (std::vector<double> (from, from + length), hz, 48000.0));
    return out;
}

// When each stall of a chip begins, in tenths of a second.
std::vector<int> stallsOf (Chip::Settings settings, double seconds, std::uint32_t seed, double rate = 48000.0)
{
    Chip chip;
    chip.set (settings);
    chip.prepare (rate, Random { seed });
    std::vector<int> out;
    auto was = false;
    for (int i = 0; i < static_cast<int> (seconds * rate); ++i)
    {
        chip.tick();
        const auto still = chip.pace() < 1.0e-12;
        if (still && ! was)
            out.push_back (static_cast<int> (std::lround (10.0 * i / rate)));
        was = still;
    }
    return out;
}
}

TEST_CASE ("Noise: prepared again, it is as if for the first time", "[noise]")
{
    const auto holds = []<NoiseSource Source> (typename Source::Settings settings) {
        for (std::uint32_t seed = 1; seed <= 6; ++seed)
        {
            Source fresh, used;
            used.set (settings);
            used.prepare (44100.0, Random { seed + 50u });
            for (int i = 0; i < 44100 * 2; ++i)
                used.tick();
            auto same = true;
            for (auto* source : { &fresh, &used })
            {
                source->set (settings);
                source->prepare (48000.0, Random { seed });
            }
            for (int i = 0; i < 48000; ++i)
                same = same && std::abs (fresh.tick() - used.tick()) < 1.0e-9f && std::abs (fresh.moves() - used.moves()) < 1.0e-12;
            CHECK (same);
        }
    };
    holds.template operator()<Hiss> ({ 0.5, 1.0 });
    holds.template operator()<Velvet> ({ 0.3, 0.5 });
    holds.template operator()<Crackle> ({ 0.8, 1.0 });
    holds.template operator()<Hum> ({ 50.0, 0.6 });
    holds.template operator()<Chip> ({ 0.7, 1.0 });
}

TEST_CASE ("Noise: a bad number from outside is left out", "[noise]")
{
    const auto holds = []<NoiseSource Source> (typename Source::Settings good) {
        // By their bits, as fast maths may not see them any other way.
        const auto never = std::bit_cast<double> (std::uint64_t { 0x7ff8000000000000 }), endless = std::bit_cast<double> (std::uint64_t { 0x7ff0000000000000 });
        for (const auto bad : { never, endless })
        {
            Source source, clean;
            for (auto* s : { &source, &clean })
            {
                s->set (good);
                s->prepare (48000.0, Random { 3u });
            }
            source.set ({ bad, bad });
            auto same = true;
            for (int i = 0; i < 24000; ++i)
                same = same && std::abs (source.tick() - clean.tick()) < 1.0e-9f;
            CHECK (same);
        }
    };
    holds.template operator()<Hiss> ({ 0.5, 0.5 });
    holds.template operator()<Velvet> ({ 0.5, 0.5 });
    holds.template operator()<Crackle> ({ 0.8, 0.5 });
    holds.template operator()<Hum> ({ 50.0, 0.5 });
    holds.template operator()<Chip> ({ 0.5, 0.5 });
}

TEST_CASE ("Noise: turned up from hardly any, it is heard at once", "[noise]")
{
    const auto quiet = []<NoiseSource Source> (std::uint32_t seed) {
        Source source;
        source.set ({ 0.0, 0.3 });
        source.prepare (48000.0, Random { seed });
        for (int i = 0; i < 4800; ++i)
            source.tick();
        source.set ({ 1.0, 0.3 });
        auto sum = 0.0;
        for (int i = 0; i < 9600; ++i)
        {
            const auto x = static_cast<double> (source.tick());
            sum += i > 4800 ? x * x : 0.0;
        }
        return std::sqrt (sum / 4800.0) < 0.004;
    };
    for (std::uint32_t seed = 1; seed <= 30; ++seed)
    {
        CHECK (! quiet.template operator()<Crackle> (seed));
        CHECK (! quiet.template operator()<Velvet> (seed));
    }
}

TEST_CASE ("Noise: every source moves things, and some only when it should", "[noise]")
{
    CHECK (spread (watch<Hiss> ({ 0.5, 0.5 }, 20.0)) > 0.2);
    CHECK (spread (watch<Hiss> ({ 0.5, 0.0 }, 5.0)) < 1.0e-9);
    CHECK (spread (watch<Hum> ({}, 20.0)) > 0.15);
    CHECK (spread (watch<Chip> ({ 0.7, 0.8 }, 20.0)) > 0.2);
    CHECK (spread (watch<Velvet> ({ 0.1, 0.0 }, 20.0)) > 0.1);
    CHECK (spread (watch<Velvet> ({ 0.8, 0.0 }, 5.0)) < 0.05);   // so many would only buzz
    for (const auto density : { 0.2, 0.45, 1.0 })
    {
        const auto moved = watch<Crackle> ({ density, 0.4 }, 20.0);
        CHECK (spread (moved) > 0.04);
        CHECK (std::count_if (moved.begin(), moved.end(), [] (double x) { return x > 0.5; }) < static_cast<std::ptrdiff_t> (moved.size() / 5));
    }
}

TEST_CASE ("Wander: Speed is how fast, Shake is flicker", "[noise]")
{
    const auto steps = [] (Wander::Settings settings, int apart) {
        Wander wander;
        wander.set (settings);
        wander.start (Random { 8u });
        std::vector<double> path;
        for (int i = 0; i < 100000; ++i)
        {
            wander.advance (0.004);
            path.push_back (wander.now());
        }
        auto sum = 0.0;
        for (std::size_t i = static_cast<std::size_t> (apart); i < path.size(); ++i)
            sum += std::abs (path[i] - path[i - static_cast<std::size_t> (apart)]);
        return sum / 100000.0;
    };
    CHECK (steps ({ 0.4, 0.0 }, 50) > 1.6 * steps ({ 0.0, 0.0 }, 50));
    CHECK (steps ({ 0.9, 0.0 }, 50) > 1.6 * steps ({ 0.4, 0.0 }, 50));
    CHECK (steps ({ 0.2, 1.0 }, 5) > 3.0 * steps ({ 0.2, 0.0 }, 5));
}

TEST_CASE ("Hiss: Unevenness swells, then jumps, and never all at once", "[noise]")
{
    const auto sways = [] (double uneven) { return spread (through (play<Hiss> ({ Hiss::white, uneven }, 40.0), 4000.0, 0.25)); };
    CHECK (sways (0.0) < 0.6);
    CHECK (sways (0.5) > 2.5);
    CHECK (inOctave (play<Hiss> ({ Hiss::white, 1.0 }, 40.0), 60.0, 48000.0) > inOctave (play<Hiss> ({ Hiss::white, 0.5 }, 40.0), 60.0, 48000.0) + 12.0);
    // The first jump comes when it comes.
    std::set<int> firsts;
    for (std::uint32_t seed = 1; seed <= 12; ++seed)
    {
        const auto moved = watch<Hiss> ({ 0.5, 1.0 }, 8.0, seed);
        for (std::size_t i = 1; i < moved.size(); ++i)
            if (std::abs (moved[i] - moved[i - 1]) > 0.3)
            {
                firsts.insert (static_cast<int> (i / 30));
                break;
            }
    }
    CHECK (firsts.size() >= 6);
    // A setting glides there.
    auto atOnce = 0.0, later = 0.0;
    for (std::uint32_t seed = 1; seed <= 20; ++seed)
    {
        Hiss hiss;
        hiss.set ({ 0.5, 0.0 });
        hiss.prepare (48000.0, Random { seed });
        hiss.tick();
        hiss.set ({ 0.5, 0.5 });
        for (int i = 0; i < 9600; ++i)
        {
            hiss.tick();
            atOnce += i == 40 ? std::abs (hiss.moves()) : 0.0;
        }
        later += std::abs (hiss.moves());
    }
    CHECK (atOnce < 0.3 * later);
}

TEST_CASE ("Velvet: a click is anywhere in its slot", "[noise]")
{
    const auto sound = play<Velvet> ({ std::log (10.0) / std::log (6000.0), 0.0 }, 100.0);
    std::vector<double> places;
    for (std::size_t i = 12; i + 40 < sound.size(); ++i)
        if (const auto x = std::abs (sound[i]); x > 0.25 && x >= std::abs (sound[i - 1]) && x > std::abs (sound[i + 1]))
        {
            places.push_back (std::fmod (static_cast<double> (i) - 12.0, 2400.0) / 2400.0);
            i += 6;
        }
    CHECK (std::abs (spread (places) - 0.2887) < 0.015);   // evenly over all of it
}

TEST_CASE ("Crackle: as many pops as it says, in flurries, both ways up", "[noise]")
{
    const auto density = 0.17, seconds = 600.0;
    const auto sound = play<Crackle> ({ density, 0.0 }, seconds);
    auto pops = 0, up = 0, close = 0;
    std::size_t last = 0, heard = 0;
    for (std::size_t i = 0; i < sound.size(); ++i)
        if (std::abs (sound[i]) > 0.0004)
        {
            if (i - heard > 72 || pops == 0)
            {
                ++pops;
                close += i - last < 960 ? 1 : 0;
                last = i;
                auto most = 0.0;
                for (std::size_t k = i; k < std::min (i + 48, sound.size()); ++k)
                    most = std::abs (sound[k]) > std::abs (most) ? sound[k] : most;
                up += most > 0.0 ? 1 : 0;
            }
            heard = i;
        }
    CHECK (std::abs (Crackle::perSecond (0.0) - 0.5) < 1.0e-9);
    CHECK (std::abs (Crackle::perSecond (1.0) - 2000.0) < 1.0e-6);
    CHECK (std::abs (Velvet::perSecond (0.0) - 2.0) < 1.0e-9);
    CHECK (std::abs (Velvet::perSecond (1.0) - 12000.0) < 1.0e-6);
    const auto expected = Crackle::perSecond (density) * seconds;
    CAPTURE (pops, expected, up, close);
    CHECK (std::abs (pops / expected - 1.0) < 0.15);
    CHECK (std::abs (static_cast<double> (up) / pops - 0.5) < 0.08);
    CHECK (static_cast<double> (close) / pops > 0.15);   // by chance alone, 0.04
}

TEST_CASE ("Crackle: Size makes pops longer, then gives the biggest a thump", "[noise]")
{
    const auto dust = play<Crackle> ({ 0.7, 0.0 }, 20.0), middle = play<Crackle> ({ 0.7, 0.5 }, 20.0), scratch = play<Crackle> ({ 0.7, 1.0 }, 20.0);
    const auto dull = [] (const std::vector<double>& x) { return inOctave (x, 250.0, 48000.0) - inOctave (x, 4000.0, 48000.0); };
    CHECK (dull (middle) > dull (dust) + 6.0);
    CHECK (inOctave (scratch, 45.0, 48000.0) - inOctave (scratch, 500.0, 48000.0) > inOctave (middle, 45.0, 48000.0) - inOctave (middle, 500.0, 48000.0) + 8.0);
}

TEST_CASE ("Hum: at 50 or 60 Hz, drifting a little, its edge never still", "[noise]")
{
    for (const auto mains : { 50.0, 60.0 })
    {
        const auto sound = play<Hum> ({ mains, 0.0 }, 240.0);
        std::vector<double> crossed;
        for (std::size_t i = 4800; i < sound.size(); ++i)
            if (sound[i - 1] < 0.0 && sound[i] >= 0.0 && (crossed.empty() || static_cast<double> (i) - crossed.back() > 400.0))
                crossed.push_back (static_cast<double> (i) - sound[i] / (sound[i] - sound[i - 1]));
        std::vector<double> hz;
        const auto turns = static_cast<std::size_t> (mains) * 5;
        for (std::size_t i = turns; i < crossed.size(); i += turns)
            hz.push_back (static_cast<double> (turns) * 48000.0 / (crossed[i] - crossed[i - turns]));
        CHECK (std::abs (static_cast<double> (crossed.size() - 1) * 48000.0 / (crossed.back() - crossed.front()) - mains) < 0.12);
        CHECK (spread (hz) > 0.01);
        CHECK (spread (hz) < 0.12);
    }
    CHECK (spread (through (play<Hum> ({ 50.0, 0.5 }, 60.0), 2000.0, 0.5)) > 1.5);
}

TEST_CASE ("Chip: clunks come round, then it lurches, then it stalls, whatever its clock", "[noise]")
{
    // A few bad places and nothing else: the same moments, one trip of 2 seconds apart.
    const auto moved = watch<Chip> ({ 1.0, 0.18 }, 8.0);
    std::vector<double> clunks;
    for (std::size_t i = 1; i < moved.size(); ++i)
        if (std::abs (moved[i] - moved[i - 1]) > 1.0e-6)
            clunks.push_back (static_cast<double> (i) * tickSamples / 48000.0);
    REQUIRE (clunks.size() >= 8);
    for (const auto at : clunks)
        if (at < 5.5)
            CHECK (std::any_of (clunks.begin(), clunks.end(), [at] (double other) { return std::abs (other - at - 2.0) < 0.03; }));

    const auto paces = [] (double broken) {
        Chip chip;
        chip.set ({ 0.5, broken });
        chip.prepare (48000.0, Random { 2u });
        auto slowest = 9.0, fastest = 0.0;
        for (int i = 0; i < 48000 * 30; ++i)
        {
            chip.tick();
            slowest = std::min (slowest, chip.pace());
            fastest = std::max (fastest, chip.pace());
        }
        return std::array { slowest, fastest };
    };
    CHECK (paces (0.15)[0] > 0.98);
    CHECK (paces (0.15)[1] < 1.02);
    CHECK (paces (0.5)[0] < 0.8);
    CHECK (paces (0.5)[0] > 0.1);
    CHECK (paces (0.5)[1] > 1.2);
    CHECK (paces (1.0)[1] < 5.0);

    for (std::uint32_t seed = 1; seed <= 6; ++seed)
    {
        CHECK (stallsOf ({ 0.5, 0.58 }, 20.0, seed).empty());
        const auto stalls = stallsOf ({ 0.5, 1.0 }, 20.0, seed);
        CHECK (stalls.size() >= 3);
        CHECK (stalls == stallsOf ({ 0.9, 1.0 }, 20.0, seed));
        const auto at96 = stallsOf ({ 0.5, 1.0 }, 20.0, seed, 96000.0);
        REQUIRE (at96.size() == stalls.size());
        for (std::size_t i = 0; i < stalls.size(); ++i)
            CHECK (std::abs (at96[i] - stalls[i]) <= 1);
    }
}

TEST_CASE ("Chip: its faults come in small and grow", "[noise]")
{
    // The furthest a lurch goes, in octaves, and the longest stall, in seconds, over a few seeds.
    const auto worst = [] (double broken) {
        auto furthest = 0.0, longest = 0.0;
        for (std::uint32_t seed = 1; seed <= 4; ++seed)
        {
            Chip chip;
            chip.set ({ 0.5, broken });
            chip.prepare (48000.0, Random { seed });
            auto still = 0;
            for (int i = 0; i < 48000 * 30; ++i)
            {
                chip.tick();
                const auto stopped = chip.pace() < 1.0e-12;
                still = stopped ? still + 1 : 0;
                longest = std::max (longest, still / 48000.0);
                furthest = std::max (furthest, stopped ? 0.0 : std::abs (std::log2 (chip.pace())));
            }
        }
        return std::array { furthest, longest };
    };
    const auto start = worst (0.25), middle = worst (0.6), early = worst (0.65), late = worst (0.8), full = worst (1.0);
    CHECK (start[0] > 0.03);
    CHECK (start[0] < 0.2);
    CHECK (middle[0] > 3.0 * start[0]);
    CHECK (full[0] > 1.5 * middle[0]);
    CHECK (full[0] > 1.8);
    CHECK (early[1] > 0.01);
    CHECK (early[1] < 0.55);
    CHECK (late[1] > 1.5 * early[1]);
    CHECK (full[1] > 1.3 * late[1]);
}

TEST_CASE ("Chip: turning Breakage up doesn't set a fault off at once", "[noise]")
{
    for (std::uint32_t seed = 1; seed <= 20; ++seed)
    {
        Chip chip;
        chip.set ({ 0.5, 0.1 });
        chip.prepare (48000.0, Random { seed });
        for (int i = 0; i < 48000 * 10; ++i)
            chip.tick();
        chip.set ({ 0.5, 1.0 });
        auto stalled = false;
        for (int i = 0; i < 48000 / 3; ++i)
        {
            chip.tick();
            stalled = stalled || chip.pace() < 1.0e-12;
        }
        CHECK (! stalled);
    }
}
