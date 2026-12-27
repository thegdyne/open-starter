#pragma once

#include "FourTimes.h"
#include "Frame.h"
#include "Glide.h"
#include "Random.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

namespace rumination
{
// What Filter and DualFilter are made of: one filter for one channel, run at 4 times the rate.
//
// Two state variable stages in a row (one, at 12 dB). Each integrator gives way as it is pushed, as the ones in an analogue
// filter do, so a loud sound growls instead of just getting louder. Resonance is what is left of the damping; at the top of
// its travel there is less than none, so it sings by itself, and a limit on the band in the middle keeps the note at a
// steady level. What it remembers is the sound at its own level: Drive only says how soon it gives way, so turning Drive down
// never blows up what is still ringing.
class FilterCore
{
public:
    enum Type { low, band, high, notch, count };

    // Where the knobs are, worked out by FilterKnobs. Both sides of a filter share one.
    struct Place
    {
        double g = 0.01, first = 1.848, second = 0.765, push = 1.0, steep = 1.0;
        double lows = 1.0, bands = 0.0, highs = 0.0, bandLevel = 1.0, through = 0.0;
    };

    double tick (double x, const Place& p) noexcept
    {
        const auto once = stage (a, x, p, p.first, 0.0, p.first);
        const auto out = stage (b, x + (once - x) * p.steep, p, p.second, songLimit, p.bandLevel);
        return out + (x - out) * p.through;
    }

private:
    static constexpr double songLimit = 0.32;

    struct Memory
    {
        double one = 0.0, two = 0.0, edge = 0.0, middle = 0.0;
    };

    // How far an integrator has given way: 1 when it is quiet, less and less as it is pushed.
    static double ease (double u) noexcept { return 1.0 / std::sqrt (1.0 + 0.67 * u * u); }

    static double stage (Memory& m, double x, const Place& p, double damping, double limit, double bandLevel) noexcept
    {
        const auto g1 = p.g * ease (p.push * m.edge), g2 = p.g * ease (p.push * m.middle), k = damping + limit * m.middle * m.middle;
        const auto edge = (x - (k + g2) * m.one - m.two) / (1.0 + g1 * (k + g2));
        const auto middle = m.one + g1 * edge, below = m.two + g2 * middle;
        m.one = 2.0 * middle - m.one;
        m.two = 2.0 * below - m.two;
        m.edge = edge;
        m.middle = middle;
        return p.lows * below + p.bands * bandLevel * middle + p.highs * edge;
    }

    Memory a, b;
};

// The knobs of one FilterCore, gliding. Cutoff moves on every sample, in octaves, so it can be swept as fast as you like.
class FilterKnobs
{
public:
    static constexpr double lowestHz = 20.0, highestHz = 20000.0;

    void prepare (double newRate) noexcept
    {
        rate = newRate;
        step = glideOver (0.012, rate);
        quick = glideOver (0.0015, rate);
        for (auto* g : { &octave, &resonance, &steep, &lows, &bands, &highs })
            g->jump();
        moved = shaken = 0.0;
        place();
    }

    void set (int type, double hz, double newResonance, bool is24) noexcept
    {
        octave.to = std::log2 (std::clamp (hz, lowestHz, highestHz));
        resonance.to = std::clamp (newResonance, 0.0, 1.0);
        steep.to = is24 ? 1.0 : 0.0;
        lows.to = type == FilterCore::low || type == FilterCore::notch ? 1.0 : 0.0;
        bands.to = type == FilterCore::band ? 1.0 : 0.0;
        highs.to = type == FilterCore::high || type == FilterCore::notch ? 1.0 : 0.0;
    }

    // Every sample: `octaves` is how far something else moves the cutoff, `push` how hard the integrators are worked, and `shake`
    // moves the cutoff as `octaves` does but with nothing smoothed, for moving it with a sound.
    const FilterCore::Place& tick (double octaves, double push, double shake = 0.0) noexcept
    {
        for (auto* g : { &octave, &resonance, &steep, &lows, &bands, &highs })
            g->tick (step);
        moved += (octaves - moved) * quick;
        shaken = shake;
        now.push = push;
        place();
        return now;
    }

    double hz() const noexcept { return heardHz; }
    // Whether it sings by itself.
    bool sings() const noexcept { return now.second < 0.0; }
    // A peak is louder, so the rest comes down to meet it.
    double level() const noexcept { return levelNow; }

private:
    void place() noexcept
    {
        heardHz = std::clamp (std::exp2 (octave.now + moved + shaken), 15.0, std::min (21000.0, 0.45 * rate));
        // tan, by its first terms: at 4 times the rate this is never past a third.
        const auto w = std::numbers::pi * heardHz / (4.0 * rate), w2 = w * w;
        now.g = w * (1.0 + w2 * (1.0 / 3.0 + w2 * (2.0 / 15.0 + w2 * 17.0 / 315.0)));

        const auto r = resonance.now, open = 1.0 - r;
        const auto r2 = r * r, r8 = r2 * r2 * r2 * r2;
        const auto left = open * std::sqrt (open) - 0.09 * r8;   // of the damping
        now.first = 1.848;
        now.second = left * (1.414 + (0.765 - 1.414) * steep.now);
        now.steep = steep.now;
        now.lows = lows.now;
        now.bands = bands.now;
        now.highs = highs.now;
        // Fully open is no filter at all: not even its delay in the highs, so Mix leaves the sound alone.
        now.through = std::clamp ((heardHz - 17000.0) / 2500.0, 0.0, 1.0) * now.lows * (1.0 - now.highs)
                      + std::clamp ((24.0 - heardHz) / 3.0, 0.0, 1.0) * now.highs * (1.0 - now.lows);
        const auto damped = std::max (0.03, now.second);
        now.bandLevel = 1.3 * std::pow (damped, 0.3);
        levelNow = 1.0 / (1.0 + 0.17 * (std::sqrt (1.0 / std::max (0.05, damped)) - 0.85) * r);
    }

    double rate = 48000.0, step = 0.002, quick = 0.01, moved = 0.0, shaken = 0.0, heardHz = 1000.0, levelNow = 1.0;
    Glide octave { 10.0, 10.0 }, resonance, steep { 1.0, 1.0 }, lows { 1.0, 1.0 }, bands, highs;
    FilterCore::Place now;
};

// How loud a sound is, from 0 (45 dB down or less) to 1 (loud), for opening a filter with it.
class Follower
{
public:
    void prepare (double rate) noexcept
    {
        up = glideOver (0.004, rate);
        down = glideOver (0.14, rate);
        level = 0.0;
    }
    double tick (Frame in) noexcept
    {
        const auto size = static_cast<double> (std::max (std::abs (in.left), std::abs (in.right)));
        level += (size - level) * (size > level ? up : down);
        // Between a straight line and decibels, without a log: quiet sounds still count.
        return std::min (1.0, std::sqrt (level * 1.6));
    }

private:
    double up = 0.005, down = 0.0001, level = 0.0;
};

// A filter that growls and sings: low-pass, band-pass, high-pass or notch, 12 or 24 dB an octave. Grown from the multimode
// filter in Noise Engine (github.com/thegdyne/noise-engine, MIT, copyright (c) 2025 Gareth Millar), whose 24 dB was 12.
//
// Resonance sings by itself from about 90%, at the cutoff's pitch. Drive pushes the sound into the filter itself: it gets
// thicker and dirtier, not louder. Follow opens the filter with how loud the sound is, or closes it, up to 5 octaves.
// Mix 0 is the sound as it came. All of it is `latencySamples` late, the dry too, so Mix never combs.
class Filter
{
public:
    static constexpr int latencySamples = FourTimes::latencySamples;

    struct Settings
    {
        int type = FilterCore::low;
        float hz = 1000.0f;          // 20 to 20000
        float resonance = 0.3f;      // 0 to 1
        float drive = 0.0f;          // 0 to 1
        float follow = 0.0f;         // -1 to 1
        bool steep = true;           // 24 dB an octave, or 12
        float mix = 1.0f;            // 0 to 1
    };

    // Its own random numbers (Random.h), so two of these never move alike. Call it whenever they should begin again.
    // Never called, it is as it always was: every one the same.
    void start (Random from) noexcept { random = from.bits(); }

    void prepare (double newRate)
    {
        rate = newRate;
        step = glideOver (0.01, rate);
        knobs.prepare (rate);
        follower.prepare (rate);
        for (auto* g : { &drive, &follow, &mix })
            g->jump();
        sides = {};
        dry = {};
        dryAt = 0;
    }

    void set (const Settings& s) noexcept
    {
        knobs.set (std::clamp (s.type, 0, static_cast<int> (FilterCore::count) - 1), static_cast<double> (s.hz), static_cast<double> (s.resonance), s.steep);
        drive.to = std::clamp (static_cast<double> (s.drive), 0.0, 1.0);
        follow.to = std::clamp (static_cast<double> (s.follow), -1.0, 1.0);
        mix.to = std::clamp (static_cast<double> (s.mix), 0.0, 1.0);
    }

    // `octaves` moves the cutoff, as fast as you like.
    Frame tick (Frame in, double octaves = 0.0) noexcept
    {
        for (auto* g : { &drive, &follow, &mix })
            g->tick (step);
        if (std::abs (mix.now - mix.to) < 1.0e-4)
            mix.jump();
        const auto push = pushAt (drive.now), back = knobs.level() * levelAt (drive.now);
        const auto& place = knobs.tick (octaves + 5.0 * follow.now * follower.tick (in), push);
        const auto breath = knobs.sings() ? 2.0e-6 : 0.0;

        const Frame clean = dry[dryAt];
        dry[dryAt] = in;
        dryAt = dryAt + 1 == dry.size() ? 0 : dryAt + 1;
        const auto one = [&] (Side& s, float x) {
            // Something for a singing filter to start from.
            random = random * 1664525u + 1013904223u;
            const auto start = breath * (static_cast<double> (random >> 8) / 8388608.0 - 1.0);
            return four.tick (s.four, x, [&] (float u) {
                return static_cast<float> (back * s.core.tick (s.ceiling.tick (push * static_cast<double> (u)) / push + start, place));
            });
        };
        const Frame wet { one (sides[0], in.left), one (sides[1], in.right) };
        const auto w = static_cast<float> (mix.now);
        return { clean.left + (wet.left - clean.left) * w, clean.right + (wet.right - clean.right) * w };
    }

    double hz() const noexcept { return knobs.hz(); }   // where the cutoff is just now, for the page

    // Drive's gain going in, and what makes it as loud as before. Shared with DualFilter.
    static double pushAt (double drive) noexcept { return 0.25 * std::pow (64.0, drive); }
    static double levelAt (double drive) noexcept { return std::pow (10.0, 0.5 * std::pow (drive, 3.0)); }

private:
    struct Side
    {
        FourTimes::Side four;
        Smoothed<SoftCeiling> ceiling;
        FilterCore core;
    };

    double rate = 48000.0, step = 0.002;
    Glide drive, follow, mix { 1.0, 1.0 };
    FilterKnobs knobs;
    Follower follower;
    FourTimes four;
    std::array<Side, 2> sides;
    std::array<Frame, static_cast<std::size_t> (latencySamples)> dry {};
    std::size_t dryAt = 0;
    std::uint32_t random = 11;
};
}
