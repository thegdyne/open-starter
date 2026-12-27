// The library's resonator (sound/Resonator.h) for resonator.html, the page to play it on. build-resonator.sh compiles it.
// This is the part a plugin would have around it: knobs, cables and sounds to feed it, laid out as on the module it comes from.
#include "../sound/Resonator.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace
{
using rumination::Resonator;
constexpr int rate = 48000, mostFrames = 4096, longest = rate * 60;
enum Knob { frequency, structure, brightness, damping, position, knobs };
enum Sound { voice, drone, riff, own, sounds };

Resonator resonator;
Resonator::Settings settings;

float tapes[sounds][longest];
int lengths[sounds], playing = -1, place = 0;
float fade = 0, level = 0.6f, knob[knobs], transpose = 0, note = 0;
int repeatEvery = 0, untilRepeat = 0;
bool strumCable = true, noteCable = true;
float left[mostFrames], right[mostFrames];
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

// What the page's knobs and cables ask of the part.
void readPanel()
{
    // Steps of a semitone with a cable in V/Oct, smooth without.
    const float turned = 60.0f * knob[frequency];
    transpose = float (int (turned + (turned - transpose > 0.0f ? -0.3f : 0.3f) + 0.5f));
    settings.frequency = 12.0f + (noteCable ? transpose : turned);
    settings.structure = knob[structure];
    settings.brightness = knob[brightness];
    settings.damping = knob[damping];
    settings.position = knob[position];
    settings.fed = playing >= 0;
    settings.hearsStarts = ! strumCable && ! noteCable;
    resonator.set (settings);
}

void strike()
{
    readPanel();
    resonator.strike (440.0 * std::exp2 ((settings.frequency + (noteCable ? note : 0.0f) - 69.0) / 12.0));
}
}

#ifdef __wasm__
 #define OUT(name) extern "C" __attribute__ ((export_name (#name)))
#else
 #define OUT(name) extern "C"
#endif

OUT (prepare) void prepare (uint32_t seed)
{
    transpose = std::round (60.0f * knob[frequency]);
    readPanel();
    resonator.prepare (rate, rumination::Random { seed }.stream ("resonator"));
    makeDrone();
    makeRiff();
}
OUT (set) void set (int k, float v) { knob[k] = v; }
OUT (type) void type (int t) { settings.type = Resonator::Type (t); }
OUT (notes) void notes (int n) { settings.notes = n; }
OUT (cables) void cables (int strum, int pitch)
{
    strumCable = strum != 0;
    noteCable = pitch != 0;
}
OUT (key) void key (float semitones)
{
    // With nothing in Strum, only a change of note plucks it.
    const bool moved = std::fabs (semitones - note) > 0.4f;
    note = semitones;
    untilRepeat = repeatEvery;
    if (strumCable || (noteCable && moved)) strike();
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
OUT (look) float* look()
{
    report[0] = float (resonator.strikesSoFar());
    report[1] = float (settings.frequency);
    report[2] = float (resonator.chordNow());
    return report;
}
OUT (lefts) float* lefts() { return left; }
OUT (rights) float* rights() { return right; }
OUT (render) void render (int n)
{
    readPanel();
    for (int i = 0; i < n; ++i)
    {
        if (repeatEvery > 0 && --untilRepeat <= 0)
        {
            untilRepeat = repeatEvery;
            if (strumCable) strike();
        }
        float x = 0.0f;
        if (playing >= 0 && lengths[playing] > 0)
        {
            fade = std::min (1.0f, fade + 1.0f / 480.0f);
            x = tapes[playing][place] * fade * level;
            place = (place + 1) % lengths[playing];
        }
        const auto y = resonator.tick ({ x, x });
        left[i] = y.left;
        right[i] = y.right;
    }
}
