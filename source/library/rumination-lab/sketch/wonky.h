#pragma once

#include "../sound/Filter.h"
#include "../sound/LevelFollower.h"
#include "../sound/RiseFall.h"
#include "../sound/TapeEcho.h"
#include "../sound/Wonky.h"

// wonky.html's sound: a hub on four elastics, knocked by what comes in, each elastic moving one thing you can hear.
namespace rumination
{
class WonkySketch
{
public:
    struct Settings
    {
        Wonky::Settings wonky;
        double hits = 0.6, depth = 0.6;
        bool fromSound = true;
        int clicks = 0;                    // counted up by the page, once for each click on it
        double aim = 0.0, along = 0.0;     // which way the click knocks it, as an angle, and where along the bar
    };

    void prepare (double newRate)
    {
        rate = newRate;
        wonky.prepare (rate / tickSamples);
        follower.prepare (rate);
        follower.set ({ 0.003, 0.12, 0.5 });
        low.prepare (rate);
        tape.prepare (rate);
    }
    void set (const Settings& s) noexcept
    {
        if (s.clicks != settings.clicks)
            knock (1.0, s.aim, s.along);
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
        const auto l = 1.0f - std::max (0.0f, pan), r = 1.0f + std::min (0.0f, pan);
        return { 0.7f * (dry.left * l + wet.left), 0.7f * (dry.right * r + wet.right) };
    }

    const Wonky& all() const noexcept { return wonky; }
    int knocks() const noexcept { return count; }   // for the page to flash

private:
    void knock (double hard, double aim, double along) noexcept
    {
        wonky.knock (hard, { std::cos (aim), std::sin (aim) }, along);
        ++count;
    }
    void control() noexcept
    {
        wonky.set (settings.wonky);
        if (edge.tick (follower.gate() ? 1.0 : 0.0) && settings.fromSound && settings.hits > 0.005)
            knock (settings.hits, 2.4 * (count % 1000), 0.6);   // each from another side, up the bar, so it tips too
        wonky.tick();
        const auto far = [this] (std::size_t i) { return settings.depth * wonky.level (i); };
        Filter::Settings f;
        f.hz = static_cast<float> (std::clamp (900.0 * std::exp2 (4.0 * far (0)), 40.0, 16000.0));
        f.resonance = static_cast<float> (std::clamp (0.35 + 0.5 * far (1), 0.0, 0.85));
        low.set (f);
        send = static_cast<float> (std::max (0.0, far (2)));
        pan = static_cast<float> (far (3));
        TapeEcho::Settings t;
        t.seconds = 0.375f;
        t.feedback = 0.55f;
        tape.set (t);
    }

    Settings settings;
    Wonky wonky;
    LevelFollower follower;
    Trigger edge;
    Filter low;
    TapeEcho tape;
    float send = 0.0f, pan = 0.0f;
    double rate = 48000.0;
    int left = 0, count = 0;
};
}
