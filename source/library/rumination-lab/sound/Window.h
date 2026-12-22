#pragma once

#include "Buffer.h"
#include "Frame.h"
#include "Glide.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// A window into a frozen Buffer, played in grains, so its speed and its pitch are apart: Speed walks through the
// window (1 as recorded, 0.5 half as fast at the same pitch, 0 holding one spot, below 0 backwards), Pitch is how fast
// each grain plays. Grain is each one's length: short is buzzy, long smears. From Hold Music.
//
// Position is where the window starts, across what was frozen, oldest on the left. Size is the part of what lies from
// there to the newest sound, so the knob is never dead. Grains overlap four deep with a raised-cosine shape, so at
// Speed 1 and Pitch 0 they add up to the sound itself. The window is a loop: a grain that reaches its end carries on
// from its start, so nothing past the end is heard, and the last 10 ms crossfade (equal power) into what leads into the
// start, so the join doesn't click wherever it falls. The loop is exactly the window's length.
namespace rumination
{
class Window
{
public:
    static constexpr double shortest = 0.04;   // seconds of window
    static constexpr int most = 8;             // grains at once

    struct Settings
    {
        double position = 0.0;    // 0 to 1
        double size = 1.0;        // 0 to 1, of what lies from Position to the newest sound
        double semitones = 0.0;
        double speed = 1.0;       // -2 to 2
        double grain = 0.1;       // seconds, 0.01 to 0.5
        bool playing = true;      // its transport: stopped, it fades out; played again, it starts from its start
    };

    void prepare (double newRate, std::uint32_t seed = 1)
    {
        rate = newRate;
        random = seed * 2654435761u + 1u;
        fade = glideOver (0.015, rate);
        slide = glideOver (0.03, rate);
        gain = {};
        grains = {};
        seen = 0;
        toBegin = begin = 0.0;
        toLength = length = 1.0;
        scan = 0.0;
        untilNext = 0.0;
    }

    // Every few samples, or as often as the controls change.
    void set (const Settings& s, const Buffer& buffer) noexcept
    {
        settings = s;
        settings.speed = std::clamp (s.speed, -2.0, 2.0);
        settings.grain = std::clamp (s.grain, 0.01, 0.5);
        const auto whole = static_cast<double> (buffer.length()), first = static_cast<double> (buffer.firstHeld());
        const auto least = std::round (shortest * rate);
        toBegin = std::min (std::round (first + std::clamp (s.position, 0.0, 1.0) * (whole - first)), whole - least);
        toLength = std::round (least + std::clamp (s.size, 0.0, 1.0) * std::max (0.0, whole - toBegin - least));
        step = std::exp2 (std::clamp (s.semitones, -24.0, 24.0) / 12.0);
    }

    // One frame of the window, after the buffer has recorded it. Nothing while the buffer isn't frozen.
    Frame tick (const Buffer& buffer) noexcept
    {
        const auto play = buffer.isOn() && settings.playing;
        gain.to = play ? 1.0 : 0.0;
        const auto again = play && ! wasPlaying && gain.now < 1e-5;   // played after it had faded out
        wasPlaying = play;
        if ((buffer.freezeCount() != seen && buffer.isOn()) || again)
        {
            // A new freeze, or Play: start at the window's beginning (its end, backwards), with nothing left over.
            seen = buffer.freezeCount();
            begin = toBegin;
            length = toLength;
            scan = settings.speed < 0.0 ? begin + length - 1.0 : begin;
            grains = {};
            untilNext = 0.0;
        }
        const auto level = gain.tick (fade);
        if (level < 1e-5 && ! play)
            return {};

        begin += (toBegin - begin) * slide;
        length += (toLength - length) * slide;

        // A new grain every quarter of a grain, where the scan is. Away from Speed 1 the grains no longer line up, and a
        // steady spacing would cancel some notes outright, so where they start is sprayed by up to 10 ms.
        const auto grainSamples = std::max (16.0, settings.grain * rate);
        untilNext -= 1.0;
        if (untilNext <= 0.0)
        {
            untilNext += grainSamples / 4.0;
            const auto spray = 0.01 * rate * std::min (1.0, std::abs (1.0 - std::abs (settings.speed))) * (noise() * 2.0 - 1.0);
            start (scan + spray, grainSamples, settings.speed < 0.0 ? -step : step);
        }

        Frame out;
        for (auto& g : grains)
        {
            if (g.left <= 0.0)
                continue;
            const auto shape = 0.5 - 0.5 * std::cos (6.283185307179586 * g.age / g.span);
            const auto heard = looped (buffer, g.at);
            out.left += static_cast<float> (shape) * heard.left;
            out.right += static_cast<float> (shape) * heard.right;
            g.at += g.step;
            g.age += 1.0;
            g.left -= 1.0;
        }

        // The scan walks through the window and goes round.
        scan += settings.speed;
        if (scan >= begin + length)
            scan = begin + std::fmod (scan - begin, std::max (1.0, length));
        else if (scan < begin)
            scan = begin + length - std::fmod (begin - scan, std::max (1.0, length));

        const auto g = static_cast<float> (0.5 * level);   // four raised cosines overlapping add to 2
        out.left *= g;
        out.right *= g;
        return out;
    }

    // As parts of the whole buffer, for the picture.
    double shownBegin (const Buffer& buffer) const noexcept { return (buffer.isOn() ? begin : toBegin) / static_cast<double> (buffer.length()); }
    double shownLength (const Buffer& buffer) const noexcept { return (buffer.isOn() ? length : toLength) / static_cast<double> (buffer.length()); }
    double shownHead (const Buffer& buffer) const noexcept { return scan / static_cast<double> (buffer.length()); }

private:
    struct Grain
    {
        double at = 0.0, step = 1.0, age = 0.0, span = 1.0, left = 0.0;
    };

    // The window as a loop: a place wrapped into it, and near its end crossfaded into what comes just before its start,
    // so the end runs into the start as if they were joined.
    Frame looped (const Buffer& buffer, double place) const noexcept
    {
        const auto span = std::max (1.0, length);
        place = begin + std::fmod (std::fmod (place - begin, span) + span, span);
        const auto join = std::min (0.01 * rate, 0.5 * span), left = begin + span - place;
        const Frame here { buffer.frozenAt (place, 0), buffer.frozenAt (place, 1) };
        if (left >= join)
            return here;
        const Frame before { buffer.frozenAt (place - span, 0), buffer.frozenAt (place - span, 1) };
        const auto x = left / join;   // 1 where the join starts, 0 at the end
        const auto keep = static_cast<float> (std::sin (1.5707963267948966 * x)), take = static_cast<float> (std::cos (1.5707963267948966 * x));
        return { here.left * keep + before.left * take, here.right * keep + before.right * take };
    }

    void start (double at, double span, double grainStep) noexcept
    {
        auto* free = &grains[0];
        for (auto& g : grains)
            if (g.left <= free->left)
                free = &g;   // a free one, or else the one nearest its end
        *free = { at, grainStep, 0.0, span, span };
    }

    double noise() noexcept
    {
        random = random * 1664525u + 1013904223u;
        return static_cast<double> (random >> 8) / 16777216.0;
    }

    double rate = 48000.0, fade = 0.001, slide = 0.001, step = 1.0;
    Settings settings;
    Glide gain;
    std::array<Grain, most> grains {};
    std::uint32_t seen = 0, random = 1;
    bool wasPlaying = false;
    double toBegin = 0.0, begin = 0.0, toLength = 1.0, length = 1.0, scan = 0.0, untilNext = 0.0;
};
}
