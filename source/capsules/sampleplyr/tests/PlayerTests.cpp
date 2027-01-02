#include "Player.h"
#include <catch2/catch_test_macros.hpp>

using namespace capsule;

namespace
{
constexpr double rate = 48000.0, bpm = 120.0;   // a bar is 96,000 samples

// A level that says which sample it is, this many seconds long.
std::shared_ptr<const Sample> steady (int which, double seconds)
{
    auto s = std::make_shared<Sample>();
    s->name = std::to_string (which);
    s->data.assign (static_cast<std::size_t> (seconds * rate), static_cast<std::int16_t> (3276 * (which + 1)));
    s->seconds = seconds;
    s->fade = 0.01;
    return s;
}

World small()
{
    World w;
    w.state = World::ready;
    Track a;
    a.number = 9;
    a.bars = 40;
    a.samples = { steady (0, 3.0), steady (1, 2.0), steady (2, 1.0) };
    a.deal = { { 1, 24, 1.0 }, { 0, 16, 1.5 }, { 2, 32, 0.5 } };
    Track b;
    b.number = 4;
    b.bars = 20;
    b.samples = { steady (4, 1.0) };
    b.deal = { { 0, 17, 0.5 } };
    w.tracks = { a, b };
    return w;
}

struct Run
{
    World world = small();
    Player player;
    engine::HostTime time;
    Player::Asked asked;
    double beat = 0.0;
    std::vector<float> heard;   // every 16th sample
    Run()
    {
        player.prepare (rate, 0);
        time.bpm = bpm;
        time.playing = true;
        asked.amount = 1.0;
    }
    void block (int samples = 256)
    {
        std::vector<float> left (static_cast<std::size_t> (samples)), right (static_cast<std::size_t> (samples));
        time.beats = beat;
        player.run (world, time, asked, left.data(), right.data(), samples);
        asked.hear = asked.track = -1;
        for (std::size_t i = 0; i < left.size(); i += 16)
            heard.push_back (left[i]);
        if (time.playing)
            beat += samples * bpm / 60.0 / rate;
    }
    void toBar (double bar, int samples = 256)
    {
        while (beat < bar * 4.0 - 1.0e-9)
            block (samples);
    }
    // Which one is heard now: 0 for none, or its place and one.
    int now() const { return static_cast<int> (std::lround (heard.back() * 10.0f)); }
    void say (int number, int bar)
    {
        player.heardNote (Player::beatChannel, number, 100);
        player.heardNote (Player::beatChannel, number, 0);
        player.heardNote (Player::barChannel, bar % 128, 1 + bar / 128);
        player.heardNote (Player::barChannel, bar % 128, 0);
    }
};
}

TEST_CASE ("SamplePLYR: by itself it plays the plan, each sample on its bar, and goes on to the next beat", "[sampleplyr]")
{
    for (const int samples : { 64, 256, 1024 })
    {
        Run r;
        r.toBar (16.0 - 0.01, samples);
        CHECK (r.now() == 0);
        r.toBar (16.1, samples);
        CHECK (r.now() == 1);
        r.toBar (17.6, samples);
        CHECK (r.now() == 0);
        r.toBar (24.1, samples);
        CHECK (r.now() == 2);
        r.toBar (32.1, samples);
        CHECK (r.now() == 3);
        r.toBar (40.1, samples);
        CHECK (r.player.where().track == 1);
        CHECK (r.player.where().bar == 0);
        r.toBar (57.1, samples);
        CHECK (r.now() == 5);
        r.toBar (60.1, samples);
        CHECK (r.player.where().track == 0);
    }
}

TEST_CASE ("SamplePLYR: a sample starts on the sample its bar does", "[sampleplyr]")
{
    Run r;
    std::vector<float> left (512), right (512);
    r.toBar (16.0 - 200.0 / 96000.0, 8);
    r.time.beats = r.beat;
    r.player.run (r.world, r.time, r.asked, left.data(), right.data(), 512);
    const auto first = std::find_if (left.begin(), left.end(), [] (float v) { return v != 0.0f; }) - left.begin();
    CHECK (std::abs (static_cast<int> (first) - 200) <= 2);
}

TEST_CASE ("SamplePLYR: SeedPLYR chooses the beat and the bar", "[sampleplyr]")
{
    Run r;
    // Said a little before each bar. It starts the second beat at its bar 16.
    const auto bars = [&] (int number, int from, int count) {
        for (int i = 0; i < count; ++i)
        {
            const auto line = std::ceil (r.beat / 4.0 - 0.001) * 4.0;
            while (r.beat < line - 0.06)
                r.block (64);
            r.say (number, from + i);
            while (r.beat < line + 2.2)
                r.block (64);
        }
    };
    r.say (4, 16);
    r.block (64);
    CHECK (r.player.where().isLinked);
    CHECK (r.player.where().track == 1);
    CHECK (r.player.where().bar == 16);
    bars (4, 17, 1);
    CHECK (r.player.where().bar == 17);
    CHECK (r.player.where().playing == -1);   // its one second has gone: it played in this bar
    bars (9, 130, 1);
    CHECK (r.player.where().track == 0);
    CHECK (r.player.where().bar == 130);      // over 127

    // A loop of two bars plays what starts in it once.
    bars (9, 23, 1);
    r.heard.clear();
    int starts = 0;
    for (int i = 0; i < 6; ++i)
    {
        bars (9, 24 + i % 2, 1);
    }
    for (std::size_t i = 1; i < r.heard.size(); ++i)
        starts += r.heard[i] > 0.01f && r.heard[i - 1] <= 0.01f;
    CHECK (starts == 1);

    // A breakdown says nothing: it waits, and starts nothing of its own.
    const auto at = r.player.where().bar;
    r.toBar (std::ceil (r.beat / 4.0) + 12.0);
    CHECK (r.player.where().bar == at);
    CHECK (r.player.where().isLinked);
    bars (77, 0, 1);                          // a beat there are no samples for
    CHECK (r.player.where().isLinked);
}

TEST_CASE ("SamplePLYR: Out is silent at once, and in again at once", "[sampleplyr]")
{
    Run r;
    r.toBar (16.5);
    REQUIRE (r.now() == 1);
    r.asked.isOut = true;
    r.toBar (16.6);
    CHECK (r.now() == 0);
    r.asked.isOut = false;
    r.toBar (16.7);
    CHECK (r.now() == 1);                     // from where it would have got to
    r.toBar (17.45);
    CHECK (r.now() == 1);
    r.toBar (17.6);
    CHECK (r.now() == 0);

    // Between two: the next one there and then, and not again at its own bar.
    r.toBar (20.3);
    r.asked.isOut = true;
    r.toBar (20.6);
    r.asked.isOut = false;
    r.toBar (20.7);
    CHECK (r.now() == 2);
    r.toBar (24.2);
    CHECK (r.now() == 0);
    r.toBar (32.1);
    CHECK (r.now() == 3);
}

TEST_CASE ("SamplePLYR: one at a time, pads too, and stopping the host stops the plan", "[sampleplyr]")
{
    Run r;
    r.toBar (16.5);
    r.asked.hear = 2;
    r.block();
    r.toBar (16.6);
    CHECK (r.now() == 3);
    r.asked.hear = 2;                         // pressed again, it stops
    r.block();
    r.toBar (16.7);
    CHECK (r.now() == 0);

    r.toBar (24.2);
    REQUIRE (r.now() == 2);
    r.time.playing = false;
    for (int i = 0; i < 40; ++i)
        r.block();
    CHECK (r.now() == 0);
    CHECK (r.player.isSilent());
    r.asked.hear = 1;                         // a pad sounds while it is stopped
    for (int i = 0; i < 4; ++i)
        r.block();
    CHECK (r.now() == 2);
}

TEST_CASE ("SamplePLYR: Amount and left out samples", "[sampleplyr]")
{
    Run r;
    r.asked.amount = 0.3;                     // the first of the deal only
    r.toBar (16.1);
    CHECK (r.now() == 0);
    r.toBar (24.1);
    CHECK (r.now() == 2);
    r.asked.amount = 1.0;
    r.world.tracks[0].isLeftOut.set (2);
    r.toBar (32.1);
    CHECK (r.now() == 0);
}

TEST_CASE ("SamplePLYR: when the samples are changed, one that has gone is let go and the rest plays on", "[sampleplyr]")
{
    Run r;
    r.toBar (16.3);
    REQUIRE (r.now() == 1);
    const auto before = r.world;              // holds the old samples, as the library does
    const auto other = std::make_unique<World> (before);
    const auto run = [&] (const World& w) {
        for (int i = 0; i < 20; ++i)
        {
            std::vector<float> left (256), right (256);
            r.time.beats = r.beat;
            r.player.run (w, r.time, r.asked, left.data(), right.data(), 256);
            r.heard.push_back (left[0]);
            r.beat += 256 * bpm / 60.0 / rate;
        }
    };
    run (*other);
    CHECK (r.now() == 1);
    other->tracks[0].samples[0] = steady (6, 1.0);
    const auto gone = std::make_unique<World> (*other);
    run (*gone);
    CHECK (r.now() == 0);
    CHECK (r.player.isSettled());
}
