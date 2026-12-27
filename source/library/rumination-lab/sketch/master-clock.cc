// One clock for a whole instrument, by itself or inside a DAW, for master-clock.html. Compiled by build-clock.sh.
// Clock.h, Division.h and Lfo.h are the library's, unchanged. What is new here is OwnSong: with no DAW, the instrument's own Play
// and Tempo pretend to be one. So Clock.h and everything after it never know the difference.
#include "../../../engine/HostTime.h"
#include "../sound/Clock.h"
#include "../sound/Division.h"
#include "../sound/Hiss.h"
#include "../sound/Lfo.h"

#define EXPORT(name) __attribute__ ((export_name (name)))

namespace
{
using namespace rumination;
constexpr int most = 4096, notes = 3, wobble = 3, parts = 4;

// A song that is only a place and a tempo.
struct OwnSong
{
    double bpm = 120.0, beat = 0.0;
    bool playing = false;

    void play (bool on) noexcept
    {
        if (on && ! playing)
            beat = 0.0;
        playing = on;
    }
    engine::HostTime time() const noexcept
    {
        engine::HostTime t;
        t.playing = playing;
        t.bpm = bpm;
        t.beats = beat;
        t.barStart = 4.0 * std::floor (beat / 4.0);
        t.meter = engine::HostTime::Meter {};
        return t;
    }
    void move (double seconds) noexcept
    {
        if (playing)
            beat += seconds * bpm / 60.0;
    }
};

struct Part
{
    int every = Division::quarter;
    bool on = true;
    double before = 1.0, loud = 0.0, turns = 0.0;
};

OwnSong own, daw;
Clock song;
Clock::Now now;
Lfo lfo;
Hiss hiss;
Part list[parts];
float left[most];
double rate = 48000.0, level = 0.0, low1 = 0.0, low2 = 0.0, drone[3] {}, bright = 0.0, hz[] { 880.0, 82.4, 0.0 }, bass = 0.0;
bool inside = false, sounded = false;
int hits[parts] {}, left32 = 0;

void beatOn()
{
    auto& source = inside ? daw : own;
    song.alone (source.bpm);
    song.block (source.time(), true);
    now = song.tick (tickSamples);
    own.move (tickSamples / rate);
    daw.move (tickSamples / rate);
    // Notes play with the song. Movement never stops: with the song stopped it goes on at the same tempo.
    const auto playing = now.following && ! now.own;
    for (int k = 0; k < notes; ++k)
    {
        auto& p = list[k];
        const auto turn = Division::turn (now, p.every);
        const auto came = turn < p.before - 0.5 || (sounded != playing && turn < 0.01);
        p.before = turn;
        if (playing && came)
        {
            ++hits[k];
            if (p.on)
                p.loud = 1.0;
        }
    }
    sounded = playing;
    lfo.set ({ 1.0, list[wobble].every, Lfo::sine, 0.0 });
    lfo.time (now);
}
}

EXPORT ("prepare") void prepare (double newRate)
{
    rate = newRate;
    song.prepare (rate);
    lfo.prepare (rate);
    hiss.set ({ Hiss::white, 0.0 });
    hiss.prepare (rate, Random { 3u });
}
EXPORT ("sound") float* sound() { return left; }
EXPORT ("where") void where (int isInside) { inside = isInside != 0; }
EXPORT ("play") void play (int which, int on) { (which != 0 ? daw : own).play (on != 0); }
EXPORT ("tempo") void tempo (int which, double bpm) { (which != 0 ? daw : own).bpm = std::clamp (bpm, 30.0, 300.0); }
EXPORT ("land") void land() { own.beat = std::round (own.beat); }   // a tap is on the beat
EXPORT ("every") void every (int part, int division) { list[part].every = division; }
EXPORT ("on") void on (int part, int isOn) { list[part].on = isOn != 0; }
EXPORT ("beat") double beat() { return now.beat; }
EXPORT ("bpm") double bpm() { return now.bpm; }
EXPORT ("running") int running() { return now.following && ! now.own; }
EXPORT ("count") int count (int part) { return hits[part]; }
EXPORT ("moves") double moves() { return lfo.at (0.0); }
EXPORT ("render") void render (int n)
{
    constexpr double turn = 6.283185307179586;
    const double fades[] { std::exp (-1.0 / (0.09 * rate)), std::exp (-1.0 / (0.16 * rate)), std::exp (-1.0 / (0.028 * rate)) };
    const auto ease = 1.0 - std::exp (-1.0 / (0.03 * rate));
    for (int i = 0; i < n; ++i)
    {
        if (left32 == 0)
            beatOn();
        left32 = (left32 + 1) % tickSamples;
        auto x = 0.0;
        for (int k = 0; k < notes; ++k)
        {
            auto& p = list[k];
            p.loud *= fades[k];
            p.turns += hz[k] / rate;
            p.turns -= std::floor (p.turns);
        }
        x += 0.22 * list[0].loud * (std::sin (turn * list[0].turns) + 0.3 * std::sin (2.0 * turn * list[0].turns));
        bass = std::sin (turn * list[1].turns);
        x += 0.5 * list[1].loud * std::tanh (2.0 * bass);
        x += 1.6 * list[2].loud * static_cast<double> (hiss.tick());
        // Three saws and a filter that the wobble opens.
        level += ((list[wobble].on ? 1.0 : 0.0) - level) * ease;
        auto saws = 0.0;
        for (int k = 0; k < 3; ++k)
        {
            drone[k] += 110.0 * (k == 0 ? 1.0 : k == 1 ? 1.4983 : 2.003) / rate;
            drone[k] -= std::floor (drone[k]);
            saws += drone[k] - 0.5;
        }
        bright += (lfo.at (0.0) - bright) * ease;
        const auto open = 1.0 - std::exp (-turn * 420.0 * std::exp2 (1.7 * bright) / rate);
        low1 += (saws - low1) * open;
        low2 += (low1 - low2) * open;
        x += 0.24 * level * low2;
        left[i] = static_cast<float> (std::tanh (x));
    }
}
