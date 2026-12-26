#pragma once

#include "Biquad.h"
#include "Frame.h"
#include "Glide.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace rumination
{
// A bus compressor, from holding a mix together to flattening it. Grown from the one in Noise Engine
// (github.com/thegdyne/noise-engine, MIT, copyright (c) 2025 Gareth Millar), whose attack and release were three times
// faster than marked, and whose Auto was only ever fast.
//
// Attack and Release are how long it takes to get 63% of the way. Auto release has two speeds: it lets go of a hit at once,
// and of a long loud stretch slowly. Both sides are turned down together. The low notes don't make it buzz: it waits
// for the next half of a 40 Hz wave before it starts to let go.
//
// Auto makeup keeps it as loud as it came in, judged over a second or two, so what you hear is the squash and not the level.
// tick (in, key) listens to another sound instead: a kick that ducks a loop. No delay, so Mix never combs.
class Compressor
{
public:
    struct Settings
    {
        float threshold = -18.0f;    // dB, -40 to 0
        float ratio = 4.0f;          // 1 to 20
        float attackMs = 10.0f;      // 0.1 to 30
        float release = 0.3f;        // seconds, 0.05 to 1.2
        bool autoRelease = true;
        float knee = 6.0f;           // dB, 0 to 24: how gradually it starts
        float cutHz = 0.0f;          // what it listens to loses its lows below here: 0 is off, 30 to 300
        float makeup = 0.0f;         // dB, 0 to 24
        bool autoMakeup = true;      // as well
        float mix = 1.0f;            // 0 to 1
    };

    void prepare (double newRate)
    {
        rate = newRate;
        step = glideOver (0.01, rate);
        fast = glideOver (0.08, rate);
        charge = glideOver (0.8, rate);
        drain = glideOver (1.4, rate);
        weigh = glideOver (1.2, rate);
        holdFor = static_cast<int> (0.0125 * rate);
        for (auto* g : { &threshold, &makeup, &mix, &matching })
            g->jump();
        cuts = {};
        peak = slow = now = 0.0;
        held = 0;
        powerIn = powerOut = 1.0e-6;
        set (settings);
    }

    void set (const Settings& s) noexcept
    {
        settings = s;
        threshold.to = std::clamp (static_cast<double> (s.threshold), -60.0, 0.0);
        slope = 1.0 - 1.0 / std::clamp (static_cast<double> (s.ratio), 1.0, 20.0);
        knee = std::clamp (static_cast<double> (s.knee), 0.0, 24.0);
        attack = glideOver (std::clamp (static_cast<double> (s.attackMs), 0.05, 100.0) * 0.001, rate);
        release = glideOver (std::clamp (static_cast<double> (s.release), 0.02, 5.0), rate);
        makeup.to = std::clamp (static_cast<double> (s.makeup), 0.0, 24.0);
        matching.to = s.autoMakeup ? 1.0 : 0.0;
        mix.to = std::clamp (static_cast<double> (s.mix), 0.0, 1.0);
        cutting = s.cutHz >= 10.0f;
        if (cutting)
            for (auto& c : cuts)
                c.highPass (rate, std::min (300.0, static_cast<double> (s.cutHz)), 0.7071);
    }

    Frame tick (Frame in) noexcept { return tick (in, in); }
    Frame tick (Frame in, Frame key) noexcept
    {
        for (auto* g : { &threshold, &makeup, &mix, &matching })
            g->tick (step);

        auto left = static_cast<double> (key.left), right = static_cast<double> (key.right);
        if (cutting)
        {
            left = cuts[0].tick (left);
            right = cuts[1].tick (right);
        }
        const auto wanted = less (20.0 * std::log10 (std::max (std::abs (left), std::abs (right)) + 1.0e-6));

        // What is held down for long is let go of slowly, with Auto.
        slow += (now - slow) * (now > slow ? charge : drain);
        if (wanted >= peak)
        {
            peak = wanted;
            held = holdFor;
        }
        else if (held > 0)
            --held;
        else if (settings.autoRelease)
            peak += (std::max (wanted, std::min (peak, 0.85 * slow)) - peak) * fast;
        else
            peak += (wanted - peak) * release;
        now += (peak - now) * attack;

        const auto down = std::pow (10.0, -now / 20.0);
        const auto before = 0.5 * squares (in), after = before * down * down;
        if (before > 1.0e-6)   // it doesn't change its mind in a silence
        {
            powerIn += (before - powerIn) * weigh;
            powerOut += (after - powerOut) * weigh;
        }
        const auto match = std::clamp (std::sqrt ((powerIn + 1.0e-9) / (powerOut + 1.0e-9)), 1.0, 30.0);
        const auto up = std::pow (10.0, makeup.now / 20.0) * (1.0 + (match - 1.0) * matching.now);
        const auto gain = static_cast<float> (1.0 + (down * up - 1.0) * mix.now);
        return { in.left * gain, in.right * gain };
    }

    double reduction() const noexcept { return now; }   // in dB, 0 or more, for a meter

private:
    static double squares (Frame f) noexcept { return static_cast<double> (f.left) * static_cast<double> (f.left) + static_cast<double> (f.right) * static_cast<double> (f.right); }

    // How many dB less, for a level in dB.
    double less (double level) const noexcept
    {
        const auto over = level - threshold.now;
        if (over <= -0.5 * knee)
            return 0.0;
        if (over >= 0.5 * knee)
            return slope * over;
        const auto into = over + 0.5 * knee;
        return slope * into * into / (2.0 * knee);
    }

    double rate = 48000.0, step = 0.002, attack = 0.002, release = 0.0001, fast = 0.0003, charge = 0.00003, drain = 0.00002, weigh = 0.00002;
    double slope = 0.75, knee = 6.0, peak = 0.0, slow = 0.0, now = 0.0, powerIn = 1.0e-6, powerOut = 1.0e-6;
    int held = 0, holdFor = 600;
    bool cutting = false;
    Settings settings;
    Glide threshold { -18.0, -18.0 }, makeup, mix { 1.0, 1.0 }, matching { 1.0, 1.0 };
    std::array<Biquad, 2> cuts;
};
}
