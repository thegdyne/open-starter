#pragma once

#include "Clicks.h"
#include "Glide.h"
#include "Random.h"
#include "Wander.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// Mains hum, and the buzz of the supply that makes it.
//
//   Mains   50 or 60 Hz
//   Buzz    a round hum at 0, the hard edge of a rectifier at 1. Its loudness stays put
//
// Buzz comes twice for each turn of the mains, as a rectifier lets a short gulp of current through at the top of each half: so
// its overtones are 100, 200, 300 Hz and up. The two halves are never quite alike, which puts a little of 50, 150 and 250 back.
// The mains itself drifts as Britain's does: 0.04 to 0.075 Hz (a month's standard deviation, 2014 to 2018, Homan and others). That is
// under 3 cents, too little to hear. What is heard to be alive is the edge and the balance of the halves shifting, by ear.
//
// Mono: hum is the same everywhere. A NoiseSource (NoiseSource.h): moves() is its slow sway, not the 50 Hz.
namespace rumination
{
class Hum
{
public:
    struct Settings
    {
        double mains = 50.0;   // Hz
        double buzz = 0.35;
    };

    void prepare (double newRate, Random newRandom) noexcept
    {
        rate = newRate;
        random = newRandom;
        drift.start (random.stream ("mains"));
        drift.set ({ 0.1, 0.0 });
        sway.start (random.stream ("sway"));
        sway.set ({ 0.62, 0.35 });
        ease = glideOver (0.02, rate / tickSamples);
        centre = filterAt (10.0, rate);
        turn = middle = 0.0;
        gulp = 1.0;
        second = false;
        ticks = 0;
        mains.jump();
        buzz.jump();
        control();
    }

    void set (const Settings& s) noexcept
    {
        mains.to = std::clamp (s.mains, 40.0, 70.0);
        buzz.to = std::clamp (s.buzz, 0.0, 1.0);
    }

    float tick() noexcept
    {
        if (ticks == 0)
            control();
        ticks = (ticks + 1) % tickSamples;

        turn += step;
        turn -= std::floor (turn);
        // Between two gulps, the size of the next.
        if (const auto half = turn >= 0.5; half != second)
        {
            second = half;
            gulp = 1.0 + 0.05 * random.bell();
        }
        const auto angle = 6.283185307179586 * turn;
        const auto sine = std::sin (angle), cosine = std::cos (angle);
        const auto sine2 = 2.0 * sine * cosine, cosine2 = 1.0 - 2.0 * sine * sine;
        const auto round = 0.8 * sine + 0.42 * sine2 + 0.16 * (sine2 * cosine + cosine2 * sine);
        // One smooth bump in each half, narrower with Buzz, and its slope, which is what a coil picks up.
        const auto bump = std::exp (narrow * (-cosine2 - 1.0));
        const auto edge = -sine2 * bump * slope;
        const auto hard = (bump + 1.3 * edge) * gulp * (1.0 + uneven * sine);
        const auto x = (round * roundLevel + hard * hardLevel) * level;
        middle += (x - middle) * centre;
        return static_cast<float> (underOne (x - middle));
    }

    // -1 to 1.
    double moves() const noexcept { return sway.now(); }

private:
    // How loud each Buzz is made so that all are equally loud (ITU-R BS.1770). tests/NoiseSources.cpp holds it.
    static constexpr std::array<double, 9> evenly { 0.1855, 0.217, 0.2413, 0.263, 0.2811, 0.2889, 0.2892, 0.3125, 0.3649 };

    void control() noexcept
    {
        mains.tick (ease);
        buzz.tick (ease);
        const auto seconds = tickSamples / rate;
        drift.advance (seconds);
        sway.advance (seconds);
        const auto sways = sway.now(), b = buzz.now;
        step = (mains.now + 0.15 * drift.now()) / rate;
        narrow = 3.0 * std::pow (400.0, b) * std::exp2 (1.1 * sways);
        slope = std::sqrt (narrow) * 1.65;
        uneven = 0.12 + 0.16 * sways;
        const auto part = std::min (1.0, 1.25 * b);
        roundLevel = 1.0 - 0.9 * part;
        hardLevel = part;
        const auto place = b * static_cast<double> (evenly.size() - 1);
        const auto i = std::min (static_cast<std::size_t> (place), evenly.size() - 2);
        level = std::lerp (evenly[i], evenly[i + 1], place - static_cast<double> (i)) * std::pow (10.0, 2.0 * sways / 20.0);
    }

    Random random;
    Wander drift, sway;
    Glide mains { 50.0, 50.0 }, buzz { 0.35, 0.35 };
    double rate = 48000.0, ease = 1.0, centre = 0.0, step = 0.0, turn = 0.0, middle = 0.0, gulp = 1.0;
    double narrow = 1.0, slope = 1.0, uneven = 0.0, roundLevel = 1.0, hardLevel = 0.0, level = 1.0;
    int ticks = 0;
    bool second = false;
};
}
