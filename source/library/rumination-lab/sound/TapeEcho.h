#pragma once

#include "../../timelooper/TickMath.h"
#include "EchoTime.h"
#include "FourTimes.h"
#include "Frame.h"
#include "Glide.h"
#include "Random.h"
#include "Spaces.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

namespace rumination
{
// A worn tape echo. Grown from Tape Echo in Noise Engine (github.com/thegdyne/noise-engine, MIT, copyright (c) 2025 Gareth
// Millar) by way of the Gloop firmware's. Every time round, the tape bends the tops over, loses some highs and some lows,
// drifts in speed and passes its worn patches again, so no two repeats are the same and the last ones are mumbling.
//
// Three playback heads, a third of the way along each: Heads picks which of them play, as bits (1 the nearest, 2 the
// middle, 4 the one at Time). Whatever is picked, Feedback all but holds at 95%
// and builds past it, up to what the tape can take.
// Spring is the library's own, fed by the repeats.
//
// It gives only the repeats, never the sound that went in. Wow, Flutter and Wear at 0 are a perfect machine.
// Time can be a note length, `every`, by the clock given to time (now): then it follows the song's tempo, sliding as the motor does.
// Stereo in, each side its own. All that moves is one motor and one tape, so both sides move together.
class TapeEcho
{
public:
    static constexpr double shortest = 0.01, longest = 3.0;   // seconds

    struct Settings
    {
        float seconds = 0.3f;
        float feedback = 0.5f;                             // 0 to 1.1
        float tone = 0.8f, lows = 0.55f;                   // what each trip keeps of the highs, and takes of the lows
        float drive = 0.15f;                               // how hard the tape is hit
        float wow = 0.35f, flutter = 0.4f, wear = 0.35f;
        float spring = 0.0f;
        int heads = 4;                                     // 1 to 7
        int every = Wheel::isFree;     // into Division, or free, at `seconds`
        float bend = 0.0f;             // octaves off that time: 0 is exact, 1 twice as long
    };

    // Its own random numbers (Random.h), so two of these never move alike. Call it whenever they should begin again.
    // Never called, it is as it always was: every one the same.
    void start (Random from) noexcept
    {
        random = from.bits();
        tank.start (from.stream ("spring"));
    }

    void prepare (double newRate)
    {
        rate = newRate;
        const auto size = static_cast<int> ((longest + 0.05) * rate);
        for (auto& s : sides)
            s = Side { timelooper::TickLine (size) };
        length.prepare (rate, shortest, longest);
        motor = 1.0 / (0.08 * rate);
        ease = glideOver (0.01, rate);
        easeTick = glideOver (0.015, rate / tickSamples);
        patchStep = glideOver (0.02, rate);
        shade = filterAt (900.0, rate);
        for (auto* g : { &tone, &lows, &wow, &flutter, &wear, &feedback, &drive, &spring })
            g->jump();
        for (std::size_t h = 0; h < heads.size(); ++h)
            heads[h].jump();
        const auto real = spaces::spacePreset (5);
        tank.prepare (rate);
        tank.set (real.midRt, 1.0, false, 6500.0, 1.0f);
        tankLevel = real.level;
        tankLeft = 0;
        delay = length.samples();
        worn = patch = 1.0;
        untilPatch = 0;
        at = 0;
        started = false;
    }

    void set (const Settings& s) noexcept
    {
        const auto part = [] (float v) { return std::clamp (static_cast<double> (v), 0.0, 1.0); };
        length.set (static_cast<double> (s.seconds), s.every, static_cast<double> (s.bend));
        feedback.to = std::clamp (static_cast<double> (s.feedback), 0.0, 1.1);
        tone.to = part (s.tone);
        lows.to = part (s.lows);
        drive.to = part (s.drive);
        wow.to = part (s.wow);
        flutter.to = part (s.flutter);
        wear.to = part (s.wear);
        spring.to = part (s.spring);
        const auto picked = std::clamp (s.heads, 1, 7);
        for (std::size_t h = 0; h < heads.size(); ++h)
            heads[h].to = (picked >> h) & 1 ? 1.0 : 0.0;
    }

    // What Clock::tick gave, every tickSamples, for `every`.
    void time (const Clock::Now& now) noexcept
    {
        length.time (now);
        if (length.startsHere())
            delay = length.samples();
    }

    // How long it should be now, and the length it is really playing (EchoTime::playing): one too long is halved until it fits.
    double seconds() const noexcept { return length.samples() / rate; }
    int playing() const noexcept { return length.playing(); }

    Frame tick (Frame in) noexcept
    {
        if (at == 0)
            control();
        at = at + 1 == tickSamples ? 0 : at + 1;

        // The motor takes a moment to change speed, so turning Time bends the repeats.
        delay += std::clamp ((length.samples() - delay) * motor, -0.5, 0.5);
        length.hear (in.left, in.right);
        sway += (swayTo - sway) * ease;
        level.tick (ease);
        push.tick (ease);
        returned.tick (ease);
        spring.tick (ease);
        for (auto& h : heads)
            h.tick (ease);
        if (--untilPatch <= 0)
        {
            // How good the next few centimetres of tape are. Mostly fine, now and then not.
            untilPatch = static_cast<int> (rate * (0.04 + 0.22 * chance()));
            const auto r = chance();
            patch = 1.0 - r * r * r;
        }
        worn += (patch - worn) * patchStep;
        const auto kept = 1.0 - (1.0 - worn) * 0.95 * wear.now;

        const Frame out { one (sides[0], in.left, kept, sway), one (sides[1], in.right, kept, sway * 0.85) };

        // The spring, for as long as it is wanted and until it has rung out.
        if (spring.to > 0.0)
            tankLeft = static_cast<int> (4.0 * rate);
        if (tankLeft <= 0)
            return out;
        --tankLeft;
        Frame wet;
        tank.tick (0.5f * (out.left + out.right), 0.5f * (out.left - out.right), wet.left, wet.right);
        const auto much = static_cast<float> (spring.now * tankLevel);
        return { out.left + much * wet.left, out.right + much * wet.right };
    }

private:
    struct Side
    {
        timelooper::TickLine tape { 1 };
        FourTimes::Side four {};
        Smoothed<SoftCeiling> ceiling {};
        double top1 = 0.0, top2 = 0.0, low = 0.0, dull = 0.0;
    };

    // Every tickSamples: where the knobs, the motor and the losses are.
    void control() noexcept
    {
        for (auto* g : { &tone, &lows, &wow, &flutter, &wear, &feedback, &drive })
            g->tick (easeTick);
        const auto seconds = tickSamples / rate;

        // Speed: a slow swing that never quite repeats, a quicker shake, and both wander.
        wander += (2.0 * chance() - 1.0 - wander) * glideOver (0.4, rate / tickSamples);
        const auto turn = [&] (double& phase, double hz) {
            phase += hz * seconds;
            phase -= std::floor (phase);
            return std::sin (2.0 * std::numbers::pi * phase);
        };
        const auto drifts = turn (drift, 0.23), slow = turn (swing, 0.7 * (1.0 + 0.35 * drifts + 1.5 * wander));
        const auto quick = turn (shake, 6.3 * (1.0 + 2.0 * wander));
        const auto room = std::min (1.0, delay / (0.06 * rate));   // a very short echo can't be pulled about as far
        swayTo = rate * room * (0.008 * wow.now * wow.now * (slow + 0.35 * drifts) + 0.0004 * flutter.now * flutter.now * (quick + 3.0 * wander));

        const auto topHz = 500.0 * std::pow (16.0, tone.now), lowHz = 20.0 * std::pow (30.0, lows.now);
        top = filterAt (topHz, rate);
        bottom = filterAt (lowHz, rate);

        // What one trip keeps of the note it keeps best: Feedback is set against that, so it holds at the same place on
        // the knob whatever Tone, Lows and Heads are.
        auto best = 0.0;
        for (int k = 0; k < 28; ++k)
        {
            const auto hz = 30.0 * std::pow (2.0, k / 3.0), t = hz / topHz, l = lowHz / hz;
            best = std::max (best, 1.0 / ((1.0 + t * t) * std::sqrt (1.0 + l * l)));
        }
        auto playing = 0.0;
        for (const auto& h : heads)
            playing += h.now;
        returned.to = feedback.now / (0.95 * best * std::max (1.0, playing));

        push.to = 0.8 * std::pow (12.5, drive.now);
        // As loud however hard it is hit, for a sound around -10 dB; and however many heads play.
        level.to = 0.3 * push.to / std::tanh (0.3 * push.to) / std::sqrt (std::max (1.0, playing));

        if (! started)
        {
            for (auto* g : { &push, &level, &returned })
                g->jump();
            sway = swayTo;
            started = true;
        }
    }

    float one (Side& s, float in, double kept, double moved) noexcept
    {
        // The heads, on the tape as it passes.
        auto heard = 0.0;
        for (std::size_t h = 0; h < heads.size(); ++h)
        {
            if (heads[h].now < 1.0e-5 && heads[h].to <= 0.0)
                continue;
            const auto along = static_cast<double> (h + 1) / 3.0;
            heard += heads[h].now * read (s.tape, std::max (4.0, delay * along + moved * std::sqrt (along) - FourTimes::latencySamples));
        }
        // A worn patch lets go of the highs before the rest.
        s.dull += (heard - s.dull) * shade;
        heard = s.dull + (heard - s.dull) * kept * kept;
        heard *= kept;

        s.top1 += (heard - s.top1) * top;
        s.top2 += (s.top1 - s.top2) * top;
        s.low += (s.top2 - s.low) * bottom;
        const auto repeat = s.top2 - s.low;

        const auto going = static_cast<double> (in) + returned.now * repeat;
        s.tape.write (four.tick (s.four, static_cast<float> (going), [&] (float x) {
            return static_cast<float> (s.ceiling.tick (push.now * static_cast<double> (x)) / push.now);
        }));
        return static_cast<float> (repeat * level.now);
    }

    // `back` samples ago, before this sample is written: a curve through the four round it.
    static double read (const timelooper::TickLine& line, double back) noexcept
    {
        const auto k = static_cast<int> (back);
        const auto f = back - k;
        const double a = line.read (k - 2), b = line.read (k - 1), c = line.read (k), d = line.read (k + 1);
        return ((((0.5 * (d - a) + 1.5 * (b - c)) * f + a - 2.5 * b + 2.0 * c - 0.5 * d) * f) + 0.5 * (c - a)) * f + b;
    }

    double chance() noexcept
    {
        random = random * 1664525u + 1013904223u;
        return static_cast<double> (random >> 8) / 16777216.0;
    }

    double rate = 48000.0, motor = 0.0003, ease = 0.002, easeTick = 0.04, patchStep = 0.001, shade = 0.1;
    double delay = 14400.0, sway = 0.0, swayTo = 0.0, wander = 0.0, drift = 0.0, swing = 0.0, shake = 0.0;
    double worn = 1.0, patch = 1.0, top = 0.4, bottom = 0.02;
    Glide tone { 0.8, 0.8 }, lows { 0.55, 0.55 }, wow { 0.35, 0.35 }, flutter { 0.4, 0.4 }, wear { 0.35, 0.35 };
    Glide feedback { 0.5, 0.5 }, drive { 0.15, 0.15 }, spring, push { 1.2, 1.2 }, level { 1.0, 1.0 }, returned;
    std::array<Glide, 3> heads { Glide {}, Glide {}, Glide { 1.0, 1.0 } };
    int untilPatch = 0, at = 0, tankLeft = 0;
    bool started = false;
    std::uint32_t random = 7;
    EchoTime length;
    FourTimes four;
    std::array<Side, 2> sides;
    spaces::Springs tank;
    double tankLevel = 1.0;
};
}
