#pragma once

#include "Clicks.h"
#include "Glide.h"
#include "Random.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// Velvet noise (Karjalainen and Jarvelainen, 2007): time in equal slots, and in each one click, up or down by chance, at a
// chance place in the slot. Few are ticks. From about 1,500 a second they run together, into something smoother than white.
//
//   Density   0 is 2 a second, 1 is 12,000 (perSecond)
//   Width     0 is a click with everything in it. Turned up each is a longer, softer bump, so all of it is darker
//
// From 300 a second its loudness stays put. Below that a click keeps its size, or a single one would have to be enormous.
// The clicks are even in time and all one size: Crackle.h's come in flurries, in all sizes.
//
// Mono. For stereo use two, with a stream each: they are as unlike as two noises can be, and add up without colouring.
// A NoiseSource (NoiseSource.h): moves() jumps up or down with each click and falls back.
// It is for few clicks: past about 40 a second it fades out, as so many would only be a buzz.
namespace rumination
{
class Velvet
{
public:
    struct Settings
    {
        double density = 0.75;
        double width = 0.0;
    };

    static double perSecond (double density) noexcept { return 2.0 * std::pow (6000.0, std::clamp (density, 0.0, 1.0)); }

    void prepare (double newRate, Random newRandom) noexcept
    {
        rate = newRate;
        random = newRandom;
        clicks.prepare (rate);
        ease = glideOver (0.02, rate / tickSamples);
        falls = std::exp (-tickSamples / (0.09 * rate));
        soft = soft2 = movedBy = 0.0;
        ticks = 0;
        density.jump();
        width.jump();
        control();
        slotAt = 0.0;
        place();
    }

    void set (const Settings& s) noexcept
    {
        aim (density, s.density, 0.0, 1.0);
        aim (width, s.width, 0.0, 1.0);
    }

    float tick() noexcept
    {
        if (ticks == 0)
            control();
        ticks = (ticks + 1) % tickSamples;

        // It goes by slots, not seconds, so a new Density is heard at once.
        while (clickAt < step)
        {
            const auto way = random.chance (0.5) ? 1.0 : -1.0;
            clicks.add (std::clamp (clickAt / step, 0.0, 1.0), way);
            movedBy = way * hits;
            slotAt += 1.0;
            place();
        }
        clickAt -= step;
        slotAt -= step;

        const auto x = static_cast<double> (clicks.tick());
        soft += (x - soft) * softens;
        soft2 += (soft - soft2) * softens;
        return static_cast<float> (underOne (std::lerp (x, soft2, softened) * level));
    }

    // -1 to 1.
    double moves() const noexcept { return movedBy; }

private:
    // How loud each Width is made so that all are equally loud (ITU-R BS.1770). tests/NoiseSources.cpp holds it.
    static constexpr std::array<double, 9> evenly { 0.7643, 1.576, 2.173, 3.047, 4.277, 5.912, 8.059, 11.03, 15.47 };

    void place() noexcept { clickAt = slotAt + random.next(); }

    void control() noexcept
    {
        density.tick (ease);
        width.tick (ease);
        movedBy *= falls;
        const auto many = perSecond (density.now);
        step = many / rate;
        hits = std::min (1.0, 40.0 / many);
        const auto hz = 9000.0 * std::pow (0.022, width.now);
        softens = filterAt (hz, rate);
        softened = std::min (1.0, 8.0 * width.now);
        // Fewer clicks are each louder, up to a point. A softer click has less in it, and is made up for the same way.
        const auto crowd = std::sqrt (std::max (1.0, many / 300.0));
        const auto spot = width.now * static_cast<double> (evenly.size() - 1);
        const auto i = std::min (static_cast<std::size_t> (spot), evenly.size() - 2);
        level = 0.8 * std::lerp (evenly[i], evenly[i + 1], spot - static_cast<double> (i)) / crowd;
    }

    Random random;
    Clicks clicks;
    Glide density { 0.75, 0.75 }, width;
    double rate = 48000.0, ease = 1.0, falls = 0.0, softens = 1.0, softened = 0.0, level = 1.0;
    double step = 0.01, hits = 1.0, slotAt = 0.0, clickAt = 0.0, soft = 0.0, soft2 = 0.0, movedBy = 0.0;
    int ticks = 0;
};
}
