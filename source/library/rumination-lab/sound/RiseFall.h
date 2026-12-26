#pragma once

#include "Glide.h"
#include <algorithm>
#include <cmath>

// One pair of slopes for everything that goes up and comes down: a Rise and a Fall in seconds, and a Curve that bends them both.
// Fired by a hit it is an envelope, going round by itself it is an LFO, and following a level it slows it down.
namespace rumination
{
class RiseFall
{
public:
    enum Mode { follow, hits, cycle };
    struct Settings
    {
        double rise = 0.005, fall = 0.4;   // seconds, from bottom to top and back
        double curve = 0.0;                // -1 bulges (quick, then slow to arrive at the top), 0 is straight, 1 scoops
        int mode = follow;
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
        if (s.mode != settings.mode)
            climbing = s.mode == cycle;
        settings = s;
        settings.rise = std::max (s.rise, 0.0005);
        settings.fall = std::max (s.fall, 0.0005);
        settings.curve = std::clamp (s.curve, -1.0, 1.0);
        up = 1.0 / (settings.rise * rate);
        down = 1.0 / (settings.fall * rate);
        bend = 5.0 * settings.curve;
        straight = std::abs (bend) < 0.01;
        whole = std::expm1 (bend);
    }
    // On Hits: up to the top, then down. Fired again on its way down, it climbs from where it is, so it never jumps. Follow and
    // Cycle take no notice.
    void fire() noexcept
    {
        if (settings.mode == hits)
            climbing = true;
    }

    // to: what it follows, 0 to 1. Hits and Cycle take no notice of it.
    void tick (double to) noexcept
    {
        if (settings.mode == follow)
        {
            const auto goal = unbent (isSane (to) ? std::clamp (to, 0.0, 1.0) : 0.0);
            climbing = goal > at;
            at = climbing ? std::min (goal, at + up) : std::max (goal, at - down);
            return;
        }
        at += climbing ? up : -down;
        if (at >= 1.0)
        {
            at = 1.0;
            climbing = false;
        }
        else if (at <= 0.0)
        {
            at = 0.0;
            climbing = settings.mode == cycle;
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
    double unbent (double y) const noexcept { return straight ? y : std::log1p (y * whole) / bend; }

    Settings settings;
    double rate = 48000.0, at = 0.0, up = 0.004, down = 0.00005, bend = 0.0, whole = 0.0;
    bool climbing = false, straight = true;
};

// How loud a sound is, 0 to 1, against the loudest it has been lately: 1 is as loud as that, 0 is 18 dB below it or less. So a
// riff that never stops still swings all the way, and a quiet sound as far as a loud one. Nothing quieter than -60 dB counts.
class Loudness
{
public:
    void prepare (double rate) noexcept
    {
        up = glideOver (0.001, rate);
        down = glideOver (0.03, rate);
        forget = std::pow (10.0, -3.0 / 20.0 / rate);   // 3 dB a second
        now = 0.0;
        loudest = quietest;
    }
    // loud: this sample's size, both sides' larger.
    void tick (double loud) noexcept
    {
        loud = isSane (loud) ? std::abs (loud) : 0.0;
        now += (loud - now) * (loud > now ? up : down);
        loudest = std::max ({ now, loudest * forget, quietest });
    }
    double level() const noexcept { return std::clamp (1.0 + 20.0 * std::log10 ((now + 1.0e-9) / loudest) / range, 0.0, 1.0); }

private:
    static constexpr double range = 18.0, quietest = 0.0079;   // -42 dB, so 0 is never below -60
    double up = 0.02, down = 0.0007, forget = 0.99999, now = 0.0, loudest = quietest;
};
}
