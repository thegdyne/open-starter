#pragma once

#include "Glide.h"
#include "Seed.h"
#include <algorithm>
#include <cmath>

namespace rumination
{
// Lungs, and the pressure they make. They empty as they are blown, faster when blown harder, and a breath is taken:
//   when the breath is let go, if some was used; when a note is chosen and nothing is blowing, as a player gets ready;
//   between two notes, when they are getting low; and when they are empty, whatever is being played.
// Pressures are parts of the one that shuts the reed. From Wind (sketch 8, where it is measured and why).
// Each block of controls: run(), then aim(). Each fast step (fastSteps a sample): tick().
class Breath
{
public:
    struct Settings
    {
        double least = 0.17, hardest = 1.32;   // the pressure just above nothing, and with the hand right up
        double most = 1.42, bend = 1.3;
        double catches = 0.85;   // the most a note can start at: much past it a reed is blown shut and never starts
        double slips = 0.85;     // where the breath is held while the lip slips
    };

    // What is wanted of the lungs.
    struct Wants
    {
        bool blowing = false;
        bool moved = false;     // another note was chosen
        double drains = 0.1;    // how much of the lungs goes in a second of blowing
        bool endless = false;   // breathing in through the nose while blowing from the cheeks: they never empty
        bool itself = false;    // something else decides when it breathes in, with take()
    };

    // How hard to blow. lean, drift, shift and lasted are Movement's.
    struct Aim
    {
        double hand = 0.0, part = 1.0;   // the fader, and how much of it is wanted now
        double lean = 1.0, drift = 0.0, shift = 0.0, lasted = 0.0;
        double alive = 0.0;              // how much drift shakes it
        double slow = 0.0;               // seconds longer to build up
        bool rings = false;              // the tube is ringing
        bool slipping = false;           // the lip is slipping on the reed
    };

    void prepare (double sampleRate, const Settings& chosen) noexcept
    {
        fast = sampleRate * fastSteps;
        set = chosen;
        intake = {};
        isFresh = isBlown = isFlowing = isTaking = hasBegun = isBack = false;
        air = 1.0;
        shakes = suck = fader = wanted = goal = eases = pressure = 0.0;
        hardness = 0.5;
    }

    // Breathes in for about this long, until the lungs are at `to`. forced: it stops the note, which starts again after it.
    void take (double seconds, double to, bool forced, double wait, Chance& luck) noexcept
    {
        intake.on = true;
        intake.time = -wait;
        intake.seconds = seconds * (0.9 + 0.2 * luck.next());
        intake.from = air;
        intake.to = to;
        intake.forced = forced;
        intake.tone = 0.9 + 0.2 * luck.next();
        isFresh = true;
    }
    void clear() noexcept
    {
        isFresh = false;
        intake.on = false;
    }

    void run (double seconds, const Wants& wants, Chance& luck) noexcept
    {
        hasBegun = wants.blowing && ! isBlown;
        isBack = false;
        if (hasBegun)
        {
            if (! intake.forced)
                intake.on = false;
            air = std::max (0.3, air);
        }
        if (! wants.blowing)
            intake.forced = false;
        if (! wants.itself)
            breatheIfNeeded (wants, luck);
        isBlown = wants.blowing;
        isTaking = intake.on && intake.forced;

        if (wants.blowing && ! isTaking)
        {
            isFresh = false;
            air = wants.endless ? 1.0 : std::max (0.0, air - seconds * wants.drains);
        }
        else if (! wants.blowing && ! intake.on)
            air = std::min (1.0, air + seconds / 2.5);

        suck = 0.0;
        if (intake.on)
            breatheIn (seconds);
        isFlowing = wants.blowing && ! isTaking;
        shakes = wants.endless || wants.itself ? 0.0 : std::max (0.0, 1.0 - air / 0.16);
    }

    void aim (double seconds, const Aim& at) noexcept
    {
        fader += (at.hand - fader) * (1.0 - std::exp (-seconds / 0.025));   // a controller has 128 steps
        hardness = std::max (at.hand * at.part, 0.0);
        wanted = isFlowing ? strengthOf (fader * at.part * (1.0 - 0.3 * shakes) * at.lean) : 0.0;
        const auto alive = std::min (set.most, wanted * (1.0 + (at.alive + 0.12 * shakes) * at.drift - 0.1 * at.shift));
        // A reed blown shut stays shut, and the note would never come back. A player feels it and eases off, so until the
        // tube is ringing the breath goes no higher than a note can start at. The same while a lip slips.
        goal = alive;
        if (! at.rings)
            goal = std::min (goal, set.catches);
        if (at.slipping)
            goal = std::min (goal, set.slips);
        const auto takes = goal > pressure ? 0.04 + at.slow : isFlowing ? 0.04 : isTaking ? 0.03 : 0.06 + 0.1 * at.lasted;
        eases = glideOver (takes, fast);
    }

    double tick() noexcept { return pressure += (goal - pressure) * eases; }

    double mouth() const noexcept { return pressure; }       // the pressure now
    double asked() const noexcept { return wanted; }         // the pressure wanted, before it wanders. 0 when nothing flows
    double blows() const noexcept { return hardness; }       // how hard, 0 to 1, for the tongue
    double pushed (double part) const noexcept { return fader * part; }
    double lungs() const noexcept { return air; }            // 0 to 1
    double sucks() const noexcept { return suck; }           // how hard it breathes in, for Noise
    double tone() const noexcept { return intake.on ? intake.tone : 1.0; }
    bool flows() const noexcept { return isFlowing; }
    bool taking() const noexcept { return isTaking; }        // a breath that stops the note
    bool breathing() const noexcept { return intake.on; }    // any breath in, or one about to be
    bool fresh() const noexcept { return isFresh; }          // it has breathed in and not blown since
    bool begun() const noexcept { return hasBegun; }         // it started blowing in this block
    bool back() const noexcept { return isBack; }            // a breath that stopped the note is over: tongue it again
    double intakeTime() const noexcept { return intake.time; }

private:
    struct Intake
    {
        bool on = false, forced = false;
        double time = 0.0, seconds = 0.3, from = 0.0, to = 1.0, tone = 1.0;
    };

    double strengthOf (double v) const noexcept { return v <= 0.002 ? 0.0 : set.least + (set.hardest - set.least) * std::pow (v, set.bend); }

    void breatheIfNeeded (const Wants& wants, Chance& luck) noexcept
    {
        if (wants.blowing && ! intake.on && ! wants.endless)
        {
            if (wants.moved && air < 0.45)
                take (0.27, std::max (0.85, air), true, 0.05, luck);
            else if (air <= 0.0)
                take (0.42, 1.0, true, 0.05, luck);
        }
        if (! wants.blowing && isBlown && air < 0.8 && ! intake.on)
            take (0.22 + 0.3 * (1.0 - air), 1.0, false, 0.16, luck);
        if (! wants.blowing && wants.moved && ! isFresh && ! intake.on)
            take (0.34, 1.0, false, 0.0, luck);
    }

    void breatheIn (double seconds) noexcept
    {
        intake.time += seconds;
        const auto through = intake.time / intake.seconds;
        if (through > 0.0)
        {
            const auto arch = std::max (0.0, std::sin (3.141592653589793 * std::min (1.0, std::pow (through, 0.8))));
            suck = std::pow (arch, 0.8) * (0.55 + 0.45 * std::min (1.0, intake.seconds / 0.4));
            air = std::max (air, intake.from + (intake.to - intake.from) * std::min (1.0, through));
        }
        if (through >= 1.0)
        {
            isBack = intake.forced;
            intake.on = false;
        }
    }

    Settings set;
    Intake intake;
    double fast = 96000.0;
    double air = 1.0, shakes = 0.0, suck = 0.0, fader = 0.0, hardness = 0.5, wanted = 0.0, goal = 0.0, eases = 0.0, pressure = 0.0;
    bool isFresh = false, isBlown = false, isFlowing = false, isTaking = false, hasBegun = false, isBack = false;
};
}
