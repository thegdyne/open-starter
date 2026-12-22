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
// each grain plays. From Hold Music. Two engines:
//
// Clean, for a stretch that sounds like the sound itself, only slower or faster: 43 ms grains overlapping by half,
// each placed where its waveform best continues the one before (WSOLA: searched 11 ms either way), so held notes don't
// beat or cancel. A hit is played once, sharp: the grain before it stops where the hit begins, and the hit starts its
// own grain, which rises in 2 ms. At Speed 1 and Pitch 0 every grain continues the last exactly: the sound itself.
//
// Grain, the creative one: grains of Grain's length, four deep, sprayed by up to 10 ms away from Speed 1.
//
// Position is where the window starts, across what was frozen, oldest on the left. Size is the part of what lies from
// there to the newest sound, so the knob is never dead. The window is a loop: a grain that reaches its end carries on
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
        double grain = 0.1;       // seconds, 0.01 to 0.5 (the Grain engine)
        bool playing = true;      // its transport: stopped, it fades out; played again, it starts from its start
        int engine = 0;           // 0 Clean, 1 Grain
    };

    void prepare (double newRate, std::uint32_t seed = 1)
    {
        rate = newRate;
        random = seed * 2654435761u + 1u;
        cleanSpan = std::round (0.0427 * rate);   // 2048 at 48 kHz
        cleanHop = std::round (cleanSpan / 2.0);
        reach = std::round (0.0107 * rate);       // how far either way a grain may move to line up
        lastStart = -1.0;
        playedHit = -1e18;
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
            lastStart = -1.0;
            playedHit = -1e18;
        }
        const auto level = gain.tick (fade);
        if (level < 1e-5 && ! play)
            return {};

        begin += (toBegin - begin) * slide;
        length += (toLength - length) * slide;

        const auto backwards = settings.speed < 0.0;
        untilNext -= 1.0;
        if (untilNext <= 0.0)
        {
            if (settings.engine == 0)
            {
                untilNext += cleanHop;
                startClean (buffer, backwards ? -step : step);
            }
            else
            {
                // A new grain every quarter of a grain, where the scan is. Away from Speed 1 the grains no longer line
                // up, and a steady spacing would cancel some notes outright, so where they start is sprayed by 10 ms.
                const auto grainSamples = std::max (16.0, settings.grain * rate);
                untilNext += grainSamples / 4.0;
                const auto spray = 0.01 * rate * std::min (1.0, std::abs (1.0 - std::abs (settings.speed))) * (noise() * 2.0 - 1.0);
                start (scan + spray, grainSamples, backwards ? -step : step, 0.5, false);
                lastStart = -1.0;
            }
        }

        Frame out;
        for (auto& g : grains)
        {
            if (g.left <= 0.0)
                continue;
            auto shape = 0.5 - 0.5 * std::cos (6.283185307179586 * g.age / g.span);
            if (g.sharp && g.age < g.span / 2.0)
                shape = std::min (1.0, g.age / (0.002 * rate));   // a hit: up in 2 ms, then down as any grain
            if (g.cut >= 0.0)
            {
                shape *= g.cut / (0.002 * rate);   // stopped where a hit begins: down in 2 ms
                g.cut -= 1.0;
                if (g.cut <= 0.0)
                    g.left = 0.0;
            }
            const auto heard = looped (buffer, g.at);
            out.left += static_cast<float> (shape * g.weight) * heard.left;
            out.right += static_cast<float> (shape * g.weight) * heard.right;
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

        out.left *= static_cast<float> (level);   // each grain's weight already makes its overlap add to 1
        out.right *= static_cast<float> (level);
        return out;
    }

    // As parts of the whole buffer, for the picture.
    double shownBegin (const Buffer& buffer) const noexcept { return (buffer.isOn() ? begin : toBegin) / static_cast<double> (buffer.length()); }
    double shownLength (const Buffer& buffer) const noexcept { return (buffer.isOn() ? length : toLength) / static_cast<double> (buffer.length()); }
    double shownHead (const Buffer& buffer) const noexcept { return scan / static_cast<double> (buffer.length()); }

private:
    struct Grain
    {
        double at = 0.0, step = 1.0, age = 0.0, span = 1.0, left = 0.0, weight = 0.5, cut = -1.0;
        bool sharp = false;
    };

    // One mono sample of the window as a loop, for lining grains up.
    float mono (const Buffer& buffer, double place) const noexcept
    {
        const auto f = looped (buffer, place);
        return f.left + f.right;
    }

    // Clean: the next grain, where the scan is, moved up to `reach` either way to where its waveform best continues the
    // grain before. Playing forwards, a hit is played once: grains before it stop short of it, and once the scan has
    // reached it, it starts a grain of its own.
    void startClean (const Buffer& buffer, double grainStep) noexcept
    {
        const auto target = scan, natural = lastStart + cleanHop * grainStep;
        if (lastStart < -0.5 || std::abs (natural - target) > 4.0 * reach
            || (std::abs (settings.speed - 1.0) < 1e-9 && std::abs (grainStep - 1.0) < 1e-9))
        {
            // The first grain, one after a jump (the window moved, or went round), or Speed 1 at Pitch 0: no searching.
            const auto place = lastStart < -0.5 || std::abs (natural - target) > 4.0 * reach ? target : natural;
            start (place, cleanSpan, grainStep, 1.0, false);
            lastStart = place;
            return;
        }

        auto lowest = target - reach, highest = target + reach;
        if (grainStep > 0.0)
        {
            const auto hit = hitNear (buffer, target - cleanHop * std::abs (settings.speed), target + cleanSpan * grainStep);
            if (hit > -1e17 && hit <= target + 1.0)
            {
                for (auto& g : grains)
                    if (g.left > 0.0 && g.cut < 0.0)
                        g.cut = 0.002 * rate;
                start (hit, cleanSpan, grainStep, 1.0, true);
                lastStart = hit;
                playedHit = hit;
                return;
            }
            if (hit > -1e17)
            {
                // A hit ahead: this grain ends where it begins, even if that means going back over what came before,
                // and if the scan reaches it before the next grain is due, the next grain comes when it does, so the
                // hit is on time to the sample.
                highest = std::min (highest, hit - cleanSpan * grainStep);
                lowest = std::min (lowest, highest);
                const auto due = (hit - target) / std::max (1e-6, settings.speed);
                if (due < untilNext)
                    untilNext = std::max (1.0, std::ceil (due));
            }
        }

        // Line up: where the last grain would have gone on to, against each place from lowest to highest, every 4th
        // sample of half a grain, every 2nd place; then the best of those, to the sample.
        constexpr int compared = 256;
        std::array<float, compared> want {};
        for (int k = 0; k < compared; ++k)
            want[static_cast<std::size_t> (k)] = mono (buffer, natural + 4.0 * k * grainStep);
        const auto travel = 4.0 * compared * grainStep;
        const auto low = lowest + std::min (0.0, travel), high = highest + std::max (0.0, travel);
        const auto across = static_cast<int> (std::min<double> (static_cast<double> (region.size()), (high - low) / 2.0 + 2.0));
        for (int m = 0; m < across; ++m)
            region[static_cast<std::size_t> (m)] = mono (buffer, low + 2.0 * m);
        const auto places = static_cast<int> ((highest - lowest) / 2.0);
        auto best = 0;
        auto bestScore = -1e30f;
        for (int d = 0; d <= places; ++d)
        {
            auto score = 0.0f;
            for (int k = 0; k < compared; ++k)
            {
                const auto at = static_cast<int> (std::lround ((lowest - low) / 2.0 + d + 2.0 * k * grainStep));
                if (at >= 0 && at < across)
                    score += want[static_cast<std::size_t> (k)] * region[static_cast<std::size_t> (at)];
            }
            if (score > bestScore)
            {
                bestScore = score;
                best = d;
            }
        }
        auto place = lowest + 2.0 * best;
        auto bestFine = -1e30f;
        for (int fine = -1; fine <= 1; ++fine)
        {
            const auto at = lowest + 2.0 * best + fine;
            if (at > highest)
                continue;
            auto score = 0.0f;
            for (int k = 0; k < compared; ++k)
                score += want[static_cast<std::size_t> (k)] * mono (buffer, at + 4.0 * k * grainStep);
            if (score > bestFine)
            {
                bestFine = score;
                place = at;
            }
        }
        start (place, cleanSpan, grainStep, 1.0, false);
        lastStart = place;
    }

    // Where a hit begins between from and to, if one does and it hasn't been played: the sound over 2 ms jumping to 8
    // times what it was over the 20 ms before, and loud enough to hear. The first one found.
    double hitNear (const Buffer& buffer, double from, double to) const noexcept
    {
        const auto small = 0.002 * rate, before = 0.02 * rate;
        const auto energy = [&] (double at, double over) {
            auto sum = 0.0;
            for (double i = 0.0; i < over; i += 4.0)
            {
                const auto v = static_cast<double> (mono (buffer, at + i));
                sum += v * v;
            }
            return sum / std::max (1.0, over / 4.0);
        };
        for (auto at = from; at < to; at += small)
        {
            if (std::abs (at - playedHit) < cleanSpan)
                continue;
            const auto now = energy (at, small);
            if (now > 1e-4 && now > 8.0 * energy (at - before, before))
                return at;
        }
        return -1e18;
    }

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

    void start (double at, double span, double grainStep, double weight, bool sharp) noexcept
    {
        auto* free = &grains[0];
        for (auto& g : grains)
            if (g.left <= free->left)
                free = &g;   // a free one, or else the one nearest its end
        *free = { at, grainStep, 0.0, span, span, weight, -1.0, sharp };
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
    double cleanSpan = 2048.0, cleanHop = 1024.0, reach = 512.0, lastStart = -1.0, playedHit = -1e18;
    std::array<float, 4096> region {};
    double toBegin = 0.0, begin = 0.0, toLength = 1.0, length = 1.0, scan = 0.0, untilNext = 0.0;
};
}
