#pragma once

#include "../../params/Params.h"

// Roostin' Vampires' parameters: every control on the panel (ui/index.html), starting where the sketch does (handoff/sketch.html).
// A percentage is 0 to 100 here and 0 to 1 in Wash.h.
namespace capsule::param
{
inline constexpr params::FloatParameter blend { "blend", "Blend", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr params::FloatParameter regen { "regen", "Regen", 0.0f, 100.0f, 30.0f, 1.0f, "%", 1 };
inline constexpr params::FloatParameter tone { "tone", "Tone", -100.0f, 100.0f, 0.0f, 1.0f, "%", 1 };
inline constexpr params::FloatParameter speed { "speed", "Speed", 0.0f, 100.0f, 25.0f, 1.0f, "%", 1 };
inline constexpr params::FloatParameter size { "size", "Size", 0.0f, 100.0f, 55.0f, 1.0f, "%", 1 };
inline constexpr params::FloatParameter index { "index", "Index", -100.0f, 100.0f, 0.0f, 1.0f, "%", 1 };
inline constexpr params::FloatParameter dense { "dense", "Dense", 0.0f, 100.0f, 0.0f, 1.0f, "%", 1 };

// In the order of Wash::Style and Wash::Change.
inline constexpr params::SteppedParameter style { "style", "Style", { "Limit", "Distort", "Shimmer" }, 3, 0, 1 };
inline constexpr params::SteppedParameter change { "change", "Change", { "Blend", "Glide", "Jump" }, 3, 1, 1 };

inline constexpr params::BoolParameter hold { "hold", "Hold", false, 1 };

// Host parameter order: floats, then stepped, then bools.
inline constexpr std::array floats { &blend, &regen, &tone, &speed, &size, &index, &dense };
inline constexpr std::array stepped { &style, &change };
inline constexpr std::array bools { &hold };
}
