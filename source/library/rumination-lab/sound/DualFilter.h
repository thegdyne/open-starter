#pragma once

#include "Clock.h"
#include "Division.h"
#include "Filter.h"
#include "FourTimes.h"
#include "Frame.h"
#include "Glide.h"
#include "Heat.h"
#include "Random.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

namespace rumination
{
// Two filters and a distortion, for tearing a loop apart. Grown from Dual Filter in Noise Engine (github.com/thegdyne/noise-engine,
// MIT, copyright (c) 2025 Gareth Millar), after the Sherman Filterbank.
//
// Heat goes first (Drive 0 is clean, and none of it), then two filters of Filter.h's kind. Routing slides from one after the
// other to side by side. Track locks filter 2 to a whole number times filter 1's frequency, or a fraction of it, wherever
// filter 1 is swept. Each has a sweep in time with the song, up or down from where its knob is, up to 6 octaves; Follow
// opens both with how loud the sound is.
//
// Three more, for the bite of a filter that runs off a clock. All start at 0, where there is none of them:
//   Grain   each filter gives its sound out in steps, on a clock that keeps to so many times its cutoff. The lower the cutoff
//           and the higher Grain, the coarser the steps, so a sweep down crumbles and a sweep up comes clean.
//   Shake   the sound moves both cutoffs itself, at its own pitch, up to 3 octaves either way.
//   Ring    filter 2's sound multiplies everything that comes out. Turn Reso 2 up and it rings.
//
// Everything runs in step, so neither Mix nor Routing combs: all of it is `latencySamples` late, the dry too.
class DualFilter
{
public:
    static constexpr int latencySamples = Heat::latencySamples + FourTimes::latencySamples;

    enum Shape { swing, fall, rise, steps, shapeCount };

    // What Track makes filter 2 of filter 1: 0 is free, then below it, then above.
    static constexpr std::array<double, 14> tracks { 0.0, 1.0, 1.0 / 2, 1.0 / 3, 1.0 / 4, 1.0 / 5, 1.0 / 8, 1.0 / 16, 2, 3, 4, 5, 8, 16 };

    struct Settings
    {
        int circuit = Heat::tube;                      // Heat's
        float drive = 0.0f;                            // 0 to 1
        int type1 = FilterCore::low, type2 = FilterCore::low;
        float hz1 = 1000.0f, resonance1 = 0.3f;        // 20 to 20000, 0 to 1
        float hz2 = 1000.0f, resonance2 = 0.3f;
        int track = 0;                                 // into tracks
        float routing = 0.0f;                          // 0 one after the other, 1 side by side
        int rate1 = Division::quarter, rate2 = Division::quarter;   // how long a sweep takes, into Division
        float sweep1 = 0.0f, sweep2 = 0.0f;            // -1 to 1: down or up
        int shape = swing;
        float follow = 0.0f;                           // -1 to 1
        float mix = 1.0f;                              // 0 to 1
        float grain = 0.0f, shake = 0.0f, ring = 0.0f; // 0 to 1
    };

    // Its own random numbers (Random.h), so two of these never move alike. Call it whenever they should begin again.
    // Never called, it is as it always was: every one the same.
    void start (Random from) noexcept { random = from.bits(); }

    void prepare (double newRate)
    {
        rate = newRate;
        step = glideOver (0.01, rate);
        up = glideOver (0.004, rate);
        down = glideOver (0.14, rate);
        warm = glideOver (1.0 / (2.0 * std::numbers::pi * 1000.0), rate);
        still = glideOver (0.02, 4.0 * rate);   // 8 Hz
        heat.prepare (rate);
        for (auto& k : knobs)
            k.prepare (rate);
        follower.prepare (rate);
        for (auto* g : { &routing, &sweeps[0], &sweeps[1], &follow, &mix, &grain, &shake, &ring })
            g->jump();
        sides = {};
        low = loud = 0.0;
        dry = {};
        dryAt = 0;
        turns = {};
    }

    void set (const Settings& s) noexcept
    {
        const auto part = [] (float v) { return std::clamp (static_cast<double> (v), 0.0, 1.0); };
        // Heat comes in over the first 2% of Drive, so there is none of it at 0.
        heat.set ({ s.circuit, s.drive, 0.0f, 0.0f, std::min (1.0f, 50.0f * s.drive) });
        const auto type = [] (int t) { return std::clamp (t, 0, static_cast<int> (FilterCore::count) - 1); };
        const auto ratio = tracks[static_cast<std::size_t> (std::clamp (s.track, 0, static_cast<int> (tracks.size()) - 1))];
        tracking = ratio > 0.0;
        knobs[0].set (type (s.type1), static_cast<double> (s.hz1), static_cast<double> (s.resonance1), true);
        knobs[1].set (type (s.type2), tracking ? static_cast<double> (s.hz1) : static_cast<double> (s.hz2), static_cast<double> (s.resonance2), true);
        above = tracking ? std::log2 (ratio) : 0.0;
        lengths = { s.rate1, s.rate2 };
        shape = std::clamp (s.shape, 0, static_cast<int> (shapeCount) - 1);
        routing.to = part (s.routing);
        sweeps[0].to = std::clamp (static_cast<double> (s.sweep1), -1.0, 1.0);
        sweeps[1].to = std::clamp (static_cast<double> (s.sweep2), -1.0, 1.0);
        follow.to = std::clamp (static_cast<double> (s.follow), -1.0, 1.0);
        mix.to = part (s.mix);
        grain.to = part (s.grain);
        shake.to = part (s.shake);
        ring.to = part (s.ring);
    }

    // What Clock::tick gave, every tickSamples: the sweeps are then always in the same place in the bar. Give the clock a tempo
    // of its own (Clock::alone) and they go on when the song stops; with no beat at all they run on as they were.
    void time (const Clock::Now& now) noexcept
    {
        for (std::size_t k = 0; k < 2; ++k)
        {
            turnSteps[k] = 1.0 / Division::samples (now, lengths[k]);
            if (now.following)
                turns[k] = Division::turn (now, lengths[k]);
        }
    }

    Frame tick (Frame in) noexcept
    {
        for (auto* g : { &routing, &sweeps[0], &sweeps[1], &follow, &mix, &grain, &shake, &ring })
            g->tick (step);
        if (std::abs (mix.now - mix.to) < 1.0e-4)
            mix.jump();
        const Frame clean = dry[dryAt];
        dry[dryAt] = in;
        dryAt = dryAt + 1 == dry.size() ? 0 : dryAt + 1;

        const auto opened = 5.0 * follow.now * follower.tick (in);
        const auto first = opened + 6.0 * sweeps[0].now * wave (turns[0]);
        const auto second = (tracking ? first + above : opened) + 6.0 * sweeps[1].now * wave (turns[1]);
        for (std::size_t k = 0; k < 2; ++k)
            turns[k] += turnSteps[k];

        const auto hot = heat.tick (in);
        // The sound's own shape, always as big, so a quiet sound shakes the cutoffs as far as a loud one.
        low += (0.5 * static_cast<double> (hot.left + hot.right) - low) * warm;
        loud += (std::abs (low) - loud) * (std::abs (low) > loud ? up : down);
        const auto shaking = 3.0 * shake.now * std::clamp (low / (loud + 0.003), -1.0, 1.0);
        const auto &one = knobs[0].tick (first, push, shaking), &two = knobs[1].tick (second, push, shaking);
        // How much of a step goes by in each sample, at 4 times the rate.
        const auto perStep = 100.0 * std::exp2 (-5.0 * grain.now) / (4.0 * rate), stepped = std::min (1.0, 50.0 * grain.now);
        const auto clock1 = perStep * knobs[0].hz(), clock2 = perStep * knobs[1].hz();
        const auto breath1 = knobs[0].sings() ? 2.0e-6 : 0.0, breath2 = knobs[1].sings() ? 2.0e-6 : 0.0;
        const auto beside = routing.now, back1 = knobs[0].level(), back2 = knobs[1].level(), both = 1.0 - 0.5 * beside;
        const auto rung = ring.now, centring = std::min (1.0, 50.0 * std::max (shake.now, ring.now));
        const auto run = [&] (Side& s, float x) {
            s.loud += (s.most - s.loud) * (s.most > s.loud ? up : down);
            s.most = 0.0;
            random = random * 1664525u + 1013904223u;
            const auto start = static_cast<double> (random >> 8) / 8388608.0 - 1.0;
            return four.tick (s.four, x, [&] (float u) {
                const auto pushed = s.ceiling.tick (push * static_cast<double> (u)) / push;
                const auto a = s.steps1.tick (back1 * s.first.tick (pushed + breath1 * start, one), clock1, stepped);
                const auto b = s.steps2.tick (back2 * s.second.tick (a + (pushed - a) * beside + breath2 * start, two), clock2, stepped);
                const auto out = (b + a * beside) * both;
                s.most = std::max (s.most, std::abs (b));
                const auto times = 1.7 * out * std::clamp (b / (s.loud + 0.001), -1.5, 1.5);
                const auto done = out + (times - out) * rung;
                // Shake and Ring both push a sound off centre, as it is moved by itself: put it back.
                s.middle += (done - s.middle) * still;
                return static_cast<float> (done - s.middle * centring);
            });
        };
        const Frame wet { run (sides[0], hot.left), run (sides[1], hot.right) };
        const auto w = static_cast<float> (mix.now);
        return { clean.left + (wet.left - clean.left) * w, clean.right + (wet.right - clean.right) * w };
    }

    double hz (std::size_t filter) const noexcept { return knobs[filter].hz(); }   // where each cutoff is just now, for the page

private:
    // Holds a sound still from one tick of a clock to the next. A tick can come part way through a sample: that sample is then
    // part old, part new, which keeps the clock's own pitch true.
    struct Steps
    {
        double tick (double x, double clock, double amount) noexcept
        {
            if (clock >= 1.0 || amount <= 0.0)
            {
                held = x;
                return x;
            }
            at += clock;
            auto out = held;
            if (at >= 1.0)
            {
                at -= 1.0;
                const auto fresh = std::min (1.0, at / clock);
                out += (x - held) * fresh;
                held = x;
            }
            return x + (out - x) * amount;
        }

        double held = 0.0, at = 0.0;
    };

    struct Side
    {
        FourTimes::Side four;
        Smoothed<SoftCeiling> ceiling;
        FilterCore first, second;
        Steps steps1, steps2;
        double most = 0.0, loud = 0.0, middle = 0.0;   // filter 2's level, and how far off centre it all is
    };

    // Once round is 0 to 1. Each starts and ends at the knob, and gets furthest from it in its own way.
    double wave (double turned) const noexcept
    {
        const auto t = turned - std::floor (turned);
        switch (shape)
        {
            case swing: return 0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * t);
            case fall: return 1.0 - t;     // away at once, on the beat, and back
            case rise: return t;           // slowly away, and back at once
            default: return t < 0.5 ? 1.0 : 0.0;
        }
    }

    // How hot the filters run. Enough for resonance to have some bite; Heat does the rest.
    static constexpr double push = 0.7;

    double rate = 48000.0, step = 0.002, above = 0.0;
    double up = 0.005, down = 0.0001, warm = 0.1, still = 0.0004, low = 0.0, loud = 0.0;
    bool tracking = false;
    int shape = swing;
    std::array<int, 2> lengths { Division::quarter, Division::quarter };
    std::array<double, 2> turns {}, turnSteps { 1.0 / 24000.0, 1.0 / 24000.0 };
    Heat heat;
    std::array<FilterKnobs, 2> knobs;
    Follower follower;
    Glide routing, follow, mix { 1.0, 1.0 }, grain, shake, ring;
    std::array<Glide, 2> sweeps;
    FourTimes four;
    std::array<Side, 2> sides;
    std::array<Frame, static_cast<std::size_t> (latencySamples)> dry {};
    std::size_t dryAt = 0;
    std::uint32_t random = 13;
};
}
