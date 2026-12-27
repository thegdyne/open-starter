#pragma once

#include "Clicks.h"
#include "Glide.h"
#include "Random.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// Pops and dust, from one now and then to a frying bed.
//
//   Density   0 is one every 2 seconds, 1 is 2,000 a second, a bad record's (perSecond)
//   Size      how big and long the pops are: dust at 0, scratches at 1. Past a half the biggest have a low thump after them
//
// A pop keeps its size as Density moves, so more are louder, up to a ceiling: a lone pop as loud as a full bed would be enormous.
//
// From studies of worn records (Moliner and Valimaki, 2022, and those they draw on): pops last from under 20 us to 4 ms, their
// sizes vary greatly, a bad record has about 2,000 a second of which only the biggest are heard singly, and a deep scratch is a
// jolt with a low tail over 50 ms long that falls in pitch. How they gather into flurries, and how sizes are shared out, is by ear.
//
// Mono. A NoiseSource (NoiseSource.h): moves() jumps up with each pop, as far as the pop is big, and falls back. In a
// thick bed it goes by what stands out from the rest, so it never sticks at the top.
namespace rumination
{
class Crackle
{
public:
    struct Settings
    {
        double density = 0.45;
        double size = 0.4;
    };

    static double perSecond (double density) noexcept { return 0.5 * std::pow (4000.0, std::clamp (density, 0.0, 1.0)); }

    void prepare (double newRate, Random newRandom) noexcept
    {
        rate = newRate;
        random = newRandom;
        ease = glideOver (0.02, rate / tickSamples);
        falls = std::exp (-tickSamples / (0.12 * rate));
        for (std::size_t k = 0; k < bodies.size(); ++k)
            bodies[k].prepare (rate, lengths[k]);
        thumpSize = thumpHeard = movedBy = usual = 0.0;
        thumpTurn = 0.0;
        thumpHz = 80.0;
        thumpFades = std::exp (-1.0 / (0.075 * rate));
        thumpOn = glideOver (0.002, rate);
        ticks = 0;
        density.jump();
        size.jump();
        control();
        until = gap();
    }

    void set (const Settings& s) noexcept
    {
        aim (density, s.density, 0.0, 1.0);
        aim (size, s.size, 0.0, 1.0);
    }

    float tick() noexcept
    {
        if (ticks == 0)
            control();
        ticks = (ticks + 1) % tickSamples;

        // It waits in pops, not seconds, so a new Density is heard at once.
        while (until < step)
        {
            pop (std::clamp (until / step, 0.0, 1.0));
            until += gap();
        }
        until -= step;

        auto x = 0.0;
        for (auto& body : bodies)
            x += body.tick();
        if (thumpSize > 1.0e-5)
        {
            thumpSize *= thumpFades;
            thumpHz += (24.0 - thumpHz) * thumpDrops;
            thumpTurn += thumpHz / rate;
            thumpTurn -= std::floor (thumpTurn);
        }
        else
            thumpSize = 0.0;
        thumpHeard = thumpSize + thumpHeard > 1.0e-9 ? thumpHeard + (thumpSize - thumpHeard) * thumpOn : 0.0;
        x += thumpHeard * std::sin (6.283185307179586 * thumpTurn);
        return static_cast<float> (underOne (x * level));
    }

    // 0 to 1.
    double moves() const noexcept { return std::clamp (movedBy - usual, 0.0, 1.0); }

private:
    // A pop of one length: a click, ringing for less than a turn.
    struct Body
    {
        Clicks clicks;
        double real = 0.0, imaginary = 0.0, turnsReal = 0.0, turnsImaginary = 0.0, drive = 1.0;

        void prepare (double bodyRate, double seconds) noexcept
        {
            clicks.prepare (bodyRate);
            real = imaginary = 0.0;
            const auto fades = std::exp (-1.0 / (seconds * bodyRate)), turn = 2.6 / (seconds * bodyRate);
            turnsReal = fades * std::cos (turn);
            turnsImaginary = fades * std::sin (turn);
            // The longer it rings the more there is of it, so the less it is driven.
            drive = 48000.0 / bodyRate * 0.8 * std::pow (0.0001 / seconds, 0.35);
        }
        double tick() noexcept
        {
            const auto click = static_cast<double> (clicks.tick()), in = click * drive;
            const auto r = real * turnsReal - imaginary * turnsImaginary + in;
            imaginary = real * turnsImaginary + imaginary * turnsReal;
            real = r;
            if (std::abs (real) + std::abs (imaginary) < 1.0e-12)
                real = imaginary = 0.0;   // numbers this small are slow to work out
            return imaginary + 0.55 * click;
        }
    };

    // To the next pop, where 1 is the average.
    double gap() noexcept
    {
        // Two in five follow close on the last. The rest wait longer, so there are as many in all.
        constexpr auto close = 0.4;
        const auto near = std::min (0.25, 0.018 * perSecond (density.now));
        return random.chance (close) ? random.wait (near) : random.wait ((1.0 - close * near) / (1.0 - close));
    }

    void pop (double part) noexcept
    {
        const auto big = random.around (1.0, 0.95);
        const auto loud = std::min (1.0, (0.12 + 0.2 * size.now) * big);
        // Bigger pops are longer.
        const auto length = std::clamp (0.3 + 2.0 * size.now + 0.55 * std::log (big) + 0.5 * random.swing(), 0.0, static_cast<double> (bodies.size() - 1));
        const auto way = random.chance (0.5) ? loud : -loud;
        const auto shorter = std::min (static_cast<std::size_t> (length), bodies.size() - 2);
        const auto longer = length - static_cast<double> (shorter);
        bodies[shorter].clicks.add (part, way * (1.0 - longer));
        bodies[shorter + 1].clicks.add (part, way * longer);
        movedBy = std::max (movedBy, std::min (1.0, 1.6 * loud));

        // Drawn for every pop, thump or not, so that what has gone before never changes what is drawn next.
        const auto hz = random.between (70.0, 110.0);
        const auto deep = std::max (0.0, 2.0 * size.now - 1.0);
        if (deep > 0.0 && big > 2.6 && thumpSize < 0.1)
        {
            thumpSize = std::min (0.6, 0.9 * deep * loud);
            thumpHz = hz;
            thumpTurn = 0.0;
        }
    }

    void control() noexcept
    {
        density.tick (ease);
        size.tick (ease);
        movedBy *= falls;
        usual += (movedBy - usual) * glideOver (0.5, rate / tickSamples);
        step = perSecond (density.now) / rate;
        thumpDrops = glideOver (0.06, rate);
        // The ceiling: past about 600 a second, a bed grows more slowly, then not at all.
        level = 1.0 / std::sqrt (1.0 + perSecond (density.now) / 600.0);
    }

    static constexpr std::array<double, 5> lengths { 0.00003, 0.0001, 0.0004, 0.0012, 0.0035 };

    Random random;
    std::array<Body, 5> bodies;
    Glide density { 0.45, 0.45 }, size { 0.4, 0.4 };
    double rate = 48000.0, ease = 1.0, falls = 0.0, until = 0.0, step = 0.01, level = 1.0, movedBy = 0.0, usual = 0.0;
    double thumpSize = 0.0, thumpHeard = 0.0, thumpHz = 80.0, thumpTurn = 0.0, thumpFades = 0.0, thumpDrops = 0.0, thumpOn = 1.0;
    int ticks = 0;
};
}
