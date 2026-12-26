#pragma once

#include "../sound/Clock.h"
#include "../sound/Envelope.h"
#include "../sound/Filter.h"
#include "../sound/Freeze.h"
#include "../sound/Lfo.h"
#include "../sound/Lorenz.h"
#include "../sound/MatrixMixer.h"
#include "../sound/Onset.h"
#include "../sound/TapeEcho.h"

// matrix-mixer.html's sound: an echo, a filter and a freeze, with slow chaos, a pair of LFOs and an envelope to move them, on the matrix mixer. The example of using it.
namespace rumination
{
class MixerSketch
{
public:
    enum Source : std::size_t { input, echo, filter, freeze, soundCount, drift = soundCount, wave1, wave2, envelope, sourceCount };
    enum Target : std::size_t { output, echoIn, filterIn, freezeIn, echoTime, echoRepeats, echoSpring, cutoff, resonance, drive, size, pitch, speed, driftAmount, driftOffset,
                              waveRate1, waveSkew1, waveAmount1, waveOffset1,
                              waveRate2, waveSkew2, waveAmount2, waveOffset2, rise, fall, envelopeAmount, envelopeOffset, targetCount };
    using Mixer = MatrixMixer<sourceCount, targetCount, soundCount>;
    static constexpr std::size_t columns = 4;

    struct Settings
    {
        Mixer::Settings grid;
        int filterType = 0;
        bool frozen = false;
        std::array<int, 2> waveEvery { Lfo::isFree, Lfo::isFree }, waveShape { Lfo::sine, Lfo::sine };
        int envelopeFrom = input;      // which sound it listens to
        bool envelopeHits = false;     // fired by its hits, or following how loud it is
    };

    void prepare (double newRate)
    {
        rate = newRate;
        mixer.prepare (rate);
        tape.prepare (rate);
        low.prepare (rate);
        loop.prepare (rate, 4.0, 2);
        lfos.prepare (rate);
        clock.prepare (rate);
        clock.alone (90.0);   // the test drums'. A plugin gives it the host's time
        clock.block ({}, true);
        fired.prepare (rate);
        followed.prepare (rate);
        onset.prepare (rate);
        for (int i = 0; i < 60000; ++i)   // swinging already: near its start it hardly moves
            chaos.advance (0.001, 1.0);
    }
    void set (const Settings& s) noexcept { settings = s; }

    Frame tick (Frame in) noexcept
    {
        if (left-- <= 0)
        {
            left = tickSamples - 1;
            control();
        }
        mixer.arrives (input, in);
        const auto& into = mixer.mix();
        mixer.returns (echo, tape.tick (into[echoIn]));
        mixer.returns (filter, low.tick (into[filterIn]));
        mixer.returns (freeze, loop.tick (into[freezeIn]));

        const auto& heard = mixer.last (static_cast<std::size_t> (settings.envelopeFrom));
        const auto loud = static_cast<double> (std::max (std::abs (heard.left), std::abs (heard.right)));
        if (onset.tick (loud, 0.5))
            fired.fire();
        fired.tick();
        followed.tick (loud);
        return Mixer::ceiling (into[output]);
    }

    const Mixer& where() const noexcept { return mixer; }
    // What a movement sends, after its amount and offset.
    double moving (std::size_t source) const noexcept { return std::clamp (signals[source].now * signals[source].amount + signals[source].offset, -1.0, 1.0); }

private:
    void control() noexcept
    {
        // Where the grid has a control, or, before it has moved anything, where it is set.
        const auto where = [this] (std::size_t k) { return started ? mixer.value (k) : settings.grid.set[k]; };
        chaos.advance (tickSamples / rate, where (speed));
        lfos.one.set ({ where (waveRate1), settings.waveEvery[0], settings.waveShape[0], where (waveSkew1) });
        lfos.two.set ({ where (waveRate2), settings.waveEvery[1], settings.waveShape[1], where (waveSkew2) });
        lfos.time (clock.tick (tickSamples));
        fired.set (where (rise), where (fall));
        followed.set (where (rise), where (fall));
        const auto turned = chaos.sources();
        signals[drift] = { static_cast<double> (turned[0]), static_cast<double> (turned[1]), Signal::Shape::circle, where (driftAmount), where (driftOffset) };
        signals[wave1] = { lfos.one.at (0.0), 0.0, Signal::Shape::loop, where (waveAmount1), where (waveOffset1) };
        signals[wave2] = { lfos.two.at (0.0), 0.0, Signal::Shape::loop, where (waveAmount2), where (waveOffset2) };
        signals[envelope] = { settings.envelopeHits ? fired.level() : followed.level(), 0.0, Signal::Shape::plain, where (envelopeAmount), where (envelopeOffset) };
        std::array<double, columns> looped {};
        for (std::size_t c = 0; c < columns; ++c)
            looped[c] = (settings.grid.sources[c] == wave1 ? lfos.one : lfos.two).at (Mixer::partOf (settings.grid, c));
        mixer.control (settings.grid, signals, looped);
        started = true;

        const auto at = [this] (std::size_t k) { return static_cast<float> (mixer.value (k)); };
        TapeEcho::Settings t;
        t.seconds = at (echoTime) / 1000.0f;
        t.feedback = at (echoRepeats);
        t.spring = at (echoSpring);
        tape.set (t);
        Filter::Settings f;
        f.type = settings.filterType;
        f.hz = at (cutoff);
        f.resonance = at (resonance);
        f.drive = at (drive);
        low.set (f);
        Freeze::Settings z;
        z.on = settings.frozen;
        z.length = mixer.value (size);
        z.semitones = mixer.value (pitch);
        z.fromNewest = true;
        loop.set (z, {});
    }

    // min, max, the dial's curve, octaves, share, low and high: in Target's order, as the page's controls.
    static constexpr std::array<Travel, targetCount> travels { {
        { 0, 1, 1, 0, 1, 0, 1 }, { 0, 1, 1, 0, 1, 0, 1 }, { 0, 1, 1, 0, 1, 0, 1 }, { 0, 1, 1, 0, 1, 0, 1 },
        { 10, 3000, 0.4, 2, 0, 10, 3000 }, { 0, 1.1, 1, 0, 0.5, 0, 1.1 }, { 0, 1, 1, 0, 0.7, 0, 1 },
        { 20, 20000, 0.3, 3, 0, 20, 20000 }, { 0, 1, 1, 0, 0.6, 0, 1 }, { 0, 1, 1, 0, 0.7, 0, 1 },
        { 0.04, 4, 0.4, 3, 0, 0.04, 4 }, { -24, 24, 1, 0, 0.25, -24, 24 }, { 0.05, 5, 0.4, 3, 0, 0.02, 8 }, { -1, 1, 1, 0, 0.5, -1, 1 }, { -1, 1, 1, 0, 0.5, -1, 1 },
        { 0.002, 20, 0.25, 3, 0, 0.0008, 60 }, { -1, 1, 1, 0, 0.5, -1, 1 }, { -1, 1, 1, 0, 0.5, -1, 1 }, { -1, 1, 1, 0, 0.5, -1, 1 },
        { 0.002, 20, 0.25, 3, 0, 0.0008, 60 }, { -1, 1, 1, 0, 0.5, -1, 1 }, { -1, 1, 1, 0, 0.5, -1, 1 }, { -1, 1, 1, 0, 0.5, -1, 1 },
        { 0.001, 2, 0.3, 3, 0, 0.001, 2 }, { 0.02, 5, 0.4, 3, 0, 0.02, 5 }, { -1, 1, 1, 0, 0.5, -1, 1 }, { -1, 1, 1, 0, 0.5, -1, 1 } } };

    Settings settings;
    Mixer mixer { travels, { 0, Mixer::ownTime, Filter::latencySamples, Mixer::ownTime } };
    TapeEcho tape;
    Filter low;
    Freeze loop;
    Lorenz chaos;
    LfoPair lfos;
    Clock clock;
    Envelope fired;
    EnvelopeFollower followed;
    Onset onset;
    std::array<Signal, sourceCount> signals {};
    bool started = false;
    double rate = 48000.0;
    int left = 0;
};
}
