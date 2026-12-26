#pragma once

#include "Glide.h"
#include <algorithm>
#include <cmath>

// Follows how loud a sound is, 0 to 1, and gives a gate while it is loud enough.
//
// It goes by the loudest the sound has been lately: 1 is as loud as that, 0 is 18 dB below it or less. So a riff that never stops
// still swings a long way, and a quiet sound as far as a loud one. Nothing quieter than -60 dB counts.
namespace rumination
{
class LevelFollower
{
public:
    struct Settings
    {
        double rise = 0.005, fall = 0.15;   // seconds, from bottom to top and back
        double gateAt = 0.5;                // the gate opens when the level gets here, and shuts a little below it
    };

    void prepare (double newRate) noexcept
    {
        rate = newRate;
        quick = glideOver (0.001, rate);
        slow = glideOver (0.03, rate);
        forget = std::pow (10.0, -3.0 / 20.0 / rate);   // 3 dB a second
        now = follows = 0.0;
        loudest = quietest;
        open = false;
        set ({});
    }
    void set (const Settings& s) noexcept
    {
        up = 1.0 / (std::max (s.rise, 0.0005) * rate);
        down = 1.0 / (std::max (s.fall, 0.0005) * rate);
        gateAt = std::clamp (s.gateAt, 0.05, 1.0);
    }
    // loud: this sample's size, both sides' larger.
    void tick (double loud) noexcept
    {
        loud = isSane (loud) ? std::abs (loud) : 0.0;
        now += (loud - now) * (loud > now ? quick : slow);
        loudest = std::max ({ now, loudest * forget, quietest });
        const auto goal = heard();
        follows = goal > follows ? std::min (goal, follows + up) : std::max (goal, follows - down);
        open = follows >= (open ? gateAt * 0.8 : gateAt * 0.98);
    }

    double heard() const noexcept { return std::clamp (1.0 + 20.0 * std::log10 ((now + 1.0e-9) / loudest) / range, 0.0, 1.0); }   // before Rise and Fall
    double level() const noexcept { return follows; }
    bool gate() const noexcept { return open; }

private:
    static constexpr double range = 18.0, quietest = 0.0079;   // -42 dB, so 0 is never below -60
    double rate = 48000.0, quick = 0.02, slow = 0.0007, forget = 0.99999, now = 0.0, loudest = quietest, follows = 0.0, up = 0.004, down = 0.0001, gateAt = 0.5;
    bool open = false;
};
}
