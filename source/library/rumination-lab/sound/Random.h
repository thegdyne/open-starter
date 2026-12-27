#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

// Where every random thing starts: chances, noise, drift and pops. Anything new uses this and never makes its own.
//
// One seed for each copy of a plugin, and a stream of its own for everything in it, by name:
//
//   rumination::Random random { rumination::freshSeed() };       // Seed.h. A test gives it a fixed one
//   hissLeft.prepare (rate, random.stream ("hiss").stream ("left"));
//   hissRight.prepare (rate, random.stream ("hiss").stream ("right"));
//   wander.start (random.stream ("drift"));
//
//   - The same seed gives the same numbers on every machine. What is worked out from them can differ in its last digits.
//   - Streams have nothing to do with each other, however close their seeds or names are. For two names to clash is a chance
//     of 1 in 4 billion.
//   - A stream comes from the seed and the names on the way to it, not from what has been drawn. So adding a part, or drawing
//     more in one, never changes another: a sound that is settled stays settled.
//   - Two with the same name are the same stream. Give each its own.
//
// The numbers are xoshiro128++ (Blackman and Vigna, public domain), which repeats after 2^128. Everything in it is a whole
// number of 32 bits, so JavaScript can give exactly the same ones and a sketch can match its plugin. Not for secrets.
//
// Chance (Seed.h) and the lines in the older effects stay as they are: their sounds were settled with them.
//
// It never allocates, locks or throws.
namespace rumination
{
class Random
{
public:
    explicit Random (std::uint32_t seed = 1) noexcept : Random (seed, 0) {}

    // A stream of its own, by name or by number.
    Random stream (std::string_view name) const noexcept
    {
        auto hash = 0x811c9dc5u;   // FNV-1a
        for (const auto letter : name)
            hash = (hash ^ static_cast<std::uint8_t> (letter)) * 0x01000193u;
        return Random (root, mixed (path + golden) ^ mixed (hash + 1u));
    }
    Random stream (std::size_t number) const noexcept
    {
        const auto high = static_cast<std::uint32_t> (static_cast<std::uint64_t> (number) >> 32);
        return Random (root, mixed (path + 2u * golden) ^ mixed (static_cast<std::uint32_t> (number) * golden + 3u) ^ (high == 0 ? 0u : mixed (high + 5u)));
    }

    // Back to its beginning.
    void restart() noexcept { *this = Random (root, path); }

    // 32 random bits. All the rest is made from these.
    std::uint32_t bits() noexcept
    {
        const auto result = std::rotl (state[0] + state[3], 7) + state[0];
        const auto shifted = state[1] << 9;
        state[2] ^= state[0];
        state[3] ^= state[1];
        state[1] ^= state[2];
        state[0] ^= state[3];
        state[2] ^= shifted;
        state[3] = std::rotl (state[3], 11);
        return result;
    }

    // 0 up to 1, never 1.
    double next() noexcept { return bits() * 0x1p-32; }
    // Evenly from low up to high.
    double between (double low, double high) noexcept { return low + (high - low) * next(); }
    // -1 to 1, evenly. As sound it is flat white noise, 4.8 dB under its peaks.
    double swing() noexcept { return 2.0 * next() - 1.0; }
    // Most near 0 and a few far out, as in nature: a bell curve, 1 on average (RMS). Never past 10.
    double bell() noexcept
    {
        if (spared)
        {
            spared = false;
            return spare;
        }
        double x, y, square;
        do
        {
            x = swing();
            y = swing();
            square = x * x + y * y;
        } while (square >= 1.0 || square == 0.0);
        const auto size = std::sqrt (-2.0 * std::log (square) / square);
        spare = y * size;
        spared = true;
        return x * size;
    }

    // True this much of the time: never at 0, always at 1.
    bool chance (double part) noexcept { return next() < part; }
    // One of so many, 0 up to count - 1, for a count of up to 4 billion.
    std::size_t pick (std::size_t count) noexcept
    {
        return static_cast<std::size_t> ((static_cast<std::uint64_t> (bits()) * std::max<std::uint64_t> (1, count)) >> 32);
    }
    // How long until the next, when they come by chance this long apart on average: pops, faults, drops of rain.
    double wait (double average) noexcept { return -std::max (0.0, average) * std::log (1.0 - next()); }
    // Mostly about middle, now and then many times it. spread: 0 is always middle, 1 is wild. Sizes of pops, lengths, gaps.
    double around (double middle, double spread) noexcept { return middle * std::exp (spread * bell()); }

private:
    static constexpr std::uint32_t golden = 0x9e3779b9u;

    Random (std::uint32_t seed, std::uint32_t way) noexcept : root (seed), path (way)
    {
        for (std::uint32_t k = 0; k < 4; ++k)
            state[k] = mixed (mixed (root + k * golden) + mixed (path ^ (k * 0x85ebca6bu)));
        if ((state[0] | state[1] | state[2] | state[3]) == 0)
            state[0] = 1;   // the one start it can't leave
    }

    // Changing any bit of what goes in changes about half of what comes out (MurmurHash3's last step).
    static std::uint32_t mixed (std::uint32_t x) noexcept
    {
        x = (x ^ (x >> 16)) * 0x85ebca6bu;
        x = (x ^ (x >> 13)) * 0xc2b2ae35u;
        return x ^ (x >> 16);
    }

    std::uint32_t root, path;
    std::array<std::uint32_t, 4> state {};
    double spare = 0.0;
    bool spared = false;
};
}
