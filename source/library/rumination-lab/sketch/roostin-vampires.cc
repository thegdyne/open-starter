// The playable reverb (Wash.h) for roostin-vampires.html, compiled to WebAssembly by build-roostin-vampires.sh, and three things to feed it.
#include "../sound/Limiter.h"
#include "../sound/Wash.h"

#define EXPORT(name) __attribute__ ((export_name (name)))

namespace
{
using namespace rumination;
constexpr int most = 4096, voiceMost = 192000 * 12;

Wash wash;
Wash::Settings settings;
Limiter limiter;
float left[most], right[most], voice[voiceMost];
int voiceLength = 0, voiceAt = 0, feeding = -1;
double rate = 48000.0, seconds = 0.0, level[3] {}, turns[12] {}, pluck = 0.0, bite = 0.0, one = 0.0, two = 0.0, hz = 110.0;
int stepNow = -1;

double saw (double& turn, double at)
{
    turn += at / rate;
    turn -= std::floor (turn);
    return 2.0 * turn - 1.0;
}

// Four low notes, each two slightly apart, breathing slowly.
Frame drone()
{
    static constexpr double notes[4] { 73.42, 110.0, 146.83, 174.61 };
    Frame out;
    for (int n = 0; n < 4; ++n)
        for (int side = 0; side < 2; ++side)
        {
            auto& turn = turns[n * 2 + side];
            turn += notes[n] * (side == 0 ? 0.9985 : 1.0015) / rate;
            turn -= std::floor (turn);
            const auto a = 6.283185307179586 * turn;
            const auto breath = 0.6 + 0.4 * std::sin (6.283185307179586 * seconds * (0.05 + 0.017 * n) + n);
            const auto v = static_cast<float> (0.075 * breath * (std::sin (a) + 0.35 * std::sin (2.0 * a) + 0.2 * std::sin (3.0 * a) + 0.08 * std::sin (5.0 * a)));
            (side == 0 ? out.left : out.right) += v;
            (side == 0 ? out.right : out.left) += 0.5f * v;
        }
    return out;
}

// Two bars of plucks, then a bar with nothing, so the tail is heard by itself.
double riff()
{
    static constexpr int line[32] { 0, -1, -1, 12, -1, 10, -1, -1, 7, -1, -1, 10, -1, -1, 3, -1, 0, -1, -1, 12, -1, 15, -1, -1, 10, -1, 7, -1, 5, -1, -1, -1 };
    const auto step = static_cast<int> (seconds * 7.4) % 48;
    if (step != stepNow)
    {
        stepNow = step;
        if (step < 32 && line[step] >= 0)
        {
            hz = 110.0 * std::exp2 (line[step] / 12.0);
            pluck = bite = 1.0;
        }
    }
    pluck *= std::exp (-1.0 / (0.16 * rate));
    bite *= std::exp (-1.0 / (0.05 * rate));
    const auto in = saw (turns[8], hz) + 0.6 * saw (turns[9], hz * 1.004);
    const auto open = filterAt (250.0 + 4200.0 * bite, rate);
    one += (in - one) * open;
    two += (one - two) * open;
    return 0.36 * two * pluck;
}
}

EXPORT ("lefts") float* lefts() { return left; }
EXPORT ("rights") float* rights() { return right; }
EXPORT ("voiceRoom") float* voiceRoom() { return voice; }
EXPORT ("voiceIs") void voiceIs (int n) { voiceLength = std::min (n, voiceMost); }
EXPORT ("feed") void feed (int which)
{
    feeding = which;
    if (which == 0)
        voiceAt = 0;
    if (which == 2)
    {
        seconds = 0.0;
        stepNow = -1;
    }
}
EXPORT ("clear") void clear() { wash.clear(); }
EXPORT ("knob") void knob (int which, double value)
{
    double* const all[] { &settings.size, &settings.dense, &settings.regen, &settings.tone, &settings.index, &settings.speed, &settings.mix };
    if (which < 7)
        *all[which] = value;
    else if (which == 7)
        settings.style = static_cast<int> (value);
    else if (which == 8)
        settings.change = static_cast<int> (value);
    else
        settings.hold = value > 0.5;
    wash.set (settings);
}
EXPORT ("msOf") double msOf (double size) { return 1000.0 * Wash::secondsOf (size); }
EXPORT ("feedbackOf") double feedbackOf (double regen) { return Wash::feedbackOf (regen); }
EXPORT ("wobblesOf") double wobblesOf (double speed) { return Wash::wobblesOf (speed); }
EXPORT ("prepare") void prepare (double newRate, unsigned seed)
{
    rate = newRate;
    wash.set (settings);
    wash.prepare (rate, Random { seed });
    limiter.prepare (rate);
}
EXPORT ("render") void render (int n)
{
    const auto ease = 1.0 - std::exp (-1.0 / (0.01 * rate));
    for (int i = 0; i < n; ++i)
    {
        seconds += 1.0 / rate;
        Frame in;
        for (int k = 0; k < 3; ++k)
        {
            level[k] += ((feeding == k ? 1.0 : 0.0) - level[k]) * ease;
            if (level[k] < 1.0e-5)
                continue;
            Frame one;
            if (k == 0 && voiceLength > 0)
            {
                one.left = one.right = voiceAt < voiceLength ? voice[voiceAt] : 0.0f;
                if (++voiceAt > voiceLength + static_cast<int> (4.0 * rate))
                    voiceAt = 0;
            }
            else if (k == 1)
                one = drone();
            else if (k == 2)
                one.left = one.right = static_cast<float> (riff());
            in.left += one.left * static_cast<float> (level[k]);
            in.right += one.right * static_cast<float> (level[k]);
        }
        const auto out = limiter.tick (wash.tick (in));
        left[i] = out.left;
        right[i] = out.right;
    }
}
// How loud the tail is, from 0, for the bats' eyes.
EXPORT ("tail") double tail() { return wash.level(); }
