#pragma once

#include "Biquad.h"
#include "FourTimes.h"
#include "Frame.h"
#include "Glide.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace rumination
{
// Distortion, four ways. Grown from Heat and the Analog Stage in Noise Engine (github.com/thegdyne/noise-engine, MIT, copyright
// (c) 2025 Gareth Millar), where all the circuits were one curve with different numbers. Here each is its own: its own
// tone going in, its own curve, its own way of answering how loud you are, its own tone coming out.
//
//   Tape    thick and squashed. The highs bend first, the lows swell, and a loud moment holds the level down for a second.
//   Tube    two stages, leaning. The louder it gets the further it leans, so it growls and sags on the hit.
//   Crunch  the lows are taken out before it and the middle pushed in, against a hard rail: tight, gritty, forward.
//   Fuzz    one side meets a lower rail than the other, with the octave above in it. Quiet ends sputter out.
//
// Drive changes what it sounds like, not how loud it is. Low and High are the circuit's own: where they work, and how, goes
// with it. Mix 0 is the sound as it came. All of it is `latencySamples` late, the dry too, so Mix never combs.
class Heat
{
public:
    enum Circuit { tape, tube, crunch, fuzz, count };
    static constexpr int latencySamples = FourTimes::latencySamples;

    struct Settings
    {
        int circuit = tape;
        float drive = 0.5f;               // 0 to 1
        float low = 0.0f, high = 0.0f;    // dB, -12 to 12
        float mix = 1.0f;                 // 0 to 1
    };

    // Starts at the last settings given, without gliding to them.
    void prepare (double newRate)
    {
        rate = newRate;
        fast = rate * 4.0;
        step = glideOver (0.015, rate / tickSamples);
        gainStep = glideOver (0.005, rate);
        fadeStep = 1.0 / (0.03 * rate);
        hitStep = glideOver (0.001, rate);
        easeStep = glideOver (0.12, rate);
        loadStep = glideOver (0.03, rate);
        restStep = glideOver (0.9, rate);
        coupling = filterAt (25.0, fast);
        for (auto* g : { &drive, &low, &high, &mix })
            g->jump();
        now = wanted;
        fade = 1.0;
        at = 0;
        voices[0] = voices[1] = {};
        playing = 0;
        for (auto& line : dry)
            line = {};
        dryAt = 0;
        shape (voices[0], now);
        voices[0].gain.jump();
        voices[0].level.jump();
    }

    void set (const Settings& s) noexcept
    {
        wanted = std::clamp (s.circuit, 0, static_cast<int> (count) - 1);
        drive.to = std::clamp (static_cast<double> (s.drive), 0.0, 1.0);
        low.to = std::clamp (static_cast<double> (s.low), -12.0, 12.0);
        high.to = std::clamp (static_cast<double> (s.high), -12.0, 12.0);
        mix.to = std::clamp (static_cast<double> (s.mix), 0.0, 1.0);
    }

    Frame tick (Frame in) noexcept
    {
        if (at == 0)
            control();
        at = at + 1 == tickSamples ? 0 : at + 1;

        const auto wetness = mix.now;
        auto wet = run (voices[playing], now, in);
        if (fade < 1.0)
        {
            fade = std::min (1.0, fade + fadeStep);
            const auto before = run (voices[1 - playing], old, in);
            const auto f = static_cast<float> (fade);
            wet = { before.left + (wet.left - before.left) * f, before.right + (wet.right - before.right) * f };
        }
        const auto clean = late (in);
        const auto w = static_cast<float> (wetness);
        return { clean.left + (wet.left - clean.left) * w, clean.right + (wet.right - clean.right) * w };
    }

private:
    // The area under tanh, from 0.
    static double tanhArea (double u) noexcept
    {
        const auto a = std::abs (u);
        return a + std::log1p (std::exp (-2.0 * a)) - std::numbers::ln2;
    }

    // Soft on one side, softer still on the other.
    struct Lean
    {
        static constexpr double wide = 2.6;
        static double shape (double u) noexcept { return u > 0.0 ? std::tanh (u) : wide * std::tanh (u / wide); }
        static double area (double u) noexcept { return u > 0.0 ? tanhArea (u) : wide * wide * tanhArea (u / wide); }
    };
    struct Soft
    {
        static double shape (double u) noexcept { return std::tanh (u); }
        static double area (double u) noexcept { return tanhArea (u); }
    };
    // Straight, then stopped dead.
    struct Rail
    {
        static constexpr double lower = 0.8;
        static double shape (double u) noexcept { return std::clamp (u, -lower, 1.0); }
        static double area (double u) noexcept
        {
            return u > 1.0 ? u - 0.5 : u < -lower ? -lower * u - 0.5 * lower * lower : 0.5 * u * u;
        }
    };
    // Nothing until it is loud enough, then up to rails a long way apart. The negative side also folds up a little: the octave.
    struct Starved
    {
        static constexpr double gap = 0.35, lower = 0.45, octave = 0.85;
        static double shape (double u) noexcept
        {
            if (u > 0.0)
                return std::clamp (u - gap, 0.0, 1.0);
            const auto v = -u - gap;
            return v <= 0.0 ? 0.0 : v < lower ? -v : v < lower + turn ? -lower + (v - lower) * octave / turn : -lower + octave;
        }
        static double area (double u) noexcept
        {
            if (u > 0.0)
            {
                const auto v = std::max (0.0, u - gap);
                return v < 1.0 ? 0.5 * v * v : v - 0.5;
            }
            // Going down from 0, so what is under the curve counts the other way.
            const auto v = std::max (0.0, -u - gap);
            if (v < lower)
                return 0.5 * v * v;
            const auto past = v - lower, base = 0.5 * lower * lower;
            if (past < turn)
                return base + lower * past - 0.5 * octave / turn * past * past;
            return base + lower * turn - 0.5 * octave * turn + (lower - octave) * (past - turn);
        }
        static constexpr double turn = 6.0;
    };

    struct Side
    {
        Biquad inA, inB, outA, outB, outC, lowEq, highEq;
        FourTimes::Side four;
        Smoothed<Soft> soft;
        Smoothed<Lean> leanA, leanB;
        Smoothed<Rail> rail;
        Smoothed<Starved> starved;
        double hit = 0.0, load = 0.0, blocked = 0.0;
    };
    struct Voice
    {
        std::array<Side, 2> sides;
        Glide gain, level;
    };

    static double toGain (double db) noexcept { return std::pow (10.0, db / 20.0); }

    // What makes each circuit as loud as what went in, on speech at -18 dB, at Drive 0, 25, 50, 75 and 100%. Measured.
    static constexpr std::array<std::array<double, 5>, count> levels { {
        { -9.2, -11.3, -12.5, -13.2, -13.6 },
        { -14.8, -17.9, -20.0, -20.7, -21.2 },
        { -12.5, -15.0, -16.4, -17.3, -18.0 },
        { -7.6, -8.7, -8.9, -8.6, -8.0 },
    } };
    static constexpr std::array<double, count> quietest { 14.0, 10.0, 16.0, 26.0 }, loudest { 38.0, 36.0, 42.0, 54.0 };   // dB of gain

    void control() noexcept
    {
        for (auto* g : { &drive, &low, &high, &mix })
            g->tick (step);
        if (std::abs (mix.now - mix.to) < 1.0e-4)
            mix.jump();   // so Mix at an end is all there
        if (wanted != now && fade >= 1.0)
        {
            old = now;
            now = wanted;
            playing = 1 - playing;
            voices[playing] = {};
            fade = 0.0;
            shape (voices[playing], now);
            voices[playing].gain.jump();
            voices[playing].level.jump();
        }
        shape (voices[playing], now);
        if (fade < 1.0)
            shape (voices[1 - playing], old);
    }

    // Where the filters and gains are for this Drive, Low and High.
    void shape (Voice& voice, int circuit) const noexcept
    {
        const auto k = static_cast<std::size_t> (circuit);
        const auto d = drive.now;
        const auto place = std::min (3.999, d * 4.0);
        const auto from = static_cast<std::size_t> (place);
        voice.gain.to = toGain (quietest[k] + (loudest[k] - quietest[k]) * d);
        voice.level.to = toGain (levels[k][from] + (levels[k][from + 1] - levels[k][from]) * (place - static_cast<double> (from)));
        for (auto& s : voice.sides)
        {
            switch (circuit)
            {
                case tape:
                    s.inA.highShelf (rate, 3000.0, 9.0);
                    s.inB.bell (rate, 85.0, 5.0 + 5.0 * d, 0.8);
                    s.outA.highShelf (rate, 3000.0, -9.0);
                    s.outB.lowPass (rate, 8500.0 * std::pow (0.38, d), 0.62);
                    s.outC.highPass (rate, 28.0, 0.8);
                    s.lowEq.lowShelf (rate, 110.0, low.now);
                    s.highEq.highShelf (rate, 4500.0, high.now);
                    break;
                case tube:
                    s.inA.highPass (rate, 70.0, 0.7);
                    s.inB.bell (rate, 650.0, 5.0, 0.6);
                    s.outA.highPass (rate, 35.0, 0.7);
                    s.outB.bell (rate, 2600.0, 3.0, 0.9);
                    s.outC.lowPass (rate, 9000.0, 0.7);
                    s.lowEq.lowShelf (rate, 180.0, low.now);
                    s.highEq.bell (rate, 3000.0, high.now, 0.5);
                    break;
                case crunch:
                    s.inA.highPass (rate, 240.0, 0.6);
                    s.inB.bell (rate, 1400.0, 9.0, 0.7);
                    s.outA.highPass (rate, 90.0, 0.7);
                    s.outB.bell (rate, 3400.0, 5.0, 0.8);
                    s.outC.lowPass (rate, 12000.0, 0.7);
                    s.lowEq.bell (rate, 200.0, low.now, 0.6);
                    s.highEq.highShelf (rate, 5000.0, high.now);
                    break;
                default:
                    s.inA.highPass (rate, 60.0, 0.7);
                    s.inB.lowPass (rate, 3200.0, 0.7);
                    s.outA.highPass (rate, 45.0, 0.7);
                    s.outB.bell (rate, 750.0, -8.0, 0.7);
                    s.outC.lowPass (rate, 7500.0, 0.7);
                    s.lowEq.lowShelf (rate, 130.0, low.now);
                    s.highEq.highShelf (rate, 1800.0, high.now);
                    break;
            }
        }
    }

    Frame run (Voice& voice, int circuit, Frame in) noexcept
    {
        const auto gain = voice.gain.tick (gainStep), level = voice.level.tick (gainStep);
        return { static_cast<float> (one (voice.sides[0], circuit, in.left, gain) * level),
                 static_cast<float> (one (voice.sides[1], circuit, in.right, gain) * level) };
    }

    double one (Side& s, int circuit, double in, double gain) noexcept
    {
        // How loud it has just been, and for the last second.
        const auto size = std::abs (in);
        s.hit += (size - s.hit) * (size > s.hit ? hitStep : easeStep);
        s.load += (s.hit - s.load) * (s.hit > s.load ? loadStep : restStep);

        const auto toned = static_cast<float> (s.inB.tick (s.inA.tick (in)));
        auto out = 0.0f;
        switch (circuit)
        {
            case tape:
            {
                const auto held = gain / (1.0 + 0.22 * gain * s.load);
                out = four.tick (s.four, toned, [&] (float x) { return static_cast<float> (s.soft.tick (held * x)); });
                break;
            }
            case tube:
            {
                // The bias moves with the level: a hit pushes the first stage off its centre, and it takes a while to come back.
                const auto bias = 1.1 * s.load * std::sqrt (gain), first = std::sqrt (gain) * 1.6;
                out = four.tick (s.four, toned, [&] (float x) {
                    const auto a = s.leanA.tick (first * x - bias);
                    s.blocked += (a - s.blocked) * coupling;
                    return static_cast<float> (-s.leanB.tick (first * (s.blocked - a)));
                });
                break;
            }
            case crunch:
                out = four.tick (s.four, toned, [&] (float x) { return static_cast<float> (s.rail.tick (gain * x)); });
                break;
            default:
                out = four.tick (s.four, toned, [&] (float x) { return static_cast<float> (s.starved.tick (gain * x)); });
                break;
        }
        return s.highEq.tick (s.lowEq.tick (s.outC.tick (s.outB.tick (s.outA.tick (out)))));
    }

    Frame late (Frame in) noexcept
    {
        const Frame out { dry[0][dryAt], dry[1][dryAt] };
        dry[0][dryAt] = in.left;
        dry[1][dryAt] = in.right;
        dryAt = dryAt + 1 == dry[0].size() ? 0 : dryAt + 1;
        return out;
    }

    double rate = 48000.0, fast = 192000.0, step = 0.05, gainStep = 0.004, fadeStep = 0.0007;
    double hitStep = 0.02, easeStep = 0.0002, loadStep = 0.0007, restStep = 0.00002, coupling = 0.0008;
    Glide drive { 0.5, 0.5 }, low, high, mix { 1.0, 1.0 };
    int wanted = tape, now = tape, old = tape, at = 0;
    std::size_t playing = 0;
    double fade = 1.0;
    FourTimes four;
    std::array<Voice, 2> voices;
    std::array<std::array<float, static_cast<std::size_t> (latencySamples)>, 2> dry {};
    std::size_t dryAt = 0;
};
}
