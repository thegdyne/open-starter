#pragma once

#include "Breakup.h"
#include "Drive.h"
#include "Frame.h"
#include "Glide.h"
#include "Pt2399.h"
#include "Random.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <vector>

namespace rumination
{
// Three dirty delays in a ring, each with its own way in and out. The wiring is that of Delay No More 3, a module by Andrew
// Fitch of Nonlinearcircuits, traced from the schematic in its build guide. The sound is Sloth No More's, sample for sample:
// Grit drives what goes in, then makes each delay duller and its chip slower, and past 1200 ms a delay breaks up (Breakup.h).
//
// Each delay goes three ways, all counted from the delay it leaves:
//   feedback  back into itself                              (the module's FEEDBACK)
//   back      into the one before: 2 to 1, 3 to 2, 1 to 3   (its FB-1)
//   pass      on into the next: 1 to 2, 2 to 3, 3 to 1      (no knob on the module: always on, unless its second row is plugged)
// They are plain gains, 1 being as loud as it came out. All at 0, as it starts, it is three delays that know nothing of each
// other. A ring whose gains multiply to over 1 howls by itself, safely: what goes into a delay can't pass 1.
//
// Chip brings in the PT2399 itself (Pt2399.h): its noise, which grows with the delay time, a clock that drifts, and faults. At 0, as
// it starts, there is none of it, and the sound is Sloth No More's.
//
// Sockets: three sounds in, three out. It gives only the repeats, never the sound that went in, and levels and pans are up to whoever loads it. Anything may be
// moved: call set() every tickSamples. A change of time glides, bending what is in the delay.
class DelayNoMore3
{
public:
    static constexpr std::size_t count = 3;
    static constexpr double shortest = 20.0, longest = 2600.0;   // ms
    using Three = std::array<double, count>;

    struct Settings
    {
        Three ms { 240.0, 360.0, 540.0 };
        Three feedback {}, back {}, pass {};   // 0 to 2
        double grit = 0.25;                    // 0 to 1, for all three
        double chip = 0.0;                     // 0 to 1: from Sloth No More's delays to the chip's
        Pt2399Loose::Settings loose;           // how the chip drifts, hisses and goes wrong. Nothing with chip at 0
    };

    // The module's links, worked out from its resistors: into 1 is about half as strong as into 2 and 3. Together they come
    // to 3.7 times round the ring, so it howls. Two of the real ones are upside down too, which isn't done here.
    static constexpr Three wiredPass { 1.94, 1.94, 0.99 };

    // Sloth No More's way of working all three from two knobs, 0 to 1. Feedback is how long it goes on, and Cross how much of
    // that goes to the next delay and not to itself. Up to 80% the gain round any loop is never above Feedback, so the repeats
    // always die away; from there it climbs past 1. One into the next: only delay 1 should be given the sound.
    static void together (Settings& s, double feedback, double cross, bool oneIntoTheNext) noexcept
    {
        const auto danger = std::clamp ((feedback - 0.8) / 0.2, 0.0, 1.0);
        const auto all = feedback * 1.04 + 0.25 * danger * danger, own = all * (1.0 - cross);
        const auto held = std::pow (std::max (0.02, 1.0 - own), 3.0 * (1.0 - danger));
        s.feedback = { own, own, own };
        s.back = {};
        s.pass = oneIntoTheNext ? Three { 1.0, 1.0, all * cross * held } : Three { all * cross, all * cross, all * cross };
    }

    // Starts at the last settings given, without gliding to them. Copies with different seeds have different noise.
    void prepare (double newRate, std::uint32_t seed = 0)
    {
        rate = newRate;
        const auto length = static_cast<std::size_t> (rate * 2.8);
        for (auto& stage : stages)
        {
            stage = {};
            stage.line.assign (length, 0.0f);
            stage.breakup.prepare (rate, ++seed);
        }
        quick = glideOver (0.015, rate);
        slow = glideOver (0.12, rate);
        blocker = 1.0 - 2.0 * std::numbers::pi * 20.0 / rate;
        quieter = std::pow (0.9999, 48000.0 / rate);
        set (settings);
        for (auto& drive : drives)
            drive.prepare (rate);
        makeUp.jump();
        chip.jump();
        chipDull = 1.0 - std::exp (-2.0 * std::numbers::pi * 16000.0 / rate);
        awake = false;
        for (auto& stage : stages)
        {
            stage.real.prepare (rate);
            stage.breakup.jump();
            for (auto* glide : { &stage.time, &stage.feedback, &stage.back, &stage.pass })
                glide->jump();
        }
    }

    // The chips' own random numbers (Random.h), so two of these never drift alike. Before prepare.
    void start (const Random& from) noexcept { random = from; }

    void set (const Settings& s) noexcept
    {
        settings = s;
        aim (chip, s.chip, 0.0, 1.0);
        loose.set (s.loose);
        const auto grit = std::clamp (s.grit, 0.0, 1.0);
        const auto push = 1.0 + grit * grit * 14.0;
        for (auto& drive : drives)
            drive.set ({ static_cast<float> (20.0 * std::log10 (push)) });
        makeUp.to = std::pow (push, -0.6);
        clocked = std::min (1.0, 48000.0 * (1.0 - 0.86 * grit) / rate);
        rough = std::clamp (grit * 1.5 - 0.15, 0.0, 1.0);
        const auto brightest = 10500.0 * std::pow (0.2, grit);

        for (std::size_t k = 0; k < count; ++k)
        {
            auto& stage = stages[k];
            const auto ms = std::clamp (s.ms[k], shortest, longest);
            stage.time.to = ms * 0.001 * rate;
            stage.feedback.to = std::clamp (s.feedback[k], 0.0, 2.0);
            stage.back.to = std::clamp (s.back[k], 0.0, 2.0);
            stage.pass.to = std::clamp (s.pass[k], 0.0, 2.0);
            stage.dull = 1.0 - std::exp (-2.0 * std::numbers::pi * brightest / (1.0 + ms / 1600.0) / rate);
            stage.breakup.set (ms);
        }
    }

    // What goes into each, and what comes out of each. The drive is 48 samples late, so the first repeat is too: about 1 ms.
    Three tick (const Three& in) noexcept
    {
        const auto first = drives[0].tick ({ static_cast<float> (in[0]), static_cast<float> (in[1]) });
        const auto last = drives[1].tick ({ static_cast<float> (in[2]), 0.0f });
        const auto up = makeUp.tick (quick);
        const Three driven { static_cast<double> (first.left) * up, static_cast<double> (first.right) * up, static_cast<double> (last.left) * up };

        // They hear each other as they were a sample ago, so the order they are worked out in doesn't matter.
        Three into;
        for (std::size_t k = 0; k < count; ++k)
        {
            auto& stage = stages[k];
            stage.feedback.tick (quick);
            stage.back.tick (quick);
            stage.pass.tick (quick);
        }
        for (std::size_t k = 0; k < count; ++k)
        {
            const auto &own = stages[k], &before = stages[(k + 2) % count], &after = stages[(k + 1) % count];
            into[k] = driven[k] + own.out * own.feedback.now + before.out * before.pass.now + after.out * after.back.now;
        }
        const auto real = chip.tick (quick);
        wake (real > 1.0e-5);
        if (awake)
            loose.tick();

        Three out;
        for (std::size_t k = 0; k < count; ++k)
        {
            out[k] = run (stages[k], into[k]);
            if (awake)
                stages[k].out = out[k] += (realOut (k, into[k]) - out[k]) * real;
            stages[k].loud = std::max (stages[k].loud * quieter, std::abs (out[k]));
        }
        return out;
    }

    // For a page: where a delay's time has got to, in ms, and how loud it is.
    double ms (std::size_t k) const noexcept { return stages[k].time.now / rate * 1000.0; }
    double loud (std::size_t k) const noexcept { return stages[k].loud; }

    // And how fast its chip's clock runs just now: 1 is as it should, 0 is stopped.
    double pace (std::size_t k) const noexcept { return awake ? loose.pace[k] : 1.0; }

private:
    struct Stage
    {
        std::vector<float> line;
        std::size_t at = 0;
        Breakup breakup;
        Glide time, feedback, back, pass;   // time in samples
        double dull = 1.0, phase = 0.0, held = 0.0, low = 0.0, lastLow = 0.0, own = 0.0, out = 0.0, loud = 0.0;
        Pt2399 real;
        double realLow = 0.0, realLast = 0.0, realOwn = 0.0;
    };

    // With Chip at 0 the chips don't run. They start empty, so nothing old comes out of them.
    void wake (bool now) noexcept
    {
        if (now == awake)
            return;
        awake = now;
        if (! now)
            return;
        loose.prepare (rate, random);
        for (auto& stage : stages)
        {
            stage.real.clear();
            stage.realLow = stage.realLast = stage.realOwn = 0.0;
        }
    }

    // The same thing going in, through the chip: then its hiss, the little filter after it, and a DC blocker.
    double realOut (std::size_t k, double in) noexcept
    {
        auto& stage = stages[k];
        const auto volts = stage.real.tick (Pt2399::full * std::tanh (in), stage.time.now / rate, loose.pace[k], [&] { return loose.comparator (k); });
        stage.realLow += (volts / Pt2399::full + loose.hiss[k] - stage.realLow) * chipDull;
        stage.realOwn = stage.realLow - stage.realLast + blocker * stage.realOwn;
        stage.realLast = stage.realLow;
        if (! isSane (stage.realOwn))
        {
            stage.real.clear();
            stage.realOwn = stage.realLow = stage.realLast = 0.0;
        }
        return stage.realOwn;
    }

    double run (Stage& stage, double in) const noexcept
    {
        stage.line[stage.at] = static_cast<float> (std::tanh (in));
        const auto late = stage.breakup.tick (read (stage, stage.time.tick (slow)));
        stage.at = stage.at + 1 < stage.line.size() ? stage.at + 1 : 0;

        // The chip: a sample and hold, then the low-pass and a DC blocker.
        stage.phase += clocked;
        if (stage.phase >= 1.0)
        {
            stage.phase -= 1.0;
            stage.held = late;
        }
        stage.low += (late + (stage.held - late) * rough - stage.low) * stage.dull;
        stage.own = stage.low - stage.lastLow + blocker * stage.own;
        stage.lastLow = stage.low;
        if (! isSane (stage.own))
        {
            stage.own = stage.low = stage.lastLow = stage.held = 0.0;
            stage.breakup.clear();
        }
        return stage.out = stage.own;
    }

    // This many samples back, between samples (Hermite).
    static double read (const Stage& stage, double behind) noexcept
    {
        const auto length = stage.line.size();
        auto place = static_cast<double> (stage.at) - behind;
        if (place < 0.0)
            place += static_cast<double> (length);
        const auto i = std::min (static_cast<std::size_t> (std::max (0.0, place)), length - 1);
        const auto f = place - static_cast<double> (i);
        const auto sample = [&] (std::size_t k) { return static_cast<double> (stage.line[k % length]); };
        const auto a = sample (i + length - 1), b = sample (i), c = sample (i + 1), d = sample (i + 2);
        const auto m = 0.5 * (c - a), n = a - 2.5 * b + 2.0 * c - 0.5 * d, o = 0.5 * (d - a) + 1.5 * (b - c);
        return ((o * f + n) * f + m) * f + b;
    }

    Settings settings;
    double rate = 48000.0, quick = 0.001, slow = 0.0002, blocker = 0.997, quieter = 0.9999;
    double clocked = 1.0, rough = 0.0, chipDull = 1.0;
    bool awake = false;
    Random random { 2399 };
    Pt2399Loose loose;
    Glide chip;
    std::array<Drive, 2> drives;   // each takes two: 1 and 2, then 3
    Glide makeUp;
    std::array<Stage, count> stages;
};
}
