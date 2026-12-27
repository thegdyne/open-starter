// The melody player for melody.html, compiled to WebAssembly by build-melody.sh. The page plays the library's own code. Clock.h with a
// tempo of its own and Tone, a plain tone with a decay, are stand-ins, so there is something to feed Melody and something to hear it on.
#include "../sound/Clock.h"
#include "../sound/Hooks.h"
#include "../sound/Melody.h"

#define EXPORT(name) __attribute__ ((export_name (name)))

namespace
{
using namespace rumination;
constexpr int most = 4096;

Clock clock;
Melody melody;
Melody::Settings settings;
hooks::Thrower thrower { 1 };
float out[most];
double rate = 48000.0, bpm = 120.0;

struct Tone
{
    double turn = 0.0, step = 0.0, level = 0.0, bright = 0.0, now = 0.0;
    bool isOn = false;
} tone;
}

EXPORT ("outs") float* outs() { return out; }
EXPORT ("prepare") void prepare (double newRate, unsigned seed)
{
    rate = newRate;
    clock.prepare (rate);
    clock.alone (bpm);
    melody.prepare (Random { seed }.stream ("melody"));
    melody.set (settings);
}
EXPORT ("dice") void dice (unsigned seed) { thrower = hooks::Thrower { seed }; }
EXPORT ("throwAgain") unsigned throwAgain() { return thrower.next(); }
EXPORT ("set") void set (unsigned seed, int style, int part, int key, int scale, int octave, double busy, double change, int repeat, int bars, int rest, double newBpm)
{
    settings = { .seed = seed, .style = style, .part = part, .key = key, .scale = scale, .octave = octave, .busy = busy, .change = change, .repeat = repeat != 0, .bars = bars, .rest = rest };
    bpm = newBpm;
    clock.alone (bpm);
    melody.set (settings);
}
EXPORT ("play") void play (int isOn) { melody.play (isOn != 0); }
EXPORT ("playing") int playing() { return melody.playing() ? 1 : 0; }
EXPORT ("restsFor") int restsFor() { return melody.restsFor(); }
EXPORT ("place") double place() { return melody.place(); }
EXPORT ("steps") int steps() { return static_cast<int> (melody.line().count); }
EXPORT ("stepBeat") double stepBeat (int i) { return melody.line()[static_cast<std::size_t> (i)].beat; }
EXPORT ("stepMidi") int stepMidi (int i) { return melody.midi (melody.line()[static_cast<std::size_t> (i)]); }
EXPORT ("stepOwn") int stepOwn (int i) { return melody.line()[static_cast<std::size_t> (i)].isOwn ? 1 : 0; }

EXPORT ("render") void render (int count)
{
    clock.block ({}, false);
    const auto ease = 1.0 - std::exp (-1.0 / (0.002 * rate));
    for (int done = 0; done < count;)
    {
        const auto n = std::min (tickSamples, count - done);
        melody.time (clock.tick (n));
        const auto& events = melody.tick (n);
        std::size_t next = 0;
        for (int i = 0; i < n; ++i)
        {
            for (; next < events.count && events[next].at == i; ++next)
            {
                const auto& e = events[next];
                tone.isOn = e.isOn;
                if (! e.isOn)
                    continue;
                tone.step = e.hz / rate;
                tone.level = 0.45 * e.force;
                tone.bright = 1.0;
            }
            tone.level *= std::exp (-(tone.isOn ? 4.0 : 18.0) / rate);
            tone.bright *= std::exp (-9.0 / rate);
            tone.now += (tone.level - tone.now) * ease;
            tone.turn += tone.step;
            tone.turn -= std::floor (tone.turn);
            const auto x = 6.283185307179586 * tone.turn;
            out[done + i] = static_cast<float> (tone.now * (std::sin (x) + (0.35 + 0.5 * tone.bright) * std::sin (2.0 * x) + (0.15 + 0.35 * tone.bright) * std::sin (3.0 * x)));
        }
        done += n;
    }
}
