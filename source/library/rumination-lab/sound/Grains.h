#pragma once

#include "Frame.h"
#include "Random.h"
#include <array>
#include <cstddef>
#include <memory>

// A grain cloud: always recording the last 4 seconds, and playing them back as up to 32 grains at once, over the live sound.
//
// The engine is Emilie Gillet's own code (MIT licence, grains/README.md), with nothing in its sound changed. Settings are where
// the knobs of her module point, 0 fully left to 1 fully right, and are smoothed as it smooths them.
//
//   density    steady to the left, by chance to the right, faster the further from the middle. No grains from 0.48 to 0.52
//   time       where in the recording grains start: 0 is now, 1 is 4 seconds ago
//   size       8 ms at a third, up to 3.5 s at 1. Below a third they play backwards, longer towards 0. A long one is cut
//              short where it would run out of recording
//   shape      0 square, a third quick decay, two thirds bell, 1 reversed
//   pitch      -24 to 24 semitones, resting on 0, 1, 3, 4, 7, 12 and 24 on the way
//   ...Random  -1 to 1, for each of those four: to the right anywhere, to the left mostly near. 0 is none, as it starts
//   feedback   the grains back into the recording, limited
//   mix        0 only the live sound, 1 only the grains
//   reverb     her reverb, last, on both. At 0 there is none
//   frozen     stops recording. Grains play what was recorded, and the live sound carries on. Feedback does nothing meanwhile
//
// Her module turns its input up until it peaks near full level. This doesn't: give it a good level, peaking at about 0.9.
//
// Sockets: sound in, sound out, movement in (call set() as often as you like). No clock.
// It runs at 48 kHz inside, whatever the rate outside, and is late by latencySamples(), live sound too. Stereo.
// prepare asks for about 1 MB. Nothing after that does.
namespace rumination
{
class Grains
{
public:
    struct Settings
    {
        double density = 0.8, time = 0.25, size = 0.75, shape = 2.0 / 3.0, pitch = 0.5;
        double timeRandom = 0.0, sizeRandom = 0.0, shapeRandom = 0.0, pitchRandom = 0.0;
        double feedback = 0.0, mix = 0.5, reverb = 0.0;
        bool frozen = false;
    };

    // For drawing it. Everything is a part of the 4 seconds, counted back from now.
    struct View
    {
        struct Grain
        {
            float at = 0.0f, loudness = 0.0f, speed = 0.0f;   // not playing when loudness is 0. Backwards when speed is below 0
        };
        static constexpr std::size_t columns = 480;
        std::array<float, columns> loudest {};   // of each part of the memory. Column c is ((c + 0.5) / columns - head), turned round into 0 to 1, back from now
        float head = 0.0f;
        std::array<Grain, 32> grains {};
    };

    Grains();
    ~Grains();
    Grains (Grains&&) noexcept;
    Grains& operator= (Grains&&) noexcept;

    // Starts empty, at the last settings given. Copies with different streams scatter their grains differently.
    void prepare (double rate, Random random = Random {});
    void set (const Settings&) noexcept;
    Frame tick (Frame in) noexcept;

    // Whole samples, at the rate given to prepare.
    int latencySamples() const noexcept;
    // Call it from where tick is called, 30 times a second or so. At least once every 4 seconds, or the picture misses some.
    const View& look() noexcept;

private:
    struct Inside;
    std::unique_ptr<Inside> inside;
    Settings settings;
};
}
