#pragma once

#include "Glide.h"
#include "Seed.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace rumination
{
// Air that isn't note. The hiss comes in bursts as the reed lets the air through, not as a steady layer: on a real duduk it
// is 35 to 45 dB under the note, most of it from 2 to 4 kHz. Round it, a puff before the reed catches, a breath of it as the
// fingers move, and what is left after the note ends. The breath in is air rushing through the mouth, so noise with the
// mouth's own resonances in it. From Wind; the breath's colour is from Werner and others (JSLHR 2023).
// Each block of controls: run(). Each sample: tick(), then into() for the exciter at each fast step, then out().
class Noise
{
public:
    struct Resonance
    {
        double hz = 1000.0, q = 1.0, level = 0.0;
    };

    struct Settings
    {
        double hiss = 2.0;
        std::array<Resonance, 3> mouth { Resonance { 520.0, 1.2, 1.0 }, Resonance { 1450.0, 2.0, 0.8 }, Resonance { 2500.0, 2.4, 0.3 } };
    };

    struct Now
    {
        double amount = 0.35;   // how much of the air going out is heard, 0 to 1
        double inhale = 0.4;    // and coming in
        bool flows = false;     // Breath's, and the next three
        double sucks = 0.0, lungs = 1.0, tone = 1.0;
    };

    void prepare (double sampleRate, const Settings& chosen) noexcept
    {
        rate = sampleRate;
        set = chosen;
        mouths = {};
        puffed = tail = rough = loose = hiss = hiss2 = hissLow = suck = soft = hissedNow = inhaledNow = 0.0;
        puffFades = std::exp (-1.0 / (0.07 * rate));
        tailFades = std::exp (-1.0 / (0.13 * rate));
        top = filterAt (2300.0, rate);
        bottom = filterAt (1500.0, rate);
        run (Now());
    }

    void puff (double much) noexcept { puffed = much; }   // 1 as a breath begins

    void run (const Now& now) noexcept
    {
        flowing = now.flows;
        suckTo = now.sucks;
        air = std::pow (now.amount, 1.4);
        loudIn = 0.12 * std::pow (now.inhale, 1.5);
        for (std::size_t k = 0; k < mouths.size(); ++k)   // it rises a little as the lungs fill
            mouths[k].pull = 2.0 * std::sin (3.141592653589793 * std::min (0.16, set.mouth[k].hz * now.tone * (0.92 + 0.2 * now.lungs) / rate));
        // Until the reed catches there is little air to be heard, unless there is a lot of it.
        first = 0.22 + 0.78 * std::clamp ((now.amount - 0.35) / 0.5, 0.0, 1.0);
        if (flowing)
            tail = 1.0;
    }

    // shift is Movement's, mouth Breath's.
    void tick (double shift, double mouth, Chance& chance) noexcept
    {
        rough = 2.0 * chance.next() - 1.0;
        puffed *= puffFades;
        if (! flowing)
            tail *= tailFades;
        loose = first * (0.5 * puffed + 0.3 * shift) * std::min (1.0, mouth * 2.0) + (flowing ? 0.0 : 0.2 * tail);
    }

    // The noise in the air the exciter is blown with. flow: the air through it.
    double into (double flow) const noexcept { return rough * ((0.001 + 0.02 * air) * flow + 0.06 * air * loose); }

    void out (double flow, double brightness) noexcept
    {
        hiss += (rough - hiss) * top;
        hiss2 += (hiss - hiss2) * top;
        hissLow += (hiss2 - hissLow) * bottom;
        hissedNow = set.hiss * air * (hiss2 - hissLow) * (flow * (first + (1.0 - first) * brightness) + 0.5 * loose);

        suck += (suckTo - suck) * 0.002;
        auto inward = 0.0;
        if (suck > 1e-4)
        {
            for (std::size_t k = 0; k < mouths.size(); ++k)
            {
                auto& m = mouths[k];
                const auto& at = set.mouth[k];
                const auto high = rough - m.low - m.band / at.q;
                m.band += m.pull * high;
                m.low += m.pull * m.band;
                inward += m.band / at.q * at.level;
            }
            soft += (inward - soft) * top;
            inward = soft;
        }
        inhaledNow = loudIn * suck * inward;
    }

    double hissed() const noexcept { return hissedNow; }      // to go with the note, at its level
    double inhaled() const noexcept { return inhaledNow; }    // to be heard as it is

private:
    struct Mouth
    {
        double low = 0.0, band = 0.0, pull = 0.0;
    };

    Settings set;
    std::array<Mouth, 3> mouths {};
    double rate = 48000.0, air = 0.0, loudIn = 0.0, first = 0.0, puffFades = 0.0, tailFades = 0.0, top = 0.0, bottom = 0.0;
    double puffed = 0.0, tail = 0.0, rough = 0.0, loose = 0.0, hiss = 0.0, hiss2 = 0.0, hissLow = 0.0;
    double suckTo = 0.0, suck = 0.0, soft = 0.0, hissedNow = 0.0, inhaledNow = 0.0;
    bool flowing = false;
};
}
