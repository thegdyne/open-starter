#pragma once

#include "../../../engine/HostTime.h"
#include "Glide.h"
#include <algorithm>
#include <cmath>
#include <optional>

// The clock: the host's time, made safe to build on. It knows nothing of buffers or loops.
//
// Each block: block() with the host's time, then tick (n) for each few samples (tickSamples, or what is left of the
// block), which says where the song is at the first of them. Between blocks it counts at the host's tempo. A cycle
// that turns round inside a block turns round here too.
//
// It follows the host only while SYNC is on, the host plays, and the host gives a tempo and a place. Otherwise there is
// no beat (following is false), unless it was given a tempo of its own with alone(): then it carries on by itself, in 4/4,
// from where the song was, and there is always a beat. That is for a sweep or an echo, which must not stop when the song
// does. A loop that belongs to the song leaves alone() off.
namespace rumination
{
class Clock
{
public:
    struct Now
    {
        bool following = false;   // there is a beat
        bool own = false;         // it is the clock's own, not the host's
        bool started = false;     // following from here: the host started, or SYNC went on
        bool stopped = false;     // no longer following, from here
        bool jumped = false;      // the song went somewhere else: a cycle, or the playhead moved
        double beat = 0.0;        // where the song is, in quarter notes
        double bpm = 120.0;
        double samplesPerBeat = 24000.0;
        double barStart = 0.0;    // where this bar began
        double barBeats = 4.0;    // a bar's length, in quarter notes
        double unit = 1.0;        // the grid's step: the meter's lower number, a quarter note at most

        double nextBar() const noexcept { return barStart + barBeats; }
    };

    static constexpr double jumpSeconds = 0.01;   // further than this from where it should be: the song jumped

    // Logic can give its old place for the first block after Play, then the right one: a jump this soon is the start.
    static constexpr double settleSeconds = 0.1;

    void prepare (double newRate) noexcept
    {
        rate = newRate;
        now = {};
        now.samplesPerBeat = 0.5 * rate;
        cycling = startedNext = stoppedNext = jumpedNext = false;
        sinceStart = 0.0;
    }

    // The tempo to keep by itself when there is no song to follow; 0 for none, as it starts. With SYNC on, a host that is
    // stopped but gives its tempo is believed before this.
    void alone (double bpm) noexcept { ownBpm = isSane (bpm) && bpm > 0.0 ? std::clamp (bpm, 1.0, 999.0) : 0.0; }

    // Before each block's ticks.
    void block (const engine::HostTime& host, bool sync) noexcept
    {
        const auto given = [] (const std::optional<double>& v) { return v.has_value() && isSane (*v); };
        if (! (sync && host.playing && given (host.bpm) && *host.bpm >= 1.0 && given (host.beats)))
        {
            if (ownBpm > 0.0)
            {
                keepOwn (sync && given (host.bpm) && *host.bpm >= 1.0 ? *host.bpm : ownBpm);
                return;
            }
            stoppedNext = stoppedNext || now.following;
            now.following = now.own = cycling = startedNext = jumpedNext = false;
            return;
        }

        const auto beat = *host.beats;
        now.bpm = *host.bpm;
        now.samplesPerBeat = 60.0 / now.bpm * rate;
        now.barBeats = 4.0;
        now.unit = 1.0;
        if (host.meter && host.meter->top > 0 && host.meter->bottom > 0)
        {
            now.unit = std::min (1.0, 4.0 / host.meter->bottom);
            now.barBeats = 4.0 * host.meter->top / host.meter->bottom;
        }

        if (! now.following || now.own)
        {
            startedNext = true;
            stoppedNext = jumpedNext = false;
            sinceStart = 0.0;
        }
        else if (std::abs (beat - now.beat) * now.samplesPerBeat > jumpSeconds * rate)
            (sinceStart < settleSeconds * rate ? startedNext : jumpedNext) = true;
        now.following = true;
        now.own = false;
        now.beat = beat;

        cycling = host.cycle && isSane (host.cycle->from) && isSane (host.cycle->to) && host.cycle->to - host.cycle->from > 0.01
                  && beat < host.cycle->to;
        if (cycling)
            cycle = *host.cycle;
        now.barStart = given (host.barStart) ? *host.barStart : 0.0;   // none given: bars from the song's start
        alignBar();
    }

    // Where the song is now; then n samples on.
    Now tick (int n) noexcept
    {
        auto out = now;
        out.started = startedNext;
        out.stopped = stoppedNext;
        out.jumped = jumpedNext;
        startedNext = stoppedNext = jumpedNext = false;
        if (now.following)
        {
            now.beat += static_cast<double> (n) / now.samplesPerBeat;
            sinceStart += n;
            if (cycling && now.beat >= cycle.to - 1e-9)
            {
                now.beat -= cycle.to - cycle.from;
                jumpedNext = true;
            }
            alignBar();
        }
        return out;
    }

private:
    // No song: on from where it was, at this tempo.
    void keepOwn (double bpm) noexcept
    {
        startedNext = startedNext || ! now.following;
        now.following = now.own = true;
        cycling = stoppedNext = jumpedNext = false;
        now.bpm = bpm;
        now.samplesPerBeat = 60.0 / bpm * rate;
        if (now.barBeats != 4.0)
            now.barStart = 4.0 * std::floor (now.beat / 4.0);
        now.barBeats = 4.0;
        now.unit = 1.0;
        alignBar();
    }

    // The bar the song is in, from any bar line.
    void alignBar() noexcept { now.barStart += std::floor ((now.beat - now.barStart) / now.barBeats + 1e-9) * now.barBeats; }

    double rate = 48000.0, sinceStart = 0.0, ownBpm = 0.0;
    Now now;
    engine::HostTime::Cycle cycle;
    bool cycling = false, startedNext = false, stoppedNext = false, jumpedNext = false;
};
}
