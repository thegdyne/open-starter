#pragma once

#include "../sound/Filter.h"
#include "../sound/LevelFollower.h"
#include "../sound/RiseFall.h"
#include "../sound/TapeEcho.h"
#include "../sound/Weights.h"

// weights.html's sound: the four weights, hit by what comes in, each moving one thing you can hear.
namespace rumination
{
class WeightsSketch
{
public:
    struct Settings
    {
        Weights::Settings weights;
        double hits = 0.8, depth = 0.6;
        bool fromSound = true;
        std::array<int, Weights::count + 1> struck {};   // counted up by the page, once for each click on a weight or, last, the hub
        double aim = 9.0;                                // which way the click knocks it, as an angle. Past 4, outwards
    };

    void prepare (double newRate)
    {
        rate = newRate;
        weights.prepare (rate / tickSamples);
        follower.prepare (rate);
        follower.set ({ 0.003, 0.12, 0.5 });
        low.prepare (rate);
        tape.prepare (rate);
    }
    void set (const Settings& s) noexcept
    {
        const Weights::Point towards { std::cos (s.aim), std::sin (s.aim) };
        for (std::size_t i = 0; i < Weights::count; ++i)
            if (s.struck[i] != settings.struck[i])
            {
                ++counted[i];
                if (s.aim > 4.0)
                    weights.hit (i, 0.95);
                else
                    weights.hit (i, 0.95, towards);
            }
        if (s.struck[Weights::count] != settings.struck[Weights::count])
        {
            ++counted[Weights::count];
            weights.hitHub (1.0, towards);
        }
        settings = s;
    }

    Frame tick (Frame in) noexcept
    {
        follower.tick (static_cast<double> (std::max (std::abs (in.left), std::abs (in.right))));
        if (left-- <= 0)
        {
            left = tickSamples - 1;
            control();
        }
        const auto dry = low.tick (in);
        const auto wet = tape.tick ({ dry.left * send, dry.right * send });
        const auto pan = static_cast<float> (settings.depth * weights.level (3));
        const auto l = 1.0f - std::max (0.0f, pan), r = 1.0f + std::min (0.0f, pan);
        return { 0.7f * (dry.left * l + wet.left), 0.7f * (dry.right * r + wet.right) };
    }

    double level (std::size_t i) const noexcept { return weights.level (i); }
    const Weights& all() const noexcept { return weights; }
    int hitsOn (std::size_t i) const noexcept { return counted[i]; }   // for the page to flash

private:
    void control() noexcept
    {
        weights.set (settings.weights);
        if (edge.tick (follower.gate() ? 1.0 : 0.0) && settings.fromSound && settings.hits > 0.005)
        {
            weights.hit (next, settings.hits);
            ++counted[next];
            next = (next + 1) % Weights::count;
        }
        weights.tick();
        Filter::Settings f;
        f.hz = static_cast<float> (std::clamp (900.0 * std::exp2 (4.0 * settings.depth * weights.level (0)), 40.0, 16000.0));
        f.resonance = static_cast<float> (std::clamp (0.35 + 0.5 * settings.depth * weights.level (1), 0.0, 0.85));
        low.set (f);
        send = static_cast<float> (settings.depth * std::max (0.0, weights.level (2)));
        TapeEcho::Settings t;
        t.seconds = 0.375f;
        t.feedback = 0.55f;
        tape.set (t);
    }

    Settings settings;
    Weights weights;
    LevelFollower follower;
    Trigger edge;
    Filter low;
    TapeEcho tape;
    std::array<int, Weights::count + 1> counted {};
    std::size_t next = 0;
    float send = 0.0f;
    double rate = 48000.0;
    int left = 0;
};
}
