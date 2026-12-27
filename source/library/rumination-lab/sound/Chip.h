#pragma once

#include "Biquad.h"
#include "Clicks.h"
#include "Glide.h"
#include "Random.h"
#include "Wander.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// An early delay chip with nothing going in, its clock turned down far past where it was meant to run.
//
// It keeps sound as 45,056 single bits, each saying up or down. With nothing to keep they go up, down, up, down, and that is a
// whine at half the speed of its clock. The slower the clock, the longer one trip through the memory, and the lower the whine.
//
//   Clock      1 is a trip of 2 seconds and a whine at 11 kHz. 0 is a trip of a minute and 375 Hz (tripSeconds, whineHz)
//   Breakage   0 is only the whine and a little grit. Then bad places in the memory, heard as clunks that come round once a
//              trip; past 0.2 zipper, as the clock lurches and comes back in steps; past 0.6 the clock stops dead, and starts again.
//              Each comes in small and grows to its worst at 1
//
// The memory, the whine and the way a run of the same bits makes bigger and bigger steps are how the chip works. All of Breakage
// is by ear: players describe zipper, clunks and stalls, and nobody has published measurements.
//
// Mono. A NoiseSource (NoiseSource.h): moves() jumps with each clunk and holds, through a stall too. pace() is its clock alone,
// to drive another clock with: 1 when all is well, 0 in a stall, and from about 0.2 to 4.6 as it lurches.
namespace rumination
{
class Chip
{
public:
    static constexpr int memory = 45056;

    struct Settings
    {
        double clock = 0.7;
        double breakage = 0.3;
    };

    static double tripSeconds (double clock) noexcept { return 60.0 * std::pow (30.0, -std::clamp (clock, 0.0, 1.0)); }
    static double whineHz (double clock) noexcept { return memory / (2.0 * tripSeconds (clock)); }

    void prepare (double newRate, Random newRandom) noexcept
    {
        rate = newRate;
        random = newRandom;
        // A stream each: how fast the clock goes must not change when it stalls.
        clunks = random.stream ("clunks");
        lurches = random.stream ("lurches");
        stalls = random.stream ("stalls");
        wander.set ({ 0.6, 0.5 });
        wander.start (random.stream ("clock"));
        ease = glideOver (0.02, rate / tickSamples);
        centre = filterAt (15.0, rate);
        leak = std::exp (-35.0 / (rate * times));
        for (std::size_t k = 0; k < tops.size(); ++k)
        {
            tops[k].lowPass (rate * times, 17000.0, k == 0 ? 0.5176 : k == 1 ? 0.7071 : 1.9319);
            tops[k].reset();
        }
        // Its bad places, the same ones every trip. The first few are found first as Breakage goes up.
        auto places = random.stream ("places");
        for (auto& p : bad)
        {
            p.from = static_cast<int> (places.pick (memory));
            p.length = static_cast<int> (std::min (400.0, places.around (26.0, 0.8)));
            p.stuck = places.chance (0.65);
        }
        at = run = 0;
        last = false;
        phase = volts = slope = lift = middle = held = 0.0;
        lurch = 0.0;
        lurchFor = stallFor = 0.0;
        lurchLasts = paceNow = 1.0;
        untilLurch = lurches.wait (1.0);
        untilStall = 0.5 + stalls.wait (1.5);
        ticks = 0;
        clock.jump();
        breakage.jump();
        control();
    }

    void set (const Settings& s) noexcept
    {
        aim (clock, s.clock, 0.0, 1.0);
        aim (breakage, s.breakage, 0.0, 1.0);
    }

    float tick() noexcept
    {
        if (ticks == 0)
            control();
        ticks = (ticks + 1) % tickSamples;

        auto x = 0.0;
        for (int k = 0; k < times; ++k)
        {
            auto left = 1.0;
            while (perStep > 0.0 && phase + left * perStep >= 1.0)
            {
                const auto went = (1.0 - phase) / perStep;
                volts += slope * went * perStep;
                left -= went;
                phase = 0.0;
                bit();
            }
            phase += left * perStep;
            volts = std::clamp ((volts + slope * left * perStep) * leak, -1.0, 1.0);
            x = volts;
            for (auto& top : tops)
                x = top.tick (x);
        }
        middle += (x - middle) * centre;
        return static_cast<float> (underOne ((x - middle) * level));
    }

    // -1 to 1.
    double moves() const noexcept { return held; }
    double pace() const noexcept { return paceNow; }

private:
    static constexpr int times = 4;   // the whine has corners, so it is worked out this many times a sample

    struct Place
    {
        int from = 0, length = 0;
        bool stuck = false;
    };

    void bit() noexcept
    {
        at = at + 1 == memory ? 0 : at + 1;
        auto up = (at & 1) != 0;
        for (std::size_t k = 0; k < badCount; ++k)
            if (const auto in = at - bad[k].from; in >= 0 && in < bad[k].length)
            {
                if (in == 0)
                    held = clunks.swing();
                up = bad[k].stuck ? (k & 1) != 0 : random.chance (0.5);
            }
        if (random.chance (flips))
            up = ! up;
        run = up == last ? std::min (run + 1, 1000) : 1;
        last = up;
        // Four alike and it takes bigger steps, to catch up with a sound that isn't there.
        lift += ((run >= 4 ? 1.0 : 0.0) - lift) * (run >= 4 ? 0.3 : 0.09);
        slope = (up ? 1.0 : -1.0) * 0.16 * (1.0 + 2.5 * lift * lift);
    }

    void control() noexcept
    {
        clock.tick (ease);
        breakage.tick (ease);
        const auto seconds = tickSamples / rate, b = breakage.now;
        wander.advance (seconds);
        flips = 0.00002 + 0.02 * b * b * b;
        badCount = static_cast<std::size_t> (std::lround (b * static_cast<double> (bad.size())));

        // Each waits only while Breakage is up enough for it, so turning it up doesn't set one off at once.
        if (b > 0.2 && (untilLurch -= seconds) <= 0.0)
        {
            lurch = (b - 0.2) / 0.8 * lurches.between (0.6, 2.2) * (lurches.chance (0.65) ? -1.0 : 1.0);
            lurchFor = lurchLasts = lurches.between (0.12, 0.6);
            untilLurch = lurchFor + lurches.wait (3.4 - 2.8 * b);
            held = lurches.swing();
        }
        lurchFor = std::max (0.0, lurchFor - seconds);
        // Back in steps, not a slide: that is the zipper.
        const auto octaves = lurchFor > 0.0 ? lurch * std::ceil (12.0 * lurchFor / lurchLasts) / 12.0 : 0.0;

        if (b > 0.6 && (untilStall -= seconds) <= 0.0)
        {
            const auto grown = (b - 0.6) / 0.4;
            stallKick = 0.25 + 0.75 * grown;
            stallFor = std::min (2.5, stalls.around (0.4, 0.7)) * (0.08 + 0.92 * grown);
            untilStall = stallFor + stalls.wait (5.5 - 4.5 * b);
            volts = (stalls.chance (0.5) ? 0.9 : -0.9) * stallKick;
            held = stalls.swing();
        }
        if (stallFor > 0.0 && (stallFor -= seconds) <= 0.0)
        {
            volts = (volts > 0.0 ? -0.7 : 0.7) * stallKick;
            held = stalls.swing();
        }

        paceNow = stallFor > 0.0 ? 0.0 : (1.0 + 0.006 * wander.now()) * std::exp2 (octaves);
        perStep = memory / tripSeconds (clock.now) * paceNow / (rate * times);
        const auto place = clock.now * static_cast<double> (evenly.size() - 1);
        const auto i = std::min (static_cast<std::size_t> (place), evenly.size() - 2);
        level = std::lerp (evenly[i], evenly[i + 1], place - static_cast<double> (i)) * (1.0 - (0.24 + 0.32 * clock.now) * b);
    }

    // How loud each Clock is made so that all are equally loud (ITU-R BS.1770). tests/NoiseSources.cpp holds it.
    static constexpr std::array<double, 5> evenly { 1.867, 1.755, 1.294, 1.175, 1.178 };

    Random random, clunks, lurches, stalls;
    Wander wander;
    std::array<Biquad, 3> tops;
    std::array<Place, 24> bad {};
    std::size_t badCount = 0;
    Glide clock { 0.7, 0.7 }, breakage { 0.3, 0.3 };
    double rate = 48000.0, ease = 1.0, centre = 0.0, leak = 1.0, flips = 0.0, level = 1.0;
    double phase = 0.0, perStep = 0.0, volts = 0.0, slope = 0.0, lift = 0.0, middle = 0.0, held = 0.0, paceNow = 1.0;
    double lurch = 0.0, lurchFor = 0.0, lurchLasts = 1.0, untilLurch = 0.0, stallFor = 0.0, stallKick = 1.0, untilStall = 0.0;
    int at = 0, run = 0, ticks = 0;
    bool last = false;
};
}
