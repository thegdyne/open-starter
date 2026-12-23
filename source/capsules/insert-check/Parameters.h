#pragma once

#include "../../params/Params.h"

namespace capsule::param
{
inline constexpr params::FloatParameter level { "level", "Loop Level", 0.0f, 100.0f, 70.0f, 1.0f, "%", 1 };
inline constexpr params::BoolParameter rec { "rec", "Rec", false, 1 };
inline constexpr params::BoolParameter listen { "listen", "Listen to controller", false, 1 };

inline constexpr std::array floats { &level };
inline constexpr std::array<const params::SteppedParameter*, 0> stepped {};
inline constexpr std::array bools { &rec, &listen };
}
