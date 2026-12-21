#pragma once

#include "Params.h"
#include <array>
#include <cstddef>
#include <span>

// Reset buttons: each puts a list of knobs back, to where they start or to 0. Standard on every pedal: a
// section with knobs has a Reset, and one with attenuverters a Reset Mod that sends them to 0. Switches
// stay as they are. From Sloth No More.
//
// In the capsule:
//
//   inline constexpr std::array<const params::FloatParameter*, 3> delayKnobs { &param::time, &param::feedback, &param::level };
//   inline constexpr std::array<const params::FloatParameter*, 1> delayMods { &param::timeMod };
//   inline constexpr std::array resetButtons { params::Reset { &param::delayReset, delayKnobs, false },
//                                              params::Reset { &param::delayModReset, delayMods, true } };
//
//   static constexpr auto notSaved = params::withResets (std::array { param::fine.id }, resetButtons);
//   params::Resets<resetButtons.size()> resets { resetButtons };
//   prepare:  resets.start (resets.read (get))     held down now isn't a press, so loading moves nothing
//   process:  resets.take (resets.read (get))      once a block
//   template <typename Out> void takeMoves (Out&& out) noexcept { resets.moves (out); }
//
// Each button is a "trigger" with "reaction": "momentary" in midi-map.json. The page does the same on a
// click with Lab.resets, so it works while the host isn't playing.
namespace params
{
struct Reset
{
    const BoolParameter* button;
    std::span<const FloatParameter* const> knobs;
    bool toZero;

    float target (const FloatParameter& knob) const noexcept { return toZero ? 0.0f : knob.defaultValue; }
};

template <std::size_t count>
class Resets
{
public:
    using Pressed = std::array<bool, count>;

    constexpr explicit Resets (std::array<Reset, count> buttons) noexcept : list (buttons) {}

    // Which buttons are down, from the capsule's get (parameter).
    template <typename Get>
    Pressed read (Get&& get) const noexcept
    {
        Pressed down {};
        for (std::size_t i = 0; i < count; ++i)
            down[i] = get (*list[i].button) >= 0.5f;
        return down;
    }

    void start (const Pressed& down) noexcept
    {
        held = down;
        next = {};
    }

    void take (const Pressed& down) noexcept
    {
        for (std::size_t i = 0; i < count; ++i)
            next[i] = next[i] || (down[i] && ! held[i]);
        held = down;
    }

    // The knobs to move since the last call, as out (knob, value) in the knob's own units.
    template <typename Out>
    void moves (Out&& out) noexcept
    {
        for (std::size_t i = 0; i < count; ++i)
            if (next[i])
            {
                next[i] = false;
                for (const auto* knob : list[i].knobs)
                    out (*knob, list[i].target (*knob));
            }
    }

    const std::array<Reset, count>& buttons() const noexcept { return list; }

private:
    std::array<Reset, count> list;
    Pressed held {}, next {};
};

// A capsule's notSaved: its other ids, then each Reset button's.
template <std::size_t others, std::size_t count>
constexpr std::array<const char*, others + count> withResets (const std::array<const char*, others>& ids, const std::array<Reset, count>& buttons) noexcept
{
    std::array<const char*, others + count> all {};
    for (std::size_t i = 0; i < others; ++i)
        all[i] = ids[i];
    for (std::size_t i = 0; i < count; ++i)
        all[others + i] = buttons[i].button->id;
    return all;
}
}
