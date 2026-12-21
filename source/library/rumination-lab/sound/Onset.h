#pragma once

#include "Glide.h"
#include <algorithm>
#include <cmath>

namespace rumination
{
// Hears hits: the start of a drum, a plucked note, a syllable. A fast envelope against a slow one; a hit is the fast one
// jumping clear above the slow one, at most one every 60 ms. Sensitivity 0 hears only big hits (12 dB above the
// recent level), 1 small ones too (3 dB). Nothing quieter than -60 dB counts. Pads and drones have no hits.
// It reacts within about 2 ms of a hit's start; Freeze puts the hit 6 ms earlier than it was heard, so nothing is cut.
class Onset
{
public:
    static constexpr double reactsWithin = 0.006;   // seconds

    void prepare (double rate) noexcept
    {
        up = glideOver (0.0005, rate);
        down = glideOver (0.03, rate);
        average = glideOver (0.25, rate);
        holdOff = static_cast<int> (0.06 * rate);
        fast = slow = 0.0;
        wait = 0;
        armed = true;
    }

    // level: how loud this sample is (both sides' larger). True on the sample a hit is heard.
    bool tick (double level, double sensitivity) noexcept
    {
        level = isSane (level) ? std::abs (level) : 0.0;
        fast += (level - fast) * (level > fast ? up : down);
        slow += (fast - slow) * average;
        const auto jump = std::pow (10.0, (12.0 - 9.0 * std::clamp (sensitivity, 0.0, 1.0)) / 20.0);
        const auto above = fast >= 0.001 && fast >= slow * jump;
        if (wait > 0)
            --wait;
        // After a hit, it waits 60 ms and for the level to settle back before it hears another.
        if (! above)
            armed = true;
        if (! above || ! armed || wait > 0)
            return false;
        armed = false;
        wait = holdOff;
        return true;
    }

private:
    double up = 0.1, down = 0.001, average = 0.0001, fast = 0.0, slow = 0.0;
    int holdOff = 2880, wait = 0;
    bool armed = true;
};
}
