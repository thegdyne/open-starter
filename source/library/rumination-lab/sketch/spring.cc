// The spring tank (SpringTank.h) for spring.html, compiled to WebAssembly by build-spring.sh. The page gives it a sound, and what the
// real spring does with that sound, and it gives back whichever was asked for.
#include "../sound/Limiter.h"
#include "../sound/SpringTank.h"

#define EXPORT(name) __attribute__ ((export_name (name)))

namespace
{
using namespace rumination;
constexpr int most = 4096;
SpringTank tank;
Limiter limiter;
SpringTank::Settings settings;
float dry[most], real[most], realLeak[most], out[most];
// How much of the real one, of ours and of the dry sound, and the leak. Eased, so a switch never clicks.
Glide level[4];
double step = 0.001;
}

EXPORT ("dry") float* dryRoom() { return dry; }
EXPORT ("real") float* realRoom() { return real; }
EXPORT ("realLeak") float* realLeakRoom() { return realLeak; }
EXPORT ("out") float* outRoom() { return out; }
EXPORT ("clear") void clear() { tank.clear(); }
EXPORT ("prepare") void prepare (double rate)
{
    tank.prepare (rate, Random { 7 });
    limiter.prepare (rate);
    step = glideOver (0.008, rate);
}
EXPORT ("kick") void kick (double force) { tank.kick (static_cast<float> (force)); }
// which: 0 no spring, 1 the real one, 2 ours. wet, drive and feedback: 0 to 1. leak: 0 or 1.
EXPORT ("hear") void hear (int which, double wet, double leak, double drive, double feedback)
{
    level[0].to = which == 1 ? wet : 0.0;
    level[1].to = which == 2 ? wet : 0.0;
    level[2].to = which == 0 ? 1.0 : 1.0 - wet;
    level[3].to = leak;
    settings.leak = static_cast<float> (leak);
    settings.drive = static_cast<float> (drive);
    settings.feedback = static_cast<float> (feedback);
    tank.set (settings);
}
EXPORT ("render") void render (int n)
{
    for (int i = 0; i < n; ++i)
    {
        for (auto& l : level)
            l.tick (step);
        const auto ours = static_cast<double> (tank.tick ({ dry[i], dry[i] }).left);
        const auto v = static_cast<float> (level[0].now * (real[i] + level[3].now * realLeak[i]) + level[1].now * ours + level[2].now * dry[i]);
        out[i] = limiter.tick ({ v, v }).left;
    }
}
