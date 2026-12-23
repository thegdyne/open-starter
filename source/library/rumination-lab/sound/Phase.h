#pragma once

#include "Clock.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

// Where a loop is, from the clock. It holds no sound: give it the loop's length in beats, and each tick it says how far
// into the loop to play, and how fast to go through what was recorded to stay in time.
//
//   - The host starts (or SYNC goes on): the bar the song is in is the loop's bar 1; within 50 ms of the next bar, that one.
//   - A loop just recorded: lock() with the song's beat at its start, and it plays where it was played.
//   - The song cycles or jumps: the loop goes with it.
//   - The tempo changes: the loop stretches.
//   - Speed or Rev changes: it carries on from where it is. Back at 1, it joins the song again on the next bar.
//   - Restart (RTZ): it starts again on the next bar.
//   - The host stops: it plays on, free, from where it is, at the tempo it had.
namespace rumination
{
class Phase
{
public:
    struct Settings
    {
        double beats = 4.0;                 // the loop's length
        double beatInBar = 0.0;             // where in its bar it starts (Timeline::Loop)
        double samplesPerBeat = 24000.0;    // as recorded: its samples over its beats
        double speed = 1.0;                 // -2 to 2; stepped while there is a beat
        bool reverse = false;
        std::uint32_t restarts = 0;         // each time it changes: a restart
    };

    struct Out
    {
        double place = 0.0;    // beats into the loop, 0 to its length
        double rate = 1.0;     // recorded samples a sample: 1 as recorded, below 0 backwards
        bool jumped = false;   // it isn't where the last tick was heading: cut there. Otherwise ease to place
        bool restarting = false, joining = false;   // waiting for the next bar: a Restart, or Speed back at 1
    };

    // Speeds that keep the beat.
    static double stepped (double speed) noexcept
    {
        constexpr double steps[] { -2.0, -1.0, -0.5, -0.25, 0.0, 0.25, 0.5, 1.0, 2.0 };
        auto best = steps[0];
        for (const auto s : steps)
            if (std::abs (s - speed) < std::abs (best - speed))
                best = s;
        return best;
    }

    void reset() noexcept { *this = {}; }

    // A new loop, starting at this beat of the song.
    void lock (double beat) noexcept
    {
        home = from = beat;
        fromPlace = 0.0;
        speed = 1.0;
        locked = true;
        joining = restarting = false;
    }

    // Nothing locked: a new loop, from its start, or from a place in it (beats), when a loop already playing is put on its beats.
    void unlock (double place = 0.0) noexcept
    {
        locked = joining = restarting = false;
        heading = place;
        freeBeat = 0.0;
    }

    // The loop's start moved by this many beats: what is playing stays where it is, on its own beat.
    void shift (double beats) noexcept
    {
        home += beats;
        from += beats;
        heading -= beats;
    }

    // n: the samples until the next tick, as given to the clock.
    Out tick (const Clock::Now& now, const Settings& s, int n) noexcept
    {
        const auto length = std::max (1e-3, s.beats);
        const auto wrap = [length] (double v) {
            const auto r = std::fmod (v, length);
            return r < 0.0 ? r + length : r;
        };
        const auto restart = ticked && s.restarts != restartsWas;
        restartsWas = s.restarts;
        const auto asked = (now.following ? stepped (s.speed) : std::clamp (s.speed, -2.0, 2.0)) * (s.reverse ? -1.0 : 1.0);

        auto place = wrap (heading);
        auto beat = freeBeat > 1.0 ? freeBeat : std::max (1.0, s.samplesPerBeat);
        if (now.following)
        {
            beat = freeBeat = now.samplesPerBeat;
            if (now.started || ! locked)
            {
                lock (barOf (now) + s.beatInBar);
                speed = asked;
            }
            if (restart)
                restarting = true;
            if (std::abs (asked - speed) > 1e-9)
            {
                fromPlace = wrap (fromPlace + (now.beat - from) * speed);
                from = now.beat;
                speed = asked;
                joining = std::abs (speed - 1.0) < 1e-9;
                joinAt = lineFrom (now);
            }
            if (restart)
                joinAt = lineFrom (now);
            if ((joining || restarting) && (now.jumped || now.beat >= joinAt - 1e-9))
            {
                if (restarting)
                    home = barOf (now) + s.beatInBar;
                from = home;
                fromPlace = 0.0;
                joining = restarting = false;
            }
            place = wrap (fromPlace + (now.beat - from) * speed);
        }
        else
        {
            locked = joining = restarting = false;
            speed = asked;
            if (restart)
                place = 0.0;
        }

        Out out;
        out.place = place;
        const auto stretch = s.samplesPerBeat / beat;
        out.rate = speed * (std::abs (stretch - 1.0) < 1e-4 ? 1.0 : stretch);   // at the tempo it was recorded at, untouched
        out.jumped = ! ticked || std::abs (std::remainder (place - wrap (heading), length)) * beat > Clock::jumpSeconds * now.samplesPerBeat * now.bpm / 60.0;
        out.restarting = restarting;
        out.joining = joining;
        heading = place + speed * static_cast<double> (n) / beat;
        ticked = true;
        return out;
    }

private:
    // The bar a loop starts with: the one the song is in, or the next if that is under 50 ms away. A host's first block can
    // begin a little before the bar it plays from.
    static double barOf (const Clock::Now& now) noexcept { return now.nextBar() - now.beat < 0.05 * now.bpm / 60.0 ? now.nextBar() : now.barStart; }

    // This bar's line if the song is on it, else the next.
    static double lineFrom (const Clock::Now& now) noexcept { return now.beat - now.barStart < 1e-6 ? now.barStart : now.nextBar(); }

    double home = 0.0;                      // the song's beat the loop's start is on
    double from = 0.0, fromPlace = 0.0;     // place = fromPlace + (beat - from) x speed
    double speed = 1.0, joinAt = 0.0, heading = 0.0;
    double freeBeat = 0.0;                  // samples in a beat, kept when the host stops
    std::uint32_t restartsWas = 0;
    bool locked = false, joining = false, restarting = false, ticked = false;
};
}
