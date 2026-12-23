#pragma once

#include "../../params/Params.h"

namespace capsule::param
{
inline constexpr params::FloatParameter level { "level", "Click Level", -40.0f, 0.0f, -12.0f, 1.0f, "dB", 1 };

inline constexpr std::array floats { &level };
inline constexpr std::array<const params::SteppedParameter*, 0> stepped {};
inline constexpr std::array<const params::BoolParameter*, 0> bools {};
}
