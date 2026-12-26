#pragma once

#include "Clock.h"
#include "Division.h"
#include "Glide.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

// A modulation source that goes round: free, from once in twenty minutes, or once every Division of the song. -1 to 1.
//
// Skew pushes the middle of the wave to one side: a triangle becomes a ramp either way, a square a narrow pulse or a wide one,
// and a sine leans or pinches. For a wave upside down, turn its amount below 0 (PatchGrid.h's Signal).
//
// Two of them make an LfoPair, and then each has Step: its own wave, caught and held each time the other comes round. Close
// rates give long patterns that nearly repeat.
//
//   lfo.prepare (rate);
//   every tickSamples:  lfo.set ({ hz, Lfo::isFree, Lfo::sine, skew });  lfo.time (now);      // what Clock::tick gave
//                       lfo.at (0.0) is where it is, and lfo.at (0.25) a quarter of a turn behind that.
//
// For a PatchGrid or a MatrixMixer it is a Signal::Shape::loop: { lfo.at (0.0), 0.0, loop }, with looped[column] = lfo.at
// (partOf (settings, column)). For a chorus or a flanger there is Wheel.h.
namespace rumination
{
class Lfo
{
public:
    // ramp climbs, hump is a sine's top half, random holds a new level each turn, step is for a pair.
    enum Shape { sine, triangle, ramp, square, hump, random, step, shapeCount };
    static constexpr int isFree = -1;

    struct Settings
    {
        double hz = 1.0;
        int every = isFree;   // or into Division
        int shape = sine;
        double skew = 0.0;    // -1 to 1
    };

    void prepare (double newRate, std::uint32_t newSeed = 1) noexcept
    {
        rate = newRate;
        seed = newSeed;
        turns = caught = 0.0;
        came = false;
    }
    void set (const Settings& s) noexcept { settings = s; }

    void time (const Clock::Now& now) noexcept
    {
        const auto before = std::floor (turns);
        if (settings.every == isFree)
            turns += std::clamp (settings.hz, 0.0005, 100.0) * tickSamples / rate;
        else if (! now.following)
            turns += tickSamples / Division::samples (now, settings.every);
        else
        {
            // The song's own place in the turn. Only whole turns are counted here.
            const auto place = Division::turn (now, settings.every), was = turns - before;
            turns = before + place + (place < was - 0.5 ? 1.0 : 0.0);
        }
        came = std::floor (turns) > before;
    }

    // How far round it is, 0 to 1.
    double place() const noexcept { return turns - std::floor (turns); }
    // Whether it came round to its start in the last tick.
    bool cameRound() const noexcept { return came; }
    // Back to its start now, for a note or a hit.
    void restart() noexcept { turns = std::floor (turns) + 1.0; }
    // Step catches the wave where it is.
    void hold() noexcept { caught = turns; }

    // Where it was this part of a turn ago.
    double at (double part) const noexcept
    {
        const auto t = (settings.shape == step ? caught : turns) - part, whole = std::floor (t), place = t - whole;
        switch (settings.shape)
        {
            case triangle: return 1.0 - 2.0 * std::abs (2.0 * leaning (place) - 1.0);
            case ramp: return 2.0 * leaning (place) - 1.0;
            case square: return leaning (place) < 0.5 ? 1.0 : -1.0;
            case hump: return 2.0 * std::sin (3.141592653589793 * leaning (place)) - 1.0;
            case random: return chance (static_cast<std::int64_t> (whole));
            default: return std::sin (6.283185307179586 * pinched (place));
        }
    }

private:
    // The middle of the turn moved to one side: the first half is gone through quicker and the second slower, or the reverse.
    double leaning (double place) const noexcept
    {
        const auto middle = 0.5 + 0.48 * std::clamp (settings.skew, -1.0, 1.0);
        return place < middle ? 0.5 * place / middle : 0.5 + 0.5 * (place - middle) / (1.0 - middle);
    }
    // A sine's top and bottom moved apart, or together.
    double pinched (double place) const noexcept
    {
        const auto top = 0.25 + 0.23 * std::clamp (settings.skew, -1.0, 1.0);
        return place < top ? 0.25 * place / top : place < 1.0 - top ? 0.25 + 0.5 * (place - top) / (1.0 - 2.0 * top) : 1.0 - 0.25 * (1.0 - place) / top;
    }
    // The same level for the same turn, so every column that reads it agrees.
    double chance (std::int64_t turn) const noexcept
    {
        auto x = static_cast<std::uint64_t> (turn) * 0x9e3779b97f4a7c15u + seed;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9u;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebu;
        return static_cast<double> ((x ^ (x >> 31)) >> 11) / 4503599627370496.0 - 1.0;
    }

    Settings settings;
    double rate = 48000.0, turns = 0.0, caught = 0.0;
    std::uint32_t seed = 1;
    bool came = false;
};

// Two, each catching its own wave for Step as the other comes round.
struct LfoPair
{
    Lfo one, two;

    void prepare (double rate, std::uint32_t seed = 1) noexcept
    {
        one.prepare (rate, seed);
        two.prepare (rate, seed + 1);
    }
    void time (const Clock::Now& now) noexcept
    {
        one.time (now);
        two.time (now);
        if (two.cameRound())
            one.hold();
        if (one.cameRound())
            two.hold();
    }
};
}
