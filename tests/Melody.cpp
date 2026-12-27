// Hooks.h, Scale.h and Melody.h (source/library/rumination-lab/sound). Whether a riff is any good is judged by ear, on
// sketch/melody.html.

#include "../source/library/rumination-lab/sound/Clock.h"
#include "../source/library/rumination-lab/sound/Melody.h"
#include "helpers/SongHost.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <cstdint>
#include <limits>
#include <set>
#include <vector>

namespace
{
using rumination::Clock;
using rumination::Melody;
using rumination::Quantiser;
using rumination::Random;
using rumination::Scale;

struct Heard
{
    long at = 0;
    bool isOn = false;
    int midi = 0;
    double force = 0.0;
    bool operator== (const Heard&) const = default;
};

// A melody in a host, or with a clock of its own at 120.
struct Rig
{
    explicit Rig (Melody::Settings with = {}, bool hasSong = true, int newBlock = 512) : settings (with), block (newBlock), sync (hasSong)
    {
        clock.prepare (host.rate);
        if (! hasSong)
            clock.alone (120.0);
        melody.prepare (Random { 5 }.stream ("melody"));
        melody.set (settings);
    }
    void run (double beats)
    {
        for (auto left = std::lround (beats * 60.0 / host.tempo (host.beat) * host.rate); left > 0;)
        {
            const auto count = static_cast<int> (std::min<long> (block, left));
            clock.block (host.time(), sync);
            for (int done = 0; done < count;)
            {
                const auto n = std::min (rumination::tickSamples, count - done);
                const auto now = clock.tick (n);
                melody.time (now);
                for (const auto& e : melody.tick (n))
                {
                    REQUIRE ((e.at >= 0 && e.at < n));
                    heard.push_back ({ samples + e.at, e.isOn, e.midi, e.force });
                }
                for (int i = 0; i < n; ++i)
                    host.step();
                done += n;
                samples += n;
            }
            left -= count;
        }
    }
    // The notes, but for the first so many.
    std::vector<Heard> struck (std::size_t past = 0) const
    {
        std::vector<Heard> out;
        std::copy_if (heard.begin(), heard.end(), std::back_inserter (out), [] (const auto& h) { return h.isOn; });
        out.erase (out.begin(), out.begin() + static_cast<std::ptrdiff_t> (std::min (past, out.size())));
        return out;
    }
    // On, off, on, off, in order of time, each off for the note that was on.
    bool isTidy() const
    {
        for (std::size_t i = 0; i < heard.size(); ++i)
            if (heard[i].isOn != (i % 2 == 0) || (i > 0 && heard[i].at < heard[i - 1].at) || (i % 2 != 0 && heard[i].midi != heard[i - 1].midi))
                return false;
        return true;
    }

    song::Host host;
    Clock clock;
    Melody melody;
    Melody::Settings settings;
    int block;
    bool sync;
    long samples = 0;
    std::vector<Heard> heard;
};

bool same (double a, double b) { return std::abs (a - b) <= 0.0; }
bool isIn (int midi, int key, int scale)
{
    const auto& steps = Scale::of (scale).steps;
    return std::find (steps.begin(), steps.end(), ((midi - key) % 12 + 12) % 12) != steps.end();
}
}

TEST_CASE ("Melody: a seed is the song it is in MelodyMKR", "[library][melody]")
{
    // Worked out from MelodyMKR's own Hooks.h at 8d95558, where all 1,048,576 were compared. If this fails, saved seeds have changed tune.
    std::uint64_t print = 0;
    for (std::uint32_t seed = 0; seed < 20000; ++seed)
        for (const auto& tune : rumination::hooks::songOf (seed).tunes)
            for (const auto& n : tune)
                print = print * 1099511628211u + static_cast<std::uint64_t> (n.beat * 8.0) * 1000u + static_cast<std::uint64_t> ((n.place + 20) * 10)
                        + static_cast<std::uint64_t> (std::lround (n.force * 100.0));
    CHECK (print == 11995560267106681004u);
}

TEST_CASE ("Melody: Busy at 0 is the riff, at 1 every eighth is taken, and more only adds", "[library][melody]")
{
    Melody melody;
    melody.prepare (Random { 1 });
    auto wrong = 0, walks = 0;
    for (std::uint32_t seed = 0; seed < 4000; ++seed)
        for (int part = 0; part < 3; ++part)
        {
            const auto tune = rumination::hooks::songOf (seed).tunes[static_cast<std::size_t> (part)];
            Melody::Line last;
            for (int busy = 0; busy <= 16; ++busy)
            {
                melody.set ({ .seed = seed, .part = part, .busy = busy / 16.0 });
                const auto line = melody.line();
                if (busy == 0)
                {
                    wrong += line.count != tune.count;
                    for (std::size_t i = 0; i < std::min (line.count, tune.count); ++i)
                        wrong += ! same (line[i].beat * 2.0, tune[i].beat) || line[i].place != tune[i].place || ! same (line[i].force, tune[i].force) || ! line[i].isOwn;
                }
                for (const auto& was : last)
                    wrong += std::none_of (line.begin(), line.end(), [&] (const auto& s) { return same (s.beat, was.beat) && s.place == was.place && s.isOwn == was.isOwn; });
                for (std::size_t i = 1; i < line.count; ++i)
                    wrong += line[i].beat <= line[i - 1].beat;
                for (std::size_t i = 2; i < line.count; ++i)
                {
                    const auto one = line[i - 1].place - line[i - 2].place;
                    if (std::abs (one) != 1 || one != line[i].place - line[i - 1].place)
                        continue;
                    // The answer's first note is moved after MelodyMKR has looked for walks, so a riff can have one. Busy mustn't add any.
                    auto isOwn = false;
                    for (std::size_t k = 2; k < tune.count; ++k)
                        isOwn = isOwn || (tune[k - 2].place == line[i - 2].place && tune[k - 1].place == line[i - 1].place && tune[k].place == line[i].place);
                    walks += ! isOwn;
                }
                last = line;
            }
            for (int eighth = 0; eighth < 16; ++eighth)
                wrong += std::none_of (last.begin(), last.end(), [&] (const auto& s) { return std::abs (s.beat - eighth * 0.5) < 0.25; });
        }
    CHECK (wrong == 0);
    CHECK (walks == 0);
}

TEST_CASE ("Melody: Rolling is one shape on two chords, and makes the test riff", "[library][melody]")
{
    Melody melody;
    melody.prepare (Random { 1 });
    const auto notesOf = [&] (const Melody::Settings& with) {
        melody.set (with);
        std::vector<int> out;
        for (const auto& s : melody.line())
            out.push_back (melody.midi (s));
        return out;
    };
    // lab-sketch.js, riff()
    CHECK (notesOf ({ .seed = 247, .style = Melody::rolling, .key = 9, .scale = 2, .octave = -1, .busy = 1.0 })
           == std::vector<int> { 45, 57, 52, 60, 64, 57, 55, 52, 41, 53, 48, 57, 60, 53, 52, 48 });

    auto wrong = 0;
    for (std::uint32_t seed = 0; seed < 4000; ++seed)
        for (int scale = 0; scale < 4; ++scale)
            for (int part = 0; part < 3; ++part)
            {
                Melody::Line last;
                for (int busy = 0; busy <= 20; ++busy)
                {
                    melody.set ({ .seed = seed, .style = Melody::rolling, .part = part, .scale = scale, .busy = busy / 20.0 });
                    const auto line = melody.line();
                    for (const auto& was : last)
                        wrong += std::none_of (line.begin(), line.end(), [&] (const auto& s) { return same (s.beat, was.beat) && s.place == was.place; });
                    for (std::size_t i = 1; i < line.count; ++i)
                        wrong += line[i].beat <= line[i - 1].beat;
                    last = line;
                }
                const auto rounds = part == Melody::both ? 4u : 2u;
                wrong += last.count != rounds * 8;
                for (std::size_t round = 0; round + 1 < rounds; ++round)
                    for (std::size_t i = 1; i < 7; ++i)   // the last note of all can be moved, to end at home
                        wrong += last[round * 8 + i].place - last[round * 8].place != last[i].place - last[0].place;
                wrong += last[0].place == last[8].place;                                        // the chord moves
                wrong += part != Melody::answer && last[0].place != 0;                          // a question starts at home
                wrong += part != Melody::question && last.last().place != 0 && last.last().place != 7;   // and the answer ends there
                for (const auto& s : last)   // every chord has a fifth, seven semitones up, not a diminished one
                    if (std::abs (std::fmod (s.beat, 8.0 / rounds)) < 1e-9)
                        wrong += Scale::of (scale).semitones (s.place + 4) - Scale::of (scale).semitones (s.place) != 7;
            }
    CHECK (wrong == 0);

    // Back to Riffs, the same seed is the riff it was.
    const auto riff = notesOf ({ .seed = 77, .busy = 0.5 });
    CHECK (notesOf ({ .seed = 77, .style = Melody::rolling, .busy = 0.5 }) != riff);
    CHECK (notesOf ({ .seed = 77, .busy = 0.5 }) == riff);
}

TEST_CASE ("Melody: on time, one note at a time, whatever the host's buffer is", "[library][melody]")
{
    const auto style = GENERATE (0, 1);
    const Melody::Settings with { .seed = 77, .style = style, .part = Melody::both, .key = 9, .busy = 0.6, .change = 0.5 };
    std::vector<Heard> first;
    for (const auto block : { 512, 1, 37, 64, 1024 })
    {
        Rig rig (with, true, block);
        rig.melody.play (true);
        rig.run (32.0);
        CHECK (rig.isTidy());
        const auto struck = rig.struck();
        const auto line = rig.melody.line();
        REQUIRE (struck.size() == line.count * 4);
        for (std::size_t i = 0; i < struck.size(); ++i)
            CHECK (std::abs (static_cast<double> (struck[i].at) - (line[i % line.count].beat + 8.0 * static_cast<double> (i / line.count)) * 24000.0) <= 1.0);
        if (first.empty())
            first = struck;
        // Notes to the sample, or one either side where the sum of a block's beats lands on it.
        for (std::size_t i = 0; i < struck.size(); ++i)
            CHECK ((struck[i].midi == first[i].midi && std::abs (struck[i].at - first[i].at) <= 1));
    }
}

TEST_CASE ("Melody: Change wanders along the scale and comes back exactly", "[library][melody]")
{
    for (int scale = 0; scale < 4; ++scale)
    {
        Rig rig ({ .seed = 1234, .key = 4, .scale = scale, .busy = 0.5 });
        rig.melody.play (true);
        rig.run (16.0);
        const auto still = rig.struck();
        const auto each = still.size() / 2;
        rig.settings.change = 1.0;
        rig.melody.set (rig.settings);
        rig.run (64.0);
        const auto moved = rig.struck (still.size());
        std::size_t others = 0;
        for (std::size_t i = 0; i < moved.size(); ++i)
        {
            CHECK (isIn (moved[i].midi, 4, scale));
            others += moved[i].midi != still[i % each].midi;
        }
        CHECK (others * 2 > moved.size());
        const auto had = rig.struck().size();
        rig.settings.change = 0.0;
        rig.melody.set (rig.settings);
        rig.run (16.0);
        const auto back = rig.struck (had);
        REQUIRE (back.size() == still.size());
        for (std::size_t i = 0; i < back.size(); ++i)
            CHECK (back[i].midi == still[i].midi);
        CHECK (rig.isTidy());
    }
}

TEST_CASE ("Melody: a change of setting never strikes a note", "[library][melody]")
{
    Rig rig ({ .seed = 9, .busy = 0.0 });
    rig.melody.play (true);
    rig.run (8.0);
    Random dice { 3 };
    for (int go = 0; go < 400; ++go)
    {
        rig.settings.seed = static_cast<std::uint32_t> (dice.pick (1u << 20));
        rig.settings.key = static_cast<int> (dice.pick (12));
        rig.settings.style = static_cast<int> (dice.pick (2));
        rig.settings.scale = static_cast<int> (dice.pick (4));
        rig.settings.busy = dice.next();
        rig.settings.part = static_cast<int> (dice.pick (3));
        rig.melody.set (rig.settings);
        const auto from = rig.samples;
        const auto had = rig.heard.size();
        rig.run (0.3);
        for (auto i = had; i < rig.heard.size(); ++i)
            if (rig.heard[i].isOn)
            {
                const auto in = std::fmod (static_cast<double> (rig.heard[i].at) / 24000.0, 8.0);
                const auto line = rig.melody.line();
                CHECK (std::any_of (line.begin(), line.end(), [&] (const auto& s) { return std::abs (s.beat - in) < 1e-3 || std::abs (s.beat + 8.0 - in) < 1e-3; }));
                CHECK (rig.heard[i].at >= from);
            }
    }
    CHECK (rig.isTidy());
}

TEST_CASE ("Melody: starts, stops, and plays once with Repeat off", "[library][melody]")
{
    SECTION ("with a song it joins the bar it is in")
    {
        Rig rig ({ .seed = 21, .busy = 1.0 });
        rig.run (2.75);
        rig.melody.play (true);
        rig.run (8.0);
        CHECK (std::abs (static_cast<double> (rig.struck().front().at) - 3.0 * 24000.0) <= 0.25 * 24000.0 + 1.0);
    }
    SECTION ("with its own clock it starts at once, from the top")
    {
        Rig rig ({ .seed = 21 }, false);
        rig.run (2.7);
        const auto pressed = rig.samples;
        rig.melody.play (true);
        rig.run (8.0);
        CHECK (std::abs (static_cast<double> (rig.struck().front().at - pressed) - rig.melody.line()[0].beat * 24000.0) <= 1.0);
    }
    SECTION ("once")
    {
        Rig rig ({ .seed = 21, .repeat = false });
        rig.melody.play (true);
        rig.run (24.0);
        CHECK (rig.struck().size() == rig.melody.line().count);
        CHECK (! rig.melody.playing());
        CHECK (rig.heard.size() % 2 == 0);
        rig.melody.play (true);
        rig.run (9.0);
        CHECK (rig.struck().size() == rig.melody.line().count * 2);
        CHECK (rig.isTidy());
    }
    SECTION ("with no time it is silent, and lets go of its note")
    {
        Rig rig ({ .seed = 21, .busy = 1.0 });
        rig.melody.play (true);
        while (rig.heard.empty() || ! rig.heard.back().isOn)
            rig.run (0.01);
        auto ons = 0, offs = 0;
        for (int i = 0; i < 2000; ++i)
            for (const auto& e : rig.melody.tick (32))
                (e.isOn ? ons : offs) += 1;
        CHECK (ons == 0);
        CHECK (offs == 1);
    }
    SECTION ("nothing is left on: stopped, or the host stopped")
    {
        Rig rig ({ .seed = 21, .busy = 1.0 });
        rig.melody.play (true);
        rig.run (3.1);
        rig.melody.play (false);
        rig.run (1.0);
        CHECK (rig.heard.size() % 2 == 0);
        rig.melody.play (true);
        rig.run (3.1);
        rig.host.playing = false;
        const auto had = rig.struck().size();
        rig.run (4.0);
        CHECK (rig.heard.size() % 2 == 0);
        CHECK (rig.struck().size() == had);
        rig.host.playing = true;
        rig.run (4.0);
        CHECK (rig.struck().size() > had);
        CHECK (rig.isTidy());
    }
}

TEST_CASE ("Melody: Bars and Rest come and go in whole bars, and the riff carries on", "[library][melody]")
{
    const auto bars = GENERATE (1, 2);
    const auto rest = GENERATE (0, 1, 2, 3, 7);
    const auto block = GENERATE (512, 37);
    const Melody::Settings with { .seed = 247, .style = Melody::rolling, .key = 9, .octave = -1, .busy = 1.0 };
    Rig whole (with, true, block);
    whole.melody.play (true);
    whole.run (31.9);   // short of the next bar's first note
    const auto all = whole.struck();

    auto some = with;
    some.bars = bars;
    some.rest = rest;
    Rig rig (some, true, block);
    rig.melody.play (true);
    rig.run (32.0 * (bars + rest) / bars - 0.1);
    const auto heard = rig.struck();
    CHECK (rig.isTidy());
    REQUIRE (heard.size() == all.size());   // the same notes, with the rests let in between
    for (std::size_t i = 0; i < all.size(); ++i)
    {
        const auto turns = static_cast<long> (i / static_cast<std::size_t> (8 * bars));   // eight notes in a bar
        CHECK (heard[i].midi == all[i].midi);
        CHECK (std::abs (heard[i].at - all[i].at - turns * rest * 4 * 24000) <= 2);
    }
    CHECK (rig.melody.playing());
}

TEST_CASE ("Melody: a rest says how long is left, can be changed as it plays, and ends when it plays once", "[library][melody]")
{
    const Melody::Settings with { .seed = 247, .style = Melody::rolling, .key = 9, .octave = -1, .busy = 1.0, .bars = 1, .rest = 3 };
    SECTION ("how long is left")
    {
        Rig rig (with);
        rig.melody.play (true);
        rig.run (0.1);
        for (const auto left : { 0, 3, 2, 1, 0, 3, 2, 1, 0 })
        {
            CHECK (rig.melody.restsFor() == left);
            rig.run (4.0);
        }
    }
    SECTION ("once: both its bars, then it stops")
    {
        auto once = with;
        once.repeat = false;
        Rig rig (once);
        rig.melody.play (true);
        rig.run (19.0);
        CHECK (rig.melody.playing());
        rig.run (1.1);
        CHECK (! rig.melody.playing());
        rig.run (40.0);
        CHECK (rig.struck().size() == 16);
        CHECK (rig.isTidy());
    }
    SECTION ("changed as it plays: the bar it is in stays the bar it is")
    {
        for (int wasBars = 1; wasBars <= 2; ++wasBars)
            for (int wasRest = 0; wasRest < 4; ++wasRest)
                for (int bars = 1; bars <= 2; ++bars)
                    for (int rest = 0; rest < 4; ++rest)
                        for (int in = 0; in < 10; ++in)
                        {
                            auto now = with;
                            now.bars = wasBars;
                            now.rest = wasRest;
                            Rig rig (now);
                            rig.melody.play (true);
                            rig.run (in * 4.0 + 1.3);
                            const auto resting = rig.melody.restsFor();
                            const auto place = rig.melody.place();
                            const auto had = rig.heard.size();
                            now.bars = bars;
                            now.rest = rest;
                            rig.melody.set (now);
                            CHECK (rig.heard.size() == had);
                            if (resting == 0)
                            {
                                CHECK (rig.melody.restsFor() == 0);
                                CHECK (std::abs (rig.melody.place() - place) < 1e-6);
                            }
                            else
                                CHECK (rig.melody.restsFor() == std::max (0, rest - (wasRest - resting)));
                            rig.run (40.0);
                            CHECK (rig.isTidy());
                            const auto most = 40 / 4 / (bars + rest) + 2;   // it goes on coming and going
                            CHECK (rig.struck().size() >= static_cast<std::size_t> ((most - 3) * bars * 8));
                        }
    }
}

TEST_CASE ("Melody: a cycle and a jump in the song lose nothing and double nothing", "[library][melody]")
{
    // Riffs that start on the beat, so there is a note right where the cycle turns round.
    for (const auto block : { 512, 100, 64 })
        for (std::uint32_t seed = 1; seed < 40; ++seed)
        {
            Rig rig ({ .seed = seed, .busy = 1.0 }, true, block);
            rig.host.tempo = [] (double) { return 121.3; };
            rig.host.cycle = engine::HostTime::Cycle { 0.0, 8.0 };
            rig.melody.play (true);
            rig.run (8.0 * 6 - 0.1);
            CHECK (rig.struck().size() == rig.melody.line().count * 6);
            CHECK (rig.isTidy());
            rig.host.beat = 3.9;
            rig.run (4.0);
            CHECK (rig.isTidy());
        }
}

TEST_CASE ("Melody: bad numbers do no harm", "[library][melody]")
{
    Rig rig;
    const auto bad = std::numeric_limits<double>::quiet_NaN();
    rig.melody.set ({ .seed = 0xffffffffu, .part = 99, .key = -5, .scale = 40, .octave = 90, .busy = bad, .change = bad });
    rig.melody.play (true);
    rig.run (16.0);
    CHECK (rig.isTidy());
    for (const auto& h : rig.heard)
        CHECK ((h.midi >= 0 && h.midi <= 127));
}

TEST_CASE ("Scale: the nearest note, and a quantiser that doesn't chatter", "[library][melody]")
{
    const auto& minor = Scale::of (2);
    CHECK (minor.semitones (7) == 12);
    CHECK (minor.semitones (-1) == -2);
    CHECK (minor.semitones (-7) == -12);
    for (int scale = 0; scale < 4; ++scale)
        for (int key = 0; key < 12; ++key)
            for (auto midi = 0.0; midi < 127.0; midi += 0.13)
            {
                const auto to = Scale::of (scale).nearest (midi, key);
                REQUIRE (isIn (to, key, scale));
                REQUIRE (std::abs (to - midi) <= 1.0 + 1e-9);
                for (int other = to - 2; other <= to + 2; ++other)
                    REQUIRE ((! isIn (other, key, scale) || std::abs (other - midi) >= std::abs (to - midi) - 1e-9));
            }

    Quantiser quantiser;
    quantiser.set (0, 2);
    CHECK (quantiser.run (60.2) == 60);
    CHECK (quantiser.moved());
    auto moves = 0;
    for (int i = 0; i < 1000; ++i)   // resting halfway between C and D
    {
        quantiser.run (61.0 + 0.05 * std::sin (i * 0.7));
        moves += quantiser.moved();
    }
    CHECK (moves == 0);
    std::set<int> seen;
    for (auto midi = 60.0; midi < 72.01; midi += 0.01)
        seen.insert (quantiser.run (midi));
    CHECK (seen == std::set<int> { 60, 62, 63, 65, 67, 68, 70, 72 });
    quantiser.set (1, 2);   // C isn't in C sharp minor
    CHECK (isIn (quantiser.run (72.0), 1, 2));
    const auto was = quantiser.run (72.0);
    CHECK (quantiser.run (std::numeric_limits<double>::quiet_NaN()) == was);
}
