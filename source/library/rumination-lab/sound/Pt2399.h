#pragma once

#include "Chip.h"
#include "Glide.h"
#include "Hiss.h"
#include "Random.h"
#include "Wander.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <vector>

// The PT2399, the cheap delay chip in a great many pedals and modules, as a model of how it works. In and out: sound.
//
// It keeps no sound, only 45,056 single bits that go round, each saying up or down. How far up or down is worked out from the last
// few. A longer delay is the same bits spread thinner, so the steps are bigger and rougher. That is the chip's noise: it rides on
// the sound and grows with the delay time, with no place where it begins.
//
// Fitted to published measurements: distortion against delay time (datasheet, ElectroSmash) and how fast an edge can be
// (kanengomibako). The rule for the size of a step is a guess, as nobody has published it, and so are the drift and the faults.
//
// Pt2399 is the chip, with a perfect clock and no hiss. Pt2399Loose is what makes three of them real. DelayNoMore3.h uses both.
namespace rumination
{
class Pt2399
{
public:
    static constexpr int memory = 45056;
    static constexpr double full = 1.75;   // volts, as loud as it goes

    void prepare (double newRate)
    {
        rate = newRate;
        bits.resize (memory);
        clear();
    }

    // Nothing in it: up and down by turns.
    void clear() noexcept
    {
        for (std::size_t k = 0; k < bits.size(); ++k)
            bits[k] = k & 1;
        at = 0;
        phase = before = 0.0;
        writes = reads = {};
    }

    // Volts in and out. pace is how fast its clock runs: 1 is as it should, 0 is stopped. The bits stay where they are, so sound
    // already in it bends. noise() is what its comparator hears by itself, in volts, asked for once a bit.
    template <typename Noise>
    double tick (double in, double seconds, double pace, Noise&& noise) noexcept
    {
        const auto perSample = memory * std::max (0.0, pace) / (seconds * rate), apart = perSample > 0.0 ? 1.0 / (perSample * rate) : 0.0;
        auto left = 1.0, done = 0.0, sum = 0.0;
        while (left > 0.0)
        {
            const auto until = perSample > 0.0 ? (1.0 - phase) / perSample : 2.0, go = std::min (left, until);
            const auto from = reads.volts;
            reads.slide (go / rate);
            writes.slide (go / rate);
            sum += (from + reads.volts) * 0.5 * go;
            left -= go;
            done += go;
            phase += go * perSample;
            if (phase >= 1.0 - 1.0e-12)
            {
                phase = 0.0;
                const auto now = before + (in - before) * done + noise();
                const auto up = now > writes.volts, old = bits[at] != 0;
                bits[at] = up;
                at = at + 1 == bits.size() ? 0 : at + 1;
                writes.bit (up, apart);
                reads.bit (old, apart);
            }
        }
        before = in;
        return sum;
    }

private:
    // Volts a second, for the 47 nF the module uses. Fitted at 100 nF.
    static constexpr double smaller = 2.13, gentlest = 7.5 * smaller, steepest = 19451.0 * smaller;
    static constexpr double rises = 0.00022, falls = 0.00082, leak = 35.0, rail = 2.0;

    // Turns bits into volts. The same one writes, to know where it has got to, and reads.
    struct Coder
    {
        double volts = 0.0, slope = 0.0, lift = 0.0;
        unsigned last = 0;

        void slide (double seconds) noexcept { volts = std::clamp (volts + (slope - leak * volts) * seconds, -rail, rail); }
        void bit (bool up, double apart) noexcept
        {
            last = ((last << 1) | (up ? 1u : 0u)) & 7u;
            const auto run = last == 0 || last == 7;   // three alike: it isn't keeping up
            lift += ((run ? 1.0 : 0.0) - lift) * (1.0 - std::exp (-apart / (run ? rises : falls)));
            slope = (up ? 1.0 : -1.0) * (gentlest + (steepest - gentlest) * lift * lift);
        }
    };

    std::vector<std::uint8_t> bits;
    std::size_t at = 0;
    double rate = 48000.0, phase = 0.0, before = 0.0;
    Coder writes, reads;
};

// What is loose in each chip: a clock that drifts and goes wrong, and its hiss. Each has its own.
class Pt2399Loose
{
public:
    static constexpr std::size_t count = 3;
    struct Settings
    {
        // Set by ear.
        double drift = 0.0127;   // how far the clock goes, as a part of itself: mostly 0.4 of this either way
        double speed = 0.63;     // of the drift, 0 to 1
        double hiss = -68.1;     // dB. Under -90 is none
        double faults = 0.0;     // 0 is none. Then the clock lurches, and past a half it stops too, as Chip.h's does
    };

    void prepare (double rate, const Random& random) noexcept
    {
        advanceBy = tickSamples / rate;
        ease = glideOver (0.02, rate);
        ticks = 0;
        for (std::size_t k = 0; k < count; ++k)
        {
            const auto own = random.stream ("chip").stream (k);
            comparators[k] = own.stream ("comparator");
            hisses[k].set ({ Hiss::white, 0.0 });
            hisses[k].prepare (rate, own.stream ("hiss"));
            wanders[k].set ({ settings.speed, 0.5 });
            wanders[k].start (own.stream ("clock"));
            faulty[k].set ({ 0.0, breakage() });
            faulty[k].prepare (rate, own.stream ("faults"));
        }
        depth.jump();
        level.jump();
        pace.fill (1.0);
    }

    void set (const Settings& s) noexcept
    {
        settings = s;
        aim (depth, s.drift, 0.0, 0.5);
        aim (level, s.hiss < -90.0 ? 0.0 : std::pow (10.0, (s.hiss - whiteIs) / 20.0), 0.0, 1.0);
        for (auto& wander : wanders)
            wander.set ({ s.speed, 0.5 });
        for (auto& chip : faulty)
            chip.set ({ 0.0, breakage() });
    }

    void tick() noexcept
    {
        if (ticks == 0)
            for (auto& wander : wanders)
                wander.advance (advanceBy);
        ticks = (ticks + 1) % tickSamples;
        const auto d = depth.tick (ease), l = level.tick (ease);
        for (std::size_t k = 0; k < count; ++k)
        {
            faulty[k].tick();   // only its clock is used. It runs all the time, so none is never a stall left half way
            pace[k] = (1.0 + d * wanders[k].now()) * (settings.faults > 0.0 ? faulty[k].pace() : 1.0);
            hiss[k] = l * hisses[k].tick();
        }
    }

    double comparator (std::size_t k) noexcept { return 0.0002 * comparators[k].swing(); }

    std::array<double, count> pace { 1.0, 1.0, 1.0 }, hiss {};

private:
    static constexpr double whiteIs = -25.1;   // dB, Hiss.h at white

    // Where Chip.h's clock starts to go wrong, up to its worst.
    double breakage() const noexcept { return 0.2 + 0.8 * std::clamp (settings.faults, 0.0, 1.0); }

    Settings settings;
    std::array<Random, count> comparators;
    std::array<Hiss, count> hisses;
    std::array<Wander, count> wanders;
    std::array<Chip, count> faulty;
    Glide depth, level;
    double advanceBy = 0.0, ease = 1.0;
    int ticks = 0;
};
}
