#pragma once

#include "../../timelooper/TickMath.h"
#include "EchoTime.h"
#include "Frame.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace rumination
{
// A stereo delay. Ping-Pong 0 repeats the input where it is; 100 sends the repeats left,
// right, left. Three lines make that: what is in the middle, what is at the sides, and a part
// that swaps sides each time round. Time can be a note length, `every`, by the clock given to
// time (now): then it follows the song's tempo.
class Echo
{
public:
    static constexpr double shortestSeconds = 0.002, longestSeconds = 3.0;

    struct Settings
    {
        float seconds = 0.34f;
        float feedback = 0.52f, pingPong = 0.55f, tone = 0.82f, flutter = 0.18f;
        bool hold = false;
        int every = Wheel::isFree;     // into Division, or free, at `seconds`
        float bend = 0.0f;             // octaves off that time: 0 is exact, 1 twice as long
    };

    void prepare (double newRate)
    {
        rate = newRate;
        const auto size = static_cast<int> ((longestSeconds + 0.05) * rate);
        for (auto& part : parts)
            part = Part { timelooper::TickLine (size), 0.0f };
        glide = 1.0 / (0.05 * rate);
        smoothing = at48k (0.002f, rate);
        starting = true;
        length.prepare (rate, shortestSeconds, longestSeconds);
    }

    void set (const Settings& s) noexcept
    {
        settings = s;
        length.set (static_cast<double> (s.seconds), s.every, static_cast<double> (s.bend));
        damping = at48k (0.08f + 0.88f * s.tone, rate);
        if (starting)
        {
            delay = length.samples();
            across = s.pingPong;
            starting = false;
        }
    }

    // What Clock::tick gave, every tickSamples, for `every`.
    void time (const Clock::Now& now) noexcept
    {
        length.time (now);
        if (length.startsHere())
            delay = length.samples();
    }

    // How long it should be now, and the length it is really playing (EchoTime::playing): one too long is halved until it fits.
    double seconds() const noexcept { return length.samples() / rate; }
    int playing() const noexcept { return length.playing(); }

    Frame tick (Frame in) noexcept
    {
        // A new time is reached like tape changing speed: never by more than half, so turning
        // Time bends the repeats instead of tearing through them.
        delay += std::clamp ((length.samples() - delay) * glide, -0.5, 0.5);
        length.hear (in.left, in.right);
        across += (settings.pingPong - across) * smoothing;
        wobble += 1.375 / rate;
        wobble -= std::floor (wobble);
        const auto flutter = std::sin (2.0 * std::numbers::pi * wobble) * static_cast<double> (settings.flutter) * 0.001 * rate;
        const auto at = std::max (2.0, delay + flutter);

        const auto middle = 0.5f * (in.left + in.right), side = 0.5f * (in.left - in.right);
        const auto a = turn (parts[0], at, middle, 1.0f);
        const auto b = turn (parts[1], at, side * (1.0f - across), 1.0f);
        const auto c = turn (parts[2], at, middle * across, -1.0f);
        // As loud in all, however far apart the repeats are.
        const auto level = 1.0f / std::sqrt (1.0f + across * across);
        return { level * (a + b + c), level * (a - b - c) };
    }

private:
    struct Part
    {
        timelooper::TickLine line { 1 };
        float low = 0.0f;
    };

    // One part, once: its repeat, and what goes round again. `sign` -1 swaps sides.
    float turn (Part& part, double at, float in, float sign) noexcept
    {
        const auto tap = read (part.line, at);
        if (settings.hold)
        {
            // Round and round as it is: nothing in, nothing lost.
            part.low = tap;
            part.line.write (sign * tap);
        }
        else
        {
            part.low += (tap - part.low) * damping;
            part.line.write (std::tanh (in + sign * settings.feedback * part.low));
        }
        return tap;
    }

    // `at` samples ago, before this sample is written.
    static float read (const timelooper::TickLine& line, double at) noexcept
    {
        const auto whole = static_cast<int> (at);
        const auto a = line.read (whole - 1), b = line.read (whole);
        return a + (b - a) * static_cast<float> (at - whole);
    }

    double rate = 48000.0, delay = 16320.0, wobble = 0.0, glide = 0.0004;
    Settings settings;
    EchoTime length;
    std::array<Part, 3> parts;
    float smoothing = 0.002f, damping = 0.8f, across = 0.55f;
    bool starting = true;
};
}
