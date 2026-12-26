#pragma once

#include "Glide.h"
#include <algorithm>
#include <cmath>

// An envelope with two slopes: a Rise and a Fall in seconds, and a Curve that bends them both. A trigger sends it up and back down
// once. On Cycle it goes round by itself.
namespace rumination
{
class RiseFall
{
public:
    struct Settings
    {
        double rise = 0.005, fall = 0.4;   // seconds, from bottom to top and back
        double curve = 0.0;                // -1 bulges (quick, then slow to arrive at the top), 0 is straight, 1 scoops
        bool cycle = false;
    };

    void prepare (double newRate) noexcept
    {
        rate = newRate;
        at = 0.0;
        climbing = false;
        set ({});
    }
    void set (const Settings& s) noexcept
    {
        settings = s;
        settings.rise = std::max (s.rise, 0.0005);
        settings.fall = std::max (s.fall, 0.0005);
        up = 1.0 / (settings.rise * rate);
        down = 1.0 / (settings.fall * rate);
        bend = 5.0 * std::clamp (s.curve, -1.0, 1.0);
        straight = std::abs (bend) < 0.01;
        whole = std::expm1 (bend);
    }
    // Triggered again on its way down, it climbs from where it is, so it never jumps. On its way up, and on Cycle, it takes no notice.
    void trigger() noexcept
    {
        if (! settings.cycle)
            climbing = true;
    }
    void tick() noexcept
    {
        at += climbing ? up : -down;
        if (at >= 1.0)
        {
            at = 1.0;
            climbing = false;
        }
        else if (at <= 0.0)
        {
            at = 0.0;
            climbing = settings.cycle;
        }
    }

    double level() const noexcept { return bent (at); }   // 0 to 1

    // For a picture of one time up and down: the level at 0 to 1 of the way through it, and where it is in it now.
    double shape (double through) const noexcept
    {
        const auto top = settings.rise / (settings.rise + settings.fall);
        return bent (through < top ? through / top : (1.0 - through) / (1.0 - top));
    }
    double place() const noexcept
    {
        const auto both = settings.rise + settings.fall;
        return climbing ? at * settings.rise / both : 1.0 - at * settings.fall / both;
    }

private:
    // Rising and falling go along the same bent line, one way and the other.
    double bent (double x) const noexcept { return straight ? x : std::expm1 (bend * x) / whole; }

    Settings settings;
    double rate = 48000.0, at = 0.0, up = 0.004, down = 0.00005, bend = 0.0, whole = 0.0;
    bool climbing = false, straight = true;
};

// Makes a trigger from any movement: once each time it comes up through 0, as a gate or a square does at its edge. It has to drop
// back to 0 before it can do it again.
class Trigger
{
public:
    bool tick (double value) noexcept
    {
        if (value < 0.05)
            armed = true;
        if (value < 0.1 || ! armed)
            return false;
        armed = false;
        return true;
    }

private:
    bool armed = false;   // something already up when it starts isn't a rise
};
}
