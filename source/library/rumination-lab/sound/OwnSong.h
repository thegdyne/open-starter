#pragma once

#include "../../../engine/HostTime.h"
#include "Glide.h"
#include <algorithm>
#include <cmath>
#include <optional>

// The song of an instrument that runs by itself, with no DAW: Play, a tempo and Tap. It says what a DAW would, so Clock.h and
// everything after it are the same either way. Inside a DAW, don't use it: give Clock.h the DAW's own time.
//
//   song.prepare (rate);
//   each block:  clock.alone (song.tempo());                    // movement carries on when the song is stopped
//                clock.block (song.block (samples), true);      // then clock.tick() as ever
//
// Play always starts at bar 1, in 4/4. For an instrument that can also play in time with other apps there is LinkedSong.h, which
// is used the same way. All of it is for the sound's own thread.
namespace rumination
{
// A tempo from taps: from the third on, their average, to a whole BPM. Two seconds without one and it starts again.
class Taps
{
public:
    // When it was pressed, in seconds by any clock that doesn't stop.
    std::optional<double> tap (double seconds) noexcept
    {
        if (! isSane (seconds))
            return {};
        if (count > 0 && (seconds - last > 2.0 || seconds <= last))
            count = 0;
        if (count == 0)
            first = seconds;
        else if (count >= most)
            first += (seconds - first) / static_cast<double> (count);   // the last few count, so a new speed is soon followed
        last = seconds;
        count = std::min (count + 1, most);
        if (count < 3)
            return {};
        return std::round (60.0 * static_cast<double> (count - 1) / (last - first));
    }

private:
    static constexpr int most = 8;
    double first = 0.0, last = 0.0;
    int count = 0;
};

class OwnSong
{
public:
    static constexpr double slowest = 30.0, fastest = 300.0;

    void prepare (double newRate) noexcept { rate = newRate; }

    void tempo (double newBpm) noexcept
    {
        if (isSane (newBpm))
            bpm = std::clamp (newBpm, slowest, fastest);
    }
    double tempo() const noexcept { return bpm; }

    void play (bool on) noexcept
    {
        if (on && ! isPlaying)
            beat = 0.0;
        isPlaying = on;
    }
    bool playing() const noexcept { return isPlaying; }

    // A tap is on the beat, so once it has a tempo the song comes to the nearest one.
    void tap (double seconds) noexcept
    {
        const auto heard = taps.tap (seconds);
        if (! heard || *heard < slowest || *heard > fastest)
            return;
        bpm = *heard;
        beat = std::round (beat);
    }

    // What a DAW would say at the start of a block this long.
    engine::HostTime block (int samples) noexcept
    {
        engine::HostTime time;
        time.playing = isPlaying;
        time.bpm = bpm;
        time.beats = beat;
        time.barStart = 4.0 * std::floor (beat / 4.0 + 1e-9);
        time.meter = engine::HostTime::Meter {};
        if (isPlaying)
            beat += samples / rate * bpm / 60.0;
        return time;
    }

private:
    Taps taps;
    double rate = 48000.0, bpm = 120.0, beat = 0.0;
    bool isPlaying = false;
};
}
