// The sound of pt2399.html: today's delays and the chip model with a steady clock and a loose one, all fed the same.
// build-pt2399.sh compiles it.

#include "../sound/DelayNoMore3.h"
#include "pt2399.h"

#define EXPORT(name) extern "C" __attribute__ ((export_name (name)))

using namespace rumination;

namespace
{
constexpr int longest = 2048;
enum Which { today, first, loose, engines };
enum Sound { clean, pushed, ring };
using Three = std::array<double, 3>;

float left[longest], right[longest];
double rate = 48000.0, ease = 1.0, slow = 1.0, played = 0.0;
int sound = clean;
Three seconds, heard {};
double levels[engines] {}, wanted[engines] { 1.0, 0.0, 0.0 };
DelayNoMore3 delays;
Pt2399Ring steady, moving;
Pt2399Loose none, some;
int ticks = 0;

// Two bars of a plucked line, then quiet to hear it die away. Round again every 16 seconds.
double riff (double t)
{
    static constexpr int notes[] { 45, 57, 52, 60, 64, 57, 55, 52, 41, 53, 48, 57, 60, 53, 52, 48 };
    t = std::fmod (t, 16.0);
    auto sum = 0.0;
    const auto now = static_cast<int> (t / 0.25);
    for (int k = std::max (0, now - 2); k <= now && k < 32; ++k)
    {
        const auto s = t - k * 0.25, w = 2.0 * std::numbers::pi * 440.0 * std::exp2 ((notes[k % 16] - 69) / 12.0) * s;
        if (s < 0.6)
            sum += 0.3 * std::exp (-7.0 * s) * std::min (1.0, s * 400.0) * (std::sin (w) + 0.5 * std::sin (2.0 * w) * std::exp (-9.0 * s) + 0.3 * std::sin (3.0 * w) * std::exp (-14.0 * s));
    }
    return sum;
}

float ceiling (double v)
{
    const auto size = std::abs (v);
    return static_cast<float> (size < 0.7 ? v : std::copysign (0.7 + 0.28 * std::tanh ((size - 0.7) / 0.28), v));
}
}

EXPORT ("lefts") float* lefts() { return left; }
EXPORT ("rights") float* rights() { return right; }
EXPORT ("hear") void hear (int which)
{
    for (int k = 0; k < engines; ++k)
        wanted[k] = k == which ? 1.0 : 0.0;
}
EXPORT ("loosen") void loosen (double drift, double speed, double hiss, double faults) { some.set ({ drift, speed, hiss, faults }); }
EXPORT ("prepare") void prepare (double newRate, unsigned seed, int which)
{
    rate = newRate;
    sound = which;
    ease = glideOver (0.01, rate);
    slow = 1.0 / (0.12 * rate);
    played = 0.0;
    ticks = 0;
    seconds = which == clean ? Three { 0.4, 0.3, 0.3 } : which == pushed ? Three { 1.5, 0.3, 0.3 } : Three { 0.24, 0.36, 0.54 };
    const Random random { seed };
    steady.prepare (rate);
    moving.prepare (rate);
    // The same seed for both, so they differ only by what the knobs do.
    none.set ({ 0.0, 0.7, -69.2, 0.0 });   // the first model
    none.prepare (rate, random);
    some.prepare (rate, random);
    DelayNoMore3::Settings s;
    for (std::size_t k = 0; k < 3; ++k)
        s.ms[k] = 1000.0 * seconds[k];
    delays.set (s);
    delays.prepare (rate);
    for (int k = 0; k < engines; ++k)
        levels[k] = wanted[k];
}
EXPORT ("render") void render (int n)
{
    // In the ring they aren't equally loud by themselves.
    const double loudness[engines] { sound == ring ? 0.91 : 1.0, sound == ring ? 0.65 : 1.0, sound == ring ? 0.65 : 1.0 };
    for (int i = 0; i < n; ++i, played += 1.0 / rate)
    {
        const auto alone = sound != ring;
        const auto pluck = alone ? riff (played) : 0.0;
        const Three in { pluck, 0.0, 0.0 }, feedback { alone ? 0.6 : 0.0, 0.0, 0.0 };
        auto pass = Three {}, to = seconds;
        if (! alone)
        {
            const auto links = played < 12.0 ? 1.0 : 0.42;
            for (std::size_t k = 0; k < 3; ++k)
            {
                pass[k] = DelayNoMore3::wiredPass[k] * links;
                to[k] = 0.24 * (k == 0 ? 1.0 : k == 1 ? 1.5 : 2.25) * std::exp2 (played < 8.0 ? 0.0 : 1.9 * (1.0 - std::cos ((played - 8.0) * (0.31 + 0.12 * static_cast<double> (k)))));
                seconds[k] += (to[k] - seconds[k]) * slow;
            }
        }
        if (ticks == 0)
        {
            DelayNoMore3::Settings s;
            for (std::size_t k = 0; k < 3; ++k)
                s.ms[k] = 1000.0 * to[k];
            s.feedback = feedback;
            s.pass = pass;
            delays.set (s);
        }
        ticks = (ticks + 1) % tickSamples;

        none.tick();
        some.tick();
        const Three outs[engines] {
            delays.tick (in),
            steady.tick (in, seconds, feedback, pass, none.pace, none.hiss, [] (std::size_t k) { return none.comparator (k); }),
            moving.tick (in, seconds, feedback, pass, some.pace, some.hiss, [] (std::size_t k) { return some.comparator (k); })
        };
        auto l = 0.0, r = 0.0;
        for (int k = 0; k < engines; ++k)
        {
            levels[k] += (wanted[k] - levels[k]) * ease;
            const auto& o = outs[k];
            const auto a = alone ? 0.5 * pluck + o[0] : 0.6 * (o[0] + 0.6 * o[1]), b = alone ? a : 0.6 * (o[2] + 0.6 * o[1]);
            l += levels[k] * static_cast<double> (ceiling (a * loudness[k]));
            r += levels[k] * static_cast<double> (ceiling (b * loudness[k]));
        }
        left[i] = static_cast<float> (l);
        right[i] = static_cast<float> (r);
    }
}
