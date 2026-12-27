// An instrument's own song, with no DAW (sound/OwnSong.h), and the same in time with other apps (sound/LinkedSong.h).

#include "../source/library/rumination-lab/sound/Clock.h"
#include "../source/library/rumination-lab/sound/Division.h"
#include "../source/library/rumination-lab/sound/OwnSong.h"
#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>

#if PLUGIN_LINK
    #include "../source/library/rumination-lab/sound/LinkedSong.h"
    #include <chrono>
    #include <thread>
#endif

namespace
{
using rumination::Clock;
using rumination::Division;
using rumination::OwnSong;

// A song and the clock it is told to, as an instrument has them. Counts quarter notes and how far the clock has moved.
struct Alone
{
    OwnSong song;
    Clock clock;
    Clock::Now now;
    int block = 512, notes = 0, wandered = 0;
    double before = 1.0, beforeMove = 1.0;

    explicit Alone (double rate = 48000.0, int newBlock = 512) : block (newBlock)
    {
        song.prepare (rate);
        clock.prepare (rate);
    }
    void run (int samples)
    {
        while (samples > 0)
        {
            const auto count = std::min (block, samples);
            clock.alone (song.tempo());
            clock.block (song.block (count), true);
            for (int done = 0; done < count;)
            {
                const auto n = std::min (rumination::tickSamples, count - done);
                now = clock.tick (n);
                const auto turn = Division::turn (now, Division::quarter);
                const auto plays = now.following && ! now.own;
                notes += plays && (turn < before - 0.5 || now.started) ? 1 : 0;
                before = plays ? turn : 1.0;
                wandered += turn < beforeMove - 0.5 ? 1 : 0;
                beforeMove = turn;
                done += n;
            }
            samples -= count;
        }
    }
};
}

TEST_CASE ("OwnSong: plays from bar 1 at its tempo, at any rate and block size", "[library][clock]")
{
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
        for (const auto block : { 64, 480, 2048 })
        {
            Alone a { rate, block };
            a.song.tempo (90.0);
            a.run (static_cast<int> (rate));
            CHECK (a.notes == 0);
            CHECK (std::abs (a.now.bpm - 90.0) < 1e-9);
            a.song.play (true);
            a.run (static_cast<int> (rate * 10.0));
            CHECK (a.notes == 15);
            CHECK (std::abs (a.now.beat - 15.0) < 0.005);
            CHECK (std::abs (a.now.barStart - 12.0) < 1e-6);
        }
}

TEST_CASE ("OwnSong: stopped, notes stop and movement goes on, and Play is bar 1 again", "[library][clock]")
{
    Alone a;
    a.song.play (true);
    a.run (48000 * 3);
    a.song.play (false);
    const auto notes = a.notes, wandered = a.wandered;
    a.run (48000 * 4);
    CHECK (a.notes == notes);
    CHECK (std::abs (a.wandered - wandered - 8) <= 1);
    CHECK (a.now.own);
    a.song.play (true);
    a.run (480);
    CHECK (a.notes == notes + 1);
    CHECK (a.now.beat < 0.1);
    a.song.play (true);   // again, while it plays: nothing happens
    a.run (4800);
    CHECK (a.now.beat > 0.1);
}

TEST_CASE ("OwnSong: a new tempo carries on from the same beat, and a bad one is left out", "[library][clock]")
{
    Alone a;
    a.song.play (true);
    a.run (48000 * 2);
    a.song.tempo (60.0);
    a.run (48000 * 2);
    CHECK (std::abs (a.now.beat - 6.0) < 0.005);
    a.song.tempo (std::bit_cast<double> (std::uint64_t { 0x7ff8000000000000 }));
    CHECK (std::abs (a.song.tempo() - 60.0) < 1e-9);
    a.song.tempo (5000.0);
    CHECK (std::abs (a.song.tempo() - OwnSong::fastest) < 1e-9);
    a.song.tempo (0.0);
    CHECK (std::abs (a.song.tempo() - OwnSong::slowest) < 1e-9);
}

TEST_CASE ("OwnSong: Tap sets the tempo from the third tap and lands on the beat", "[library][clock]")
{
    Alone a;
    a.song.play (true);
    a.run (48000 / 5);
    // By hand: up to 12 ms out.
    const double out[] { 0.0, 0.012, -0.008, 0.005, -0.01, 0.003 };
    for (int i = 0; i < 6; ++i)
    {
        a.song.tap (10.0 + 0.6 * i + out[i]);
        CHECK (std::abs (a.song.tempo() - (i < 2 ? 120.0 : 100.0)) < (i < 3 ? 2.0 : 1.5));
    }
    const auto place = *a.song.block (0).beats;
    CHECK (std::abs (place - std::round (place)) < 1e-9);
    // After a pause it starts again, and a tap out of reach changes nothing.
    a.song.tap (20.0);
    a.song.tap (20.5);
    CHECK (std::abs (a.song.tempo() - 100.0) < 1.5);
    a.song.tap (21.0);
    CHECK (std::abs (a.song.tempo() - 120.0) < 1e-9);
    a.song.tap (21.05);
    a.song.tap (21.0);
    CHECK (a.song.tempo() >= OwnSong::slowest);
    CHECK (a.song.tempo() <= OwnSong::fastest);
}

#if PLUGIN_LINK
TEST_CASE ("LinkedSong: two find each other, share tempo, Play and the beat, and one goes on when the other leaves", "[library][clock][link]")
{
    using rumination::LinkedSong;
    LinkedSong first, second;
    double most = 0.0, here = 0.0, there = 0.0;
    auto playing = 0;
    const auto began = std::chrono::steady_clock::now();
    long done = 0;
    first.prepare (48000.0);
    second.prepare (48000.0);
    first.tempo (100.0);
    second.tempo (90.0);
    first.join (true);
    const auto run = [&] (double seconds) {
        most = 0.0;
        playing = 0;
        for (const auto to = done + std::lround (seconds * 48000.0); done < to; done += 256)
        {
            std::this_thread::sleep_until (began + std::chrono::microseconds (done * 1000000 / 48000));
            const auto a = first.block (256), b = second.block (256);
            here = *a.beats;
            there = *b.beats;
            playing += a.playing && b.playing ? 1 : 0;
            if (a.playing && b.playing)
                most = std::max (most, std::abs (here - there) * 60.0 / *a.bpm);
        }
    };
    run (0.3);
    CHECK (std::abs (second.tempo() - 90.0) < 0.01);
    second.join (true);
    run (3.0);
    REQUIRE (second.others() == 1);
    CHECK (std::abs (second.tempo() - 100.0) < 0.01);
    first.play (true);
    run (5.0);
    CHECK (second.playing());
    CHECK (playing > 400);
    run (1.0);
    CHECK (most < 0.003);
    second.tempo (140.0);
    run (1.0);
    CHECK (std::abs (first.tempo() - 140.0) < 0.01);
    CHECK (most < 0.003);
    second.join (false);
    run (2.0);
    CHECK (first.others() == 0);
    CHECK (first.playing());
    CHECK (std::abs (first.tempo() - 140.0) < 0.01);
}
#endif
