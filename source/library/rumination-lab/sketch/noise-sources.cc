// The noise sources for noise-sources.html, compiled to WebAssembly by build-noise.sh. The page plays the library's own code.
#include "../sound/Chip.h"
#include "../sound/Crackle.h"
#include "../sound/Hiss.h"
#include "../sound/Hum.h"
#include "../sound/Velvet.h"
#include "../sound/Wander.h"

#define EXPORT(name) __attribute__ ((export_name (name)))

namespace
{
using namespace rumination;
constexpr int most = 4096, count = 6;

Hiss hiss[2];
Velvet velvet[2];
Crackle crackle;
Hum hum;
Chip chip;
Wander wander;

float left[most], right[most], seen[count][most];
double knobs[count][2] {}, on[count] {}, level[count] {}, tones[count] {}, turns[count] {};
bool moving[count] {};
double rate = 48000.0;

void turn()
{
    for (auto& h : hiss)
        h.set ({ knobs[0][0], knobs[0][1] });
    crackle.set ({ knobs[1][0], knobs[1][1] });
    hum.set ({ knobs[2][0] < 0.5 ? 50.0 : 60.0, knobs[2][1] });
    chip.set ({ knobs[3][0], knobs[3][1] });
    wander.set ({ knobs[4][0], knobs[4][1] });
    for (auto& v : velvet)
        v.set ({ knobs[5][0], knobs[5][1] });
}
}

EXPORT ("lefts") float* lefts() { return left; }
EXPORT ("rights") float* rights() { return right; }
EXPORT ("shown") float* shown (int k) { return seen[k]; }
EXPORT ("knob") void knob (int k, int which, double value)
{
    knobs[k][which] = value;
    turn();
}
EXPORT ("play") void play (int k, int isOn, int moves)
{
    on[k] = isOn;
    if (isOn != 0)
        moving[k] = moves != 0;   // left alone as it stops, or the noise itself is heard on the way out
}
// What a slider stands for, from the library itself.
EXPORT ("means") double means (int k, double value) { return k == 1 ? Crackle::perSecond (value) : k == 3 ? Chip::whineHz (value) : Velvet::perSecond (value); }
EXPORT ("prepare") void prepare (double newRate, unsigned seed)
{
    rate = newRate;
    turn();
    const Random random { seed };
    hiss[0].prepare (rate, random.stream ("hiss").stream ("left"));
    hiss[1].prepare (rate, random.stream ("hiss").stream ("right"));
    velvet[0].prepare (rate, random.stream ("velvet").stream ("left"));
    velvet[1].prepare (rate, random.stream ("velvet").stream ("right"));
    crackle.prepare (rate, random.stream ("crackle"));
    hum.prepare (rate, random.stream ("hum"));
    chip.prepare (rate, random.stream ("chip"));
    wander.start (random.stream ("wander"));
}
EXPORT ("render") void render (int n)
{
    const auto ease = 1.0 - std::exp (-1.0 / (0.02 * rate)), toneEase = 1.0 - std::exp (-1.0 / (0.004 * rate));
    for (int i = 0; i < n; ++i)
    {
        auto l = 0.0, r = 0.0;
        for (int k = 0; k < count; ++k)
        {
            level[k] += (on[k] - level[k]) * ease;
            if (on[k] < 0.5 && level[k] < 1.0e-4)
            {
                seen[k][i] = 0.0f;
                continue;
            }
            auto a = 0.0, b = 0.0, m = 0.0;
            switch (k)
            {
                case 0: a = hiss[0].tick(); b = hiss[1].tick(); m = hiss[0].moves(); break;
                case 1: a = b = crackle.tick(); m = crackle.moves(); break;
                case 2: a = b = hum.tick(); m = hum.moves(); break;
                case 3: a = b = chip.tick(); m = chip.moves(); break;
                case 4: wander.advance (1.0 / rate); m = wander.now(); break;
                default: a = velvet[0].tick(); b = velvet[1].tick(); m = velvet[0].moves(); break;
            }
            if (moving[k])
            {
                // A plain tone, pushed up to a fifth either way.
                tones[k] += (m - tones[k]) * toneEase;
                turns[k] += 196.0 * std::exp2 (tones[k] * 7.0 / 12.0) / rate;
                turns[k] -= std::floor (turns[k]);
                const auto s = std::sin (6.283185307179586 * turns[k]);
                a = b = 0.16 * (s + 0.25 * std::sin (12.566370614359172 * turns[k]));
                seen[k][i] = static_cast<float> (m);
            }
            else
                seen[k][i] = static_cast<float> (a);
            l += a * level[k];
            r += b * level[k];
        }
        left[i] = static_cast<float> (l);
        right[i] = static_cast<float> (r);
    }
}
