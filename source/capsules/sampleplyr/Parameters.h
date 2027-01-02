#pragma once

#include "../../params/Params.h"

// The capsule's parameters (namespace capsule::param, the same in every capsule). Every one needs an entry in midi-map.json, beside this file.
namespace capsule::param
{
// How much of the plan is played.
inline constexpr params::FloatParameter amount { "amount", "Amount", 0.0f, 100.0f, 30.0f, 1.0f, "%", 1 };
// The reverb. At 0 it is dry.
inline constexpr params::FloatParameter space { "space", "Space", 0.0f, 100.0f, 0.0f, 1.0f, "%", 1 };
// The page's pads: the sample's place from 1, and the plugin puts them back to 0 itself.
inline constexpr params::FloatParameter hear { "hear", "Hear", 0.0f, 64.0f, 0.0f, 1.0f, "", 1 };
inline constexpr params::FloatParameter leave { "leave", "Leave out", 0.0f, 64.0f, 0.0f, 1.0f, "", 1 };

// The beat whose samples play. With SeedPLYR heard, it is the one that chooses.
inline constexpr params::SteppedParameter beat { "beat", "Beat", { "1st", "2nd", "3rd", "4th", "5th", "6th", "7th", "8th" }, 8, 0, 1 };

// Pressed, and the plugin lets go of these itself.
inline constexpr params::BoolParameter fresh { "new", "New", false, 1 };
inline constexpr params::BoolParameter back { "back", "Back", false, 1 };
inline constexpr params::BoolParameter look { "look", "Look again", false, 1 };
// Stays on until it is pressed again.
inline constexpr params::BoolParameter out { "out", "Out", false, 1 };

// Host parameter order: floats, then stepped, then bools.
inline constexpr std::array floats { &amount, &space, &hear, &leave };
inline constexpr std::array stepped { &beat };
inline constexpr std::array bools { &fresh, &back, &look, &out };
}
