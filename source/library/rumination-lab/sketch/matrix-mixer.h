#pragma once

#include "../sound/Clock.h"
#include "../sound/Filter.h"
#include "../sound/Freeze.h"
#include "../sound/Lfo.h"
#include "../sound/Lorenz.h"
#include "../sound/MatrixMixer.h"
#include "../sound/Onset.h"
#include "../sound/RiseFall.h"
#include "../sound/TapeEcho.h"

// matrix-mixer.html's sound: an echo, a filter and a freeze, with slow chaos, a pair of LFOs and an envelope to move them, on the matrix mixer. The example of using it.
namespace rumination
{
class MixerSketch
{
public:
    enum Source : std::size_t { input, echo, filter, freeze, soundCount, drift = soundCount, wave1, wave2, envelope, adjustA, adjustB, sourceCount };
    enum Target : std::size_t { output, echoIn, filterIn, freezeIn, echoTime, echoRepeats, echoSpring, cutoff, resonance, drive, size, pitch, speed, waveRate1, waveSkew1, waveRate2, waveSkew2, rise, fall, curve,
                              amountA, offsetA, amountB, offsetB, targetCount };
    using Mixer = MatrixMixer<sourceCount, targetCount, soundCount>;
    static constexpr std::size_t columns = 4;

    struct Settings
    {
        Mixer::Settings grid;
        int filterType = 0;
        bool frozen = false;
        std::array<int, 2> waveEvery { Lfo::isFree, Lfo::isFree }, waveShape { Lfo::sine, Lfo::sine };
        int envelopeFrom = input;      // what the envelope takes in: any source but itself
        std::array<int, 2> adjustFrom { wave1, wave2 };   // what each Adjust takes in: any source but the two of them
        int envelopeMode = RiseFall::follow;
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
        slopes.prepare (rate);
        loudness.prepare (rate);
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

        // The envelope goes by how loud a sound is and fires on its hits. A movement it follows from bottom to top, and it fires
        // each time that turns and rises.
        if (const auto from = envelopeFrom(); from < soundCount)
        {
            const auto& heard = mixer.last (from);
            const auto loud = static_cast<double> (std::max (std::abs (heard.left), std::abs (heard.right)));
            loudness.tick (loud);
            if (onset.tick (loud, 0.5))
                slopes.fire();
            slopes.tick (loudness.level());
        }
        else
            slopes.tick (0.5 + 0.5 * takenIn);
        return Mixer::ceiling (into[output]);
    }

    const Mixer& where() const noexcept { return mixer; }
    // One turn of an LFO, as it is set and moved just now.
    static constexpr int pictureSize = 128;
    void picture (std::size_t which, float* out) const noexcept
    {
        const auto& lfo = which == 0 ? lfos.one : lfos.two;
        for (int i = 0; i < pictureSize; ++i)
            out[i] = static_cast<float> (lfo.at (lfo.place() - (i + 0.5) / pictureSize));
    }
    double place (std::size_t which) const noexcept { return which == 0 ? lfos.one.place() : lfos.two.place(); }
    double hz (std::size_t which) const noexcept { return mixer.value (which == 0 ? waveRate1 : waveRate2); }

    // The envelope's: one time up and down as it is set, where it is in it, and what it takes in.
    void envelopePicture (float* out) const noexcept
    {
        for (int i = 0; i < pictureSize; ++i)
            out[i] = static_cast<float> (slopes.shape ((i + 0.5) / pictureSize));
    }
    double envelopePlace() const noexcept { return slopes.place(); }
    double envelopeTakes() const noexcept { return envelopeFrom() < soundCount ? loudness.level() : takenIn; }

    // What a movement sends.
    double moving (std::size_t source) const noexcept { return std::clamp (signals[source].now * signals[source].amount + signals[source].offset, -1.0, 1.0); }

private:
    std::size_t envelopeFrom() const noexcept
    {
        const auto from = static_cast<std::size_t> (std::clamp (settings.envelopeFrom, 0, static_cast<int> (sourceCount) - 1));
        return from == envelope ? static_cast<std::size_t> (input) : from;
    }
    void control() noexcept
    {
        // Where the grid has a control, or, before it has moved anything, where it is set.
        const auto where = [this] (std::size_t k) { return started ? mixer.value (k) : settings.grid.set[k]; };
        chaos.advance (tickSamples / rate, where (speed));
        lfos.one.set ({ where (waveRate1), settings.waveEvery[0], settings.waveShape[0], where (waveSkew1) });
        lfos.two.set ({ where (waveRate2), settings.waveEvery[1], settings.waveShape[1], where (waveSkew2) });
        lfos.time (clock.tick (tickSamples));
        slopes.set ({ where (rise), where (fall), where (curve), settings.envelopeMode });
        const auto turned = chaos.sources();
        signals[drift] = { static_cast<double> (turned[0]), static_cast<double> (turned[1]), Signal::Shape::circle };
        signals[wave1] = { lfos.one.at (0.0), 0.0, Signal::Shape::loop };
        signals[wave2] = { lfos.two.at (0.0), 0.0, Signal::Shape::loop };
        // An Adjust can take in the envelope and the envelope an Adjust, so here it reads what that sent last time.
        if (envelopeFrom() >= soundCount)
        {
            takenIn = moving (envelopeFrom());
            if (rises.tick (takenIn, 1.0) > 0.0)
                slopes.fire();
        }
        const auto across = settings.envelopeMode == RiseFall::follow && envelopeFrom() >= soundCount;   // -1 to 1, as what it follows
        signals[envelope] = { across ? 2.0 * slopes.level() - 1.0 : slopes.level() };
        // An Adjust is its source again, with an amount and an offset.
        const auto from = [this] (std::size_t k) { return static_cast<std::size_t> (std::clamp (settings.adjustFrom[k], 0, static_cast<int> (envelope))); };
        for (std::size_t k = 0; k < 2; ++k)
        {
            auto& out = signals[adjustA + k];
            out = from (k) < soundCount ? Signal { mixer.loudness (from (k)) } : signals[from (k)];
            out.amount = where (k == 0 ? amountA : amountB);
            out.offset = where (k == 0 ? offsetA : offsetB);
        }
        std::array<double, columns> looped {};
        for (std::size_t c = 0; c < columns; ++c)
        {
            const auto source = settings.grid.sources[c], wave = source < adjustA ? source : from (source - adjustA);
            looped[c] = (wave == wave1 ? lfos.one : lfos.two).at (Mixer::partOf (settings.grid, c));
        }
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
        { 0.04, 4, 0.4, 3, 0, 0.04, 4 }, { -24, 24, 1, 0, 0.25, -24, 24 }, { 0.05, 5, 0.4, 3, 0, 0.02, 8 },
        { 0.002, 20, 0.25, 3, 0, 0.0008, 60 }, { -1, 1, 1, 0, 0.5, -1, 1 }, { 0.002, 20, 0.25, 3, 0, 0.0008, 60 }, { -1, 1, 1, 0, 0.5, -1, 1 },
        { 0.001, 60, 0.2, 3, 0, 0.001, 60 }, { 0.001, 60, 0.2, 3, 0, 0.001, 60 }, { -1, 1, 1, 0, 0.5, -1, 1 }, { -1, 1, 1, 0, 0.5, -1, 1 }, { -1, 1, 1, 0, 0.5, -1, 1 }, { -1, 1, 1, 0, 0.5, -1, 1 }, { -1, 1, 1, 0, 0.5, -1, 1 } } };

    Settings settings;
    Mixer mixer { travels, { 0, Mixer::ownTime, Filter::latencySamples, Mixer::ownTime } };
    TapeEcho tape;
    Filter low;
    Freeze loop;
    Lorenz chaos;
    LfoPair lfos;
    Clock clock;
    RiseFall slopes;
    Loudness loudness;
    Onset onset;
    Rises rises;
    std::array<Signal, sourceCount> signals {};
    double takenIn = 0.0;
    bool started = false;
    double rate = 48000.0;
    int left = 0;
};
}
