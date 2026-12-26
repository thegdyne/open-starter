#pragma once

#include "Glide.h"
#include <algorithm>
#include <cmath>

// Two envelopes, each 0 to 1 with a Rise and a Fall in seconds. As a source, turned upside down by its amount, either one ducks.
namespace rumination
{
// One that is fired, by a hit (Onset.h) or a note: up in a straight line, then away. Fired again on its way down, it climbs from
// where it is, so it never jumps.
class Envelope
{
public:
    void prepare (double newRate) noexcept
    {
        rate = newRate;
        now = 0.0;
        climbing = false;
        set (0.005, 0.4);
    }
    void set (double rise, double fall) noexcept
    {
        up = 1.0 / (std::max (rise, 0.0005) * rate);
        down = std::exp (-4.6 / (std::max (fall, 0.001) * rate));   // a hundredth is left after Fall
    }
    void fire() noexcept { climbing = true; }

    double tick() noexcept
    {
        if (climbing)
        {
            now = std::min (1.0, now + up);
            climbing = now < 1.0;
        }
        else
            now *= down;
        return now;
    }
    double level() const noexcept { return now; }

private:
    double rate = 48000.0, now = 0.0, up = 0.004, down = 0.999;
    bool climbing = false;
};

// One that follows how loud a sound is: 0 at -48 dB and below, 1 at -6 dB and above, evenly in dB as it is heard.
class EnvelopeFollower
{
public:
    void prepare (double newRate) noexcept
    {
        rate = newRate;
        now = 0.0;
        set (0.005, 0.4);
    }
    void set (double rise, double fall) noexcept
    {
        up = glideOver (std::max (rise, 0.0005) / 3.0, rate);   // nearly there after Rise
        down = glideOver (std::max (fall, 0.001) / 4.6, rate);
    }
    // loud: this sample's size, both sides' larger.
    void tick (double loud) noexcept
    {
        loud = isSane (loud) ? std::abs (loud) : 0.0;
        now += (loud - now) * (loud > now ? up : down);
    }
    double level() const noexcept { return std::clamp ((20.0 * std::log10 (now + 1.0e-6) + 48.0) / 42.0, 0.0, 1.0); }

private:
    double rate = 48000.0, now = 0.0, up = 0.01, down = 0.0001;
};
}
