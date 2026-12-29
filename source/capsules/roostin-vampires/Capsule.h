#pragma once

#include "../../library/rumination-lab/sound/Limiter.h"
#include "../../library/rumination-lab/sound/Seed.h"
#include "../../library/rumination-lab/sound/Wash.h"
#include "Parameters.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

// Roostin' Vampires: the library's Wash, a reverb to play like an instrument, then its Limiter, as in the sketch. The page is
// ui/index.html.
namespace capsule
{
// The window's opening size: the panel's own shape, 600 x 960, at 0.8. The page scales itself to fit.
inline constexpr int editorWidth = 480;
inline constexpr int editorHeight = 768;

using Settings = rumination::Wash::Settings;

class Capsule
{
public:
    // From the middle of Regen up the tail never fades. An hour, not infinity: release builds use fast maths.
    static constexpr double tailSeconds = 3600.0;
    static constexpr int latencySamples = rumination::Limiter::latencySamples;
    // Hold is held, so a project never opens with it stuck down.
    static constexpr std::array<const char*, 1> notSaved { param::hold.id };

    // Each copy of the plugin has its own seed, so two in a project don't wander together.
    Capsule() : Capsule (rumination::freshSeed()) {}
    explicit Capsule (std::uint32_t firstSeed) : seed (firstSeed) {}

    template <typename Get>
    static Settings read (Get&& get) noexcept
    {
        const auto part = [&] (const auto& knob) { return static_cast<double> (get (knob)) / 100.0; };
        const auto choice = [&] (const auto& knob) { return std::clamp (static_cast<int> (std::lround (get (knob))), 0, knob.count - 1); };
        return { .size = part (param::size),
                 .dense = part (param::dense),
                 .regen = part (param::regen),
                 .tone = part (param::tone),
                 .index = part (param::index),
                 .speed = part (param::speed),
                 .mix = part (param::blend),
                 .style = choice (param::style),
                 .change = choice (param::change),
                 .hold = get (param::hold) >= 0.5f };
    }

    void prepare (double rate, const Settings& settings)
    {
        wash.set (settings);
        wash.prepare (rate, rumination::Random { seed });
        limiter.prepare (rate);
        loudest.store (0.0f, std::memory_order_relaxed);
    }

    // In place, stereo.
    void process (float* left, float* right, int samples, const Settings& settings) noexcept
    {
        wash.set (settings);
        auto most = 0.0;
        for (int i = 0; i < samples; ++i)
        {
            const auto out = limiter.tick (wash.tick ({ left[i], right[i] }));
            left[i] = out.left;
            right[i] = out.right;
            most = std::max (most, wash.level());
        }
        raise (loudest, static_cast<float> (most));
    }

    // For the page, from the message thread: how loud the tail has been since the last call, and what the knobs are set to in words,
    // so the page has none of the sound's figures of its own. The three curves never change, so they are sent once.
    template <typename Out>
    void live (Out&& out)
    {
        const std::array tail { loudest.exchange (0.0f, std::memory_order_relaxed) };
        out ("tail", tail);
        static const auto sizes = curve ([] (double v) { return 1000.0 * rumination::Wash::secondsOf (v); });   // ms
        static const auto trips = curve (rumination::Wash::feedbackOf);                                          // what is left after a trip
        static const auto wobbles = curve (rumination::Wash::wobblesOf);                                         // a second
        out ("sizes", sizes);
        out ("trips", trips);
        out ("wobbles", wobbles);
    }

private:
    // Across the knob in steps that land on every measured place of all three (sixteenths and twentieths).
    template <typename Of>
    static std::array<float, 81> curve (Of&& of)
    {
        std::array<float, 81> values {};
        for (std::size_t i = 0; i < values.size(); ++i)
            values[i] = static_cast<float> (of (static_cast<double> (i) / 80.0));
        return values;
    }

    static void raise (std::atomic<float>& peak, float value) noexcept
    {
        auto now = peak.load (std::memory_order_relaxed);
        while (value > now && ! peak.compare_exchange_weak (now, value, std::memory_order_relaxed)) {}
    }

    std::uint32_t seed;
    rumination::Wash wash;
    rumination::Limiter limiter;
    std::atomic<float> loudest { 0.0f };
};
}
