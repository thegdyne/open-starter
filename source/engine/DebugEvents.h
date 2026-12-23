#pragma once

#include "HostTime.h"
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

// What a debug build notes as it happens (engine/DebugLog.h), and how it gets from the audio thread to the log:
// no locks, no memory allocated, no files. Only a debug build and the tests include this.
namespace engine::debug
{
// A number that isn't there. Not a NaN: the build's fast maths may take those for ordinary numbers.
inline constexpr double none = -1.0e300;
constexpr bool given (double v) noexcept { return v > -1.0e299; }

enum class What : std::uint8_t { parameter, start, stop, jump, cycle, prepare, project };
enum class By : std::uint8_t { host, panel, midi, plugin, project };

struct Event
{
    std::int64_t ticks = 0;     // when (juce::Time's high-resolution ticks)
    double beat = none;         // where the song was
    double was = none, now = none;
    int parameter = -1;
    What what = What::parameter;
    By by = By::host;
};

// A queue any thread can add to and one thread takes from. Full, it drops the event and counts it. Size: a power of 2.
template <std::size_t size>
class Queue
{
    static_assert (size > 1 && (size & (size - 1)) == 0);

public:
    Queue() noexcept
    {
        for (std::size_t i = 0; i < size; ++i)
            cells[i].turn.store (i, std::memory_order_relaxed);
    }

    bool push (const Event& event) noexcept
    {
        auto at = head.load (std::memory_order_relaxed);
        for (;;)
        {
            auto& cell = cells[static_cast<std::size_t> (at) & (size - 1)];
            const auto ahead = static_cast<std::int64_t> (cell.turn.load (std::memory_order_acquire) - at);
            if (ahead == 0)
            {
                if (head.compare_exchange_weak (at, at + 1, std::memory_order_relaxed))
                {
                    cell.event = event;
                    cell.turn.store (at + 1, std::memory_order_release);
                    return true;
                }
            }
            else if (ahead < 0)
            {
                lost.fetch_add (1, std::memory_order_relaxed);
                return false;
            }
            else
                at = head.load (std::memory_order_relaxed);
        }
    }

    // One thread only.
    bool pop (Event& event) noexcept
    {
        auto& cell = cells[static_cast<std::size_t> (tail) & (size - 1)];
        if (cell.turn.load (std::memory_order_acquire) != tail + 1)
            return false;
        event = cell.event;
        cell.turn.store (tail + size, std::memory_order_release);
        ++tail;
        return true;
    }

    // How many were dropped since last asked.
    std::uint32_t takeLost() noexcept { return lost.exchange (0, std::memory_order_relaxed); }

private:
    struct Cell
    {
        std::atomic<std::uint64_t> turn { 0 };
        Event event;
    };
    std::array<Cell, size> cells;
    std::atomic<std::uint64_t> head { 0 };
    std::uint64_t tail = 0;
    std::atomic<std::uint32_t> lost { 0 };
};

// Tells from each block's host time when the host started, stopped, jumped or went round its cycle, with where the song
// should have been and where the host says it is. It reports what the host says, as it says it: Logic's old place for the
// first block after Play shows as a start and then a jump. (The library's Clock.h makes sense of that; this doesn't.)
class HostWatch
{
public:
    static constexpr double jumpSeconds = 0.01;   // as Clock.h

    struct Seen
    {
        What what;
        double was, now;
    };

    void prepare (double newRate) noexcept
    {
        rate = newRate > 0.0 ? newRate : 48000.0;
        known = false;
    }

    std::optional<Seen> block (const HostTime& time, int samples) noexcept
    {
        const auto place = time.beats.value_or (none);
        const auto bpm = time.bpm && *time.bpm >= 1.0 ? *time.bpm : lastBpm;
        std::optional<Seen> seen;
        if (! known || time.playing != playing)
        {
            if (known || time.playing)
                seen = Seen { time.playing ? What::start : What::stop, known ? expected : none, place };
        }
        else if (given (place) && given (expected))
        {
            const auto close = [bpm] (double beats) { return std::abs (beats) * 60.0 / bpm <= jumpSeconds; };
            const auto off = place - expected;
            if (! close (off))
            {
                const auto turned = playing && time.cycle && close (off + time.cycle->to - time.cycle->from);
                seen = Seen { turned ? What::cycle : What::jump, expected, place };
            }
        }
        known = true;
        playing = time.playing;
        lastBpm = bpm;
        expected = given (place) && playing ? place + samples / rate * bpm / 60.0 : place;
        return seen;
    }

private:
    double rate = 48000.0, lastBpm = 120.0, expected = none;
    bool known = false, playing = false;
};
}
