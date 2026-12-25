#pragma once

#include "Glide.h"
#include "Seed.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace rumination
{
// Everything that moves a note and nothing that makes it: slurs, leaps, vibrato, how it leans in and gives way. From Wind,
// measured on a real duduk swing by swing.
// Vibrato is never steady. It comes in surges of half a second to a second and a half, each smaller than the last, so a long
// note comes to rest. A note starts straight, for anything from a moment to three seconds.
// tone() goes with cents(): as the pitch rises, every overtone has to fall, the high ones most. If some rise while others
// fall, it is heard as a mouth changing vowel, like a singing machine. So use both.
// Each block of controls: note(), then run(). Each sample: tick().
class Movement
{
public:
    struct Depth
    {
        double midi = 60.0, cents = 0.0;
    };

    struct Settings
    {
        double step = 2.5;       // semitones: more than this is a leap, at the bottom of a dip, and not a slide
        double swap = 0.045;     // seconds a leap's dip takes
        double rate = 5.6;       // swings a second
        double scoop = -22.0;    // cents a new breath starts at
        // Vibrato by note, going up: cents each way at the player's lip. A little less reaches the note. A duduk's.
        std::array<Depth, 9> deep { Depth { 45.0, 6.0 }, Depth { 55.0, 8.0 }, Depth { 60.0, 13.0 }, Depth { 62.0, 16.0 }, Depth { 64.0, 25.0 }, Depth { 67.0, 33.0 }, Depth { 69.0, 34.0 }, Depth { 70.0, 40.0 }, Depth { 81.0, 40.0 } };
    };

    struct Now
    {
        int picked = 60;        // the note wanted
        bool flows = false;     // Breath's
        double amount = 1.0;    // vibrato: 1 is the real player's, 0 none
        double alive = 2.0;     // cents the slow wandering moves it
        bool tires = true;      // a held note slowly gives way
    };

    void prepare (double sampleRate, const Settings& chosen) noexcept
    {
        rate = sampleRate;
        set = chosen;
        v = {};
        current = pending = 0;
        heldFor = since = lastedFor = shifted = leapSize = wander = wanderTo = wanderFor = bend = colour = 0.0;
        swapped = leaning = 1.0;
        isJumping = false;
        shiftFades = std::exp (-1.0 / (0.045 * rate));
        swapSteps = 1.0 / (set.swap * rate * fastSteps);
    }

    void begin() noexcept { heldFor = 0.0; }   // a new breath, or a tongued note

    // mayChange: false while a breath is taken before the new note.
    void note (double seconds, int picked, bool flows, bool mayChange) noexcept
    {
        isJumping = false;
        if (flows && heldFor <= 0.0)
            since = 0.0;
        heldFor = flows ? heldFor + seconds : 0.0;
        if (flows)
            lastedFor = std::min (1.0, since / 1.5);   // a long note is let go more slowly than a short one
        if (! mayChange)
            return;

        const auto sounding = flows && current != 0;
        const auto far = std::abs (static_cast<double> (picked - current));
        const auto leaps = sounding && far > set.step;
        if (leaps && pending != picked)
        {
            if (pending == 0 || swapped >= 1.0)
                swapped = 0.0;
            pending = picked;
            leapSize = std::min (1.0, 0.5 + far / 14.0);
        }
        if (leaps && swapped < 0.2)
            return;   // the bottom of the dip is still to come
        if (current != picked)
        {
            if (sounding)
            {
                shifted = 1.0;
                isJumping = leaps;
            }
            since = 0.0;
        }
        current = picked;
        pending = 0;
    }

    void run (double seconds, const Now& now, Chance& chance) noexcept
    {
        wanderFor -= seconds;
        if (wanderFor <= 0.0)
        {
            wanderTo = 2.0 * chance.next() - 1.0;
            wanderFor = 0.12 + 0.5 * chance.next();
        }
        wander += (wanderTo - wander) * (1.0 - std::exp (-seconds / 0.18));
        since += seconds;
        const auto cents = vibrato (seconds, current != 0 ? current : now.picked, now, chance);
        // A little under at first, full after about half a second, and a held one slowly gives way: nobody keeps a note at
        // full strength.
        leaning = 1.0 - 0.13 * std::exp (-since / 0.28);
        if (now.tires)
            leaning *= 1.0 - 0.2 * (1.0 - std::exp (-std::max (0.0, since - 1.3) / 2.2));
        bend = cents + now.alive * wander + set.scoop * std::exp (-heldFor / 0.06);
    }

    void tick() noexcept
    {
        shifted *= shiftFades;
        for (int i = 0; i < fastSteps; ++i)
            if (swapped < 1.0)
                swapped = std::min (1.0, swapped + swapSteps);
    }

    int midi() const noexcept { return current; }              // the note now, 0 before the first
    double cents() const noexcept { return bend; }             // how far off it is now
    double tone() const noexcept { return colour; }            // cents of vibrato, as the tube follows it: for the overtones
    double lean() const noexcept { return leaning; }           // for Breath::Aim, and the next three
    double drift() const noexcept { return wander; }
    double shift() const noexcept { return shifted; }          // 1 as the fingers move, then gone in about 0.1 s
    double lasted() const noexcept { return lastedFor; }
    double held() const noexcept { return heldFor; }
    bool jumps() const noexcept { return isJumping; }          // give it to Tube::to
    // How loud a leap leaves what is heard: 1 when there is none.
    double dip (double depth) const noexcept
    {
        if (swapped >= 1.0)
            return 1.0;
        const auto arch = std::sin (3.141592653589793 * std::sqrt (swapped));
        return 1.0 - depth * leapSize * arch * arch;
    }

private:
    struct Vibrato
    {
        double time = 0.0, wait = 0.0, from = 0.0, to = 0.0, took = 1.0, at = 0.0, depth = 0.0, one = 1.0, spin = 0.0, ease = 0.0, cycles = 0.0, speed = 5.0;
        int surge = 0, note = 0;
        bool live = false;
    };

    double deepest (double midi) const noexcept
    {
        std::size_t i = 0;
        while (i + 2 < set.deep.size() && set.deep[i + 1].midi < midi)
            ++i;
        const auto &under = set.deep[i], &over = set.deep[i + 1];
        return under.cents + (over.cents - under.cents) * std::clamp ((midi - under.midi) / (over.midi - under.midi), 0.0, 1.0);
    }

    // One swing: a short squeeze upwards and a slack rest, not a sine. On a deep one the peaks go about twice as far above
    // the note as the dips go below; a shallow one is rounder. It leaves the note's average where it was.
    static double squeeze (double turned, double sharp) noexcept
    {
        return 2.0 * std::pow (0.5 - 0.5 * std::cos (6.283185307179586 * turned), sharp) - std::pow (sharp, -0.42);
    }

    double vibrato (double seconds, int midi, const Now& now, Chance& chance) noexcept
    {
        if (now.flows && (! v.live || midi != v.note))   // a new note. After a slur it comes sooner
        {
            const auto r = chance.next();
            v.wait = (v.live ? 0.7 : 1.0) * (0.25 + 0.5 * r + (r > 0.8 ? 5.0 * (r - 0.8) : 0.0));
            v.time = v.to = v.at = v.cycles = 0.0;
            v.from = v.depth * 0.3;
            v.took = 0.15;
            v.surge = 0;
            v.note = midi;
        }
        v.live = now.flows;
        v.time += seconds;
        v.at += seconds;
        if (v.time > v.wait && v.at >= v.took)
        {
            v.from = v.to;
            v.at = 0.0;
            if (v.surge % 2 == 0)
            {
                const auto most = std::max (0.3, std::pow (0.85, v.surge / 2));   // each surge less than the one before
                v.to = most * chance.between (0.8, 1.15);
                v.took = chance.between (0.45, 0.95);
            }
            else
            {
                v.to *= chance.between (0.3, 0.6);
                v.took = chance.between (0.35, 0.8);
            }
            ++v.surge;
        }
        const auto p = std::min (1.0, v.at / v.took), goes = v.from + (v.to - v.from) * p * p * (3.0 - 2.0 * p);
        v.depth += ((now.flows ? goes : 0.0) - v.depth) * (1.0 - std::exp (-seconds / (now.flows ? 0.04 : 0.12)));

        const auto half = static_cast<int> (v.spin * 2.0);
        v.spin += seconds * v.speed;
        if (static_cast<int> (v.spin * 2.0) != half)   // no two swings are the same size, or quite the same length
        {
            v.one = chance.between (0.84, 1.16);
            v.speed = (set.rate - std::exp (-v.cycles / 2.5)) * chance.between (0.94, 1.06);
            if (v.depth > 0.1)
                v.cycles += 0.5;
        }
        if (v.spin >= 1.0)
            v.spin -= 1.0;
        const auto cents = deepest (midi) * now.amount * v.depth * v.one * squeeze (v.spin, 1.0 + 1.3 * std::min (1.0, v.depth));
        const auto eases = 1.0 - std::exp (-seconds / 0.011);   // the tone changes when the pitch does: the tube takes this long
        v.ease += (cents - v.ease) * eases;
        colour += (v.ease - colour) * eases;
        return cents;
    }

    Settings set;
    Vibrato v;
    double rate = 48000.0;
    int current = 0, pending = 0;
    double heldFor = 0.0, since = 0.0, lastedFor = 0.0, shifted = 0.0, shiftFades = 0.0, swapped = 1.0, swapSteps = 0.0, leapSize = 0.0;
    double wander = 0.0, wanderTo = 0.0, wanderFor = 0.0, bend = 0.0, colour = 0.0, leaning = 1.0;
    bool isJumping = false;
};
}
