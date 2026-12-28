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
// One channel of Whalesong's circuit, in volts. A state variable filter as it is wired, part by part, rather than its textbook curve:
//
//   - An op amp adds the sound, the low-pass (220k each) and the resonance (33k and a capacitor), and is the high-pass. It runs out at
//     its supply, and while it does, the resonance's capacitor charges up on what it couldn't take.
//   - Two transconductance amps (CA3080) into 220 pF are the integrators. They ease off a little as they are pushed.
//   - Each has a transistor after it (2N3819, a source follower) that gives more on the way up than on the way down. That is where
//     the even harmonics are, and why the song leans to one side.
//   - Resonance is one pot between two ways into an op amp: it damps at one end, goes through nothing, and drives the ringing at the other.
//
// Two integrators, solved together (trapezoid, Newton's method), so it stays in tune and holds however hard it sings.
class WhalesongCore
{
public:
    struct Place
    {
        double g = 0.01;         // how far an integrator goes in half a step, in volts for a whole push
        double damping = 1.0;    // what the resonance pot leaves of the band-pass. Below 0 it drives itself
        double low = 1.0, band = 0.0, high = 0.0, notch = 0.0;
        double charge = 0.001;   // how fast the resonance's capacitor follows
    };

    // Volts in, volts out: the four outputs, each as loud as Place says, added up.
    double tick (double in, const Place& p) noexcept
    {
        auto a = one + (one - before1) * 0.5, b = two + (two - before2) * 0.5;   // from where it was heading
        Now now;
        for (int i = 0; i < 3; ++i)
        {
            now = at (a, b, in, p);
            const auto f = a - one - p.g * (now.push1 + was1), h = b - two - p.g * (now.push2 + was2);
            const auto aa = 1.0 - p.g * now.push1a, ab = -p.g * now.push1b, ba = -p.g * now.push2a;
            const auto size = 1.0 / (aa - ab * ba);
            const auto da = (f - ab * h) * size, db = (aa * h - ba * f) * size;
            a = std::clamp (a - da, -swing, swing);
            b = std::clamp (b - db, -swing, swing);
            if (std::abs (da) + std::abs (db) < 1.0e-4)
                break;
        }
        before1 = one;
        before2 = two;
        one = a;
        two = b;
        now = at (a, b, in, p);
        was1 = now.push1;
        was2 = now.push2;
        // What the adding op amp couldn't take pushes back into the resonance's capacitor. 0 while it isn't at its supply.
        const auto over = (in * toLow + now.low * toLow + (now.back - held) * toBack + now.high * toHigh) / (2.0 * toLow + toBack + toHigh);
        held += p.charge * (now.back - over - held);
        return p.low * now.low + p.band * now.band + p.high * now.high - p.notch * supply (now.low + now.high).at;
    }

    // How far a follower gives for a small sound, where it rests: part of what sets the pitch.
    static double slope() noexcept { return follow (rest).slope; }
    static constexpr double intoAmp = 220.0 / 100220.0 / (2.0 * 0.02585);   // the divider into a CA3080, over twice its thermal voltage

private:
    static constexpr double toLow = 1.0 / 220.0, toBack = 1.0 / 33.0, toHigh = 1.0 / 100.0;   // into the adding op amp, in thousandths of a siemens
    static constexpr double swing = 11.2;                                                     // as far as a CA3080 goes on 12 volts
    static constexpr double rest = -1.5523;                                                   // where an integrator sits so its follower is at 0

    struct Curve
    {
        double at = 0.0, slope = 1.0;
    };
    struct Now
    {
        double low = 0.0, band = 0.0, high = 0.0, back = 0.0;
        double push1 = 0.0, push2 = 0.0, push1a = 0.0, push1b = 0.0, push2a = 0.0;
    };

    // An op amp (TL072) on 12 volts: true to 9.5 volts, round the corner by 11.5, never past 10.5.
    static Curve supply (double x) noexcept
    {
        const auto size = std::abs (x);
        if (size <= 9.5)
            return { x, 1.0 };
        if (size >= 11.5)
            return { std::copysign (10.5, x), 0.0 };
        const auto past = size - 9.5;
        return { std::copysign (9.5 + past - past * past * 0.25, x), 1.0 - past * 0.5 };
    }

    // The 2N3819: 11 mA wide open, shut at 3 volts, over 4.7k to -12.
    static Curve follow (double x) noexcept
    {
        constexpr double a = 4.7 * 11.0 / 9.0;
        const auto root = std::sqrt (1.0 + 4.0 * a * std::max (0.0, x + 15.0));
        return { std::min (x + 3.0 - (root - 1.0) / (2.0 * a), 11.7), 1.0 - 1.0 / root };
    }

    // The CA3080's curve, tanh. The op amp before it runs out at 10.5 volts, so it is never pushed past 0.45, where this is it.
    static Curve ease (double x) noexcept
    {
        const auto u = x * intoAmp, uu = u * u;
        const auto t = u * (1.0 - uu * (1.0 / 3.0 - uu * (2.0 / 15.0 - uu * 17.0 / 315.0)));
        return { t, intoAmp * (1.0 - t * t) };
    }

    Now at (double a, double b, double in, const Place& p) const noexcept
    {
        const auto first = follow (a), second = follow (b);
        const auto kept = supply (first.at), back = supply (kept.at * p.damping);
        const auto high = supply (-(in + second.at) * (toLow / toHigh) - (back.at - held) * (toBack / toHigh));
        const auto i = ease (high.at), j = ease (first.at);
        Now n;
        n.low = second.at;
        n.band = first.at;
        n.high = high.at;
        n.back = back.at;
        n.push1 = i.at;
        n.push2 = j.at;
        n.push1a = -i.slope * high.slope * (toBack / toHigh) * back.slope * p.damping * kept.slope * first.slope;
        n.push1b = -i.slope * high.slope * (toLow / toHigh) * second.slope;
        n.push2a = j.slope * first.slope;
        return n;
    }

    double one = rest, two = rest, before1 = rest, before2 = rest;   // the two integrators
    double was1 = 0.0, was2 = 0.0, held = 0.0;
};

// A two-pole filter whose resonance sings like a whale. A best effort at Gareth's favourite in his rack, God's Box's Humpback, worked out
// from its published circuit, with its part values. Not measured against a real one, and nothing to do with its makers.
//
// Fed quietly it is warm and clean. Fed hard, with Resonance up, the ringing pulls harmonics out of the sound and bends as it goes. From
// about 85% it sings by itself, and the louder it sings the lower it sags, by up to three semitones. Wild is the jumper on the back of the
// module: it sings from about 74%, and at the top the ringing is driven thirteen times harder and breaks up into slow thumps.
// All four outputs are there at once, each with its own level.
class Whalesong
{
public:
    static constexpr int latencySamples = FourTimes::latencySamples;

    struct Settings
    {
        float input = 0.5f;         // 0 to 1, how hard it is fed. Full is 16 volts for a sound at full level
        float hz = 400.0f;          // 20 to 20000
        float resonance = 0.6f;     // 0 to 1
        bool wild = false;
        float low = 1.0f, band = 0.0f, high = 0.0f, notch = 0.0f;   // 0 to 1, each output
    };

    void start (Random from) noexcept { random = from.bits(); }

    void prepare (double newRate)
    {
        rate = newRate;
        step = glideOver (0.01, rate);
        for (auto* g : all())
            g->jump();
        moved = 0.0;
        sides = {};
        // How the 0.15 uF into 220k takes away what is slower than sound, going in, and the coupling at each output.
        slowIn = 1.0 - std::exp (-2.0 * std::numbers::pi * 4.8 / rate);
        slowOut = 1.0 - std::exp (-2.0 * std::numbers::pi * 2.0 / rate);
        place.charge = 1.0 - std::exp (-1.0 / (33.0e3 * 0.33e-6 * 4.0 * rate));
    }

    void set (const Settings& s) noexcept
    {
        const auto within = [] (float x) { return std::clamp (static_cast<double> (x), 0.0, 1.0); };
        input.to = within (s.input);
        octave.to = std::log2 (std::clamp (static_cast<double> (s.hz), 20.0, 20000.0));
        resonance.to = within (s.resonance);
        wild.to = s.wild ? 1.0 : 0.0;
        low.to = within (s.low);
        band.to = within (s.band);
        high.to = within (s.high);
        notch.to = within (s.notch);
    }

    // `octaves` moves the pitch, as fast as you like.
    Frame tick (Frame in, double octaves = 0.0) noexcept
    {
        for (auto* g : all())
            g->tick (step);
        moved += (octaves - moved) * std::min (1.0, step * 20.0);
        pitch = std::clamp (std::exp2 (octave.now + moved), 16.0, std::min (20000.0, 0.45 * rate));
        // In tune at every pitch: what the trapezoid takes off, tan puts back.
        const auto loop = WhalesongCore::intoAmp * WhalesongCore::slope() * std::sqrt (100.0 / 220.0);
        place.g = std::tan (std::numbers::pi * pitch / (4.0 * rate)) / loop;
        place.damping = pot (resonance.now, wild.now);
        place.low = low.now;
        place.band = band.now;
        place.high = high.now;
        place.notch = notch.now;

        // The hiss it starts to sing from. The same on both sides, so what comes in mono stays mono.
        random = random * 1664525u + 1013904223u;
        const auto hiss = 3.0e-5 * (static_cast<double> (random >> 8) / 8388608.0 - 1.0);
        const auto one = [&] (Side& s, float x) {
            const auto volts = fullIn * input.now * static_cast<double> (x);
            s.in += (volts - s.in) * slowIn;
            const auto out = static_cast<double> (four.tick (s.four, static_cast<float> (volts - s.in + hiss), [&] (float u) {
                return static_cast<float> (s.core.tick (static_cast<double> (u), place));
            }));
            s.out += (out - s.out) * slowOut;
            return static_cast<float> ((out - s.out) / fullOut);
        };
        return { one (sides[0], in.left), one (sides[1], in.right) };
    }

    double hz() const noexcept { return pitch; }   // where it is just now, for the page
    // Whether it sings with nothing coming in.
    bool sings() const noexcept { return place.damping < 0.0; }

    // The resonance pot, with the 22k at each end of it to ground. 1M, and logarithmic as a real one is: two straight stretches, 15% by halfway.
    // The knob isn't quite the pot: a perfect one would first sing at 96%, too late to play, so the song has the last 15% of the knob.
    static double pot (double knob, double wild) noexcept
    {
        constexpr double sings = 0.9551, from = 0.85;
        const auto turned = knob < from ? knob * sings / from : sings + (knob - from) * (1.0 - sings) / (1.0 - from);
        constexpr double whole = 1000.0;
        const auto toBottom = whole * (turned < 0.5 ? 0.3 * turned : 0.15 + 1.7 * (turned - 0.5)), toTop = std::max (0.001, whole - toBottom);
        const auto into = 1.0 / (1.0 / 220.0 + wild / 22.0);   // 220k, and the jumper puts 22k beside it
        constexpr double load = 22.0 * 101.0 / 123.0;
        const auto plus = load / (load + toBottom) * 100.0 / 101.0;
        const auto top = (1.0 / toTop + plus / into) / (1.0 / toTop + 1.0 / 22.0 + 1.0 / into);
        return plus + (plus - top) * 22.0 / into;
    }

private:
    static constexpr double fullIn = 16.0, fullOut = 12.0;   // volts for a sound at full level

    struct Side
    {
        FourTimes::Side four;
        WhalesongCore core;
        double in = 0.0, out = 0.0;
    };

    std::array<Glide*, 8> all() noexcept { return { &input, &octave, &resonance, &wild, &low, &band, &high, &notch }; }

    double rate = 48000.0, step = 0.002, slowIn = 0.0, slowOut = 0.0, moved = 0.0, pitch = 400.0;
    Glide input, octave { 8.6, 8.6 }, resonance, wild, low, band, high, notch;
    WhalesongCore::Place place;
    FourTimes four;
    std::array<Side, 2> sides;
    std::uint32_t random = 1;
};
}
