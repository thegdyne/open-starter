#pragma once

#include "Frame.h"
#include "Random.h"
#include <array>
#include <cstddef>
#include <memory>

// A synth voice: 24 ways of making a sound, one at a time, all played from the same few settings. An instrument offers the ones it wants.
//
//   voice.prepare (rate, random.stream ("voice"));
//   voice.set ({ .model = SynthVoice::Model::folder, .harmonics = 0.3 });
//   voice.strike (hz, force);              // Melody's events, or keys
//   voice.release();                       // only the three FM banks hear it: the rest last as long as Decay says
//   voice.move ({ .bend = semitones });    // movement, added to the settings, as often as you like
//   out = voice.tick();                    // left is the sound itself, right another side of the same one (about[...].other)
//
// The two aren't a stereo pair: for one sound in the middle, use left on both sides.
//
// The engine is Emilie Gillet's own code (MIT licence, synth-voice/README.md), with nothing in its sound changed. Settings are
// where the knobs of her module point, 0 fully left to 1 fully right, and are smoothed as it smooths them. Her module's name isn't
// used for things made from it. sketch/check-voice.sh plays both and compares them.
//
//   Sockets: notes in, movement in, sound out. No clock
//
// It runs at 48 kHz inside, whatever the rate outside (OneRate.h), and a strike is heard lateBy() samples on.
// prepare asks for about 150 KB. Nothing after that does. Silent, it rests, and takes next to nothing until it is struck.
namespace rumination
{
class SynthVoice
{
public:
    // In the module's order, a bank of eight to a line. Settings are saved by these numbers: add none in between.
    enum class Model {
        filtered, bentPhase, fmBass, fmKeys, fmPads, terrain, stringMachine, chip,
        twoWaves, folder, fm, formants, harmonics, wavetable, chords, speech,
        swarm, noise, dust, pluckedString, struckBars, bassDrum, snareDrum, hiHat
    };
    static constexpr std::size_t models = 24;

    // For a panel: a name, what the three dials do in it, and what comes out on the right.
    struct About
    {
        const char *name, *harmonics, *timbre, *morph, *other;
    };
    static constexpr std::array<About, models> about { {
        { "Filtered", "resonance", "cutoff", "wave and sub", "the high-pass side" },
        { "Bent phase", "bend frequency", "bend amount", "lopsided", "a second kind of bend" },
        { "FM 1: bass, synth", "preset", "brightness", "envelope length", "the same" },
        { "FM 2: keys, bells", "preset", "brightness", "envelope length", "the same" },
        { "FM 3: organ, pads", "preset", "brightness", "envelope length", "the same" },
        { "Terrain", "which terrain", "size of the path", "where the path is", "the terrain, bent another way" },
        { "String machine", "chord", "filter and chorus", "waveform", "the other half of the ensemble" },
        { "Chip", "chord", "arpeggio, or inversion", "pulse shape", "the bass note" },
        { "Two waves", "detune", "square, to sync", "triangle to saw", "two synced waves" },
        { "Folder", "starting wave", "fold amount", "lopsided", "another fold" },
        { "FM, two sines", "ratio", "FM amount", "feedback", "an octave below" },
        { "Formants", "gap between the two", "formant frequency", "formant width", "a filtered wave" },
        { "Harmonics", "number of bumps", "which harmonic", "width of bump", "organ drawbars" },
        { "Wavetable", "bank", "row", "column", "the same, low quality" },
        { "Chords", "chord", "inversion", "waveform", "the root note" },
        { "Speech", "kind, then words", "size of speaker", "sound or word", "the vocal cords alone" },
        { "Swarm", "pitch spread", "how many grains", "grain length", "the same in sines" },
        { "Noise", "low, band, high pass", "grain of the noise", "resonance", "two band-passes" },
        { "Dust", "frequency spread", "how much dust", "rings or smears", "the dust alone" },
        { "Plucked string", "out of tune overtones", "brightness", "how long it rings", "the pluck alone" },
        { "Struck bars", "material", "brightness", "how long it rings", "the strike alone" },
        { "Bass drum", "attack and drive", "brightness", "length", "another bass drum" },
        { "Snare drum", "tone to noise", "which tone", "length", "another snare" },
        { "Hi-hat", "metal to noise", "high-pass", "length", "another hat" },
    } };

    struct Settings
    {
        Model model = Model::twoWaves;
        double frequency = 48.0;   // a MIDI note: what it plays until it is struck. Turned later, the note goes with it
        double harmonics = 0.5, timbre = 0.5, morph = 0.5;   // 0 to 1
        double decay = 0.5;        // 0 to 1: how long a strike lasts
        double colour = 0.0;       // 0 to 1: a strike fades darker as it goes, or stays bright
        // -1 to 1: how far a strike moves each, up or down, before it falls back at the speed of Decay. 0 is none.
        // Chip has only the first, and it is how the note fades: at 0 it holds until the next.
        double timbreByStrike = 0.0, pitchByStrike = 0.0, morphByStrike = 0.0;
        bool drones = false;       // it plays without stopping, and a strike only moves it to a note
    };
    // Added to the settings. bend is in semitones, up to 48 either way.
    struct Moves
    {
        double bend = 0.0, harmonics = 0.0, timbre = 0.0, morph = 0.0;
    };

    SynthVoice();
    ~SynthVoice();
    SynthVoice (SynthVoice&&) noexcept;
    SynthVoice& operator= (SynthVoice&&) noexcept;

    void prepare (double rate, Random random = Random {});
    void set (const Settings&) noexcept;
    void move (const Moves&) noexcept;
    // A note, 0 to 1 hard: how loud it is. 1 is the module.
    void strike (double hz, double force = 1.0) noexcept;
    void release() noexcept;
    Frame tick() noexcept;

    // How long after strike() the note begins, in samples at the rate given to prepare.
    double lateBy() const noexcept;
    // For showing it: which of the 32 presets an FM bank is on, or which of the 11 chords. -1 in a model with neither.
    int picked() const noexcept;

private:
    struct Inside;
    std::unique_ptr<Inside> inside;
    Settings settings;
    Moves moves;
};
}
