#pragma once

#include "Glide.h"
#include "Seed.h"
#include <algorithm>
#include <cmath>

namespace rumination
{
// A reed: a small spring with a weight on it. Breath pushes it shut, the wave in the tube pushes it open again, and the air
// that gets through feeds the wave. Nothing is a recorded or drawn waveform: it sounds when there is breath enough, and not
// before. A duduk's to start with, from Maugeais and Dalmont, What makes the duduk special (Acta Acustica 2024); a
// clarinet's in the same model is 2000 Hz with a Q of 10. From Wind.
// Each block of controls: run(). The tongue: tap(). Each fast step, the connection an exciter and a resonator share:
//   const auto arriving = tube.arriving (reed.touch(), leaks);
//   tube.put (reed.meet (arriving, breath.tick(), rough));
class Reed
{
public:
    struct Settings
    {
        double hz = 480.0, q = 3.3;                // the reed's own note
        double up = 1.0, down = 0.6;               // how it is scaled with the note: it can't play near its own
        double flow = 0.34, lips = 0.2;            // how open it is, and how much more the lips open with the breath
        double hardest = 1.32;                     // the pressure the lips are fully open at
        double stiffHz = 1900.0, stiffQ = 9.0;     // while a lip slips
    };

    struct Now
    {
        double size = 1.0;      // how high the note is against the one the reed was measured on
        bool flows = false;     // Breath's
        double pushed = 0.0;    // how hard, 0 to 1. Over 0.9 a lip slips now and then, and the note cracks
        double held = 0.0;      // seconds since the breath began, Movement's
        double ringing = 0.0;   // the tube's
    };

    void prepare (double sampleRate, const Settings& chosen) noexcept
    {
        fast = sampleRate * fastSteps;
        set = chosen;
        place = 1.0;
        speed = through = blocked = blockedTo = tongue = biting = snapping = bright = slip = 0.0;
        slipRest = 1.0;
        slipCount = 0;
        isCaught = false;
        settle (0.0, Now());
    }

    // The tongue. The bite is how sharply the reed catches after it: in within 20 or 30 ms, louder than it will be, and
    // settled in about a tenth of a second. Soft has none, harder has more, and no two are the same.
    void tap (double blows, Chance& luck) noexcept
    {
        tongue = std::max (tongue, 0.045);
        biting = std::clamp ((1.5 * blows - 0.25) * (0.55 + 0.75 * luck.next()), 0.0, 1.0);
        isCaught = false;
    }

    double scaled (double size) const noexcept { return std::pow (size, size > 1.0 ? set.up : set.down); }

    void run (double seconds, const Now& now, Chance& chance) noexcept
    {
        slipRest -= seconds;
        if (slip > 0.0)
            slip -= seconds;
        else if (now.flows && now.pushed > 0.9 && now.held > 0.25 && slipRest <= 0.0 && chance.next() < seconds * 0.3)
        {
            slip = 0.07 + 0.08 * chance.next();
            slipRest = 0.7;
            ++slipCount;
        }
        settle (seconds, now);
    }

    // Returns how much of the wave it soaks up: a tongue on it is soft.
    double touch() noexcept
    {
        blocked += (blockedTo - blocked) * tongueMoves;
        return 0.22 * blocked;
    }

    // The air through the slit, worked out exactly: the root of the pressure across it, times how far it is open.
    // rough is noise in the air (Noise::into). Returns what it adds to the wave.
    double meet (double arriving, double mouth, double rough) noexcept
    {
        const auto across = mouth - 2.0 * arriving + rough;
        const auto open = (set.flow + set.lips * std::min (1.0, mouth / set.hardest)) * std::max (0.0, place) * (1.0 - blocked);
        const auto root = (std::sqrt (open * open + 4.0 * std::abs (across)) - open) / 2.0;
        const auto side = across < 0.0 ? -1.0 : 1.0;
        const auto adds = open * side * root;
        speed += turn * ((1.0 - side * root * root - place) * turn - speed / q);
        place += speed;
        if (place < -0.4)
        {
            place = -0.4;
            speed = 0.0;
        }
        through = std::abs (adds);
        return adds;
    }

    double flow() const noexcept { return through; }          // the air through it, for Noise and for its own edge
    double brightness() const noexcept { return bright; }     // 0 to 1: the overtones come in after the note does
    double snap() const noexcept { return snapping; }         // how far over it goes as it catches
    bool slipping() const noexcept { return slip > 0.0; }     // open the tube's vent
    int slips() const noexcept { return slipCount; }

private:
    void settle (double seconds, const Now& now) noexcept
    {
        const auto rings = now.ringing > 0.05;
        if (rings && ! isCaught)
        {
            isCaught = true;
            snapping = biting;
        }
        if (! now.flows)
            isCaught = false;
        bright += ((rings ? 1.0 : 0.0) - bright) * (1.0 - std::exp (-seconds / (0.09 - 0.075 * biting)));
        snapping *= std::exp (-seconds / 0.055);
        turn = 6.283185307179586 * (slipping() ? set.stiffHz * now.size : set.hz * scaled (now.size)) / fast;
        q = slipping() ? set.stiffQ : set.q;
        tongue -= seconds;
        blockedTo = tongue > 0.0 ? 1.0 : 0.0;
        tongueMoves = glideOver (0.0025, fast);
    }

    Settings set;
    double fast = 96000.0, turn = 0.0, q = 3.3, tongueMoves = 0.0;
    double place = 1.0, speed = 0.0, through = 0.0;
    double blocked = 0.0, blockedTo = 0.0, tongue = 0.0, biting = 0.0, snapping = 0.0, bright = 0.0;
    double slip = 0.0, slipRest = 1.0;
    int slipCount = 0;
    bool isCaught = false;
};
}
