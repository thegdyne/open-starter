// What a debug build notes on the audio thread (engine/DebugEvents.h): the queue to the log, and the host's starts, stops
// and jumps.

#include "../source/engine/DebugEvents.h"
#include "helpers/SongHost.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <memory>
#include <thread>
#include <vector>

using Catch::Approx;
using engine::debug::Event;
using engine::debug::HostWatch;
using engine::debug::What;

TEST_CASE ("Debug queue: in order, and full it drops and counts", "[debug]")
{
    engine::debug::Queue<4> queue;
    Event e;
    CHECK_FALSE (queue.pop (e));
    for (int round = 0; round < 3; ++round)
    {
        for (int i = 0; i < 6; ++i)
        {
            e.parameter = i;
            CHECK (queue.push (e) == (i < 4));
        }
        CHECK (queue.takeLost() == 2);
        CHECK (queue.takeLost() == 0);
        for (int i = 0; i < 4; ++i)
        {
            REQUIRE (queue.pop (e));
            CHECK (e.parameter == i);
        }
        CHECK_FALSE (queue.pop (e));
    }
}

TEST_CASE ("Debug queue: two threads adding lose nothing and keep their own order", "[debug]")
{
    constexpr int each = 20000;
    const auto queue = std::make_unique<engine::debug::Queue<1024>>();
    const auto add = [&queue] (int from) {
        for (int i = 0; i < each; ++i)
        {
            Event e;
            e.parameter = from + i;
            while (! queue->push (e))
                std::this_thread::yield();
        }
    };
    std::thread first (add, 0), second (add, each);
    int nextFirst = 0, nextSecond = each;
    auto inOrder = true;
    for (int taken = 0; taken < 2 * each;)
    {
        Event e;
        if (! queue->pop (e))
        {
            std::this_thread::yield();
            continue;
        }
        ++taken;
        auto& next = e.parameter < each ? nextFirst : nextSecond;
        inOrder = inOrder && e.parameter == next;
        ++next;
    }
    first.join();
    second.join();
    CHECK (inOrder);
}

namespace
{
struct Watched
{
    song::Host host;
    HostWatch watch;
    std::vector<HostWatch::Seen> seen;

    Watched() { watch.prepare (host.rate); }

    void run (int blocks, int samples = 512)
    {
        for (int b = 0; b < blocks; ++b)
        {
            if (const auto s = watch.block (host.time(), samples))
                seen.push_back (*s);
            for (int i = 0; i < samples; ++i)
                host.step();
        }
    }
};
}

TEST_CASE ("Debug host watch: a start, a jump and a stop, each once, with the place before and after", "[debug]")
{
    Watched w;
    w.host.playing = false;
    w.host.beat = 3.0;
    w.run (10);
    CHECK (w.seen.empty());

    w.host.playing = true;
    w.run (100);
    REQUIRE (w.seen.size() == 1);
    CHECK (w.seen[0].what == What::start);
    CHECK (w.seen[0].was == Approx (3.0));
    CHECK (w.seen[0].now == Approx (3.0));

    const auto before = w.host.beat;
    w.host.beat = 16.0;
    w.run (100);
    REQUIRE (w.seen.size() == 2);
    CHECK (w.seen[1].what == What::jump);
    CHECK (w.seen[1].was == Approx (before));
    CHECK (w.seen[1].now == Approx (16.0));

    w.host.playing = false;
    w.run (100);
    REQUIRE (w.seen.size() == 3);
    CHECK (w.seen[2].what == What::stop);

    // The playhead moved with the song stopped.
    w.host.beat = 1.0;
    w.run (10);
    REQUIRE (w.seen.size() == 4);
    CHECK (w.seen[3].what == What::jump);
}

TEST_CASE ("Debug host watch: the host's old place for one block after Play shows as a start and a jump", "[debug]")
{
    Watched w;
    w.host.playing = false;
    w.host.beat = 9.0;
    w.run (4);
    w.host.playing = true;
    w.run (1);
    w.host.beat = 4.0;
    w.run (50);
    REQUIRE (w.seen.size() == 2);
    CHECK (w.seen[0].what == What::start);
    CHECK (w.seen[0].now == Approx (9.0));
    CHECK (w.seen[1].what == What::jump);
    CHECK (w.seen[1].now == Approx (4.0));
}

TEST_CASE ("Debug host watch: a cycle turning round is told from a jump, and a tempo ramp is neither", "[debug]")
{
    Watched w;
    w.host.cycle = engine::HostTime::Cycle { 0.0, 4.0 };
    w.run (400);   // 8.5 beats at 120
    REQUIRE (w.seen.size() == 3);
    CHECK (w.seen[0].what == What::start);
    CHECK (w.seen[1].what == What::cycle);
    CHECK (w.seen[2].what == What::cycle);

    Watched ramp;
    ramp.host.tempo = [] (double beat) { return std::min (180.0, 90.0 + 6.0 * beat); };
    ramp.run (800);
    CHECK (ramp.seen.size() == 1);
}

TEST_CASE ("Debug host watch: a host that gives no place still starts and stops", "[debug]")
{
    Watched w;
    w.host.givesBeats = false;
    w.run (10);
    w.host.playing = false;
    w.run (10);
    REQUIRE (w.seen.size() == 2);
    CHECK_FALSE (engine::debug::given (w.seen[0].now));
    CHECK (w.seen[1].what == What::stop);
}
