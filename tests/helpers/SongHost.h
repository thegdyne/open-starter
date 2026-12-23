#pragma once

#include "../../source/engine/HostTime.h"
#include <cmath>
#include <functional>
#include <optional>

namespace song
{
// A song, moved a sample at a time, so where it is is known at every sample.
struct Host
{
    double rate = 48000.0, beat = 0.0;
    bool playing = true;
    std::function<double (double)> tempo = [] (double) { return 120.0; };   // at a beat
    int top = 4, bottom = 4;
    std::optional<engine::HostTime::Cycle> cycle;
    bool givesBeats = true, givesBar = true;

    double bar() const { return 4.0 * top / bottom; }
    engine::HostTime time() const
    {
        engine::HostTime t;
        t.playing = playing;
        t.bpm = tempo (beat);
        if (givesBeats)
            t.beats = beat;
        if (givesBar)
            t.barStart = std::floor (beat / bar() + 1e-9) * bar();
        t.meter = engine::HostTime::Meter { top, bottom };
        t.cycle = cycle;
        return t;
    }
    void step()
    {
        if (! playing)
            return;
        beat += tempo (beat) / 60.0 / rate;
        if (cycle && beat >= cycle->to - 1e-9)
            beat -= cycle->to - cycle->from;
    }
};
}
