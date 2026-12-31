#pragma once

#include "../sound/Clock.h"
#include "../sound/Whalesong.h"
#include "../sound/Freeze.h"
#include "../sound/Lfo.h"
#include "../sound/Lorenz.h"
#include "../sound/MatrixMixer.h"
#include "../sound/LevelFollower.h"
#include "../sound/RiseFall.h"
#include "../sound/TapeEcho.h"

// matrix-mixer.html's sound: an echo, a filter and a freeze, with slow chaos, a pair of LFOs, an envelope and a follower to move them, on the matrix mixer. The example of using it.
namespace rumination
{
class MixerSketch
{
public:
    enum Source : std::size_t { input, echo, filter, freeze, soundCount, drift = soundCount, wave1, wave2, envelope, follower, gate, adjustA, adjustB, sourceCount };
    enum Target : std::size_t { output, echoIn, filterIn, freezeIn, echoTime, echoRepeats, echoSpring, cutoff, resonance, drive, size, pitch, speed, waveRate1, waveSkew1, waveRate2, waveSkew2, rise, fall, curve, followRise, followFall, gateAt,
                              amountA, offsetA, amountB, offsetB, targetCount };
    using Mixer = MatrixMixer<sourceCount, targetCount, soundCount>;
    static constexpr std::size_t columns = 4;

    struct Settings
    {
        Mixer::Settings grid;
        int filterType = 0;
        bool frozen = false;
        int echoEvery = Wheel::isFree;   // into Division, or free, at echoTime
        std::array<int, 2> waveEvery { Lfo::isFree, Lfo::isFree }, waveShape { Lfo::sine, Lfo::sine };
        int triggerFrom = gate;        // what triggers the envelope: any movement but itself
        int followerFrom = input;      // which sound the follower follows
        std::array<int, 2> adjustFrom { wave1, wave2 };   // what each Adjust takes in: any source but the two of them
        bool cycle = false;            // the envelope goes round by itself
    };

    void prepare (double newRate)
    {
        rate = newRate;
        entered = {};
        fading = std::exp (-1.0 / (0.15 * rate));
        mixer.prepare (rate);
        tape.prepare (rate);
        low.prepare (rate);
        push.jump();
        pushStep = glideOver (0.01, rate);
        loop.prepare (rate, 4.0, 2);
        lfos.prepare (rate);
        clock.prepare (rate);
        clock.alone (90.0);   // the test drums'. A plugin gives it the host's time
        clock.block ({}, true);
        slopes.prepare (rate);
        loudness.prepare (rate);
        for (int i = 0; i < 60000; ++i)   // swinging already: near its start it hardly moves
            chaos.advance (0.001, 1.0);
    }
    void set (const Settings& s) noexcept
    {
        settings = s;
        // In time, what the grid does to Time bends it off the beat, by as many octaves as it would have moved it.
        if (s.echoEvery != Wheel::isFree)
            settings.grid.set[echoTime] = middle;
    }
    // The middle of Time's travel, in ms: as far from either end.
    static constexpr double middle = 173.0;

    Frame tick (Frame in) noexcept
    {
        if (left-- <= 0)
        {
            left = tickSamples - 1;
            control();
        }
        mixer.arrives (input, in);
        const auto& into = mixer.mix();
        for (std::size_t k = 0; k < soundCount; ++k)
            entered[k] = std::max (entered[k] * fading, static_cast<double> (std::max (std::abs (into[k].left), std::abs (into[k].right))));
        mixer.returns (echo, tape.tick (into[echoIn]));
        const auto fed = static_cast<float> (push.tick (pushStep));
        mixer.returns (filter, low.tick ({ into[filterIn].left * fed, into[filterIn].right * fed }));
        mixer.returns (freeze, loop.tick (into[freezeIn]));

        const auto& heard = mixer.last (static_cast<std::size_t> (std::clamp (settings.followerFrom, 0, static_cast<int> (soundCount) - 1)));
        loudness.tick (static_cast<double> (std::max (std::abs (heard.left), std::abs (heard.right))));
        slopes.tick();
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

    // The envelope's: one time up and down as it is set, and where it is in it. And what goes into the follower.
    void envelopePicture (float* out) const noexcept
    {
        for (int i = 0; i < pictureSize; ++i)
            out[i] = static_cast<float> (slopes.shape ((i + 0.5) / pictureSize));
    }
    double envelopePlace() const noexcept { return slopes.place(); }
    double followerHears() const noexcept { return loudness.heard(); }

    // How loud what goes into the output, the echo, the filter and the freeze is, 0 to 1, as MatrixMixer::loudness has what comes out.
    double entering (std::size_t which) const noexcept { return std::clamp ((20.0 * std::log10 (entered[which] + 1.0e-6) + 48.0) / 42.0, 0.0, 1.0); }

    // What a movement sends.
    double moving (std::size_t source) const noexcept { return std::clamp (signals[source].now * signals[source].amount + signals[source].offset, -1.0, 1.0); }

private:
    void control() noexcept
    {
        // Where the grid has a control, or, before it has moved anything, where it is set.
        const auto where = [this] (std::size_t k) { return started ? mixer.value (k) : settings.grid.set[k]; };
        chaos.advance (tickSamples / rate, where (speed));
        lfos.one.set ({ where (waveRate1), settings.waveEvery[0], settings.waveShape[0], where (waveSkew1) });
        lfos.two.set ({ where (waveRate2), settings.waveEvery[1], settings.waveShape[1], where (waveSkew2) });
        const auto now = clock.tick (tickSamples);
        lfos.time (now);
        slopes.set ({ where (rise), where (fall), where (curve), settings.cycle });
        loudness.set ({ where (followRise), where (followFall), where (gateAt) });
        const auto turned = chaos.sources();
        signals[drift] = { static_cast<double> (turned[0]), static_cast<double> (turned[1]), Signal::Shape::circle };
        signals[wave1] = { lfos.one.at (0.0), 0.0, Signal::Shape::loop };
        signals[wave2] = { lfos.two.at (0.0), 0.0, Signal::Shape::loop };
        signals[follower] = { loudness.level() };
        signals[gate] = { loudness.gate() ? 1.0 : 0.0 };
        // What triggers the envelope is read as it was sent last time, as an Adjust can take in the envelope and trigger it too.
        if (trigger.tick (moving (static_cast<std::size_t> (std::clamp (settings.triggerFrom, static_cast<int> (drift), static_cast<int> (sourceCount) - 1)))))
            slopes.trigger();
        signals[envelope] = { slopes.level() };
        // An Adjust is its source again, with an amount and an offset.
        const auto from = [this] (std::size_t k) { return static_cast<std::size_t> (std::clamp (settings.adjustFrom[k], 0, static_cast<int> (gate))); };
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
        if (settings.echoEvery != Wheel::isFree)
        {
            t.every = settings.echoEvery;
            t.bend = static_cast<float> (std::log2 (mixer.value (echoTime) / middle));
        }
        tape.set (t);
        tape.time (now);
        // One output at a time here, by Type. Fed so that Low comes out as loud as it went in, and Drive pushes up to 12 dB more into it.
        Whalesong::Settings f;
        f.input = 0.75f;
        f.hz = at (cutoff);
        f.resonance = at (resonance);
        f.low = settings.filterType == 0 ? 1.0f : 0.0f;
        f.band = settings.filterType == 1 ? 1.0f : 0.0f;
        f.high = settings.filterType == 2 ? 1.0f : 0.0f;
        f.notch = settings.filterType == 3 ? 1.0f : 0.0f;
        push.to = std::pow (4.0, mixer.value (drive));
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
        { 0.002, 100, 0.25, 3, 0, 0.0008, 100 }, { -1, 1, 1, 0, 0.5, -1, 1 }, { 0.002, 100, 0.25, 3, 0, 0.0008, 100 }, { -1, 1, 1, 0, 0.5, -1, 1 },
        { 0.001, 60, 0.2, 3, 0, 0.001, 60 }, { 0.001, 60, 0.2, 3, 0, 0.001, 60 }, { -1, 1, 1, 0, 0.5, -1, 1 },
        { 0.001, 60, 0.2, 3, 0, 0.001, 60 }, { 0.001, 60, 0.2, 3, 0, 0.001, 60 }, { 0.05, 1, 1, 0, 0.5, 0.05, 1 },
        { -1, 1, 1, 0, 0.5, -1, 1 }, { -1, 1, 1, 0, 0.5, -1, 1 }, { -1, 1, 1, 0, 0.5, -1, 1 }, { -1, 1, 1, 0, 0.5, -1, 1 } } };

    Settings settings;
    Mixer mixer { travels, { 0, Mixer::ownTime, Whalesong::latencySamples, Mixer::ownTime } };
    TapeEcho tape;
    Whalesong low;
    Glide push { 1.0, 1.0 };
    double pushStep = 0.002;
    Freeze loop;
    Lorenz chaos;
    LfoPair lfos;
    Clock clock;
    RiseFall slopes;
    Trigger trigger;
    LevelFollower loudness;
    std::array<Signal, sourceCount> signals {};
    std::array<double, soundCount> entered {};
    double fading = 0.9998;
    bool started = false;
    double rate = 48000.0;
    int left = 0;
};
}
