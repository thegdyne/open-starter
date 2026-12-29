// Roostin' Vampires' own tests: the panel's settings reach the reverb, and it sounds as the sketch does. The reverb itself is tested
// in tests/Wash.cpp. Run them with ./Tests "[capsule]".

#include <Capsule.h>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <span>
#include <string_view>
#include <vector>

namespace
{
using capsule::Capsule;
using capsule::Settings;

// A knock every half second.
float knock (int i) { return i % 24000 < 200 ? 0.6f * std::sin (0.09f * static_cast<float> (i % 24000)) : 0.0f; }

float tailOf (Capsule& capsule)
{
    auto tail = -1.0f;
    capsule.live ([&] (const char* name, std::span<const float> values) {
        if (std::string_view (name) == "tail")
            tail = values[0];
    });
    return tail;
}
}

TEST_CASE ("Every control on the panel reaches the reverb", "[capsule]")
{
    const auto settings = Capsule::read ([] (const auto& p) -> float {
        const std::string_view id = p.id;
        return id == "blend" ? 70.0f : id == "regen" ? 40.0f : id == "tone" ? -30.0f : id == "speed" ? 80.0f : id == "size" ? 20.0f
               : id == "index" ? 60.0f : id == "dense" ? 90.0f : id == "style" ? 2.0f : id == "change" ? 0.0f : 1.0f;
    });
    const auto near = [] (double a, double b) { return std::abs (a - b) < 1.0e-6; };
    CHECK (near (settings.mix, 0.7));
    CHECK (near (settings.regen, 0.4));
    CHECK (near (settings.tone, -0.3));
    CHECK (near (settings.speed, 0.8));
    CHECK (near (settings.size, 0.2));
    CHECK (near (settings.index, 0.6));
    CHECK (near (settings.dense, 0.9));
    CHECK (settings.style == rumination::Wash::shimmer);
    CHECK (settings.change == rumination::Wash::blend);
    CHECK (settings.hold);
}

TEST_CASE ("It is the library's reverb and limiter and nothing else, at any block size", "[capsule]")
{
    for (const auto block : { 1, 37, 512 })
    {
        CAPTURE (block);
        const Settings settings { .size = 0.4, .dense = 0.5, .regen = 0.9, .index = 0.7, .mix = 0.6, .style = rumination::Wash::distort };
        Capsule capsule (7u);
        capsule.prepare (48000.0, settings);
        rumination::Wash wash;
        wash.set (settings);
        wash.prepare (48000.0, rumination::Random { 7u });
        rumination::Limiter limiter;
        limiter.prepare (48000.0);

        std::vector<float> left (static_cast<std::size_t> (block)), right (left.size());
        auto same = true;
        for (int i = 0; i + block <= 96000; i += block)
        {
            for (int k = 0; k < block; ++k)
                left[static_cast<std::size_t> (k)] = right[static_cast<std::size_t> (k)] = knock (i + k);
            capsule.process (left.data(), right.data(), block, settings);
            wash.set (settings);
            for (int k = 0; k < block; ++k)
            {
                const auto out = limiter.tick (wash.tick ({ knock (i + k), knock (i + k) }));
                same = same && std::abs (out.left - left[static_cast<std::size_t> (k)]) < 1.0e-6f && std::abs (out.right - right[static_cast<std::size_t> (k)]) < 1.0e-6f;
            }
        }
        CHECK (same);
    }
}

TEST_CASE ("The bats hear the tail: none in silence, more as Regen goes up, and HOLD by itself", "[capsule]")
{
    const auto after = [] (const Settings& settings, bool sound) {
        Capsule capsule (3u);
        capsule.prepare (48000.0, settings);
        std::array<float, 480> left {}, right {};
        for (int i = 0; i < 48000 * 6; i += 480)
        {
            for (int k = 0; k < 480; ++k)
                left[static_cast<std::size_t> (k)] = right[static_cast<std::size_t> (k)] = sound ? knock (i + k) : 0.0f;
            tailOf (capsule);   // the loudest since the last one
            capsule.process (left.data(), right.data(), 480, settings);
        }
        return tailOf (capsule);
    };
    CHECK (after ({ .regen = 0.3 }, false) == 0.0f);
    const auto low = after ({ .regen = 0.1 }, true), high = after ({ .regen = 1.0 }, true);
    CHECK (low < 0.5f * high);
    CHECK (high > 0.75f);

    Capsule capsule (3u);
    Settings settings;
    capsule.prepare (48000.0, settings);
    settings.hold = true;
    std::array<float, 480> left {}, right {};
    for (int i = 0; i < 300; ++i)
    {
        left.fill (0.0f);
        right.fill (0.0f);
        capsule.process (left.data(), right.data(), 480, settings);
    }
    CHECK (tailOf (capsule) > 0.02f);
}
