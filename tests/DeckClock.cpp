// The slice deck in time with a host: every way the first SYNC failed, held here.

#include "../source/library/rumination-lab/sound/Deck.h"
#include "helpers/SongHost.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace
{
// A deck in a host, with a click on every beat coming in. Only the window is heard.
struct Song
{
    song::Host host;
    std::unique_ptr<rumination::Deck> deck = std::make_unique<rumination::Deck>();
    rumination::Deck::Settings s;
    int block = 512;
    double late = 0.0;    // seconds each click comes after its beat
    double every = 1.0;   // beats from one click to the next
    std::uint32_t seen = 0;
    std::vector<float> heard;     // the left side
    std::vector<double> beats;    // the song's beat at each sample of it, less `late`

    explicit Song (double from = 0.0, int newBlock = 512) : block (newBlock)
    {
        host.beat = from;
        deck->prepare (host.rate, rumination::tickSamples, 60.0);
        s.record = false;
        s.sync = true;
        s.balance = 1.0;
    }

    void run (double seconds)
    {
        std::vector<float> in (rumination::tickSamples), left (rumination::tickSamples), right (rumination::tickSamples);
        for (auto still = static_cast<int> (std::lround (seconds * host.rate)); still > 0;)
        {
            const auto count = std::min (block, still);
            deck->setHostTime (host.time());
            for (int done = 0; done < count;)
            {
                const auto n = std::min (rumination::tickSamples, count - done);
                for (int i = 0; i < n; ++i)
                {
                    const auto beat = host.beat - late * host.tempo (host.beat) / 60.0;
                    const auto since = (beat - std::floor (beat + 1e-9)) * 60.0 / host.tempo (host.beat);
                    in[static_cast<std::size_t> (i)] = ! clicks (beat) ? 0.0f
                                                      : static_cast<float> (0.6 * std::exp (-std::max (0.0, since) * 300.0) * std::cos (6283.0 * since));
                    beats.push_back (beat);
                    host.step();
                }
                deck->set (s);
                deck->process (in.data(), in.data(), left.data(), right.data(), n);
                heard.insert (heard.end(), left.begin(), left.begin() + n);
                if (read().marked != seen)   // Position and Size go to the loop Rec marked, as the plugin moves them
                {
                    seen = read().marked;
                    s.position = read().markedPosition;
                    s.size = read().markedSize;
                }
                done += n;
            }
            still -= count;
        }
    }
    bool clicks (double beat) const { return std::abs (std::remainder (std::floor (beat + 1e-9), every)) < 1e-6; }
    void runTo (double beat) { run ((beat - host.beat) * 0.5); }   // at 120

    void press()
    {
        s.record = true;
        s.play = false;
    }
    void letGo()
    {
        s.record = false;
        s.play = true;
    }
    // Rec from just before beat 4 to beat 19.6: four bars from beat 4, playing at beat 20.
    void fourBars()
    {
        runTo (3.8);
        press();
        runTo (19.6);
        letGo();
        runTo (20.5);
    }

    const rumination::Deck::Reading& read() const { return deck->read(); }
    double seconds() const { return read().size * 60.0; }
    // How far the playhead is, in milliseconds, from where the loop is with its start on this beat of the song.
    double offBy (double start) const
    {
        const auto place = (read().head - read().begin) / read().size * read().beats;
        return std::abs (std::remainder (place - (host.beat - start), read().beats)) * 60000.0 / host.tempo (host.beat);
    }
    // The latest or earliest a click was heard from its beat, in milliseconds, from this sample on; 1000 for one missing.
    double clicksOffBy (std::size_t from) const
    {
        const auto close = static_cast<std::size_t> (0.04 * host.rate);
        auto worst = 0.0;
        for (auto i = from + close; i + close < heard.size(); ++i)
        {
            if (std::floor (beats[i] + 1e-9) - std::floor (beats[i - 1] + 1e-9) < 0.5 || ! clicks (beats[i]))
                continue;
            auto at = i - close;
            while (at < i + close && std::abs (heard[at]) < 0.15f)
                ++at;
            worst = std::max (worst, at == i + close ? 1000.0 : std::abs (static_cast<double> (at) - static_cast<double> (i)) * 1000.0 / host.rate);
        }
        return worst;
    }
    // How many clicks were heard a second time, 10 to 40 ms after their beat, from this sample on.
    int clicksTwice (std::size_t from) const
    {
        const auto first = static_cast<std::size_t> (0.01 * host.rate), last = static_cast<std::size_t> (0.04 * host.rate);
        auto twice = 0;
        for (auto i = from; i + last < heard.size(); ++i)
        {
            const auto fraction = beats[i] - std::floor (beats[i] + 1e-9);
            const auto starts = i == from ? fraction < 1e-4 : std::floor (beats[i] + 1e-9) > std::floor (beats[i - 1] + 1e-9);
            if (! starts || ! clicks (beats[i]))
                continue;
            const auto begin = heard.begin() + static_cast<std::ptrdiff_t> (i);
            twice += std::any_of (begin + static_cast<std::ptrdiff_t> (first), begin + static_cast<std::ptrdiff_t> (last), [] (float v) { return std::abs (v) > 0.1f; }) ? 1 : 0;
        }
        return twice;
    }
    // The quietest and the loudest click from this sample on, each by its peak from 3 ms before its beat to 5 ms after.
    std::pair<float, float> clickPeaks (std::size_t from) const
    {
        const auto before = static_cast<std::size_t> (0.003 * host.rate), after = static_cast<std::size_t> (0.005 * host.rate);
        std::pair<float, float> peaks { 1000.0f, 0.0f };
        for (auto i = from + before; i + after < heard.size(); ++i)
        {
            if (std::floor (beats[i] + 1e-9) - std::floor (beats[i - 1] + 1e-9) < 0.5 || ! clicks (beats[i]))
                continue;
            auto peak = 0.0f;
            for (auto k = i - before; k < i + after; ++k)
                peak = std::max (peak, std::abs (heard[k]));
            peaks = { std::min (peaks.first, peak), std::max (peaks.second, peak) };
        }
        return peaks;
    }
    // Then one bar of the four is the loop, so it comes round often.
    void oneBar()
    {
        fourBars();
        s.size = 0.25 * read().markedSize;
        run (0.4);   // to beat 21.3
    }
};
}

TEST_CASE ("Deck in time: Rec let go of early records on to the bar line, then loops whole bars, on the beat, at any block size", "[library][clock]")
{
    for (const auto block : { 32, 441, 512, 2048 })
    {
        CAPTURE (block);
        Song song { 0.0, block };
        song.runTo (3.8);
        song.press();
        song.runTo (19.7);
        song.letGo();
        song.runTo (19.9);
        CHECK (song.read().waitingForBar);
        CHECK_FALSE (song.read().frozen);
        song.runTo (20.5);
        CHECK (song.read().frozen);
        CHECK (song.read().beat);
        CHECK (std::abs (song.read().beats - 16.0) < 1e-6);
        CHECK (std::abs (song.seconds() - 8.0) < 0.0002);
        CHECK (song.offBy (4.0) < 1.0);
        const auto from = song.heard.size();
        song.run (9.0);   // past the join
        CHECK (song.offBy (4.0) < 1.0);
        CHECK (song.clicksOffBy (from) < 1.0);
    }
}

TEST_CASE ("Deck in time: Rec let go of late ends on the bar just passed", "[library][clock]")
{
    Song song;
    song.runTo (3.8);
    song.press();
    song.runTo (20.3);
    song.letGo();
    song.runTo (21.0);
    CHECK (std::abs (song.read().beats - 16.0) < 1e-6);
    CHECK (song.offBy (4.0) < 1.0);
}

TEST_CASE ("Deck in time: it is on the beat from before it was recorded, and through a cycle", "[library][clock]")
{
    Song song { 32.0 };
    song.runTo (35.8);
    song.press();
    song.runTo (51.6);
    song.letGo();
    song.runTo (53.0);
    CHECK (song.offBy (36.0) < 1.0);
    song.host.beat = 1.0;
    song.run (0.5);
    CHECK (song.offBy (36.0) < 1.0);
    song.host.cycle = engine::HostTime::Cycle { 0.0, 6.0 };
    song.run (7.3);
    CHECK (song.offBy (36.0) < 1.0);
}

TEST_CASE ("Deck in time: a cycle while Rec waits for its bar line doesn't keep it waiting", "[library][clock]")
{
    Song song;
    song.host.cycle = engine::HostTime::Cycle { 0.0, 8.0 };
    song.run (1.9);     // to beat 3.8
    song.press();
    song.run (7.9);     // to beat 19.6 as they pass
    song.letGo();
    song.run (0.5);     // to 20.6
    CHECK (song.read().frozen);
    CHECK_FALSE (song.read().waitingForBar);
    CHECK (std::abs (song.read().beats - 16.0) < 1e-6);
    CHECK (song.offBy (4.0) < 1.0);
}

TEST_CASE ("Deck in time: a change of tempo stretches the same sound, its hits still on the beat", "[library][clock]")
{
    Song song;
    song.fourBars();
    const auto begin = song.read().begin, size = song.read().size;
    song.host.tempo = [] (double) { return 90.0; };
    song.run (1.0);
    const auto from = song.heard.size();
    song.run (12.0);
    CHECK (std::abs (song.read().begin - begin) < 1e-9);
    CHECK (std::abs (song.read().size - size) < 1e-9);
    CHECK (song.offBy (4.0) < 1.0);
    CHECK (song.clicksOffBy (from) < 5.0);
}

TEST_CASE ("Deck in time: back at the recorded tempo after a stretch, its hits are on the beat at once", "[library][clock]")
{
    // It played 11 ms late until the loop next came round: the last stretched grain was that far off, and at the
    // recorded tempo every grain carried on from the one before.
    for (const auto bpm : { 100.0, 140.0 })
    {
        CAPTURE (bpm);
        Song song;
        song.fourBars();   // to beat 20.5
        song.host.tempo = [bpm] (double) { return bpm; };
        song.run (4.0 * 60.0 / bpm);   // to 24.5, between two hits
        song.host.tempo = [] (double) { return 120.0; };
        const auto from = song.heard.size();
        song.run (5.0);   // to 34.5: the loop comes round at 36
        CHECK (song.offBy (4.0) < 1.0);
        CHECK (song.clicksOffBy (from) < 2.0);
    }
}

// A stretched loop's hits, each heard once, sharp, on its beat. Which way a hit went wrong turned on half a millisecond,
// so the clicks are tried on their beats and just either side.
TEST_CASE ("Deck in time: hits once: the first beat, each time a stretched loop comes round", "[library][clock]")
{
    for (const auto& tried : { std::pair { 80.0, 0.0 }, std::pair { 100.0, 0.0 }, std::pair { 110.0, 0.0 }, std::pair { 140.0, 0.0 }, std::pair { 120.0, -5.0 } })
        for (const auto late : { 0.0, 0.0005, -0.0005 })
        {
            const auto bpm = tried.first, pitch = tried.second;   // 120 is as recorded
            CAPTURE (bpm, pitch, late);
            Song song;
            song.late = late;
            song.oneBar();
            song.host.tempo = [bpm] (double) { return bpm; };
            song.s.pitch = pitch;
            const auto from = song.heard.size();
            song.run (12.0 * 60.0 / bpm);   // three times round
            CHECK (std::abs (song.read().beats - 4.0) < 1e-6);
            CHECK (song.offBy (4.0) < 1.0);
            CHECK (song.clicksOffBy (from) < 5.0);
            CHECK (song.clicksTwice (from) == 0);
        }
}

TEST_CASE ("Deck in time: hits once: a loop with one hit in it, every time round", "[library][clock]")
{
    Song song;
    song.every = 4.0;
    song.oneBar();
    song.host.tempo = [] (double) { return 100.0; };
    const auto from = song.heard.size();
    song.run (12.0);   // five times round
    CHECK (std::abs (song.read().beats - 4.0) < 1e-6);
    CHECK (song.clicksOffBy (from) < 5.0);
    CHECK (song.clicksTwice (from) == 0);
}

TEST_CASE ("Deck in time: hits once: the host starts on a beat, at another tempo", "[library][clock]")
{
    for (const auto bpm : { 80.0, 100.0, 140.0 })
    {
        CAPTURE (bpm);
        Song song;
        song.fourBars();
        song.host.playing = false;
        song.host.tempo = [bpm] (double) { return bpm; };
        song.run (0.5);
        song.host.beat = 40.0;
        song.host.playing = true;
        const auto from = song.heard.size();
        song.run (3.0);
        CHECK (song.offBy (40.0) < 1.0);
        CHECK (song.clicksOffBy (from) < 5.0);
        CHECK (song.clicksTwice (from) == 0);
    }
}

TEST_CASE ("Deck in time: hits once: the tempo changes on a beat", "[library][clock]")
{
    for (const auto block : { 32, 512 })
        for (const auto bpm : { 80.0, 100.0, 140.0 })
        {
            CAPTURE (block, bpm);
            Song song { 0.0, block };
            song.fourBars();
            song.host.tempo = [bpm] (double beat) { return beat < 24.0 - 1e-9 ? 120.0 : bpm; };
            const auto from = song.heard.size();
            song.run (1.75 + 6.0 * 60.0 / bpm);
            CHECK (song.offBy (4.0) < 1.0);
            CHECK (song.clicksOffBy (from) < 5.0);
            CHECK (song.clicksTwice (from) == 0);
        }
}

TEST_CASE ("Deck in time: hits sharp: a stretched hit is as loud as it was recorded, from its first sample, at any tempo", "[library][clock]")
{
    // A click is loudest as it starts: 0.6. At 101 and 134.4 the place a hit was found moved on with the playhead, and
    // grains piled up before it.
    for (const auto bpm : { 80.0, 100.0, 101.0, 110.0, 134.4, 140.0 })
        for (const auto late : { 0.0, 0.0005, 0.00125 })
        {
            CAPTURE (bpm, late);
            Song song;
            song.late = late;
            song.oneBar();
            song.host.tempo = [bpm] (double) { return bpm; };
            const auto from = song.heard.size();
            song.run (8.0 * 60.0 / bpm);   // twice round
            const auto [quietest, loudest] = song.clickPeaks (from);
            CHECK (quietest > 0.55f);
            CHECK (loudest < 0.7f);
            CHECK (song.clicksOffBy (from) < 5.0);
            CHECK (song.clicksTwice (from) == 0);
        }
}

TEST_CASE ("Deck in time: at Speed 2 a one bar loop comes round twice in a bar, each hit once, on its half beat", "[library][clock]")
{
    Song song;
    song.oneBar();
    song.host.playing = false;
    song.s.speed = 2.0;
    song.run (0.5);
    song.host.beat = 40.0;
    song.host.playing = true;
    const auto from = song.heard.size();
    song.run (4.2);
    CHECK (std::abs (song.read().beats - 4.0) < 1e-6);
    for (std::size_t half = 1; half < 16; ++half)
    {
        CAPTURE (half);
        const auto due = from + half * 12000;   // at 120
        auto at = due - 1920;
        while (at < due + 1920 && std::abs (song.heard[at]) < 0.15f)
            ++at;
        CHECK (std::abs (static_cast<double> (at) - static_cast<double> (due)) < 240.0);   // 5 ms
        auto after = 0.0f;
        for (auto i = due + 480; i < due + 1920; ++i)
            after = std::max (after, std::abs (song.heard[i]));
        CHECK (after < 0.1f);
    }
}

TEST_CASE ("Deck in time: Position moving doesn't lose the beat, and slides over the sound in beats", "[library][clock]")
{
    Song song;
    song.fourBars();
    const auto marked = song.read().markedPosition, size = song.read().markedSize;
    song.s.size = 0.5 * size;   // two bars
    song.run (0.5);
    CHECK (std::abs (song.read().beats - 8.0) < 1e-6);
    const auto begin = song.read().begin;
    const auto beat = 0.5 / song.read().recorded;   // a beat, as Position counts it
    auto worst = 0.0;
    for (int i = 0; i < 60; ++i)
    {
        song.s.position = marked + 0.3 * beat * std::sin (0.7 * i);   // modulated, under half a beat
        song.run (0.05);
        worst = std::max (worst, song.offBy (4.0));
    }
    CHECK (worst < 1.0);
    CHECK (std::abs (song.read().begin - begin) < 1e-9);

    song.s.position = marked + 1.1 * beat;
    song.run (0.5);
    CHECK (std::abs ((song.read().begin - begin) * 60.0 - 0.5) < 0.0002);   // one beat on
    CHECK (song.offBy (5.0) < 1.0);                                         // and each beat still on its own
}

TEST_CASE ("Deck in time: SYNC off is free, and turned on later finds the beats that were recorded", "[library][clock]")
{
    Song song;
    song.s.sync = false;
    song.runTo (3.8);
    song.press();
    song.runTo (20.3);
    song.letGo();
    song.runTo (21.0);
    CHECK_FALSE (song.read().beat);
    CHECK (std::abs (song.seconds() - 8.15) < 0.05);   // beat 4 to 20.3, as played
    song.s.sync = true;
    song.run (0.5);
    CHECK (song.read().beat);
    CHECK (std::abs (song.read().beats - 16.0) < 1e-6);
    CHECK (song.offBy (4.0) < 1.0);
}

TEST_CASE ("Deck in time: SYNC turned on bars later puts the loop where it was recorded in the song", "[library][clock]")
{
    Song song;
    song.s.sync = false;
    song.runTo (3.8);
    song.press();
    song.runTo (20.3);
    song.letGo();
    song.runTo (29.0);   // another bar, not a whole loop on
    song.s.sync = true;
    song.run (0.5);
    CHECK (std::abs (song.read().beats - 16.0) < 1e-6);
    CHECK (song.offBy (4.0) < 1.0);
}

TEST_CASE ("Deck in time: with no beat to record, or none given, a loop is free", "[library][clock]")
{
    Song stopped;
    stopped.host.playing = false;
    stopped.run (0.5);
    stopped.press();
    stopped.run (3.0);
    stopped.letGo();
    stopped.run (0.5);
    CHECK (stopped.read().frozen);
    CHECK_FALSE (stopped.read().beat);
    stopped.host.playing = true;
    stopped.run (0.5);
    CHECK (stopped.read().following);
    CHECK_FALSE (stopped.read().beat);

    Song unplaced;
    unplaced.host.givesBeats = false;
    unplaced.run (0.5);
    unplaced.press();
    unplaced.run (3.0);
    unplaced.letGo();
    unplaced.run (0.5);
    CHECK (unplaced.read().frozen);
    CHECK_FALSE (unplaced.read().beat);
}

TEST_CASE ("Deck in time: the host stops and the loop plays on; it starts and the loop is on its bar", "[library][clock]")
{
    Song song;
    song.fourBars();
    const auto place = [&song] { return (song.read().head - song.read().begin) / song.read().size * song.read().beats; };
    const auto was = place();
    song.host.playing = false;
    song.run (1.0);
    CHECK (std::abs (place() - was - 2.0) < 0.005);
    song.host.playing = true;
    song.host.beat = 41.0;   // a beat into its bar
    song.run (0.5);
    CHECK (song.offBy (40.0) < 1.0);
}

TEST_CASE ("Deck in time: Speed 0 holds, and back at 1 it joins the song on the next bar", "[library][clock]")
{
    Song song;
    song.fourBars();
    song.runTo (21.2);
    song.s.speed = 0.0;
    song.run (0.1);
    const auto held = song.read().head;
    song.run (1.0);   // to 23.4
    CHECK (std::abs (song.read().head - held) * 60.0 < 0.001);
    CHECK (! song.read().joining);
    song.s.speed = 1.0;
    song.runTo (23.9);
    CHECK (song.offBy (4.0) > 100.0);
    CHECK (song.read().joining);   // and says so until the bar
    song.runTo (24.5);
    CHECK (song.offBy (4.0) < 1.0);
    CHECK (! song.read().joining);
}

TEST_CASE ("Deck in time: it says whether its grains are at work, so the page can say when Grain does nothing", "[library][clock]")
{
    Song song;
    song.fourBars();
    song.run (1.0);
    CHECK (! song.read().stretching);   // as recorded
    song.s.speed = 0.5;
    song.run (0.2);
    CHECK (song.read().stretching);
    song.s.speed = 1.0;
    song.run (3.0);                     // past the bar it joins on
    CHECK (! song.read().stretching);
    song.s.pitch = 3.0;
    song.run (0.2);
    CHECK (song.read().stretching);
}

TEST_CASE ("Deck in time: it says when RTZ is waiting for the bar, and not while it is stopped", "[library][clock]")
{
    Song song;
    song.fourBars();
    song.runTo (21.5);
    song.s.rtz = true;
    song.runTo (23.5);
    song.s.rtz = false;
    CHECK (song.read().restarting);
    song.runTo (24.5);
    CHECK (! song.read().restarting);
    CHECK (song.offBy (24.0) < 1.0);

    song.s.play = false;
    song.s.rtz = true;
    song.runTo (25.5);
    CHECK (! song.read().restarting);
}

TEST_CASE ("Deck in time: kept with a project, a loop comes back with its beats, at another rate too", "[library][clock]")
{
    Song song;
    song.fourBars();
    rumination::Deck::Saved kept;
    REQUIRE (song.deck->saved (kept));

    for (const auto rate : { 48000.0, 44100.0 })
    {
        CAPTURE (rate);
        Song again;
        again.host.rate = rate;
        again.deck->prepare (rate, rumination::tickSamples, 60.0);
        again.deck->restore (kept);
        again.s.position = song.read().markedPosition;
        again.s.size = song.read().markedSize;
        again.s.play = true;
        again.run (1.0);
        CHECK (again.read().beat);
        CHECK (std::abs (again.read().beats - 16.0) < 1e-6);
        CHECK (std::abs (again.seconds() - 8.0) < 0.0002);
        CHECK (again.offBy (0.0) < 1.0);
    }
}

TEST_CASE ("Deck in time: Rec pressed before the host plays, sound coming in or not: the loop is the host's, from its first bar", "[library][clock]")
{
    Song song;
    song.host.playing = false;   // a steady level comes in while it is stopped (the click held)
    song.run (0.5);
    song.press();
    song.run (1.0);
    song.host.playing = true;
    song.run (7.8);              // to beat 15.6
    song.letGo();
    song.run (0.5);
    CHECK (song.read().beat);
    CHECK (std::abs (song.read().beats - 16.0) < 1e-6);
    CHECK (song.offBy (0.0) < 1.0);
}

TEST_CASE ("Deck in time: a loop let go of past the end of the host's cycle still fits it", "[library][clock]")
{
    Song song;
    song.host.cycle = engine::HostTime::Cycle { 0.0, 16.0 };
    song.press();
    song.run (9.4);   // 18.8 beats: 4.7 bars, round a 4 bar cycle
    song.letGo();
    song.run (0.5);
    CHECK (std::abs (song.read().beats - 16.0) < 1e-6);
    CHECK (song.offBy (0.0) < 1.0);
    const auto cuts = song.read().cuts;
    song.run (16.0);   // twice round
    CHECK (song.read().cuts == cuts);
    CHECK (song.offBy (0.0) < 1.0);
}

TEST_CASE ("Deck in time: Size steps through 1, 2, 4 and 8 bars, and never past what was recorded", "[library][clock]")
{
    Song song;
    song.runTo (0.2);
    song.press();
    song.runTo (30.0);   // 7.5 bars: 8, recording on
    song.letGo();
    song.runTo (30.5);
    CHECK (song.read().waitingForBar);
    CHECK (std::abs (song.read().waitingBeats - 32.0) < 1e-6);
    song.runTo (33.0);
    CHECK (std::abs (song.read().beats - 32.0) < 1e-6);
    const auto whole = song.read().markedSize;
    for (const auto& [part, beats] : { std::pair { 0.80, 32.0 }, std::pair { 0.70, 16.0 }, std::pair { 0.45, 16.0 }, std::pair { 0.30, 8.0 }, std::pair { 0.13, 4.0 } })
    {
        CAPTURE (part);
        song.s.size = part * whole;
        song.run (0.2);
        CHECK (std::abs (song.read().beats - beats) < 1e-6);
    }
}

TEST_CASE ("Deck in time: Position at either end keeps the loop's length and its beats", "[library][clock]")
{
    // Five seconds of nothing, then the host plays and four bars are recorded: the loop is all the beats there are.
    Song song;
    song.host.playing = false;
    song.run (5.0);
    song.press();
    song.host.playing = true;
    song.run (7.8);
    song.letGo();
    song.run (0.4);
    const auto begin = song.read().begin;
    const auto cuts = song.read().cuts;
    CHECK (std::abs (song.read().beats - 16.0) < 1e-6);
    for (const auto position : { 0.45, 0.7, 1.0, 0.2, 0.0 })
    {
        CAPTURE (position);
        song.s.position = position;
        song.run (0.3);
        CHECK (std::abs (song.read().beats - 16.0) < 1e-6);
        CHECK (std::abs (song.read().begin - begin) < 1e-9);
        CHECK (song.offBy (0.0) < 1.0);
    }
    CHECK (song.read().cuts == cuts);
}

TEST_CASE ("Deck in time: with more recorded than the loop, Position reaches all of it and no further", "[library][clock]")
{
    Song song;
    song.fourBars();   // beats 4 to 20, recorded from 0
    song.s.position = 0.0;
    song.run (0.3);
    CHECK (std::abs (song.read().beats - 16.0) < 1e-6);
    CHECK (song.offBy (0.0) < 1.0);
    song.s.position = 1.0;
    song.run (0.3);
    CHECK (std::abs (song.read().beats - 16.0) < 1e-6);
    CHECK (song.offBy (4.0) < 1.0);
}
