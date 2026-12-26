// The library's Clock, Timeline and Phase, against a host that does what hosts do: starts mid-bar, stops, cycles inside
// a block, jumps, changes tempo and meter, and leaves things out.

#include "../source/library/rumination-lab/sound/Clock.h"
#include "../source/library/rumination-lab/sound/Division.h"
#include "../source/library/rumination-lab/sound/Phase.h"
#include "../source/library/rumination-lab/sound/Timeline.h"
#include "helpers/SongHost.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

namespace
{
using rumination::Clock;
using song::Host;
using rumination::Phase;
using rumination::Timeline;

// The host and the clock, run together. each (now, n) is called every tick, with host.beat where the song truly is.
struct Rig
{
    Host host;
    Clock clock;
    int block = 512;
    std::uint64_t samples = 0;

    explicit Rig (double rate = 48000.0, int newBlock = 512) : block (newBlock)
    {
        host.rate = rate;
        clock.prepare (rate);
    }

    template <typename Each>
    void run (double seconds, Each&& each)
    {
        for (auto left = static_cast<int> (std::lround (seconds * host.rate)); left > 0;)
        {
            const auto count = std::min (block, left);
            clock.block (host.time(), true);
            for (int done = 0; done < count;)
            {
                const auto n = std::min (rumination::tickSamples, count - done);
                each (clock.tick (n), n);
                for (int i = 0; i < n; ++i)
                    host.step();
                done += n;
                samples += static_cast<std::uint64_t> (n);
            }
            left -= count;
        }
    }

    // How far the clock is from the song, in milliseconds.
    double offBy (const Clock::Now& now) const
    {
        auto off = std::abs (now.beat - host.beat);
        if (host.cycle)
            off = std::min (off, std::abs (host.cycle->to - host.cycle->from - off));
        return off * 60000.0 / host.tempo (host.beat);
    }
};
}

TEST_CASE ("Clock: within a millisecond of the song at any rate and block size, through a tempo ramp and a cycle", "[library][clock]")
{
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
        for (const auto block : { 32, 64, 100, 441, 512, 1024, 2048 })
        {
            CAPTURE (rate, block);
            Rig ramp { rate, block };
            ramp.host.beat = 1.3;
            ramp.host.tempo = [] (double beat) { return std::min (180.0, 90.0 + 6.0 * beat); };
            auto worst = 0.0;
            auto starts = 0, jumps = 0;
            auto inBar = true, inCycle = true;
            ramp.run (8.0, [&] (const Clock::Now& now, int) {
                worst = std::max (worst, ramp.offBy (now));
                starts += now.started ? 1 : 0;
                jumps += now.jumped ? 1 : 0;
                inBar = inBar && now.beat - now.barStart > -1e-6 && now.beat - now.barStart < 4.0 + 1e-6;
            });
            CHECK (worst < 1.0);
            CHECK (starts == 1);
            CHECK (jumps == 0);

            // From 3.3, round 2 to 6 at 123.4 bpm: 16.45 beats go round four times.
            Rig cycling { rate, block };
            cycling.host.beat = 3.3;
            cycling.host.tempo = [] (double) { return 123.4; };
            cycling.host.cycle = engine::HostTime::Cycle { 2.0, 6.0 };
            worst = 0.0;
            jumps = 0;
            cycling.run (8.0, [&] (const Clock::Now& now, int) {
                worst = std::max (worst, cycling.offBy (now));
                jumps += now.jumped ? 1 : 0;
                inCycle = inCycle && now.beat < 6.0;
            });
            CHECK (worst < 1.0);
            CHECK (jumps == 4);
            CHECK (inBar);
            CHECK (inCycle);
        }
}

TEST_CASE ("Clock: starts and stops are told once, a moved playhead is a jump, and SYNC off is free", "[library][clock]")
{
    Rig rig;
    auto starts = 0, stops = 0, jumps = 0, beats = 0;
    const auto listen = [&] (const Clock::Now& now, int) {
        starts += now.started ? 1 : 0;
        stops += now.stopped ? 1 : 0;
        jumps += now.jumped ? 1 : 0;
        beats += now.following ? 1 : 0;
    };
    rig.host.playing = false;
    rig.run (0.5, listen);
    CHECK (starts + stops + jumps + beats == 0);
    rig.host.playing = true;
    rig.host.beat = 9.0;
    rig.run (0.5, listen);
    CHECK (starts == 1);
    CHECK (jumps == 0);
    rig.host.beat = 2.5;
    rig.run (0.5, listen);
    CHECK (starts == 1);
    CHECK (jumps == 1);
    rig.host.playing = false;
    rig.run (0.5, listen);
    CHECK (stops == 1);

    rig.host.playing = true;
    rig.run (0.1, listen);
    CHECK (starts == 2);
    rig.clock.block (rig.host.time(), false);
    CHECK_FALSE (rig.clock.tick (32).following);
}

TEST_CASE ("Clock: with a tempo of its own it carries on when the song stops, and the song has it back when it starts", "[library][clock]")
{
    Rig rig;
    rig.clock.alone (90.0);
    auto starts = 0, stops = 0, jumps = 0;
    auto always = true;
    Clock::Now last;
    const auto listen = [&] (const Clock::Now& now, int) {
        starts += now.started ? 1 : 0;
        stops += now.stopped ? 1 : 0;
        jumps += now.jumped ? 1 : 0;
        always = always && now.following;
        last = now;
    };
    // The host is stopped, at its 120.
    rig.host.playing = false;
    rig.run (1.0, listen);
    CHECK (last.own);
    CHECK (std::abs (last.beat - 2.0) < 0.01);
    CHECK (starts == 1);

    // It plays from beat 9 in 7/8, then stops: on from there, in 4/4, with no jump.
    rig.host.playing = true;
    rig.host.beat = 9.0;
    rig.host.top = 7;
    rig.host.bottom = 8;
    rig.run (1.0, listen);
    CHECK_FALSE (last.own);
    CHECK (starts == 2);
    CHECK (std::abs (last.beat - 11.0) < 0.01);
    CHECK (last.barBeats == 3.5);
    rig.host.playing = false;
    rig.run (1.0, listen);
    CHECK (last.own);
    CHECK (std::abs (last.beat - 13.0) < 0.01);
    CHECK (last.barStart == 12.0);
    CHECK (last.barBeats == 4.0);
    CHECK (stops + jumps == 0);
    CHECK (always);

    // SYNC off, or no host at all: its own 90.
    rig.clock.block (rig.host.time(), false);
    CHECK (rig.clock.tick (32).bpm == 90.0);
    rig.clock.block ({}, true);
    CHECK (rig.clock.tick (32).bpm == 90.0);
    rig.clock.alone (0.0);
    rig.clock.block ({}, true);
    CHECK_FALSE (rig.clock.tick (32).following);
}

TEST_CASE ("Division: lengths start on the bar line in any meter, dotted ones run on, and it is the same at every block size", "[library][clock]")
{
    using rumination::Division;
    const auto called = [] (const char* name) {
        for (int k = 0; k < Division::count; ++k)
            if (std::string_view { Division::of (k).name } == name)
                return k;
        return -1;
    };
    Clock::Now now;
    now.following = true;
    now.beat = 9.5;   // 4/4: bar 3, a beat and a half in
    now.barStart = 8.0;
    CHECK (std::abs (Division::turn (now, called ("1 bar")) - 1.5 / 4.0) < 1e-9);
    CHECK (std::abs (Division::turn (now, called ("4 bars")) - (2.0 + 1.5 / 4.0) / 4.0) < 1e-9);
    CHECK (std::abs (Division::turn (now, called ("1/2")) - 0.75) < 1e-9);
    CHECK (std::abs (Division::turn (now, called ("1/4 dot")) - (9.5 / 1.5 - 6.0)) < 1e-9);
    CHECK (std::abs (Division::samples (now, called ("1/8")) - 12000.0) < 1e-6);
    now.barBeats = 3.5;   // 7/8, bar 3
    now.barStart = 7.0;
    now.beat = 7.25;
    CHECK (std::abs (Division::turn (now, called ("1 bar")) - 0.25 / 3.5) < 1e-9);
    CHECK (std::abs (Division::turn (now, called ("1/8")) - 0.5) < 1e-9);
    CHECK (std::abs (Division::beats (now, called ("2 bars")) - 7.0) < 1e-9);

    // Through a cycle, at odd block sizes: always where the song is.
    for (const auto block : { 32, 441, 2048 })
    {
        CAPTURE (block);
        Rig rig { 48000.0, block };
        rig.host.beat = 3.3;
        rig.host.cycle = engine::HostTime::Cycle { 2.0, 6.0 };
        auto worst = 0.0;
        rig.run (6.0, [&] (const Clock::Now& n, int) {
            const auto off = std::abs (Division::turn (n, Division::quarter) - (rig.host.beat - std::floor (rig.host.beat)));
            worst = std::max (worst, std::min (off, 1.0 - off));
        });
        CHECK (worst < 0.002);
    }
}

TEST_CASE ("Clock: what the host leaves out is never taken for beat 0", "[library][clock]")
{
    Rig rig;
    rig.host.beat = 6.0;
    rig.host.givesBeats = false;
    rig.run (0.1, [] (const Clock::Now& now, int) { CHECK_FALSE (now.following); });

    rig.host.givesBeats = true;
    rig.host.givesBar = false;   // then bars are counted from the song's start
    rig.run (0.1, [] (const Clock::Now& now, int) {
        CHECK (now.following);
        CHECK (std::abs (now.barStart - 4.0) < 1e-9);
    });

    auto time = rig.host.time();
    time.bpm.reset();
    rig.clock.block (time, true);
    CHECK_FALSE (rig.clock.tick (32).following);
}

TEST_CASE ("Clock: the grid's unit is the meter's lower number", "[library][clock]")
{
    struct Meter
    {
        int top, bottom;
        double bar, unit;
    };
    for (const auto& m : { Meter { 4, 4, 4.0, 1.0 }, Meter { 3, 4, 3.0, 1.0 }, Meter { 3, 2, 6.0, 1.0 }, Meter { 6, 8, 3.0, 0.5 },
                           Meter { 7, 8, 3.5, 0.5 }, Meter { 12, 8, 6.0, 0.5 }, Meter { 5, 16, 1.25, 0.25 } })
    {
        CAPTURE (m.top, m.bottom);
        Rig rig;
        rig.host.top = m.top;
        rig.host.bottom = m.bottom;
        rig.run (0.05, [&] (const Clock::Now& now, int) {
            CHECK (std::abs (now.barBeats - m.bar) < 1e-9);
            CHECK (std::abs (now.unit - m.unit) < 1e-9);
        });
    }
}

TEST_CASE ("Timeline: a steady song is one entry; a ramp is right to a millisecond", "[library][clock]")
{
    Timeline tape;
    tape.prepare (48000.0);
    Rig steady;
    steady.run (60.0, [&] (const Clock::Now& now, int) { tape.note (steady.samples, now); });
    CHECK (tape.size() == 1u);

    tape.clear();
    Rig ramp;
    ramp.host.tempo = [] (double beat) { return std::min (180.0, 90.0 + 6.0 * beat); };
    auto worst = 0.0;
    ramp.run (10.0, [&] (const Clock::Now& now, int) {
        tape.note (ramp.samples, now);
        const auto here = tape.place (static_cast<double> (ramp.samples));
        REQUIRE (here);
        worst = std::max (worst, std::abs (here->beat - ramp.host.beat) * 60000.0 / ramp.host.tempo (ramp.host.beat));
    });
    CHECK (worst < 1.0);
    CHECK (tape.size() < 1000u);
    const auto heard = tape.beatsBetween (0.0, static_cast<double> (ramp.samples));
    REQUIRE (heard);
    CHECK (std::abs (*heard - ramp.host.beat) < 0.003);
    const auto at = tape.sampleAt (10.0);
    REQUIRE (at);
    CHECK (std::abs (tape.place (*at)->beat - 10.0) < 0.003);
}

TEST_CASE ("Timeline: beats are counted as they pass through a cycle, and lost where the host stopped", "[library][clock]")
{
    Timeline tape;
    tape.prepare (48000.0);
    Rig rig;
    rig.host.cycle = engine::HostTime::Cycle { 0.0, 4.0 };
    const auto note = [&] (const Clock::Now& now, int) { tape.note (rig.samples, now); };
    rig.run (5.0, note);   // 10 beats, in a cycle of 4
    const auto heard = tape.beatsBetween (24000.0, 9.0 * 24000.0);
    REQUIRE (heard);
    CHECK (std::abs (*heard - 8.0) < 0.003);

    rig.host.playing = false;
    rig.run (1.0, note);
    rig.host.playing = true;
    rig.run (1.0, note);
    CHECK_FALSE (tape.place (5.5 * 48000.0));
    CHECK_FALSE (tape.beatsBetween (4.5 * 48000.0, 6.5 * 48000.0));
    CHECK (tape.beatsBetween (6.2 * 48000.0, 6.8 * 48000.0));
}

TEST_CASE ("Timeline: Rec's loop is whole bars from a bar line, or whole units when it is short", "[library][clock]")
{
    // At 120 bpm a beat is 24000 samples. `from` is the song's beat when the tape begins.
    const auto loopOf = [] (double from, double hit, double letGo, int top = 4, int bottom = 4) {
        Timeline tape;
        tape.prepare (48000.0);
        Rig rig;
        rig.host.beat = from;
        rig.host.top = top;
        rig.host.bottom = bottom;
        rig.run ((letGo - from) * 0.5 + 0.05, [&] (const Clock::Now& now, int) { tape.note (rig.samples, now); });
        return tape.loop ((hit - from) * 24000.0, (letGo - from) * 24000.0);
    };
    const auto check = [] (const std::optional<Timeline::Loop>& loop, double from, double beat, double beats, bool bars) {
        REQUIRE (loop);
        CHECK (std::abs (loop->beat - beat) < 1e-6);
        CHECK (std::abs (loop->beats - beats) < 1e-6);
        CHECK (std::abs (loop->start - (beat - from) * 24000.0) < 1.0);
        CHECK (std::abs (loop->end - loop->start - beats * 24000.0) < 1.0);
        CHECK (loop->bars == bars);
    };
    check (loopOf (0.0, 4.02, 19.6), 0.0, 4.0, 16.0, true);    // let go early: the end is still to come
    check (loopOf (0.0, 4.02, 20.3), 0.0, 4.0, 16.0, true);    // late: the bar just passed
    check (loopOf (0.0, 6.5, 20.2), 0.0, 4.0, 16.0, true);     // an offbeat hit keeps the rest before it
    check (loopOf (0.0, 7.3, 23.9), 0.0, 8.0, 16.0, true);     // in the last beat: the next bar
    check (loopOf (0.0, 2.0, 4.05), 0.0, 2.0, 2.0, false);     // short: beats
    check (loopOf (0.0, 0.02, 18.8), 0.0, 0.0, 16.0, true);    // 4.7 bars: 4
    check (loopOf (0.0, 0.02, 11.9), 0.0, 0.0, 8.0, true);     // just under 3: 2
    check (loopOf (0.0, 0.02, 12.2), 0.0, 0.0, 16.0, true);    // 3 and over: 4
    check (loopOf (0.0, 0.02, 28.0), 0.0, 0.0, 32.0, true);    // 7: 8
    check (loopOf (2.0, 2.1, 11.9), 2.0, 4.0, 8.0, true);      // the tape begins mid-bar: the next bar
    check (loopOf (0.0, 3.6, 10.6, 7, 8), 0.0, 3.5, 7.0, true);
    check (loopOf (0.0, 0.52, 1.45, 6, 8), 0.0, 0.5, 1.0, false);
}

TEST_CASE ("Phase: the loop's bar 1 is the bar the host starts in, and it keeps time through a tempo change", "[library][clock]")
{
    Rig rig;
    rig.host.beat = 9.0;
    rig.host.tempo = [] (double beat) { return beat < 20.0 ? 120.0 : 90.0; };
    Phase phase;
    Phase::Settings s;
    s.beats = 16.0;
    auto worst = 0.0;
    auto first = -1.0, before = 0.0, after = 0.0;
    auto cuts = 0;
    rig.run (12.0, [&] (const Clock::Now& now, int n) {
        const auto out = phase.tick (now, s, n);
        if (first < 0.0)
            first = out.place;
        cuts += out.jumped ? 1 : 0;
        const auto off = std::abs (std::remainder (out.place - (rig.host.beat - 8.0), 16.0));
        worst = std::max (worst, off * 60000.0 / 90.0);
        (rig.host.beat < 19.0 ? before : after) = out.rate;
    });
    CHECK (std::abs (first - 1.0) < 1e-6);
    CHECK (cuts == 1);   // the start
    CHECK (worst < 6.0);   // the block the tempo changed in, which the host only tells at its start
    CHECK (std::abs (before - 1.0) < 1e-12);
    CHECK (std::abs (after - 0.75) < 1e-9);
}

TEST_CASE ("Phase: a loop just recorded plays where it was played, from before it too", "[library][clock]")
{
    Rig rig;
    rig.host.beat = 49.0;
    Phase phase;
    Phase::Settings s;
    s.beats = 16.0;
    auto last = 0.0;
    auto each = [&] (const Clock::Now& now, int n) { last = std::abs (std::remainder (phase.tick (now, s, n).place - (rig.host.beat - 33.0), 16.0)); };
    rig.run (0.1, each);
    phase.lock (33.0);
    rig.run (1.0, each);
    CHECK (last < 0.001);
    rig.host.beat = 2.5;
    rig.run (1.0, each);
    CHECK (last < 0.001);
}

TEST_CASE ("Phase: Speed and Rev carry on from where the loop is, 0 holds it, and back at 1 it joins the song on the bar", "[library][clock]")
{
    Rig rig;
    Phase phase;
    Phase::Settings s;
    s.beats = 16.0;
    auto place = 0.0, off = 0.0, most = 0.0;
    auto cuts = 0;
    const auto each = [&] (const Clock::Now& now, int n) {
        const auto out = phase.tick (now, s, n);
        most = std::max (most, std::abs (std::remainder (out.place - place, 16.0)));
        place = out.place;
        cuts += out.jumped ? 1 : 0;
        off = std::abs (std::remainder (place - rig.host.beat, 16.0));
    };
    rig.run (2.6, each);   // to beat 5.2
    cuts = 0;
    most = 0.0;
    s.speed = 0.5;
    rig.run (0.5, each);
    s.reverse = true;
    rig.run (0.5, each);
    s.speed = 0.0;
    rig.run (0.2, each);   // to beat 7.6
    const auto held = place;
    rig.run (0.1, each);   // to beat 7.8
    CHECK (std::abs (place - held) < 1e-9);
    CHECK (cuts == 0);
    CHECK (most < 0.003);

    s.speed = 1.0;
    s.reverse = false;
    rig.run (0.09, each);   // to beat 7.98
    CHECK (off > 1.0);
    rig.run (0.05, each);   // past the bar at 8
    CHECK (off < 0.001);
    CHECK (cuts == 1);
}

TEST_CASE ("Phase: Restart waits for the next bar, and the host stopping leaves the loop playing from where it is", "[library][clock]")
{
    Rig rig;
    Phase phase;
    Phase::Settings s;
    s.beats = 16.0;
    s.samplesPerBeat = 32000.0;   // recorded at 90, playing at 120
    auto place = 0.0, rate = 0.0;
    auto cuts = 0;
    auto waits = false;
    const auto each = [&] (const Clock::Now& now, int n) {
        const auto out = phase.tick (now, s, n);
        place = out.place;
        rate = out.rate;
        cuts += out.jumped ? 1 : 0;
        waits = out.restarting;
    };
    rig.run (3.2, each);   // to beat 6.4
    CHECK (! waits);
    ++s.restarts;
    rig.run (0.7, each);   // to beat 7.8
    CHECK (std::abs (place - 7.8) < 0.01);
    CHECK (waits);          // and says so until the bar
    rig.run (0.35, each);   // to beat 8.5
    CHECK (! waits);
    CHECK (std::abs (place - 0.5) < 0.01);
    CHECK (std::abs (rate - 4.0 / 3.0) < 1e-9);

    cuts = 0;
    rig.host.playing = false;
    rig.run (0.5, each);
    CHECK (cuts == 0);
    CHECK (std::abs (place - 1.5) < 0.01);
    CHECK (std::abs (rate - 4.0 / 3.0) < 1e-9);

    rig.host.playing = true;
    rig.host.beat = 21.0;
    rig.run (0.01, each);
    CHECK (std::abs (place - 1.0) < 0.03);
    CHECK (cuts == 1);
}

TEST_CASE ("Phase: a host that gives its old place for the first block after Play still starts the loop on its bar", "[library][clock]")
{
    Rig rig;
    rig.host.beat = 7.9;   // where it was stopped, as Logic does
    Phase phase;
    Phase::Settings s;
    s.beats = 16.0;
    auto place = 0.0;
    const auto each = [&] (const Clock::Now& now, int n) { place = phase.tick (now, s, n).place; };
    rig.run (512.0 / 48000.0, each);
    rig.host.beat = 0.0;   // where it plays from
    rig.run (1.0, each);
    CHECK (std::abs (place - rig.host.beat) < 0.002);
}

TEST_CASE ("Phase: a host that starts a few samples before a bar line starts the loop on that bar, not the one before", "[library][clock]")
{
    // Logic does: its first block can begin just before the bar it plays from (63 samples, 23 December 2026), and a two
    // bar loop came in on its second bar.
    for (const auto line : { 0.0, 16.0, 36.0 })
        for (const auto early : { 0.0, 1.0, 63.0, 1900.0 })
        {
            CAPTURE (line, early);
            Rig rig;
            rig.host.beat = line - early / 24000.0;   // at 120
            Phase phase;
            Phase::Settings s;
            s.beats = 8.0;
            auto worst = 0.0;
            rig.run (6.0, [&] (const Clock::Now& now, int n) {
                worst = std::max (worst, std::abs (std::remainder (phase.tick (now, s, n).place - (rig.host.beat - line), 8.0)));
            });
            CHECK (worst < 0.002);
        }

    // An eighth of a second before the line is a choice: the bar it is in.
    Rig rig;
    rig.host.beat = 15.75;
    Phase phase;
    Phase::Settings s;
    s.beats = 8.0;
    auto place = 0.0;
    rig.run (1.0, [&] (const Clock::Now& now, int n) { place = std::abs (std::remainder (phase.tick (now, s, n).place - (rig.host.beat - 12.0), 8.0)); });
    CHECK (place < 0.002);
}

TEST_CASE ("Timeline: a first hit a few milliseconds before the host started is on its first beat, its old place or not", "[library][clock]")
{
    for (const auto old : { false, true })
    {
        CAPTURE (old);
        Timeline tape;
        tape.prepare (48000.0);
        Rig rig;
        const auto note = [&] (const Clock::Now& now, int) { tape.note (rig.samples, now); };
        rig.host.playing = false;
        rig.run (1.0, note);
        rig.host.playing = true;
        const auto began = static_cast<double> (rig.samples);
        if (old)
        {
            rig.host.beat = 7.9;
            rig.run (512.0 / 48000.0, note);
        }
        rig.host.beat = 0.0;
        const auto song = static_cast<double> (rig.samples);
        rig.run (7.8, note);   // to beat 15.6
        const auto loop = tape.loop (began - 286.0, static_cast<double> (rig.samples));
        REQUIRE (loop);
        CHECK (std::abs (loop->start - song) < 1.0);
        CHECK (std::abs (loop->beat) < 1e-6);
        CHECK (std::abs (loop->beats - 16.0) < 1e-6);
    }
}
