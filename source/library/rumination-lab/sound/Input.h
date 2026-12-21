#pragma once

#include "Frame.h"
#include "Glide.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

// The standard input stage, from Sloth No More: a level in dB and a Mute, smoothed over 15 ms, and its peaks
// for the page's input meter. Anything that isn't a number comes in as silence, and nothing louder than 100.
// What comes out is what the pedal hears and records; a Bypass should take the sound as it came instead.
namespace rumination
{
class Input
{
public:
    static constexpr float lowestDb = -24.0f, highestDb = 12.0f;

    void prepare (double rate, double db = 0.0, bool muted = false) noexcept
    {
        step = glideOver (0.015, rate);
        set (db, muted);
        gain.jump();
    }

    void set (double db, bool muted) noexcept { gain.to = muted ? 0.0 : std::pow (10.0, db / 20.0); }

    static double clean (float sample) noexcept
    {
        const auto value = static_cast<double> (sample);
        return isSane (value) ? std::clamp (value, -100.0, 100.0) : 0.0;
    }

    Frame tick (Frame in) noexcept
    {
        const auto g = gain.tick (step);
        const Frame out { static_cast<float> (clean (in.left) * g), static_cast<float> (clean (in.right) * g) };
        peakLeft = std::max (peakLeft, std::abs (out.left));
        peakRight = std::max (peakRight, std::abs (out.right));
        return out;
    }

    // After each block, for the page: the loudest since the last call.
    void publish() noexcept
    {
        raise (shown[0], peakLeft);
        raise (shown[1], peakRight);
        peakLeft = peakRight = 0.0f;
    }
    std::array<float, 2> takePeaks() noexcept
    {
        return { shown[0].exchange (0.0f, std::memory_order_relaxed), shown[1].exchange (0.0f, std::memory_order_relaxed) };
    }

private:
    static void raise (std::atomic<float>& peak, float value) noexcept
    {
        auto now = peak.load (std::memory_order_relaxed);
        while (value > now && ! peak.compare_exchange_weak (now, value, std::memory_order_relaxed)) {}
    }

    Glide gain { 1.0, 1.0 };
    double step = 0.001;
    float peakLeft = 0.0f, peakRight = 0.0f;
    std::array<std::atomic<float>, 2> shown {};
};
}
