#pragma once

#include "Filter.h"
#include "FourTimes.h"
#include "Frame.h"
#include "Glide.h"
#include "Heat.h"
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
// Everything runs in step, so neither Mix nor Routing combs: all of it is `latencySamples` late, the dry too.
class DualFilter
{
public:
    static constexpr int latencySamples = Heat::latencySamples + FourTimes::latencySamples;

    enum Shape { swing, fall, rise, steps, shapeCount };

    // Sweeps in a beat, slowest first.
    static constexpr std::array<double, 13> rates { 1.0 / 32, 1.0 / 16, 1.0 / 12, 1.0 / 8, 1.0 / 4, 1.0 / 2, 1, 2, 4, 8, 12, 16, 32 };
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
        int rate1 = 6, rate2 = 6;                      // into rates
        float sweep1 = 0.0f, sweep2 = 0.0f;            // -1 to 1: down or up
        int shape = swing;
        float follow = 0.0f;                           // -1 to 1
        float mix = 1.0f;                              // 0 to 1
    };

    void prepare (double newRate)
    {
        rate = newRate;
        step = glideOver (0.01, rate);
        heat.prepare (rate);
        for (auto& k : knobs)
            k.prepare (rate);
        follower.prepare (rate);
        for (auto* g : { &routing, &sweeps[0], &sweeps[1], &follow, &mix })
            g->jump();
        sides = {};
        dry = {};
        dryAt = 0;
        beat = 0.0;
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
        speeds = { rates[place (s.rate1)], rates[place (s.rate2)] };
        shape = std::clamp (s.shape, 0, static_cast<int> (shapeCount) - 1);
        routing.to = part (s.routing);
        sweeps[0].to = std::clamp (static_cast<double> (s.sweep1), -1.0, 1.0);
        sweeps[1].to = std::clamp (static_cast<double> (s.sweep2), -1.0, 1.0);
        follow.to = std::clamp (static_cast<double> (s.follow), -1.0, 1.0);
        mix.to = part (s.mix);
    }

    // Where the song is, in beats, and how fast (Clock.h's beat and bpm), every tickSamples or so: the sweeps are then always in the
    // same place in the bar. With no beat to follow, give only the tempo, and they run on by themselves.
    void song (double bpm) noexcept { beatStep = std::clamp (bpm, 1.0, 999.0) / (60.0 * rate); }
    void song (double bpm, double at) noexcept
    {
        song (bpm);
        beat = at;
    }

    Frame tick (Frame in) noexcept
    {
        for (auto* g : { &routing, &sweeps[0], &sweeps[1], &follow, &mix })
            g->tick (step);
        if (std::abs (mix.now - mix.to) < 1.0e-4)
            mix.jump();
        const Frame clean = dry[dryAt];
        dry[dryAt] = in;
        dryAt = dryAt + 1 == dry.size() ? 0 : dryAt + 1;

        const auto opened = 5.0 * follow.now * follower.tick (in);
        const auto first = opened + 6.0 * sweeps[0].now * wave (beat * speeds[0]);
        const auto second = (tracking ? first + above : opened) + 6.0 * sweeps[1].now * wave (beat * speeds[1]);
        beat += beatStep;

        const auto hot = heat.tick (in);
        const auto &one = knobs[0].tick (first, push), &two = knobs[1].tick (second, push);
        const auto breath1 = knobs[0].sings() ? 2.0e-6 : 0.0, breath2 = knobs[1].sings() ? 2.0e-6 : 0.0;
        const auto beside = routing.now, back1 = knobs[0].level(), back2 = knobs[1].level(), both = 1.0 - 0.5 * beside;
        const auto run = [&] (Side& s, float x) {
            random = random * 1664525u + 1013904223u;
            const auto start = static_cast<double> (random >> 8) / 8388608.0 - 1.0;
            return four.tick (s.four, x, [&] (float u) {
                const auto pushed = s.ceiling.tick (push * static_cast<double> (u)) / push;
                const auto a = back1 * s.first.tick (pushed + breath1 * start, one);
                const auto b = back2 * s.second.tick (a + (pushed - a) * beside + breath2 * start, two);
                return static_cast<float> ((b + a * beside) * both);
            });
        };
        const Frame wet { run (sides[0], hot.left), run (sides[1], hot.right) };
        const auto w = static_cast<float> (mix.now);
        return { clean.left + (wet.left - clean.left) * w, clean.right + (wet.right - clean.right) * w };
    }

    double hz (std::size_t filter) const noexcept { return knobs[filter].hz(); }   // where each cutoff is just now, for the page

private:
    struct Side
    {
        FourTimes::Side four;
        Smoothed<SoftCeiling> ceiling;
        FilterCore first, second;
    };

    static std::size_t place (int r) noexcept { return static_cast<std::size_t> (std::clamp (r, 0, static_cast<int> (rates.size()) - 1)); }

    // Once round is 0 to 1. Each starts and ends at the knob, and gets furthest from it in its own way.
    double wave (double turns) const noexcept
    {
        const auto t = turns - std::floor (turns);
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

    double rate = 48000.0, step = 0.002, beat = 0.0, beatStep = 2.0 / 48000.0, above = 0.0;
    bool tracking = false;
    int shape = swing;
    std::array<double, 2> speeds { 1.0, 1.0 };
    Heat heat;
    std::array<FilterKnobs, 2> knobs;
    Follower follower;
    Glide routing, follow, mix { 1.0, 1.0 };
    std::array<Glide, 2> sweeps;
    FourTimes four;
    std::array<Side, 2> sides;
    std::array<Frame, static_cast<std::size_t> (latencySamples)> dry {};
    std::size_t dryAt = 0;
    std::uint32_t random = 13;
};
}
