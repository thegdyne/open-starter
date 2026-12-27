// What grains.html plays: the library's Grains, with three sounds to feed it. The engine in it is Emilie Gillet's (../sound/grains).
#include "../sound/Grains.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace
{
constexpr int rate = 48000, mostFrames = 4096, longest = rate * 20;
enum Knob { density, timeBack, size, pitch, shape, timeRandom, sizeRandom, shapeRandom, pitchRandom, feedback, dryWet, reverb, knobs };
enum Sound { voice, drone, riff, sounds };

using rumination::Grains;
constexpr std::size_t columns = Grains::View::columns, mostGrains = 32;
Grains cloud;
float tapes[sounds][2][longest];
int lengths[sounds], playing = -1, place = 0;
float fade = 0, knob[knobs];
bool frozen = false, cloudHeard = true;
float heard = 1, left[mostFrames], right[mostFrames];
// The picture: the loudest of each column of the buffer, where recording has got to, then three numbers for each grain.
float picture[columns + 1 + mostGrains * 3];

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

// The page's knobs all go from 0 to 1, the small ones with their middle at a half.
Grains::Settings settingsNow()
{
    const auto small = [] (float v) { return 2.0 * v - 1.0; };
    return { .density = knob[density], .time = knob[timeBack], .size = knob[size], .shape = knob[shape], .pitch = knob[pitch],
        .timeRandom = small (knob[timeRandom]), .sizeRandom = small (knob[sizeRandom]), .shapeRandom = small (knob[shapeRandom]),
        .pitchRandom = small (knob[pitchRandom]), .feedback = knob[feedback], .mix = knob[dryWet], .reverb = knob[reverb], .frozen = frozen };
}
}

#ifdef __wasm__
 #define OUT(name) extern "C" __attribute__ ((export_name (#name)))
#else
 #define OUT(name) extern "C"
#endif

OUT (prepare) void prepare (uint32_t seed)
{
    cloud.set (settingsNow());
    cloud.prepare (rate, rumination::Random (seed));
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
    const auto& view = cloud.look();
    std::copy (view.loudest.begin(), view.loudest.end(), picture);
    picture[columns] = view.head;
    auto* to = picture + columns + 1;
    for (const auto& g : view.grains)
        for (const float x : { g.at, g.loudness, g.speed })
            *to++ = x;
    return picture;
}
OUT (looks) int looks() { return sizeof (picture) / sizeof (float); }
OUT (lefts) float* lefts() { return left; }
OUT (rights) float* rights() { return right; }
OUT (render) void render (int n)
{
    cloud.set (settingsNow());
    for (int i = 0; i < n; ++i)
    {
        rumination::Frame in;
        if (playing >= 0 && lengths[playing] > 0)
        {
            fade = std::min (1.0f, fade + 1.0f / 480.0f);
            in = { tapes[playing][0][place] * fade, tapes[playing][1][place] * fade };
            place = (place + 1) % lengths[playing];
        }
        const auto out = cloud.tick (in);
        heard += 0.002f * ((cloudHeard ? 1.0f : 0.0f) - heard);
        left[i] = in.left + (out.left - in.left) * heard;
        right[i] = in.right + (out.right - in.right) * heard;
    }
}
