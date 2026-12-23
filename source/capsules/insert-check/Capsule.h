#pragma once

#include "../../engine/HostTime.h"
#include "Parameters.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Insert Check: a test plugin, not for release. It answers whether a looper can live on an ordinary insert in Logic: does
// the host keep running it when stopped, with no region playing, and with the track muted? Rec records what comes in,
// Rec again loops it with the input muted. It keeps no time but its own: if the host stops running it, the loop stops too,
// and that is measured against the computer's clock.
namespace capsule
{
inline constexpr int editorWidth = 460;
inline constexpr int editorHeight = 470;

struct Settings
{
    float level = param::level.defaultValue;
    bool rec = false;
};

class Capsule
{
public:
    static constexpr double tailSeconds = 3600.0;   // as Hold Music: asks the host to keep running it over silence
    static constexpr std::array notSaved { param::rec.id };

    template <typename Get>
    static Settings read (Get&& get) noexcept
    {
        return { get (param::level), get (param::rec) > 0.5f };
    }

    void prepare (double newRate, const Settings&)
    {
        // The host may prepare it again at any time (on Play, say): the loop is kept unless the rate changes.
        put (atPrepares, ++prepares);
        if (newRate == rate && ! left.empty())
            return;
        rate = newRate;
        left.assign (static_cast<std::size_t> (rate * 60.0), 0.0f);
        right.assign (left.size(), 0.0f);
        length = place = 0;
        recording = false;
    }

    void setHostTime (const engine::HostTime& time) noexcept
    {
        put (atPlaying, time.playing ? 1.0 : 0.0);
        put (atBeat, time.beats.value_or (-1.0));
    }

    void process (float* l, float* r, int samples, const Settings& settings) noexcept
    {
        measure (samples);

        if (settings.rec && ! recording)
            length = place = 0;
        if (! settings.rec && recording)
            place = 0;
        recording = settings.rec;

        const auto target = settings.level * 0.01f;
        auto in = 0.0f, out = 0.0f;
        const auto fade = std::min<std::size_t> (static_cast<std::size_t> (rate * 0.005), length / 2);
        for (int i = 0; i < samples; ++i)
        {
            in = std::max ({ in, std::abs (l[i]), std::abs (r[i]) });
            level += (target - level) * 0.002f;
            if (recording)
            {
                if (length < left.size())
                {
                    left[length] = l[i];
                    right[length] = r[i];
                    ++length;
                }
            }
            else if (length > 0)
            {
                // 5 ms in and out at the join, so it doesn't click.
                const auto edge = std::min (place, length - 1 - place);
                const auto gain = level * (edge < fade ? static_cast<float> (edge) / static_cast<float> (fade) : 1.0f);
                l[i] = left[place] * gain;
                r[i] = right[place] * gain;
                place = place + 1 < length ? place + 1 : 0;
            }
            out = std::max ({ out, std::abs (l[i]), std::abs (r[i]) });
        }

        inPeak = std::max (inPeak, in);
        outPeak = std::max (outPeak, out);
        window += samples;
        if (window >= rate * 0.1)
        {
            put (atIn, inPeak);
            put (atOut, outPeak);
            inPeak = outPeak = 0.0f;
            window = 0.0;
        }
        put (atLooping, recording ? 1.0 : length > 0 ? 2.0 : 0.0);
        put (atLength, static_cast<double> (length) / rate);
        put (atPlace, static_cast<double> (place) / rate);
    }

    // The log's columns, in the order of the list below.
    static constexpr const char* logNames = "state,loop_s,place_s,host_playing,song_beat,in_peak,out_peak,running,stops_running,"
                                            "not_run_s,longest_gap_s,blocks,prepares";

    // Message thread.
    template <typename Out>
    void live (Out&& out)
    {
        std::array<float, count> now {};
        for (std::size_t i = 0; i < count; ++i)
            now[i] = shown[i].load (std::memory_order_relaxed);
        const auto then = lastRun.load (std::memory_order_relaxed);
        now[atRunning] = then != 0 && nanos() - then < 250'000'000 ? 1.0f : 0.0f;
        out ("check", std::span<const float> { now });
    }

private:
    enum : std::size_t { atLooping, atLength, atPlace, atPlaying, atBeat, atIn, atOut, atRunning, atSleeps, atMissed, atLongest, atBlocks, atPrepares, count };

    static std::int64_t nanos() noexcept
    {
        return std::chrono::duration_cast<std::chrono::nanoseconds> (std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    // How long since the last block, beyond the sound that block was for: over 0.1 s, the host had stopped running it.
    void measure (int samples) noexcept
    {
        const auto now = nanos();
        const auto then = lastRun.load (std::memory_order_relaxed);
        if (then != 0)
        {
            const auto gap = static_cast<double> (now - then) * 1e-9 - static_cast<double> (samples) / rate;
            if (gap > 0.1)
            {
                put (atSleeps, ++sleeps);
                put (atMissed, missed += gap);
                put (atLongest, longest = std::max (longest, gap));
            }
        }
        lastRun.store (now, std::memory_order_relaxed);
        put (atBlocks, ++blocks);
    }

    void put (std::size_t i, double value) noexcept { shown[i].store (static_cast<float> (value), std::memory_order_relaxed); }

    double rate = 0.0, window = 0.0, missed = 0.0, longest = 0.0;
    std::vector<float> left, right;
    std::size_t length = 0, place = 0;
    bool recording = false;
    float level = 0.0f, inPeak = 0.0f, outPeak = 0.0f;
    int sleeps = 0, blocks = 0, prepares = 0;
    std::atomic<std::int64_t> lastRun { 0 };
    std::array<std::atomic<float>, count> shown {};
};
}
