#pragma once

#include "Biquad.h"
#include "Clicks.h"
#include "Glide.h"
#include "Random.h"
#include "Wander.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// Hiss, from textbook noise to a tired machine's.
//
//   Colour       brown at 0, pink at 0.5, white at 1, and every slope between: 6 dB an octave down to flat. Its loudness stays put
//   Unevenness   0 is steady, the textbook noise. Up to a half it swells and dulls slowly, like worn tape. Past a half come
//                jumps too: a bad transistor's, which sits at one level, then steps to another ("popcorn noise")
//
// White, pink and brown are within half a dB of the textbook from 63 Hz to 4 kHz, and a little under it past that. What a jump is comes from measurements: steps between a few levels, nothing in them above 1 kHz, from
// several a second to one in many seconds (Texas Instruments, Art Kay). How far and how fast it swells is by ear.
//
// Mono. For stereo use two, with a stream each. A NoiseSource (NoiseSource.h): moves() is its swell and its jumps.
namespace rumination
{
class Hiss
{
public:
    static constexpr double brown = 0.0, pink = 0.5, white = 1.0;

    struct Settings
    {
        double colour = pink;
        double unevenness = 0.0;
    };

    void prepare (double newRate, Random newRandom) noexcept
    {
        rate = newRate;
        random = newRandom;
        faults = random.stream ("faults");
        wander.set ({ 0.72, 0.1 });
        wander.start (random.stream ("swell"));
        // White noise is spread over all the rate has. This keeps as much of it in what can be heard.
        density = std::sqrt (rate / 48000.0);
        ease = glideOver (0.02, rate / tickSamples);
        easeSample = glideOver (0.003, rate);
        centre = filterAt (12.0, rate);
        dull = filterAt (700.0, rate);
        topOn = rate > 50000.0;
        top.lowPass (rate, 21000.0, 0.7071);
        top.reset();
        inputs = outputs = {};
        middle = thud = thud2 = 0.0;
        level = levelNow = 1.0;
        held = movedBy = 0.0;
        untilJump = faults.wait (1.0);
        ticks = 0;
        colour.jump();
        uneven.jump();
        slopeNow = -1.0;
        control();
        levelNow = level;
    }

    void set (const Settings& s) noexcept
    {
        aim (colour, s.colour, 0.0, 1.0);
        aim (uneven, s.unevenness, 0.0, 1.0);
    }

    float tick() noexcept
    {
        if (ticks == 0)
            control();
        ticks = (ticks + 1) % tickSamples;

        auto x = random.bell() * density;
        for (std::size_t k = 0; k < sections; ++k)
        {
            const auto y = one[k] * x + two[k] * inputs[k] - back[k] * outputs[k];
            inputs[k] = x;
            outputs[k] = y;
            x = y;
        }
        if (topOn)
            x = top.tick (x);
        levelNow += (level - levelNow) * easeSample;
        thud += (held * jumpSize - thud) * dull;
        thud2 += (thud - thud2) * dull;
        if (std::abs (thud) + std::abs (thud2) < 1.0e-12)
            thud = thud2 = 0.0;
        x = x * levelNow + thud2;
        middle += (x - middle) * centre;
        return static_cast<float> (underOne (x - middle));
    }

    // -1 to 1.
    double moves() const noexcept { return std::clamp (movedBy, -1.0, 1.0); }

private:
    static constexpr std::size_t sections = 10;

    // How loud each slope is made so that all are equally loud (ITU-R BS.1770), brown to white. tests/NoiseSources.cpp holds it.
    static constexpr std::array<double, 9> evenly { 49.21, 38.52, 27.87, 18.19, 10.59, 5.562, 2.701, 1.244, 0.5545 };

    void control() noexcept
    {
        colour.tick (ease);
        uneven.tick (ease);
        const auto seconds = tickSamples / rate;
        wander.advance (seconds);

        const auto swells = std::min (1.0, 2.0 * uneven.now), jumps = std::max (0.0, 2.0 * uneven.now - 1.0);
        untilJump -= seconds;
        if (untilJump <= 0.0)
        {
            // It sits between three levels. Jumps come in flurries, then leave off.
            held = held != 0.0 ? 0.0 : faults.chance (0.5) ? 1.0 : -1.0;
            const auto apart = 1.6 - 1.25 * jumps;
            untilJump = faults.chance (0.6) ? 0.03 + faults.wait (0.12 * apart) : faults.wait (2.2 * apart);
        }
        jumpSize = 0.42 * jumps;

        const auto swell = wander.now();
        const auto slope = std::clamp (1.0 - colour.now + 0.16 * swells * std::min (0.0, swell) * -1.0, 0.0, 1.0);
        if (std::abs (slope - slopeNow) > 1.0e-6)
            lean (slope);
        const auto decibels = 15.0 * swells * swell - 1.6 * swells - 2.0 * jumps + 4.0 * jumps * held;
        level = 0.1 * loudness * std::pow (10.0, decibels / 20.0);
        movedBy = 1.3 * swells * swell * (1.0 - 0.4 * jumps) + 0.6 * jumps * held;
    }

    // A row of gentle steps an octave apart, from 20 Hz. How far each step goes sets the slope they add up to.
    void lean (double slope) noexcept
    {
        slopeNow = slope;
        const auto place = (1.0 - slope) * static_cast<double> (evenly.size() - 1);
        const auto i = std::min (static_cast<std::size_t> (place), evenly.size() - 2);
        loudness = std::exp (std::lerp (std::log (evenly[i]), std::log (evenly[i + 1]), place - static_cast<double> (i)));
        const auto ratio = std::exp2 (slope);
        auto hz = 20.0;
        for (std::size_t k = 0; k < sections; ++k, hz *= 2.0)
        {
            const auto pole = 1.0 / std::tan (3.141592653589793 * hz / rate);
            const auto zero = 1.0 / std::tan (3.141592653589793 * std::min (hz * ratio, 0.49 * rate) / rate);
            const auto scale = 1.0 / (1.0 + pole);
            one[k] = (1.0 + zero) * scale;
            two[k] = (1.0 - zero) * scale;
            back[k] = (1.0 - pole) * scale;
        }
    }

    Random random, faults;
    Wander wander;
    Biquad top;
    Glide colour { pink, pink }, uneven;
    std::array<double, sections> one {}, two {}, back {}, inputs {}, outputs {};
    double rate = 48000.0, density = 1.0, ease = 1.0, easeSample = 1.0, centre = 0.0, dull = 1.0;
    double level = 1.0, levelNow = 1.0, loudness = 1.0, slopeNow = -1.0, middle = 0.0;
    double held = 0.0, jumpSize = 0.0, thud = 0.0, thud2 = 0.0, untilJump = 0.5, movedBy = 0.0;
    int ticks = 0;
    bool topOn = false;
};
}
