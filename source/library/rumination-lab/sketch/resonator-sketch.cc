// The original resonator engine, unchanged, for resonator.html: a page to play next to the module, before the library gets a part of its own.
// The engine is Emilie Gillet's (MIT licence, https://github.com/pichenettes/eurorack, folder rings), with a chord table by Bryan Noll.
// build-resonator.sh fetches it. Only this file is ours: it turns knobs and cables into the engine's settings as rings.cc and
// cv_scaler.cc do on the module, and feeds it.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>

// Lets this file reach the engine's filters, for settle() below. It changes nothing in her code.
#define private public
#include "rings/dsp/part.h"
#undef private
#include "rings/dsp/strummer.h"
#include "stmlib/utils/random.h"

namespace
{
constexpr int rate = 48000, blockSize = rings::kMaxBlockSize, mostFrames = 4096, longest = rate * 60;
enum Knob { frequency, structure, brightness, damping, position, knobs };
enum Sound { voice, drone, riff, own, sounds };

uint16_t reverbMemory[32768];
rings::Part part;
rings::Strummer strummer;

float tapes[sounds][longest];
int lengths[sounds], playing = -1, place = 0, held = blockSize;
float fade = 0, level = 0.6f, gate = 0, knob[knobs], smooth[knobs], transpose = 0, note = 0;
int chord = 0, repeatEvery = 0, untilRepeat = 0;
bool strumCable = true, noteCable = true, pluckWaiting = false;
float left[mostFrames], right[mostFrames], waiting[blockSize][2];
float report[3]; // plucks so far, the note the Frequency knob gives, and which chord Structure is on.

// Each sound peaks at 1 here; the page's level says how hard it goes in.
void even (int s)
{
    float peak = 1.0e-6f;
    for (int i = 0; i < lengths[s]; ++i) peak = std::max (peak, std::fabs (tapes[s][i]));
    for (int i = 0; i < lengths[s]; ++i) tapes[s][i] /= peak;
}

void makeDrone()
{
    constexpr int seconds = 16, points = 2048;
    static float dull[points + 1], bright[points + 1];
    for (int i = 0; i <= points; ++i)
        for (int h = 1; h <= 24; ++h)
        {
            const float s = std::sin (6.2831853f * float (h * i) / points);
            dull[i] += s / float (h * h);
            bright[i] += s / float (h);
        }
    // Every pitch and sweep fits a whole number of times in the loop, so it has no join.
    const float notes[] = { 55, 55.125f, 82.4375f, 82.5625f, 110.0625f, 130.8125f, 164.8125f, 246.9375f };
    lengths[drone] = rate * seconds;
    for (int v = 0; v < 8; ++v)
    {
        const double step = std::round (double (notes[v]) * seconds) / lengths[drone];
        const float loud = v < 2 ? 0.8f : v < 5 ? 0.55f : 0.3f;
        double at = v * 0.13;
        for (int i = 0; i < lengths[drone]; ++i)
        {
            const float x = float (at) * points, f = x - std::floor (x);
            const int n = int (x);
            const float open = 0.32f - 0.3f * std::cos (6.2831853f * (float (i) / lengths[drone] * float (1 + v % 3) + v * 0.2f));
            const float d = dull[n] + (dull[n + 1] - dull[n]) * f, b = bright[n] + (bright[n + 1] - bright[n]) * f;
            tapes[drone][i] += (d + (b - d) * open) * loud;
            at += step;
            if (at >= 1.0) at -= 1.0;
        }
    }
    even (drone);
}

void makeRiff()
{
    constexpr int step = rate * 60 / 92 / 4, steps = 32;
    // Semitones above A2. -1 is a rest.
    const int tune[steps] = { 0, -1, -1, 12, -1, 7, -1, -1, 10, -1, 7, -1, 15, -1, -1, -1,
                              0, -1, -1, 12, -1, 7, -1, 5, 3, -1, -1, 5, -1, -1, -1, -1 };
    lengths[riff] = step * steps;
    uint32_t random = 7;
    static float string[1024];
    for (int s = 0; s < steps; ++s)
    {
        if (tune[s] < 0) continue;
        const float period = rate / (110.0f * std::pow (2.0f, float (tune[s]) / 12.0f)) - 0.5f;
        const int whole = int (period);
        const float part = period - float (whole);
        float soft = 0, last = 0;
        for (int i = 0; i < 1024; ++i)
        {
            random = random * 1664525u + 1013904223u;
            soft += 0.45f * (float (random) / 2147483648.0f - 1.0f - soft);
            string[i] = i <= whole ? soft : 0.0f;
        }
        for (int i = 0; i < rate * 2; ++i)
        {
            const float a = string[(i - whole + 1024) & 1023], b = string[(i - whole - 1 + 1024) & 1023], now = a + (b - a) * part;
            const float y = i <= whole ? string[i & 1023] : 0.4985f * (now + last);
            last = now;
            string[i & 1023] = y;
            tapes[riff][(s * step + i) % lengths[riff]] += y * std::min (1.0f, float (rate * 2 - i) / 9600.0f);
        }
    }
    even (riff);
}

// cv_scaler.cc, Read: what the module makes of its knobs and sockets, 2000 times a second.
void readPanel (rings::Patch& patch, rings::PerformanceState& state)
{
    for (int k = 0; k < knobs; ++k) smooth[k] += 0.01f * (knob[k] - smooth[k]);
    patch.structure = std::clamp (smooth[structure], 0.0f, 0.9995f);
    patch.brightness = std::clamp (smooth[brightness], 0.0f, 1.0f);
    patch.damping = std::clamp (smooth[damping], 0.0f, 1.0f);
    patch.position = std::clamp (smooth[position], 0.0f, 1.0f);

    const float turned = 60.0f * smooth[frequency];
    transpose = float (int32_t (turned + (turned - transpose > 0.0f ? -0.3f : 0.3f) + 0.5f));

    state.fm = 0.0f;
    state.internal_exciter = playing < 0;
    state.internal_strum = ! strumCable;
    state.internal_note = ! noteCable;
    state.strum = strumCable && pluckWaiting;
    // Steps of a semitone with a cable in V/Oct, smooth without.
    state.note = noteCable ? note : 0.0f;
    state.tonic = 12.0f + (noteCable ? transpose : turned);
    pluckWaiting = false;

    const float picked = smooth[structure] * float (rings::kNumChords - 1);
    chord = std::clamp (int (picked + (picked - float (chord) > 0.0f ? -0.1f : 0.1f) + 0.5f), 0, int (rings::kNumChords) - 1);
    state.chord = chord;
}

// A dying note gets down to numbers so small that a computer slows to a crawl on them, 30 times the work. The module's chip doesn't.
// Nothing under 1e-20 (400 dB down) can be heard, so it becomes 0.
void settle()
{
    const auto rest = [] (stmlib::Svf& f) {
        if (std::fabs (f.state_1_) < 1.0e-20f) f.state_1_ = 0.0f;
        if (std::fabs (f.state_2_) < 1.0e-20f) f.state_2_ = 0.0f;
    };
    for (auto& f : part.excitation_filter_) rest (f);
    for (int v = 0; v < part.polyphony_; ++v)
        for (auto& f : part.resonator_[v].f_) rest (f);
}

// rings.cc, FillBuffer.
void block()
{
    float in[blockSize], out[blockSize], aux[blockSize];
    if (repeatEvery > 0 && (untilRepeat -= blockSize) <= 0)
    {
        untilRepeat += repeatEvery;
        pluckWaiting = true;
    }
    rings::Patch patch;
    rings::PerformanceState state;
    readPanel (patch, state);
    for (int i = 0; i < blockSize; ++i)
    {
        float x = 0.0f;
        if (playing >= 0 && lengths[playing] > 0)
        {
            fade = std::min (1.0f, fade + 1.0f / 480.0f);
            x = tapes[playing][place] * fade * level;
            place = (place + 1) % lengths[playing];
        }
        constexpr float threshold = 0.00003f; // the module's noise gate
        const float error = x * x - gate;
        gate += error * (error > 0.0f ? 0.1f : 0.0001f);
        in[i] = x * (gate <= threshold ? (1.0f / threshold) * gate : 1.0f);
    }
    strummer.Process (in, blockSize, &state);
    part.Process (state, patch, in, out, aux, blockSize);
    settle();
    if (state.strum) report[0] += 1.0f;
    report[1] = state.tonic;
    report[2] = float (chord);
    for (int i = 0; i < blockSize; ++i)
    {
        // Clipped where the module's output is.
        waiting[i][0] = std::clamp (out[i], -1.0f, 0.999969f);
        waiting[i][1] = std::clamp (aux[i], -1.0f, 0.999969f);
    }
    held = 0;
}
}

#ifdef __wasm__
 #define OUT(name) extern "C" __attribute__ ((export_name (#name)))
#else
 #define OUT(name) extern "C"
#endif

OUT (prepare) void prepare (uint32_t seed)
{
    stmlib::Random::Seed (seed);
    strummer.Init (0.01f, rings::kSampleRate / rings::kMaxBlockSize);
    part.Init (reverbMemory);
    for (int k = 0; k < knobs; ++k) smooth[k] = knob[k];
    transpose = std::round (60.0f * knob[frequency]);
    makeDrone();
    makeRiff();
}
OUT (set) void set (int k, float v) { knob[k] = v; }
OUT (type) void type (int t) { part.set_model (rings::ResonatorModel (t)); }
OUT (notes) void notes (int n) { part.set_polyphony (n); }
OUT (cables) void cables (int strum, int pitch)
{
    strumCable = strum != 0;
    noteCable = pitch != 0;
}
OUT (key) void key (float semitones)
{
    note = semitones;
    pluckWaiting = true;
    untilRepeat = repeatEvery;
}
OUT (repeat) void repeat (float seconds)
{
    repeatEvery = int (seconds * rate);
    untilRepeat = 0;
}
OUT (loudness) void loudness (float v) { level = v; }
OUT (play) void play (int s)
{
    playing = s;
    place = 0;
    fade = 0;
}
OUT (tape) float* tape (int s) { return tapes[s]; }
OUT (taped) void taped (int s, int frames)
{
    lengths[s] = std::min (frames, longest);
    even (s);
}
OUT (room) int room() { return longest; }
OUT (look) float* look() { return report; }
OUT (lefts) float* lefts() { return left; }
OUT (rights) float* rights() { return right; }
OUT (render) void render (int n)
{
    for (int i = 0; i < n; ++i)
    {
        if (held >= blockSize) block();
        left[i] = waiting[held][0];
        right[i] = waiting[held++][1];
    }
}
