// Finding a control's value (engine/ControlValues.h): each control gets its own, in whatever order they were added, and the
// host's order is kept.

#include <catch2/catch_test_macros.hpp>
#include <array>
#include <atomic>
#include <cstddef>
#include <engine/ControlValues.h>

TEST_CASE ("Every one of 512 controls finds its own value", "[controls]")
{
    std::array<int, 513> entries {};
    std::array<std::atomic<float>, 512> values {};
    engine::ControlValues controls;
    CHECK (controls.find (&entries[0]) == nullptr);
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        const auto mixed = i * 197 % values.size();   // every one once, out of order
        controls.add (&entries[mixed], &values[mixed]);
    }
    auto right = true;
    for (std::size_t i = 0; i < values.size(); ++i)
        right = right && controls.find (&entries[i]) == &values[i] && controls.all()[i].first == &entries[i * 197 % values.size()];
    CHECK (right);
    CHECK (controls.find (&entries[512]) == nullptr);
}
