#pragma once

#include "Clock.h"
#include "Division.h"
#include "Glide.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

// A plain modulation source: a wave going round, free or once every Division of the song. -1 to 1.
//
//   lfo.prepare (rate);
//   every tickSamples:  lfo.set (hz, Lfo::isFree, Lfo::sine);  lfo.time (now);      // what Clock::tick gave
//                       lfo.at (0.0) is where it is, and lfo.at (0.25) a quarter of a turn behind that.
//
// For a PatchGrid or a MatrixMixer it is a Signal::Shape::loop: { lfo.at (0.0), 0.0, loop }, with looped[column] = lfo.at
// (partOf (settings, column)). For a ramp that falls, turn its amount below 0. For a chorus or a flanger there is Wheel.h.
namespace rumination
{
class Lfo
{
public:
    enum Shape { sine, triangle, ramp, square, random, shapeCount };   // ramp climbs, random holds a new level each turn
    static constexpr int isFree = -1;

    void prepare (double newRate, std::uint32_t newSeed = 1) noexcept
    {
        rate = newRate;
        seed = newSeed;
        turns = 0.0;
    }

    // every: into Division, or isFree, at hz.
    void set (double hz, int every, int newShape) noexcept
    {
        speed = std::clamp (hz, 0.001, 100.0);
        length = every;
        shape = newShape;
    }

    void time (const Clock::Now& now) noexcept
    {
        if (length == isFree)
            turns += speed * tickSamples / rate;
        else if (! now.following)
            turns += tickSamples / Division::samples (now, length);
        else
        {
            // The song's own place in the turn. Only whole turns are counted here.
            const auto place = Division::turn (now, length), was = turns - std::floor (turns);
            turns = std::floor (turns) + place + (place < was - 0.5 ? 1.0 : 0.0);
        }
    }

    // Where it was this part of a turn ago.
    double at (double part) const noexcept
    {
        const auto t = turns - part, whole = std::floor (t), place = t - whole;
        switch (shape)
        {
            case triangle: return place < 0.25 ? 4.0 * place : place < 0.75 ? 2.0 - 4.0 * place : 4.0 * place - 4.0;
            case ramp: return 2.0 * place - 1.0;
            case square: return place < 0.5 ? 1.0 : -1.0;
            case random: return chance (static_cast<std::int64_t> (whole));
            default: return std::sin (6.283185307179586 * place);
        }
    }

private:
    // The same level for the same turn, so every column that reads it agrees.
    double chance (std::int64_t turn) const noexcept
    {
        auto x = static_cast<std::uint64_t> (turn) * 0x9e3779b97f4a7c15u + seed;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9u;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebu;
        return static_cast<double> ((x ^ (x >> 31)) >> 11) / 4503599627370496.0 - 1.0;
    }

    double rate = 48000.0, turns = 0.0, speed = 1.0;
    std::uint32_t seed = 1;
    int length = isFree, shape = sine;
};
}
