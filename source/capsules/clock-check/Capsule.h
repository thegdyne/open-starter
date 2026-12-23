#pragma once

#include "../../engine/HostTime.h"
#include "../../library/rumination-lab/sound/Clock.h"
#include "../../library/rumination-lab/sound/Glide.h"
#include "../../library/rumination-lab/sound/Phase.h"
#include "Parameters.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <span>

// Clock Check: a test plugin, not for release. It clicks from the library's Clock and Phase on every beat (every eighth
// in 6/8 and the like), higher on the bar, over the sound that comes in. Played beside the host's own metronome, the two
// should sound as one. The page shows what the host says and what the clock made of it.
namespace capsule
{
inline constexpr int editorWidth = 420;
inline constexpr int editorHeight = 360;

struct Settings
{
    float levelDb = param::level.defaultValue;
};

class Capsule
{
public:
    template <typename Get>
    static Settings read (Get&& get) noexcept
    {
        return { get (param::level) };
    }

    void prepare (double newRate, const Settings&) noexcept
    {
        rate = newRate;
        clock.prepare (rate);
        phase.reset();
        sinceClick = 1e9;
        due = -1;
        was = {};
    }

    void setHostTime (const engine::HostTime& time) noexcept
    {
        clock.block (time, true);
        put (atPlaying, time.playing);
        put (atGives, time.bpm.has_value());
        put (atGives + 1, time.beats.has_value());
        put (atGives + 2, time.barStart.has_value());
        put (atGives + 3, time.meter.has_value());
        put (atGives + 4, time.cycle.has_value());
        if (time.meter)
        {
            shown[atMeter].store (static_cast<float> (time.meter->top), std::memory_order_relaxed);
            shown[atMeter + 1].store (static_cast<float> (time.meter->bottom), std::memory_order_relaxed);
        }
    }

    void process (float* left, float* right, int samples, const Settings& settings) noexcept
    {
        const auto level = std::pow (10.0, static_cast<double> (settings.levelDb) / 20.0);
        for (int done = 0; done < samples;)
        {
            const auto n = std::min (rumination::tickSamples, samples - done);
            tick (n);
            for (int i = 0; i < n; ++i, sinceClick += 1.0)
            {
                if (i == due)
                    sinceClick = 0.0;
                const auto t = sinceClick / rate;
                if (t > 0.05)
                    continue;
                const auto click = static_cast<float> (level * std::exp (-t * 120.0) * std::sin (6.283185307179586 * pitch * t));
                left[done + i] += click;
                right[done + i] += click;
            }
            done += n;
        }
    }

    template <typename Out>
    void live (Out&& out)
    {
        std::array<float, count> now {};
        for (std::size_t i = 0; i < count; ++i)
            now[i] = shown[i].load (std::memory_order_relaxed);
        out ("clock", std::span<const float> { now });
    }

private:
    // Whether a click falls in this tick, and on which sample (due).
    void tick (int n) noexcept
    {
        const auto now = clock.tick (n);
        rumination::Phase::Settings loop;
        loop.beats = now.barBeats;
        loop.samplesPerBeat = now.samplesPerBeat;
        const auto at = phase.tick (now, loop, n);

        due = -1;
        if (now.following)
        {
            constexpr auto hair = 1e-6;
            const auto step = now.unit, length = static_cast<double> (n) / now.samplesPerBeat;
            const auto beats = std::max (1, static_cast<int> (std::lround (now.barBeats / step)));
            const auto before = static_cast<int> (std::floor ((at.place - hair) / step));   // the beat it is in already
            const auto after = static_cast<int> (std::floor ((at.place + length - hair) / step));
            const auto clicks = [&] (int beat, int sample) {
                if (sinceClick < 0.02 * rate)
                    return;
                due = std::clamp (sample, 0, n - 1);
                pitch = ((beat % beats) + beats) % beats == 0 ? 2000.0 : 1200.0;
            };
            if (after > before)
                clicks (after, static_cast<int> (std::lround ((after * step - at.place) * now.samplesPerBeat)));
            else if (was.following && ! at.jumped && ((before - lastBeat) % beats + beats) % beats == 1)
                clicks (before, 0);   // the host nudged past the beat between two blocks
            lastBeat = after;
        }

        // What the page shows. The largest nudge: how far the host's place was from where the clock had counted to.
        if (now.following && was.following && ! now.started && ! now.jumped)
            nudge = std::max (nudge, std::abs (now.beat - next) * 60000.0 / now.bpm);
        else if (now.started)
            nudge = 0.0;
        next = now.beat + static_cast<double> (n) / now.samplesPerBeat;
        starts += now.started ? 1 : 0;
        stops += now.stopped ? 1 : 0;
        jumps += now.jumped ? 1 : 0;
        put (atFollowing, now.following);
        const auto show = [this] (std::size_t i, double v) { shown[i].store (static_cast<float> (v), std::memory_order_relaxed); };
        show (atBeat, now.following ? (now.beat - now.barStart) / now.unit + 1.0 : 0.0);
        show (atBpm, now.bpm);
        show (atStarts, starts);
        show (atStarts + 1, stops);
        show (atStarts + 2, jumps);
        show (atNudge, nudge);
        was = now;
    }

    // The page's list, in order.
    enum : std::size_t { atPlaying, atFollowing, atBeat, atBpm, atMeter, atStarts = atMeter + 2, atNudge = atStarts + 3, atGives, count = atGives + 5 };
    void put (std::size_t i, bool on) noexcept { shown[i].store (on ? 1.0f : 0.0f, std::memory_order_relaxed); }

    double rate = 48000.0, sinceClick = 1e9, pitch = 1200.0, next = 0.0, nudge = 0.0;
    int due = -1, lastBeat = 0, starts = 0, stops = 0, jumps = 0;
    rumination::Clock clock;
    rumination::Clock::Now was;
    rumination::Phase phase;
    std::array<std::atomic<float>, count> shown {};
};
}
