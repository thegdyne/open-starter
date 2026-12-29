// The complex oscillator (ComplexOscillator.h) for complex.html, compiled to WebAssembly by build-complex.sh.
#include "../sound/ComplexOscillator.h"

#define EXPORT(name) __attribute__ ((export_name (name)))

namespace
{
using namespace rumination;
constexpr int most = 4096;
ComplexOscillator voice;
ComplexOscillator::Settings settings;
float out[most];
double knobs[6] { 111.2, 177.7, 0.0, 0.0, 0.0, 0.0 };   // hz A, hz B, morph, fold, mod, damp
bool swung[4] {};
double lfo = 0.0, lfoHz = 0.2, rate = 48000.0, ease = 0.002;
Glide open;

// Where a knob is with the LFO on it: up from where it stands, half its travel.
double at (int k)
{
    const auto v = knobs[2 + k];
    return swung[k] ? std::min (1.0, v + 0.5 * (0.5 - 0.5 * std::cos (6.283185307179586 * lfo))) : v;
}
}

EXPORT ("out") float* outRoom() { return out; }
EXPORT ("prepare") void prepare (double r)
{
    rate = r;
    ease = glideOver (0.006, r);
    voice.prepare (r);
}
EXPORT ("knob") void knob (int which, double value) { knobs[which] = value; }
EXPORT ("way") void way (int which) { settings.way = static_cast<ComplexOscillator::Way> (which); }
EXPORT ("master") void master (int which) { settings.master = static_cast<ComplexOscillator::Master> (which); }
EXPORT ("swing") void swing (int which, int on) { swung[which] = on != 0; }
EXPORT ("lfoHz") void setLfo (double hz) { lfoHz = hz; }
EXPORT ("at") double where (int which) { return at (which); }
EXPORT ("restart") void restart() { voice.restart(); }
EXPORT ("open") void setOpen (int on)
{
    if (on != 0 && open.now < 0.001)
        voice.restart();
    open.to = on != 0 ? 1.0 : 0.0;
}
EXPORT ("render") void render (int n)
{
    for (int i = 0; i < n; ++i)
    {
        if (i % tickSamples == 0)
        {
            settings.hzA = static_cast<float> (knobs[0]);
            settings.hzB = static_cast<float> (knobs[1]);
            settings.morph = static_cast<float> (at (0));
            settings.fold = static_cast<float> (at (1));
            settings.mod = static_cast<float> (at (2));
            settings.damp = static_cast<float> (at (3));
            voice.set (settings);
        }
        lfo += lfoHz / rate;
        lfo -= std::floor (lfo);
        out[i] = 0.7f * voice.tick() * static_cast<float> (open.tick (ease));
    }
}
