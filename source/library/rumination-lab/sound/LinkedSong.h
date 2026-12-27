#pragma once

#include "OwnSong.h"
#include <ableton/Link.hpp>
#include <ableton/link/HostTimeFilter.hpp>
#include <chrono>
#include <cmath>
#include <cstddef>

// OwnSong.h, in time with other apps: on this machine, or on others on the same network. It uses Ableton Link, which many apps
// have, Bitwig among them. No app is in charge. Whoever changes the tempo changes it for all, Play and Stop go to every app that
// shares them, and one that closes takes nothing with it.
//
// It is used as OwnSong is, with these besides:
//
//   song.join (true);                      // from the page's thread, never the sound's
//   song.others()                          // how many it is in time with. 0: nobody, and it plays by itself
//   song.block (samples, latency)          // seconds until this block is heard, so that what is heard is together
//
//   - Joining takes the others' tempo. With nobody there it keeps its own.
//   - Play by itself starts at once. With others it waits for their next bar, and until then the song counts as stopped.
//   - A tap sets the tempo. It moves the beat only when nobody else is there, or it would throw them all.
//
// It needs PLUGIN_LINK on (CMakeLists.txt), which fetches Link itself: GPL version 2 or later. It uses the network, so don't put
// it in a plugin inside a DAW: there the DAW is the clock.
namespace rumination
{
class LinkedSong
{
public:
    LinkedSong() { link.enableStartStopSync (true); }

    void join (bool on) { link.enable (on); }
    bool joined() const { return link.isEnabled(); }
    std::size_t others() const { return link.numPeers(); }

    // Not while sound is running.
    void prepare (double newRate)
    {
        rate = newRate;
        samplesSoFar = 0.0;
        times.reset();
        now = link.clock().micros();
    }

    void tempo (double newBpm) noexcept
    {
        if (! isSane (newBpm))
            return;
        auto state = link.captureAudioSessionState();
        state.setTempo (std::clamp (newBpm, OwnSong::slowest, OwnSong::fastest), now);
        link.commitAudioSessionState (state);
        bpm = state.tempo();
    }
    double tempo() const noexcept { return bpm; }

    void play (bool on) noexcept
    {
        auto state = link.captureAudioSessionState();
        if (state.isPlaying() == on)
            return;
        state.setIsPlaying (on, now);
        link.commitAudioSessionState (state);
    }
    bool playing() const noexcept { return isPlaying; }

    void tap (double seconds) noexcept
    {
        const auto heard = taps.tap (seconds);
        if (! heard || *heard < OwnSong::slowest || *heard > OwnSong::fastest)
            return;
        auto state = link.captureAudioSessionState();
        const auto beat = state.beatAtTime (now, barBeats);
        state.setTempo (*heard, now);
        if (link.numPeers() == 0)
            state.requestBeatAtTime (std::round (beat), now, barBeats);
        link.commitAudioSessionState (state);
        bpm = state.tempo();
    }

    engine::HostTime block (int samples, double latencySeconds = 0.0) noexcept
    {
        now = times.sampleTimeToHostTime (samplesSoFar) + std::chrono::microseconds (std::llround (latencySeconds * 1.0e6));
        samplesSoFar += samples;

        auto state = link.captureAudioSessionState();
        if (state.isPlaying() && ! isPlaying)
        {
            // Bar 1 is where the start was, or the others' next bar after it.
            state.requestBeatAtStartPlayingTime (0.0, barBeats);
            link.commitAudioSessionState (state);
        }
        isPlaying = state.isPlaying();
        bpm = state.tempo();

        const auto beat = state.beatAtTime (now, barBeats);
        engine::HostTime time;
        time.playing = isPlaying && beat > -1e-6;
        time.bpm = bpm;
        time.beats = beat;
        time.barStart = barBeats * std::floor (beat / barBeats + 1e-9);
        time.meter = engine::HostTime::Meter {};
        return time;
    }

private:
    static constexpr double barBeats = 4.0;

    ableton::Link link { 120.0 };
    ableton::link::HostTimeFilter<ableton::Link::Clock> times;
    std::chrono::microseconds now { 0 };
    Taps taps;
    double rate = 48000.0, samplesSoFar = 0.0, bpm = 120.0;
    bool isPlaying = false;
};
}
