#pragma once

#include "FourTimes.h"
#include "Frame.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace rumination
{
// Level into a soft ceiling, like a compressor's input. Up, it pushes the sound into a tanh at 1, which fades
// in over the first 6 dB; down, it only turns the level down. At 0 dB the sound comes out untouched.
//
// The tanh runs at 4 times the rate (FourTimes.h), which makes the sound `latencySamples` late at every setting: add
// it to the capsule's own. At 0 dB and below nothing is made of it, so it isn't run: that was a quarter of all Spectral Five did.
class Drive
{
public:
    static constexpr int latencySamples = FourTimes::latencySamples;

    struct Settings
    {
        float db = 0.0f;
    };

    // Starts at the last settings given, without gliding to them.
    void prepare (double rate)
    {
        glide = at48k (0.01f, rate);
        sides = {};
        gain = gainTo;
        soft = softTo;
        filling = 0;
        resting = softTo <= 0.0f;
    }

    void set (const Settings& s) noexcept
    {
        gainTo = std::pow (10.0f, s.db / 20.0f);
        softTo = std::clamp (s.db / 6.0f, 0.0f, 1.0f);
    }

    Frame tick (Frame in) noexcept
    {
        gain += (gainTo - gain) * glide;
        if (resting && softTo > 0.0f)
        {
            // The filter holds sound from before the rest: it is filled again before any of it is heard, a millisecond.
            resting = false;
            filling = FourTimes::latencySamples + 1;
        }
        if (filling > 0)
            --filling;
        else
            soft += (softTo - soft) * glide;
        if (softTo <= 0.0f && soft < 1.0e-6f)
        {
            soft = 0.0f;
            resting = true;
        }
        if (resting)
            return { late (sides[0], in.left * gain), late (sides[1], in.right * gain) };
        return { shape (sides[0], in.left * gain), shape (sides[1], in.right * gain) };
    }

private:
    // As late as ever, and untouched.
    static float late (FourTimes::Side& side, float sample) noexcept
    {
        side.slow.push (sample);
        return side.clean();
    }

    float shape (FourTimes::Side& side, float sample) noexcept
    {
        const auto shaped = four.tick (side, sample, [] (float x) { return std::tanh (x); });
        // Both are equally late, so fading between them doesn't comb.
        const auto clean = side.clean();
        return clean + (shaped - clean) * soft;
    }

    float glide = 0.01f, gain = 1.0f, gainTo = 1.0f, soft = 0.0f, softTo = 0.0f;
    bool resting = true;
    int filling = 0;
    FourTimes four;
    std::array<FourTimes::Side, 2> sides;
};
}
