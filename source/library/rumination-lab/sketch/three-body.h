#pragma once

#include "../sound/ThreeBody.h"
#include "systems-sound.h"

// three-body.html's sound: ThreeBody, with systems.html's riff, harp, swell and echo.
namespace rumination
{
class ThreeBodySketch
{
public:
    struct Settings
    {
        ThreeBody::Settings bodies;
        std::array<double, 4> does { 0.7, 0.7, 0.5, 0.6 };   // Filter, Harp, Swell, Echo
        std::array<double, 4> amount {};                      // and their attenuverters, -1 to 1: the heavy one, the middle one, the light one, a close pass
    };

    void prepare (double rate) { sound.prepare (rate); }
    void set (const Settings& s) noexcept
    {
        system.bodies.set (s.bodies);
        for (std::size_t k = 0; k < 4; ++k)
            at[k] = system.bodies.modulate (k, s.does[k], s.amount[k]);
        SystemsSketch::Settings to;
        to.speed = 1.0;   // the bodies have their own
        to.hits = 0.0;
        to.filter = at[0];
        to.harp = at[1];
        to.swell = at[2];
        to.echo = at[3];
        sound.set (to);
    }
    Frame tick (Frame in) noexcept { return sound.tick (in); }
    const SystemsSketch& all() const noexcept { return sound; }
    const ThreeBody& bodies() const noexcept { return system.bodies; }
    double moved (std::size_t k) const noexcept { return at[k]; }   // where Filter, Harp, Swell and Echo have been taken

private:
    struct AsSystem final : System
    {
        ThreeBody bodies;
        void start() noexcept override {}
        void set (const Knobs&) noexcept override {}
        void step (double seconds) noexcept override { bodies.advance (seconds); }
        void push (double, double, double) noexcept override {}
        double level (std::size_t which) const noexcept override { return bodies.level (which); }
        int picture (double*) const noexcept override { return 0; }
        double pace() const noexcept override { return 1.0; }
    };
    std::array<double, 4> at {};
    AsSystem system;
    SystemsSketch sound { system };
};
}
