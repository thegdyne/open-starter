// The library's sound blocks for a browser: plain functions over them, compiled to WebAssembly by
// build.sh and called by lab-sketch.js. Not part of any plugin (the plugin build takes .cpp files).
#include <tuple>
#include <mutex>

// WebAssembly has one thread here, and its C++ library leaves locks out. These do nothing.
namespace std
{
struct mutex
{
};
template <typename>
struct scoped_lock
{
    explicit scoped_lock (mutex&) {}
};
scoped_lock (mutex&) -> scoped_lock<mutex>;
}

#include "../sound/Breakup.h"
#include "../sound/Buffer.h"
#include "../sound/Capacitors.h"
#include "../sound/Chorus.h"
#include "../sound/ComplexOscillator.h"
#include "../sound/Compressor.h"
#include "../sound/Crush.h"
#include "../sound/Deck.h"
#include "../sound/Clock.h"
#include "../sound/DualFilter.h"
#include "../sound/Echo.h"
#include "../sound/Filter.h"
#include "../sound/Flanger.h"
#include "../sound/Fold.h"
#include "../sound/Freeze.h"
#include "../sound/Grains.h"
#include "../sound/Heat.h"
#include "../sound/Input.h"
#include "../sound/Isolator.h"
#include "../sound/Lfo.h"
#include "../sound/Limiter.h"
#include "../sound/Looper.h"
#include "../sound/Lorenz.h"
#include "../sound/Melody.h"
#include "../sound/Modulation.h"
#include "../sound/Reverb.h"
#include "../sound/Rossler.h"
#include "../sound/Slip.h"
#include "../sound/Sloths.h"
#include "../sound/SpringTank.h"
#include "../sound/TapeEcho.h"
#include "../sound/SynthVoice.h"
#include "../sound/Wander.h"
#include "../sound/Wash.h"
#include "../sound/Whalesong.h"
#include "../sound/Window.h"
#include "delay-no-more-3.h"
#include "matrix-mixer.h"

#define EXPORT(name) __attribute__ ((export_name (name)))

namespace
{
using namespace rumination;
constexpr std::size_t most = 128;
float inL[most], inR[most], outL[most], outR[most], extra[most];   // a block in and out
float sendL[most], sendR[most];                                    // what a window sends
float values[2048];                                                // settings in, readings out

float value (int i) { return values[i]; }
bool isOn (int i) { return values[i] >= 0.5f; }
int whole (int i) { return static_cast<int> (std::lround (values[i])); }

// Breakup is mono: one for each side, with their own noise.
struct Breakups
{
    Breakup left, right;
};

template <typename Block>
void run (Block& block, int n)
{
    for (int i = 0; i < n; ++i)
    {
        const auto out = block.tick (Frame { inL[i], inR[i] });
        outL[i] = out.left;
        outR[i] = out.right;
    }
}

// One clock for a whole page, when it asks for one (lab.clock): its ticks for this block, for every part that follows it.
struct Song
{
    Clock clock;
    Clock::Now ticks[most / tickSamples];
};
Song song;

// A part's clock, as a sketch has no host: its own at its own tempo, or the page's one, at a tempo of 0.
struct Timekeeper
{
    void prepare (double rate) { clock.prepare (rate); }
    void alone (double bpm)
    {
        together = bpm <= 0.0;
        if (! together)
            clock.alone (bpm);
    }
    void block (const engine::HostTime& host, bool sync)
    {
        next = 0;
        if (! together)
            clock.block (host, sync);
    }
    Clock::Now tick (int n) { return together ? song.ticks[next++] : clock.tick (n); }

    Clock clock;
    bool together = false;
    std::size_t next = 0;
};

template <typename Block>
struct Clocked
{
    Block filter;
    Timekeeper clock;
    double rate = 48000.0;
};
template <typename Block>
Clocked<Block>* clocked (double rate)
{
    auto* b = new Clocked<Block>;
    b->rate = rate;
    b->filter.prepare (rate);
    b->clock.prepare (rate);
    return b;
}
template <typename Block>
void runClocked (Clocked<Block>& b, int n)
{
    b.clock.block ({}, true);
    for (int i = 0; i < n; ++i)
    {
        if (i % tickSamples == 0)
            b.filter.time (b.clock.tick (std::min (tickSamples, n - i)));
        const auto out = b.filter.tick ({ inL[i], inR[i] });
        outL[i] = out.left;
        outR[i] = out.right;
    }
}
using DualSketch = Clocked<DualFilter>;
using ChorusSketch = Clocked<Chorus>;
using FlangerSketch = Clocked<Flanger>;
struct LfoSketch
{
    Lfo lfo;
    Timekeeper clock;
    double rate = 48000.0;
};
using EchoSketch = Clocked<Echo>;
using TapeSketch = Clocked<TapeEcho>;

// The complex oscillator, its pitches gliding over a block, as they are given once a block.
struct ComplexSketch
{
    ComplexOscillator voice;
    ComplexOscillator::Settings now;
    float hzA = 110.0f, hzB = 165.0f;   // where they are going
};

// The melody player, with a clock of its own to stand in for the host's.
struct MelodySketch
{
    Melody melody;
    Timekeeper clock;
    hooks::Thrower thrower { 1 };
    double rate = 48000.0;
};
}

extern "C"
{
EXPORT ("buffers") float* buffers (int which)
{
    float* all[] { inL, inR, outL, outR, extra, values, sendL, sendR };
    return all[which];
}

EXPORT ("reverb_new") Reverb* reverbNew (double rate) { auto* b = new Reverb; b->prepare (rate); return b; }
EXPORT ("reverb_set") void reverbSet (Reverb* b) { b->set ({ value (0), value (1), value (2), value (3), value (4), whole (5), isOn (6) }); }
EXPORT ("reverb_run") void reverbRun (Reverb* b, int n) { run (*b, n); }

EXPORT ("wash_new") Wash* washNew (double rate) { auto* b = new Wash; b->prepare (rate, Random { 1 }.stream ("wash")); return b; }
EXPORT ("wash_set") void washSet (Wash* b)
{
    b->set ({ .size = value (0), .dense = value (1), .regen = value (2), .tone = value (3), .index = value (4), .speed = value (5), .mix = value (6), .style = whole (7), .change = whole (8), .hold = isOn (9) });
}
EXPORT ("wash_run") void washRun (Wash* b, int n) { run (*b, n); }

EXPORT ("complex_new") ComplexSketch* complexNew (double rate) { auto* b = new ComplexSketch; b->voice.prepare (rate); return b; }
EXPORT ("complex_set") void complexSet (ComplexSketch* b)
{
    b->hzA = value (0);
    b->hzB = value (1);
    b->now.morph = value (2);
    b->now.fold = value (3);
    b->now.mod = value (4);
    b->now.damp = value (5);
    b->now.way = static_cast<ComplexOscillator::Way> (whole (6));
    b->now.master = static_cast<ComplexOscillator::Master> (whole (7));
}
EXPORT ("complex_run") void complexRun (ComplexSketch* b, int n)
{
    const auto fromA = b->now.hzA, fromB = b->now.hzB;
    for (int i = 0; i < n; ++i)
    {
        if (i % tickSamples == 0)
        {
            const auto far = std::min (1.0f, static_cast<float> (i + tickSamples) / static_cast<float> (n));
            b->now.hzA = fromA * std::pow (b->hzA / fromA, far);
            b->now.hzB = fromB * std::pow (b->hzB / fromB, far);
            b->voice.set (b->now);
        }
        outL[i] = outR[i] = b->voice.tick();
    }
}
EXPORT ("complex_restart") void complexRestart (ComplexSketch* b) { b->now.hzA = b->hzA; b->now.hzB = b->hzB; b->voice.set (b->now); b->voice.restart(); }

// The grain cloud. mix is 1 for only the grains.
EXPORT ("grains_new") Grains* grainsNew (double rate) { auto* b = new Grains; b->prepare (rate, Random { 1 }.stream ("grains")); return b; }
EXPORT ("grains_set") void grainsSet (Grains* b)
{
    b->set ({ .density = value (0), .time = value (1), .size = value (2), .shape = value (3), .pitch = value (4), .timeRandom = value (5), .feedback = value (6), .mix = value (7), .frozen = isOn (8) });
}
EXPORT ("grains_run") void grainsRun (Grains* b, int n) { run (*b, n); }

// Slow drift and a quick flicker (Wander.h): the seconds since last time, then its speed and shake.
EXPORT ("wander_new") Wander* wanderNew (double seed) { auto* b = new Wander; b->start (Random { static_cast<std::uint32_t> (seed) }.stream ("wander")); return b; }
EXPORT ("wander_run") double wanderRun (Wander* b, double seconds, double speed, double shake) { b->set ({ speed, shake }); b->advance (seconds); return b->now(); }
EXPORT ("wander_free") void wanderFree (Wander* b) { delete b; }

// The synth voice (SynthVoice.h): one struck note at a time, the same on both sides.
struct VoiceSketch { SynthVoice voice; };
EXPORT ("voice_new") VoiceSketch* voiceNew (double rate) { auto* b = new VoiceSketch; b->voice.prepare (rate, Random { 1 }.stream ("voice")); return b; }
EXPORT ("voice_set") void voiceSet (VoiceSketch* b)
{
    b->voice.set ({ .model = static_cast<SynthVoice::Model> (whole (0)), .frequency = value (1), .harmonics = value (2), .timbre = value (3), .morph = value (4), .decay = value (5), .colour = value (6) });
}
EXPORT ("voice_strike") void voiceStrike (VoiceSketch* b, double hz, double force) { b->voice.strike (hz, force); }
EXPORT ("voice_release") void voiceRelease (VoiceSketch* b) { b->voice.release(); }
EXPORT ("voice_run") void voiceRun (VoiceSketch* b, int n) { for (int i = 0; i < n; ++i) outL[i] = outR[i] = b->voice.tick().left; }
EXPORT ("voice_free") void voiceFree (VoiceSketch* b) { delete b; }

// For a page that swaps its parts while it plays: gives one's memory back.
EXPORT ("wash_free") void washFree (Wash* b) { delete b; }
EXPORT ("grains_free") void grainsFree (Grains* b) { delete b; }
EXPORT ("complex_free") void complexFree (ComplexSketch* b) { delete b; }
EXPORT ("spring_free") void springFree (SpringTank* b) { delete b; }
EXPORT ("whalesong_free") void whalesongFree (Whalesong* b) { delete b; }
EXPORT ("heat_free") void heatFree (Heat* b) { delete b; }
EXPORT ("crush_free") void crushFree (Crush* b) { delete b; }
EXPORT ("echo_free") void echoFree (EchoSketch* b) { delete b; }

EXPORT ("spring_new") SpringTank* springNew (double rate) { auto* b = new SpringTank; b->prepare (rate, Random { 1 }.stream ("spring")); return b; }
EXPORT ("spring_set") void springSet (SpringTank* b) { b->set ({ .mix = value (0), .leak = value (1), .drive = value (2), .feedback = value (3) }); }
EXPORT ("spring_run") void springRun (SpringTank* b, int n) { run (*b, n); }
EXPORT ("spring_kick") void springKick (SpringTank* b, float force) { b->kick (force); }

// The echoes: their settings in order, then the tempo. seconds and playing: the time it is going to, and which length that is.
EXPORT ("echo_new") EchoSketch* echoNew (double rate) { return clocked<Echo> (rate); }
EXPORT ("echo_set") void echoSet (EchoSketch* b)
{
    b->filter.set ({ value (0), value (1), value (2), value (3), value (4), isOn (5), whole (6), value (7) });
    b->clock.alone (static_cast<double> (value (8)));
}
EXPORT ("echo_run") void echoRun (EchoSketch* b, int n) { runClocked (*b, n); }
EXPORT ("echo_seconds") double echoSeconds (EchoSketch* b) { return b->filter.seconds(); }
EXPORT ("echo_playing") int echoPlaying (EchoSketch* b) { return b->filter.playing(); }

EXPORT ("heat_new") Heat* heatNew (double rate) { auto* b = new Heat; b->prepare (rate); return b; }
EXPORT ("heat_set") void heatSet (Heat* b) { b->set ({ whole (0), value (1), value (2), value (3), value (4) }); }
EXPORT ("heat_run") void heatRun (Heat* b, int n) { run (*b, n); }

EXPORT ("fold_new") Fold* foldNew (double rate) { auto* b = new Fold; b->prepare (rate); return b; }
EXPORT ("fold_set") void foldSet (Fold* b) { b->set ({ value (0), value (1), value (2) }); }
EXPORT ("fold_run") void foldRun (Fold* b, int n) { run (*b, n); }

EXPORT ("tape_new") TapeSketch* tapeNew (double rate) { return clocked<TapeEcho> (rate); }
EXPORT ("tape_set") void tapeSet (TapeSketch* b)
{
    b->filter.set ({ value (0), value (1), value (2), value (3), value (4), value (5), value (6), value (7), value (8), whole (9), whole (10), value (11) });
    b->clock.alone (static_cast<double> (value (12)));
}
EXPORT ("tape_run") void tapeRun (TapeSketch* b, int n) { runClocked (*b, n); }
EXPORT ("tape_seconds") double tapeSeconds (TapeSketch* b) { return b->filter.seconds(); }
EXPORT ("tape_playing") int tapePlaying (TapeSketch* b) { return b->filter.playing(); }

EXPORT ("crush_new") Crush* crushNew (double rate) { auto* b = new Crush; b->prepare (rate); return b; }
EXPORT ("crush_set") void crushSet (Crush* b) { b->set ({ value (0), value (1), value (2), value (3), value (4) }); }
EXPORT ("crush_run") void crushRun (Crush* b, int n) { run (*b, n); }

EXPORT ("filter_new") Filter* filterNew (double rate) { auto* b = new Filter; b->prepare (rate); return b; }
EXPORT ("filter_set") void filterSet (Filter* b) { b->set ({ whole (0), value (1), value (2), value (3), value (4), isOn (5), value (6) }); }
EXPORT ("filter_run") void filterRun (Filter* b, int n) { run (*b, n); }
EXPORT ("filter_hz") double filterHz (Filter* b) { return b->hz(); }

EXPORT ("whalesong_new") Whalesong* whalesongNew (double rate) { auto* b = new Whalesong; b->prepare (rate); return b; }
EXPORT ("whalesong_set") void whalesongSet (Whalesong* b) { b->set ({ value (0), value (1), value (2), isOn (3), value (4), value (5), value (6), value (7) }); }
EXPORT ("whalesong_run") void whalesongRun (Whalesong* b, int n) { run (*b, n); }
EXPORT ("whalesong_hz") double whalesongHz (Whalesong* b) { return b->hz(); }
EXPORT ("whalesong_sings") int whalesongSings (Whalesong* b) { return b->sings() ? 1 : 0; }

EXPORT ("dual_new") DualSketch* dualNew (double rate) { return clocked<DualFilter> (rate); }
// The settings in DualFilter's order, then the tempo.
EXPORT ("dual_set") void dualSet (DualSketch* b)
{
    b->filter.set ({ whole (0), value (1), whole (2), whole (3), value (4), value (5), value (6), value (7), whole (8), value (9), whole (10), whole (11),
              value (12), value (13), whole (14), value (15), value (16), value (17), value (18), value (19) });
    b->clock.alone (static_cast<double> (value (20)));
}
EXPORT ("dual_run") void dualRun (DualSketch* b, int n) { runClocked (*b, n); }
EXPORT ("dual_hz") double dualHz (DualSketch* b, int which) { return b->filter.hz (which == 0 ? 0 : 1); }
EXPORT ("dual_restart") void dualRestart (DualSketch* b) { b->clock.prepare (b->rate); }

// An LFO alone, with a clock of its own. Its settings, then the tempo.
EXPORT ("lfo_new") LfoSketch* lfoNew (double rate)
{
    auto* b = new LfoSketch;
    b->rate = rate;
    b->lfo.prepare (rate);
    b->clock.prepare (rate);
    return b;
}
EXPORT ("lfo_set") void lfoSet (LfoSketch* b)
{
    b->lfo.set ({ static_cast<double> (value (0)), whole (1), whole (2), static_cast<double> (value (3)) });
    b->clock.alone (static_cast<double> (value (4)));
}
EXPORT ("lfo_run") void lfoRun (LfoSketch* b, int n)
{
    b->clock.block ({}, true);
    for (int done = 0; done < n; done += tickSamples)
        b->lfo.time (b->clock.tick (tickSamples));
}
EXPORT ("lfo_at") double lfoAt (LfoSketch* b) { return b->lfo.at (0.0); }
EXPORT ("lfo_restart") void lfoRestart (LfoSketch* b)
{
    b->clock.prepare (b->rate);
    b->lfo.restart();
}

// Their settings in order, then the tempo.
EXPORT ("chorus_new") ChorusSketch* chorusNew (double rate) { return clocked<Chorus> (rate); }
EXPORT ("chorus_set") void chorusSet (ChorusSketch* b)
{
    b->filter.set ({ value (0), value (1), value (2), value (3), value (4), whole (5), value (6), value (7), value (8), whole (9) });
    b->clock.alone (static_cast<double> (value (10)));
}
EXPORT ("chorus_run") void chorusRun (ChorusSketch* b, int n) { runClocked (*b, n); }
EXPORT ("chorus_restart") void chorusRestart (ChorusSketch* b) { b->clock.prepare (b->rate); }

EXPORT ("flanger_new") FlangerSketch* flangerNew (double rate) { return clocked<Flanger> (rate); }
EXPORT ("flanger_set") void flangerSet (FlangerSketch* b)
{
    b->filter.set ({ whole (0), value (1), value (2), value (3), value (4), isOn (5), value (6), value (7), whole (8), whole (9), value (10), value (11), isOn (12), value (13) });
    b->clock.alone (static_cast<double> (value (14)));
}
EXPORT ("flanger_run") void flangerRun (FlangerSketch* b, int n) { runClocked (*b, n); }
EXPORT ("flanger_restart") void flangerRestart (FlangerSketch* b) { b->clock.prepare (b->rate); }
EXPORT ("flanger_apart") double flangerApart (FlangerSketch* b) { return b->filter.apartMs(); }

EXPORT ("isolator_new") Isolator* isolatorNew (double rate) { auto* b = new Isolator; b->prepare (rate); return b; }
EXPORT ("isolator_set") void isolatorSet (Isolator* b) { b->set ({ value (0), value (1), value (2), isOn (3), isOn (4), isOn (5), value (6), value (7), value (8) }); }
EXPORT ("isolator_run") void isolatorRun (Isolator* b, int n) { run (*b, n); }

EXPORT ("compressor_new") Compressor* compressorNew (double rate) { auto* b = new Compressor; b->prepare (rate); return b; }
EXPORT ("compressor_set") void compressorSet (Compressor* b)
{
    b->set ({ value (0), value (1), value (2), value (3), isOn (4), value (5), value (6), value (7), isOn (8), value (9) });
}
EXPORT ("compressor_run") void compressorRun (Compressor* b, int n) { run (*b, n); }
EXPORT ("compressor_reduction") double compressorReduction (Compressor* b) { return b->reduction(); }

EXPORT ("limiter_new") Limiter* limiterNew (double rate) { auto* b = new Limiter; b->prepare (rate); return b; }
EXPORT ("limiter_set") void limiterSet (Limiter* b) { b->set ({ value (0), value (1), value (2) }); }
EXPORT ("limiter_run") void limiterRun (Limiter* b, int n) { run (*b, n); }
EXPORT ("limiter_reduction") double limiterReduction (Limiter* b) { return b->reduction(); }

EXPORT ("slip_new") Slip* slipNew (double rate) { auto* b = new Slip; b->prepare (rate); return b; }
EXPORT ("slip_set") void slipSet (Slip* b) { b->set ({ value (0), value (1), value (2), value (3), value (4), whole (5), whole (6), isOn (7) }); }
EXPORT ("slip_run") void slipRun (Slip* b, int n)
{
    for (int i = 0; i < n; ++i)
    {
        const auto out = b->tick (0.5f * (inL[i] + inR[i]));
        outL[i] = out.left;
        outR[i] = out.right;
    }
}

EXPORT ("rossler_new") Rossler* rosslerNew() { return new Rossler; }
EXPORT ("rossler_run") void rosslerRun (Rossler* b, int n, double rate, double speed)
{
    for (int done = 0; done < n; done += 32)
        b->advance (std::min (32, n - done) / rate, speed);
    values[0] = static_cast<float> (b->outX());
    values[1] = static_cast<float> (b->outY());
}

EXPORT ("lorenz_new") Lorenz* lorenzNew() { return new Lorenz; }
EXPORT ("lorenz_run") void lorenzRun (Lorenz* b, int n, double rate, double speed, double rho)
{
    for (int done = 0; done < n; done += 32)
        b->advance (std::min (32, n - done) / rate, speed, rho);
    const auto sources = b->sources();
    const auto position = b->position();
    std::copy (sources.begin(), sources.end(), values);
    std::copy (position.begin(), position.end(), values + 4);
}

EXPORT ("capacitors_new") Capacitors* capacitorsNew (double rate) { auto* b = new Capacitors; b->prepare (rate); return b; }
EXPORT ("capacitors_run") void capacitorsRun (Capacitors* b, Lorenz* lorenz, int n, double rate)
{
    b->advance (n / rate, { { isOn (0), isOn (1), isOn (2), isOn (3) }, isOn (4), value (5) }, *lorenz);
    for (std::size_t h = 0; h < Capacitors::count; ++h)
    {
        const auto thrown = b->thrown (h);
        const float readings[] { b->charge (h), b->burst (h), thrown.position, thrown.size, thrown.semitones, thrown.pan };
        std::copy (std::begin (readings), std::end (readings), values + 6 * h);
    }
    values[24] = b->bursts();
}

EXPORT ("looper_new") Looper* looperNew (double rate) { auto* b = new Looper; b->prepare (rate); return b; }
// Plays the heads, through the capacitors if there are any, and records inL.
EXPORT ("looper_run") void looperRun (Looper* b, Capacitors* capacitors, int n)
{
    Looper::Settings now { isOn (0), isOn (1) };
    for (int h = 0; h < Looper::headCount; ++h)
    {
        const auto at = 2 + 7 * h;
        now.heads[static_cast<std::size_t> (h)] = { value (at), value (at + 1), value (at + 2), value (at + 3), isOn (at + 4), isOn (at + 5), value (at + 6) };
    }
    b->update (now);
    for (int i = 0; i < n; ++i)
    {
        if (capacitors != nullptr)
            capacitors->listen (inL[i]);
        const auto out = b->play ([&] (std::size_t h, float sample, bool round) { return capacitors != nullptr ? capacitors->process (h, sample, round) : sample; });
        b->record (inL[i], std::abs (inL[i]));
        outL[i] = out.left;
        outR[i] = out.right;
        extra[i] = capacitors != nullptr ? capacitors->takeSend() : 0.0f;
    }
    b->publish();
}
EXPORT ("looper_read") int looperRead (Looper* b)
{
    values[0] = static_cast<float> (b->state());
    values[1] = static_cast<float> (b->seconds());
    for (std::size_t h = 0; h < Looper::headCount; ++h)
    {
        values[2 + h] = b->headAt (h);
        values[6 + h] = b->headOn (h) ? 1.0f : 0.0f;
    }
    return b->takeWave (std::span<float, Looper::waveBins> { values + 16, Looper::waveBins }) ? 1 : 0;
}

EXPORT ("freeze_new") Freeze* freezeNew (double rate, double seconds, int channels) { auto* b = new Freeze; b->prepare (rate, seconds, channels); return b; }
EXPORT ("freeze_set") void freezeSet (Freeze* b)
{
    b->set ({ isOn (0), value (1), value (2), value (3), isOn (7), value (8), isOn (10), isOn (12) }, { value (4), value (5), value (6) });
    if (isOn (9))
        b->restart();
    if (isOn (11))
        b->clear();
}
EXPORT ("freeze_run") void freezeRun (Freeze* b, int n) { run (*b, n); }
// Where the loop is, every block. With pictures (13 on): the whole buffer and a close-up from 14 to 15 (parts of the whole;
// 14 below 0 is around the loop), each 800 peaks: what was frozen while it is on, else what is being recorded.
EXPORT ("freeze_read") void freezeRead (Freeze* b)
{
    const auto pictures = isOn (13);
    auto from = static_cast<double> (value (14)), to = static_cast<double> (value (15));
    const auto& now = b->where();
    const float readings[] { b->isOn() ? 1.0f : 0.0f, static_cast<float> (now.position), static_cast<float> (now.length), static_cast<float> (now.semitones),
                             static_cast<float> (b->shownBegin()), static_cast<float> (b->shownLength()), static_cast<float> (b->shownHead()),
                             b->takeHit() ? 1.0f : 0.0f };
    std::copy (std::begin (readings), std::end (readings), values);
    if (! pictures)
        return;
    if (from < 0.0)
        std::tie (from, to) = b->zoomAround();
    values[8] = static_cast<float> (from);
    values[9] = static_cast<float> (to);
    b->peaks (std::span<float> { values + 16, 800 }, 0.0, 1.0, b->isOn());
    b->peaks (std::span<float> { values + 816, 800 }, from, to, b->isOn());
}

// One buffer and its windows (Hold Music). The buffer records the block first, then each window plays it.
EXPORT ("buffer_new") Buffer* bufferNew (double rate, double seconds, int channels) { auto* b = new Buffer; b->prepare (rate, seconds, channels); return b; }
EXPORT ("buffer_set") void bufferSet (Buffer* b)
{
    if (isOn (1))
        b->clear();
    b->set (isOn (0));
}
EXPORT ("buffer_run") void bufferRun (Buffer* b, int n)
{
    for (int i = 0; i < n; ++i)
        b->record ({ inL[i], inR[i] });
}
// The buffer from 0 to 1 and a close-up from 2 to 3 (parts of the whole), each 800 peaks, from 16 and 816; then
// whether it is frozen and how much is recorded, at 0 and 1.
EXPORT ("buffer_read") void bufferRead (Buffer* b)
{
    const auto wholeFrom = static_cast<double> (value (0)), wholeTo = static_cast<double> (value (1));
    const auto from = static_cast<double> (value (2)), to = static_cast<double> (value (3));
    b->peaks (std::span<float> { values + 16, 800 }, wholeFrom, wholeTo);
    b->peaks (std::span<float> { values + 816, 800 }, from, to);
    values[0] = b->isOn() ? 1.0f : 0.0f;
    values[1] = static_cast<float> (b->recordedSeconds());
}
EXPORT ("window_new") Window* windowNew (double rate, int seed) { auto* w = new Window; w->prepare (rate, static_cast<std::uint32_t> (seed)); return w; }
// position, size, semitones, speed, grain, playing, grains, cloud, shimmer, width, slices, then which are off as two
// 16-bit halves (a float holds 24 bits exactly, not 32), how many times it has been sent back to its start, two that
// were the clock's and aren't used, and, unsliced, its send.
EXPORT ("window_set") void windowSet (Window* w, Buffer* b)
{
    const auto off = static_cast<std::uint32_t> (std::lround (value (11))) | (static_cast<std::uint32_t> (std::lround (value (12))) << 16);
    Window::Settings settings { value (0), value (1), value (2), value (3), value (4), isOn (5), isOn (6), value (7), value (8), value (9),
                                static_cast<int> (std::lround (value (10))), off, static_cast<std::uint32_t> (std::lround (value (13))) };
    settings.send = value (16);
    w->set (settings, *b);
    // Then each of 16 slices' own settings, from 20: chance, semitones, level, reverse, retrig, nudge, send, then its
    // Vary: pitch, level, retrig, nudge, send, reverse.
    for (int k = 0; k < 16; ++k)
    {
        const auto* s = values + 20 + 13 * k;
        w->slice (k, { s[0], s[1], s[2], s[3] >= 0.5f, static_cast<int> (std::lround (s[4])), s[5], s[6],
                       s[7], s[8], s[9], s[10], s[11], s[12] });
    }
}
EXPORT ("window_run") void windowRun (Window* w, Buffer* b, int n)
{
    for (int i = 0; i < n; ++i)
    {
        const auto out = w->tick (*b);
        outL[i] = out.left;
        outR[i] = out.right;
        const auto sent = w->sent();
        sendL[i] = sent.left;
        sendR[i] = sent.right;
    }
}
EXPORT ("window_read") void windowRead (Window* w, Buffer* b)
{
    values[0] = static_cast<float> (w->shownBegin (*b));
    values[1] = static_cast<float> (w->shownLength (*b));
    values[2] = static_cast<float> (w->shownHead (*b));
}

// The slice deck (Deck.h): one buffer, one window, its sends, the Space, Balance and the ceiling.
EXPORT ("deck_new") Deck* deckNew (double rate, double seconds) { auto* d = new Deck; d->prepare (rate, static_cast<int> (most), seconds); return d; }
// record, play, reverse, rtz, eject, then six that were the clock's and aren't used (a sketch has no host); then the
// window: position, size, pitch, speed, grain, pan, level, send, slices, off as two 16-bit halves; the Space: type,
// size, decay, tone, return; balance. Each slice's own settings from 40, 13 each, as window_set's.
EXPORT ("deck_set") void deckSet (Deck* d)
{
    Deck::Settings s;
    s.record = isOn (0); s.play = isOn (1); s.reverse = isOn (2); s.rtz = isOn (3); s.eject = isOn (4);
    s.position = value (11); s.size = value (12); s.pitch = value (13); s.speed = value (14); s.grain = value (15);
    s.pan = value (16); s.level = value (17); s.send = value (18); s.slices = whole (19);
    s.off = static_cast<std::uint32_t> (whole (20)) | (static_cast<std::uint32_t> (whole (21)) << 16);
    s.spaceType = whole (22); s.spaceSize = value (23); s.spaceDecay = value (24); s.spaceTone = value (25);
    s.spaceReturn = value (26); s.balance = value (27);
    for (int k = 0; k < Deck::slots; ++k)
    {
        const auto* v = values + 40 + 13 * k;
        s.locks[static_cast<std::size_t> (k)] = { v[0], v[1], v[2], v[3] >= 0.5f, static_cast<int> (std::lround (v[4])), v[5], v[6],
                                                  v[7], v[8], v[9], v[10], v[11], v[12] };
    }
    d->set (s);
}
EXPORT ("deck_run") void deckRun (Deck* d, int n) { d->process (inL, inR, outL, outR, n); }
// begin, size, head, heard, frozen, recorded (seconds), beat, following, bpm, speed (as played), ejects
EXPORT ("deck_read") void deckRead (Deck* d)
{
    const auto& r = d->read();
    const double out[] { r.begin, r.size, r.head, r.heard ? 1.0 : 0.0, r.frozen ? 1.0 : 0.0, r.recorded, r.beat ? 1.0 : 0.0,
                         r.following ? 1.0 : 0.0, r.bpm, r.speed, static_cast<double> (r.ejects) };
    for (std::size_t i = 0; i < std::size (out); ++i)
        values[i] = static_cast<float> (out[i]);
}
// Its buffer, for buffer_read's pictures.
EXPORT ("deck_tape") Buffer* deckTape (Deck* d) { return &d->tape(); }

EXPORT ("sloths_new") Sloths* slothsNew (int seed) { auto* b = new Sloths; b->start (static_cast<std::uint32_t> (seed)); return b; }
EXPORT ("sloths_kick") void slothsKick (Sloths* b) { b->kick(); }
EXPORT ("sloths_run") void slothsRun (Sloths* b, int n, double rate, double speed)
{
    for (int done = 0; done < n; done += tickSamples)
        b->advance (std::min (tickSamples, n - done) / rate, speed);
    const auto& s = b->signals();
    for (std::size_t k = 0; k < Sloths::count; ++k)
    {
        values[k] = static_cast<float> (s.x[k]);
        values[3 + k] = static_cast<float> (s.y[k]);
        values[6 + k] = static_cast<float> (s.z[k]);
    }
}

EXPORT ("breakup_new") Breakups* breakupNew (double rate)
{
    auto* b = new Breakups;
    b->left.prepare (rate, 1);
    b->right.prepare (rate, 2);
    return b;
}
EXPORT ("breakup_set") void breakupSet (Breakups* b)
{
    b->left.set (value (0));
    b->right.set (value (0));
}
EXPORT ("breakup_run") void breakupRun (Breakups* b, int n)
{
    for (int i = 0; i < n; ++i)
    {
        outL[i] = static_cast<float> (b->left.tick (inL[i]));
        outR[i] = static_cast<float> (b->right.tick (inR[i]));
    }
}

// delay-no-more-3.h: for each delay in turn its ms, feedback, back, pass, in and level, then Grit, Width, Mix, Chip and Faults. Back:
// where each one's time has got to, how loud each is, and how fast its chip's clock runs.
// The page's one clock, once a block, before the parts that follow it. Back: where the song is, in quarter notes.
EXPORT ("clock_new") void clockNew (double rate) { song.clock.prepare (rate); }
static double songTicks (int n)
{
    for (int done = 0; done < n; done += tickSamples)
        song.ticks[done / tickSamples] = song.clock.tick (tickSamples);
    return song.ticks[0].beat;
}
EXPORT ("clock_run") double clockRun (double bpm, int n)
{
    song.clock.alone (bpm);
    song.clock.block ({}, true);
    return songTicks (n);
}
// The same, told where the song is by something else that keeps time, as a DAW would. Its bars are given in pairs, so a two bar riff
// starts on the first of a pair and not on whichever bar it joined.
EXPORT ("clock_follow") double clockFollow (double bpm, double beat, int n)
{
    song.clock.alone (bpm);
    song.clock.block ({ .playing = true, .bpm = bpm, .beats = beat, .meter = engine::HostTime::Meter { 8, 4 } }, true);
    return songTicks (n);
}

EXPORT ("melody_new") MelodySketch* melodyNew (double rate, std::uint32_t seed)
{
    auto* b = new MelodySketch;
    b->rate = rate;
    b->clock.prepare (rate);
    b->melody.prepare (Random { seed }.stream ("melody"));
    b->thrower = hooks::Thrower { seed };
    return b;
}
EXPORT ("melody_free") void melodyFree (MelodySketch* b) { delete b; }
EXPORT ("melody_set") void melodySet (MelodySketch* b, std::uint32_t seed)
{
    b->melody.set ({ .seed = seed, .style = whole (0), .part = whole (1), .key = whole (2), .scale = whole (3), .octave = whole (4), .busy = value (5), .change = value (6), .repeat = isOn (7), .bars = whole (8), .rest = whole (9) });
    b->clock.alone (static_cast<double> (value (10)));
}
EXPORT ("melody_throw") std::uint32_t melodyThrow (MelodySketch* b) { return b->thrower.next(); }
// Starting it starts the song from its top.
EXPORT ("melody_play") void melodyPlay (MelodySketch* b, int on)
{
    if (on != 0 && ! b->melody.playing())
        b->clock.prepare (b->rate);
    b->melody.play (on != 0);
}
// One block. values: where the song is in quarter notes, whether it plays, how far through its two bars it is, bars until it is back, how
// many events, then for each on or off, samples into the block, note and force.
EXPORT ("melody_run") void melodyRun (MelodySketch* b, int n)
{
    b->clock.block ({}, true);
    auto count = 0;
    for (int done = 0; done < n;)
    {
        const auto some = std::min (tickSamples, n - done);
        const auto now = b->clock.tick (some);
        if (done == 0)
            values[0] = static_cast<float> (now.beat);
        b->melody.time (now);
        for (const auto& e : b->melody.tick (some))
        {
            auto* v = values + 5 + 4 * count++;
            v[0] = e.isOn ? 1.0f : 0.0f;
            v[1] = static_cast<float> (done + e.at);
            v[2] = static_cast<float> (e.midi);
            v[3] = static_cast<float> (e.force);
        }
        done += some;
    }
    values[1] = b->melody.playing() ? 1.0f : 0.0f;
    values[2] = static_cast<float> (b->melody.place());
    values[3] = static_cast<float> (b->melody.restsFor());
    values[4] = static_cast<float> (count);
}
// Its notes as they stand, for drawing: how many, and in values for each its beat, note, and whether it is the riff's own.
EXPORT ("melody_line") int melodyLine (MelodySketch* b)
{
    auto* v = values;
    for (const auto& step : b->melody.line())
    {
        *v++ = static_cast<float> (step.beat);
        *v++ = static_cast<float> (b->melody.midi (step));
        *v++ = step.isOwn ? 1.0f : 0.0f;
    }
    return static_cast<int> (b->melody.line().count);
}

EXPORT ("dnm3_new") DelaysSketch* dnm3New (double rate) { auto* b = new DelaysSketch; b->prepare (rate); return b; }
EXPORT ("dnm3_run") void dnm3Run (DelaysSketch* b, int n)
{
    DelaysSketch::Settings s;
    const auto* v = values;
    for (std::size_t k = 0; k < DelaysSketch::count; ++k)
        for (auto* list : { &s.delays.ms, &s.delays.feedback, &s.delays.back, &s.delays.pass, &s.in, &s.level })
            (*list)[k] = static_cast<double> (*v++);
    for (auto* one : { &s.delays.grit, &s.width, &s.mix, &s.delays.chip, &s.delays.loose.faults })
        *one = static_cast<double> (*v++);
    b->set (s);
    run (*b, n);
    for (std::size_t k = 0; k < DelaysSketch::count; ++k)
    {
        values[k] = static_cast<float> (b->delays().ms (k));
        values[DelaysSketch::count + k] = static_cast<float> (b->delays().loud (k));
        values[2 * DelaysSketch::count + k] = static_cast<float> (b->delays().pace (k));
    }
}

// matrix-mixer.h: 16 sends a column at a time, 4 sources, 4 targets, the controls in Target's order, the filter's type, Freeze,
// each LFO's length and shape, what triggers the envelope, its Cycle, what the follower follows, what each Adjust takes in, and the echo's length.
// Then the small knobs, in Target's order: all their amounts, then what moves each, into Source. Then the grid's own small knobs the same way, a column at a time.
EXPORT ("mixer_new") MixerSketch* mixerNew (double rate) { auto* b = new MixerSketch; b->prepare (rate); return b; }
EXPORT ("mixer_run") void mixerRun (MixerSketch* b, int n)
{
    MixerSketch::Settings s;
    auto* v = values;
    for (auto& column : s.grid.sends)
        for (auto& send : column)
            send = static_cast<double> (*v++);
    for (auto& source : s.grid.sources)
        source = static_cast<std::size_t> (*v++);
    for (auto& target : s.grid.targets)
        target = static_cast<std::size_t> (*v++);
    for (auto& one : s.grid.set)
        one = static_cast<double> (*v++);
    s.filterType = static_cast<int> (*v++);
    s.frozen = *v++ >= 0.5f;
    for (std::size_t k = 0; k < 2; ++k)
    {
        s.waveEvery[k] = static_cast<int> (std::lround (*v++));
        s.waveShape[k] = static_cast<int> (*v++);
    }
    s.triggerFrom = static_cast<int> (*v++);
    s.cycle = *v++ >= 0.5f;
    s.followerFrom = static_cast<int> (*v++);
    for (auto& from : s.adjustFrom)
        from = static_cast<int> (*v++);
    s.echoEvery = static_cast<int> (std::lround (*v++));
    for (auto& one : s.grid.direct)
        one.amount = static_cast<double> (*v++);
    for (auto& one : s.grid.direct)
        one.source = static_cast<std::size_t> (*v++);
    for (auto& column : s.grid.sendDirect)
        for (auto& one : column)
            one.amount = static_cast<double> (*v++);
    for (auto& column : s.grid.sendDirect)
        for (auto& one : column)
            one.source = static_cast<std::size_t> (*v++);
    b->set (s);
    run (*b, n);
    // Back: how loud the four sounds are, what the columns send, where the controls are, what the movements send, and for each LFO
    // where it is, how fast, and a picture of one turn. Then the envelope's place, what goes into the follower, and the envelope's picture. Last, how loud
    // what goes into the output, the echo, the filter and the freeze is, and where the grid's knobs are, a column at a time.
    v = values;
    for (std::size_t k = 0; k < MixerSketch::soundCount; ++k)
        *v++ = static_cast<float> (b->where().loudness (k));
    for (std::size_t k = 0; k < MixerSketch::columns; ++k)
        *v++ = static_cast<float> (b->where().sending()[k]);
    for (std::size_t k = 0; k < MixerSketch::targetCount; ++k)
        *v++ = static_cast<float> (b->where().place (k));
    for (std::size_t k = MixerSketch::drift; k < MixerSketch::sourceCount; ++k)
        *v++ = static_cast<float> (b->moving (k));
    for (std::size_t k = 0; k < 2; ++k)
    {
        *v++ = static_cast<float> (b->place (k));
        *v++ = static_cast<float> (b->hz (k));
        b->picture (k, v);
        v += MixerSketch::pictureSize;
    }
    *v++ = static_cast<float> (b->envelopePlace());
    *v++ = static_cast<float> (b->followerHears());
    b->envelopePicture (v);
    v += MixerSketch::pictureSize;
    for (std::size_t k = 0; k < MixerSketch::soundCount; ++k)
        *v++ = static_cast<float> (b->entering (k));
    for (const auto& column : b->where().sends())
        for (const auto knob : column)
            *v++ = static_cast<float> (knob);
}

EXPORT ("input_new") Input* inputNew (double rate) { auto* b = new Input; b->prepare (rate); return b; }
EXPORT ("input_set") void inputSet (Input* b) { b->set (value (0), isOn (1)); }
EXPORT ("input_run") void inputRun (Input* b, int n) { run (*b, n); }

// The standard modulation over n controls: values[0, n) their travel (0 to 1), values[n, 2n) their
// attenuverters (-1 to 1) in, where the Lorenz takes them out in values[0, n).
static void modulateBy (Plane plane, int n, int on)
{
    const auto count = static_cast<std::size_t> (std::clamp (n, 0, 150));
    for (std::size_t k = 0; k < count; ++k)
        values[k] = on != 0 ? static_cast<float> (moveTravel (values[k], values[count + k], phaseOf (plane, k, count))) : values[k];
}
EXPORT ("modulate") void modulate (Lorenz* lorenz, int n, int on) { modulateBy (planeOf (*lorenz), n, on); }
// The same, moved by a Rossler.
EXPORT ("modulate_rossler") void modulateRossler (Rossler* rossler, int n, int on) { modulateBy (planeOf (*rossler), n, on); }
}
