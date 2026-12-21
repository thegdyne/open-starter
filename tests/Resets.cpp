// params/Resets.h: Reset buttons, on their own.

#include "params/Resets.h"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <string_view>
#include <vector>

namespace
{
inline constexpr params::FloatParameter time { "time", "Time", 20.0f, 1500.0f, 340.0f, 0.3f, "ms", 1 };
inline constexpr params::FloatParameter level { "level", "Level", 0.0f, 100.0f, 80.0f, 1.0f, "%", 1 };
inline constexpr params::FloatParameter timeMod { "time_mod", "Time Mod", -100.0f, 100.0f, 0.0f, 1.0f, "%", 1 };
inline constexpr params::BoolParameter fine { "fine", "Fine", false, 1 };
inline constexpr params::BoolParameter reset { "reset", "Reset", false, 1 };
inline constexpr params::BoolParameter resetMod { "reset_mod", "Reset Mod", false, 1 };

inline constexpr std::array<const params::FloatParameter*, 2> knobs { &time, &level };
inline constexpr std::array<const params::FloatParameter*, 1> mods { &timeMod };
inline constexpr std::array buttons { params::Reset { &reset, knobs, false }, params::Reset { &resetMod, mods, true } };

struct Moved
{
    const char* id;
    float value;
};

std::vector<Moved> movesOf (params::Resets<buttons.size()>& resets)
{
    std::vector<Moved> moved;
    resets.moves ([&] (const params::FloatParameter& knob, float value) { moved.push_back ({ knob.id, value }); });
    return moved;
}
}

TEST_CASE ("Reset puts its knobs back where they start, Reset Mod sends its attenuverters to 0, each once a press", "[resets]")
{
    params::Resets<buttons.size()> resets { buttons };
    resets.start ({ false, false });
    CHECK (movesOf (resets).empty());

    resets.take ({ true, false });
    resets.take ({ true, false });   // still held: one press
    const auto first = movesOf (resets);
    REQUIRE (first.size() == 2);
    CHECK (std::string_view (first[0].id) == "time");
    CHECK (std::abs (first[0].value - 340.0f) < 1e-6f);
    CHECK (std::abs (first[1].value - 80.0f) < 1e-6f);
    CHECK (movesOf (resets).empty());

    resets.take ({ false, true });
    const auto second = movesOf (resets);
    REQUIRE (second.size() == 1);
    CHECK (std::string_view (second[0].id) == "time_mod");
    CHECK (std::abs (second[0].value) < 1e-6f);
}

TEST_CASE ("A Reset held down when a project loads moves nothing", "[resets]")
{
    params::Resets<buttons.size()> resets { buttons };
    resets.start ({ true, true });
    resets.take ({ true, true });
    CHECK (movesOf (resets).empty());
}

TEST_CASE ("Reset buttons are added to notSaved", "[resets]")
{
    constexpr auto notSaved = params::withResets (std::array { fine.id }, buttons);
    STATIC_REQUIRE (notSaved.size() == 3);
    CHECK (std::string_view (notSaved[0]) == "fine");
    CHECK (std::string_view (notSaved[1]) == "reset");
    CHECK (std::string_view (notSaved[2]) == "reset_mod");
}
