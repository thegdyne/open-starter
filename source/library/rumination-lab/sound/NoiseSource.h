#pragma once

#include "Random.h"
#include <concepts>

// What every noise source is, so an instrument can take any of them the same way: Hiss.h, Velvet.h, Crackle.h, Hum.h, Chip.h.
// A new one meets this too.
//
//   prepare (rate, random)   its own stream, so it never changes another's
//   set (settings)           as often as you like. Moves are smoothed
//   tick()                   the next sample, never past 1
//   moves()                  what it is doing, as a movement, -1 to 1
//
// So one can be a sound, a movement or both in a MatrixMixer or a PatchGrid:
//
//   as a sound:      mixer.arrives (hiss, { left.tick(), right.tick() });     // one of the mixer's sounds, its lateness Mixer::ownTime
//   as a movement:   signals[pops] = { crackle.moves() };       // in PatchGrid, or a MatrixMixer source after soundCount
//
// Use moves() for movement. A MatrixMixer reads a sound as a movement by how loud it is, and a steady hiss is always as loud.
// In a MatrixMixer each sound has a way in at the same place. A noise has no use for one: leave it off the page.
// Wander.h is movement only, so it isn't one of these.
namespace rumination
{
template <typename T>
concept NoiseSource = requires (T source, const T& same, double rate, Random random, typename T::Settings settings) {
    { source.prepare (rate, random) } noexcept;
    { source.set (settings) } noexcept;
    { source.tick() } noexcept -> std::same_as<float>;
    { same.moves() } noexcept -> std::convertible_to<double>;
};
}
