// The original grain engine, unchanged, for grains.html: a page to play next to the module, before the library gets a part of its own.
// The engine is Emilie Gillet's (MIT licence, https://github.com/pichenettes/eurorack, folder beads). build-grains.sh fetches it.
// Only this file is ours: it turns knob positions into the engine's settings as beads.cc and cv_reader.h do on the module, and feeds it.
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>

// Lets this file look inside the engine, to draw what it holds. It changes nothing in there.
#define private public
#define protected public
#include "beads/dsp/processor.h"
#undef private
#undef protected
#include "stmlib/utils/random.h"

namespace
{
constexpr int rate = 48000, blockSize = 12, mostFrames = 4096, longest = rate * 20;
enum Knob { density, timeBack, size, pitch, shape, timeRandom, sizeRandom, shapeRandom, pitchRandom, feedback, dryWet, reverb, knobs };
enum Sound { voice, drone, riff, sounds };

constexpr int bufferFrames = 192000, columns = 480, perColumn = bufferFrames / columns, mostGrains = 32;
uint8_t memoryA[512 * 1024], memoryB[256 * 1024];
uint16_t reverbMemory[32768];
beads::Processor engine;
float tapes[sounds][2][longest];
int lengths[sounds], playing = -1, place = 0, held = blockSize;
float fade = 0, knob[knobs], smooth[knobs];
bool frozen = false, cloudHeard = true;
float heard = 1, left[mostFrames], right[mostFrames], waiting[blockSize][2];
// The picture: the loudest of each column of the buffer, where recording has got to, then three numbers for each grain.
float picture[columns + 1 + mostGrains * 3];
int seen = 0;

// cv_reader.h, LAW_DETUNE: the Pitch knob rests on 0, 1, 3, 4, 7, 12 and 24 semitones.
float semitonesFor (float v)
{
    const float turn = 2.0f * v - 1.0f, sign = turn < 0.0f ? -1.0f : 1.0f, at = std::min (turn * sign * 6.0f, 6.0f);
    const float steps[] = { 0, 1, 3, 4, 7, 12, 24, 24 };
    const int i = int (at);
    return stmlib::Crossfade (steps[i], steps[i + 1], stmlib::SmoothStep (std::max ((at - float (i) - 0.33333333f) * 1.5f, 0.0f))) * sign;
}

// cv_reader.h, LAW_ATTENUVERTER: the small knobs.
float smallKnob (float v)
{
    const float x = v - 0.5f;
    return (2.0f / 0.47f) * x * std::max (std::fabs (x) - 0.03f, 0.0f);
}

float aim (int k)
{
    if (k == pitch) return semitonesFor (knob[k]);
    if (k >= timeRandom && k <= pitchRandom) return smallKnob (knob[k]);
    return k >= feedback ? std::min (knob[k] * 1.005f, 1.0f) : knob[k]; // beads.cc: the last three reach the top just before the end.
 }

// The module turns its input up until it peaks near 0.9, so that is where each sound is put.
void level (int s)
{
    float peak = 1.0e-6f;
    for (auto& side : tapes[s])
        for (int i = 0; i < lengths[s]; ++i) peak = std::max (peak, std::fabs (side[i]));
    for (auto& side : tapes[s])
        for (int i = 0; i < lengths[s]; ++i) side[i] *= 0.9f / peak;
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
        const float loud = v < 2 ? 0.8f : v < 5 ? 0.55f : 0.3f, side = v % 2 ? 0.75f : 0.25f;
        double at = v * 0.13;
        for (int i = 0; i < lengths[drone]; ++i)
        {
            const float x = float (at) * points, f = x - std::floor (x);
            const int n = int (x);
            const float open = 0.32f - 0.3f * std::cos (6.2831853f * (float (i) / lengths[drone] * float (1 + v % 3) + v * 0.2f));
            const float d = dull[n] + (dull[n + 1] - dull[n]) * f, b = bright[n] + (bright[n + 1] - bright[n]) * f;
            const float y = (d + (b - d) * open) * loud;
            tapes[drone][0][i] += y * (1.0f - side);
            tapes[drone][1][i] += y * side;
            at += step;
            if (at >= 1.0) at -= 1.0;
        }
    }
    level (drone);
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
        const float part = period - float (whole), side = s % 3 ? 0.62f : 0.38f;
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
            const float out = y * std::min (1.0f, float (rate * 2 - i) / 9600.0f);
            const int at = (s * step + i) % lengths[riff];
            tapes[riff][0][at] += out * (1.0f - side);
            tapes[riff][1][at] += out * side;
        }
    }
    level (riff);
}

void block()
{
    beads::FloatFrame in[blockSize], out[blockSize];
    bool freeze[blockSize];
    for (int i = 0; i < blockSize; ++i)
    {
        in[i] = 0.0f;
        freeze[i] = frozen;
        if (playing >= 0 && lengths[playing] > 0)
        {
            fade = std::min (1.0f, fade + 1.0f / 480.0f);
            in[i].l = tapes[playing][0][place] * fade;
            in[i].r = tapes[playing][1][place] * fade;
            place = (place + 1) % lengths[playing];
        }
    }
    // The module's own smoothing of its knobs, at the same 4000 times a second.
    for (int k = 0; k < knobs; ++k) smooth[k] += 0.05f * (aim (k) - smooth[k]);

    beads::Parameters p;
    p.time = { smooth[timeBack], smooth[timeRandom], 0.0f, false };
    p.size = { smooth[size], smooth[sizeRandom], 0.0f, false };
    p.shape = { smooth[shape], smooth[shapeRandom], 0.0f, false };
    p.pitch = { smooth[pitch], smooth[pitchRandom], 0.0f, false };
    p.monophonic_mode = false;
    const beads::ModulatedParameter d { smooth[density], 0.0f };
    const beads::Processor::MixParameters mix { smooth[feedback], smooth[dryWet], smooth[reverb], false };
    engine.Process (beads::SEED_BUTTON_STATE_LOCKED, nullptr, freeze, d, p, mix, in, out, blockSize);
    for (int i = 0; i < blockSize; ++i)
    {
        heard += 0.002f * ((cloudHeard ? 1.0f : 0.0f) - heard);
        // Clipped where the module's output is.
        out[i].l = std::clamp (out[i].l, -1.0f, 0.999999f);
        out[i].r = std::clamp (out[i].r, -1.0f, 0.999999f);
        waiting[i][0] = in[i].l + (out[i].l - in[i].l) * heard;
        waiting[i][1] = in[i].r + (out[i].r - in[i].r) * heard;
    }
    held = 0;
}

float loudnessOf (const beads::DelayGrain& g)
{
    using Shape = beads::GrainEnvelope;
    const auto& e = g.envelope_;
    if (g.done()) return 0.0f;
    float v = 1.0f;
    if (e.stage_ != Shape::STAGE_SUSTAIN)
    {
        const float t = e.stage_ == Shape::STAGE_ATTACK ? e.phase_ : 1.0f - e.phase_;
        const float base = e.stage_ == Shape::STAGE_ATTACK ? t : t * t * t * t;
        v = base + (stmlib::SmoothStep (t) - base) * e.smoothness_;
    }
    return std::max (0.0f, v * std::max (0.0f, g.voice_stealing_envelope_.value_));
}

void lookInside()
{
    const auto& tape = engine.processor_digital_.stereo_delay_line_;
    static_assert (std::remove_reference_t<decltype (tape)>::MAX_DELAY == bufferFrames);
    // Recording runs down through the memory, so only what it has passed since last time has changed.
    const int now = tape.write_ptr_, passed = (seen - now + bufferFrames) % bufferFrames;
    for (int c = 0; c <= passed / perColumn + 1; ++c)
    {
        const int column = (now / perColumn + c) % columns;
        float peak = 0;
        for (int i = column * perColumn; i < (column + 1) * perColumn; i += 2)
        {
            const auto x = tape.Load (i);
            peak = std::max (peak, std::max (std::fabs (x.l), std::fabs (x.r)));
        }
        picture[column] = peak;
    }
    seen = now;
    picture[columns] = float (now) / bufferFrames;
    for (int g = 0; g < mostGrains; ++g)
    {
        const auto& grain = engine.processor_digital_.granular_player_.grain_[g];
        float* out = picture + columns + 1 + g * 3;
        out[0] = float (grain.delay_) / 1024.0f / bufferFrames;
        out[1] = loudnessOf (grain);
        out[2] = float (grain.speed_) / 1024.0f;
    }
}
}

#ifdef __wasm__
 #define OUT(name) extern "C" __attribute__ ((export_name (#name)))
#else
 #define OUT(name) extern "C"
#endif

OUT (prepare) void prepare (uint32_t seed)
{
    uint8_t* memory[] = { memoryA, memoryA + 256 * 1024, memoryB };
    stmlib::Random::Seed (seed);
    engine.Init (memory, reverbMemory);
    engine.Configure (beads::Processor::MEDIA_DIGITAL, false);
    for (int k = 0; k < knobs; ++k) smooth[k] = aim (k);
    makeDrone();
    makeRiff();
}
OUT (set) void set (int k, float v) { knob[k] = v; }
OUT (freeze) void freeze (int on) { frozen = on != 0; }
OUT (listen) void listen (int cloud) { cloudHeard = cloud != 0; }
OUT (play) void play (int s)
{
    playing = s;
    place = 0;
    fade = 0;
}
OUT (tape) float* tape (int side) { return tapes[voice][side]; }
OUT (taped) void taped (int frames)
{
    lengths[voice] = std::min (frames, longest);
    level (voice);
}
OUT (look) float* look()
{
    lookInside();
    return picture;
}
OUT (looks) int looks() { return sizeof (picture) / sizeof (float); }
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
