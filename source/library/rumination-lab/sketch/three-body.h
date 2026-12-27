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
        double filter = 0.7, harp = 0.7, swell = 0.5, echo = 0.6;
        int clicks = 0;
        double x = 0.0, y = 0.0;
    };

    void prepare (double rate) { sound.prepare (rate); }
    void set (const Settings& s) noexcept
    {
        system.bodies.set (s.bodies);
        SystemsSketch::Settings to;
        to.speed = 1.0;   // the bodies have their own
        to.hits = system.bodies.push();
        to.filter = s.filter;
        to.harp = s.harp;
        to.swell = s.swell;
        to.echo = s.echo;
        to.clicks = s.clicks;
        to.x = s.x;
        to.y = s.y;
        sound.set (to);
    }
    Frame tick (Frame in) noexcept { return sound.tick (in); }
    const SystemsSketch& all() const noexcept { return sound; }
    const ThreeBody& bodies() const noexcept { return system.bodies; }

private:
    struct AsSystem final : System
    {
        ThreeBody bodies;
        void start() noexcept override {}
        void set (const Knobs&) noexcept override {}
        void step (double seconds) noexcept override { bodies.advance (seconds); }
        void push (double howHard, double x, double y) noexcept override { bodies.push (howHard, x, y); }
        double level (std::size_t which) const noexcept override { return bodies.level (which); }
        int picture (double*) const noexcept override { return 0; }
        double pace() const noexcept override { return 1.0; }
    };
    AsSystem system;
    SystemsSketch sound { system };
};
}
