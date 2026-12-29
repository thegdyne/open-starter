#include "SynthVoice.h"
#include "Glide.h"
#include "OneRate.h"
#include <algorithm>
#include <cassert>
#include <cinttypes>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <new>
#include <utility>

// Emilie Gillet's engine, whole, seen by this file alone: so nothing in it can clash with another part that uses her library.
#if defined(__clang__)
 #pragma clang diagnostic push
 #pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wall"
 #pragma GCC diagnostic ignored "-Wextra"
 #pragma GCC diagnostic ignored "-Wpedantic"
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wfloat-conversion"
 #pragma GCC diagnostic ignored "-Wsign-conversion"
 #pragma GCC diagnostic ignored "-Wsign-compare"
 #pragma GCC diagnostic ignored "-Wshadow"
 #pragma GCC diagnostic ignored "-Wold-style-cast"
 #pragma GCC diagnostic ignored "-Wfloat-equal"
 #pragma GCC diagnostic ignored "-Wswitch-enum"
 #pragma GCC diagnostic ignored "-Wunused"
 #pragma GCC diagnostic ignored "-Wdeprecated-enum-float-conversion"
 #pragma GCC diagnostic ignored "-Wunused-function"
 #pragma GCC diagnostic ignored "-Wunused-parameter"
 #pragma GCC diagnostic ignored "-Wunused-local-typedefs"
#elif defined(_MSC_VER)
 #pragma warning(push, 0)
 #define __attribute__(x)
#endif
#ifndef M_PI
 #define M_PI 3.14159265358979323846
#endif
// Her own switch for building it off the module, and a way to see which preset or chord it is on.
#define TEST
#undef PAGE_SIZE
#define printf(...) static_cast<void> (0)   // it would say so when it saved to the module
#define private public
#define protected public
namespace
{
#include "grains/stmlib/utils/random.cc"
#include "grains/stmlib/dsp/units.cc"
#include "synth-voice/plaits/resources.cc"
#include "synth-voice/plaits/dsp/chords/chord_bank.cc"
#include "synth-voice/plaits/dsp/engine/additive_engine.cc"
#include "synth-voice/plaits/dsp/engine/bass_drum_engine.cc"
#include "synth-voice/plaits/dsp/engine/chord_engine.cc"
#include "synth-voice/plaits/dsp/engine/fm_engine.cc"
#include "synth-voice/plaits/dsp/engine/grain_engine.cc"
#include "synth-voice/plaits/dsp/engine/hi_hat_engine.cc"
#include "synth-voice/plaits/dsp/engine/modal_engine.cc"
#include "synth-voice/plaits/dsp/engine/noise_engine.cc"
#include "synth-voice/plaits/dsp/engine/particle_engine.cc"
#include "synth-voice/plaits/dsp/engine/snare_drum_engine.cc"
#include "synth-voice/plaits/dsp/engine/speech_engine.cc"
#include "synth-voice/plaits/dsp/engine/string_engine.cc"
#include "synth-voice/plaits/dsp/engine/swarm_engine.cc"
#include "synth-voice/plaits/dsp/engine/virtual_analog_engine.cc"
#include "synth-voice/plaits/dsp/engine/waveshaping_engine.cc"
#include "synth-voice/plaits/dsp/engine/wavetable_engine.cc"
#include "synth-voice/plaits/dsp/engine2/chiptune_engine.cc"
#include "synth-voice/plaits/dsp/engine2/phase_distortion_engine.cc"
// Two of her files use the same names for things of their own.
#define registrations stringRegistrations
#define kRegistrationTableSize stringRegistrationTableSize
#include "synth-voice/plaits/dsp/engine2/string_machine_engine.cc"
#undef kRegistrationTableSize
#undef registrations
#include "synth-voice/plaits/dsp/engine2/virtual_analog_vcf_engine.cc"
#include "synth-voice/plaits/dsp/engine2/wave_terrain_engine.cc"
#include "synth-voice/plaits/dsp/fm/algorithms.cc"
#include "synth-voice/plaits/dsp/fm/dx_units.cc"
#include "synth-voice/plaits/dsp/physical_modelling/modal_voice.cc"
#include "synth-voice/plaits/dsp/physical_modelling/resonator.cc"
#include "synth-voice/plaits/dsp/physical_modelling/string.cc"
#include "synth-voice/plaits/dsp/physical_modelling/string_voice.cc"
#include "synth-voice/plaits/dsp/speech/lpc_speech_synth.cc"
#include "synth-voice/plaits/dsp/speech/lpc_speech_synth_controller.cc"
#include "synth-voice/plaits/dsp/speech/lpc_speech_synth_phonemes.cc"
#include "synth-voice/plaits/dsp/speech/lpc_speech_synth_words.cc"
#include "synth-voice/plaits/dsp/speech/naive_speech_synth.cc"
#include "synth-voice/plaits/dsp/speech/sam_speech_synth.cc"
#include "synth-voice/plaits/dsp/voice.cc"
// Last: it uses all of plaits::fm, which has a Voice too.
#define Voice fm::Voice
#include "synth-voice/plaits/dsp/engine2/six_op_engine.cc"
#undef Voice
}
#undef printf
#undef OUT
#undef protected
#undef private
#undef TEST
#if defined(__clang__)
 #pragma clang diagnostic pop
#elif defined(__GNUC__)
 #pragma GCC diagnostic pop
#elif defined(_MSC_VER)
 #undef __attribute__
 #pragma warning(pop)
#endif

namespace rumination
{
namespace
{
constexpr std::size_t blockFrames = plaits::kBlockSize;
enum Knob : std::size_t { frequency, harmonics, timbre, morph, timbreAmount, pitchAmount, morphAmount, decay, colour, knobs };
// How fast the module follows each of its knobs (ui.cc).
constexpr std::array<float, knobs> speeds { 0.005f, 0.005f, 0.01f, 0.01f, 0.005f, 0.005f, 0.005f, 0.01f, 0.01f };
// Silent for half a second it rests, and once the last of it is through the bridge it does nothing at all.
constexpr int blocksToRest = 2000, blocksToSleep = blocksToRest + 100;
}

struct SynthVoice::Inside
{
    // She leaves some values unset, which are 0 on the module, as all its memory is when it starts. calloc gives the same.
    struct Free
    {
        void operator() (plaits::Voice* v) const noexcept { std::free (v); }
    };
    static_assert (alignof (plaits::Voice) <= alignof (std::max_align_t));
    std::unique_ptr<plaits::Voice, Free> made;
    alignas (16) std::array<char, 16384> memory {};
    std::array<float, knobs> smooth {};
    std::array<plaits::Voice::Frame, blockFrames> out {};
    OneRate bridge;
    double rate = 48000.0;
    float tuning = 0.0f, above = 0.0f, force = 1.0f, loud = 1.0f;   // above: how far the struck note is from Frequency
    std::size_t place = 0;
    std::uint32_t dice = 1;
    int low = 0, tap = 0, quiet = 0, picked = -1;
    std::size_t model = 0;
    bool down = false, slept = false;

    static std::array<float, knobs> aims (const Settings& s) noexcept
    {
        const auto keep = [] (double x, double lowest, double highest, double otherwise) { return static_cast<float> (isSane (x) ? std::clamp (x, lowest, highest) : otherwise); };
        const auto knob = [&] (double x) { return keep (x, 0.0, 1.0, 0.5); };
        const auto small = [&] (double x) { return keep (x, -1.0, 1.0, 0.0); };
        return { keep (s.frequency, 0.0, 127.0, 48.0), knob (s.harmonics), knob (s.timbre), knob (s.morph), small (s.timbreByStrike), small (s.pitchByStrike), small (s.morphByStrike),
            knob (s.decay), knob (s.colour) };
    }

    // One of her blocks: 12 samples, 4000 times a second.
    void run (const Settings& s, const Moves& m) noexcept
    {
        const auto aim = aims (s);
        for (std::size_t k = 0; k < knobs; ++k)
            smooth[k] += speeds[k] * (aim[k] - smooth[k]);
        const auto next = static_cast<std::size_t> (std::clamp (static_cast<int> (s.model), 0, static_cast<int> (models) - 1));
        if (next != model || s.drones || low > 0 || tap > 0)
            quiet = 0;
        model = next;
        place = 0;
        if (quiet >= blocksToRest)
        {
            out.fill ({ 1, 1 });
            ++quiet;
            return;
        }

        const auto added = [] (double x, double most) { return static_cast<float> (isSane (x) ? std::clamp (x, -most, most) : 0.0); };
        const auto moved = [&] (Knob k, double by) { return std::clamp (smooth[k] + added (by, 1.0), 0.0f, 1.0f); };
        plaits::Patch patch {};
        patch.note = std::clamp (smooth[frequency] + added (m.bend, 48.0), -above, 127.0f - above) + tuning;   // the lowest and highest MIDI note
        patch.harmonics = moved (harmonics, m.harmonics);
        patch.timbre = moved (timbre, m.timbre);
        patch.morph = moved (morph, m.morph);
        patch.timbre_modulation_amount = smooth[timbreAmount];
        patch.frequency_modulation_amount = smooth[pitchAmount];
        patch.morph_modulation_amount = smooth[morphAmount];
        patch.decay = smooth[decay];
        patch.lpg_colour = smooth[colour];
        patch.engine = static_cast<int> (model);
        plaits::Modulations in {};
        in.note = above;
        in.trigger_patched = ! s.drones;
        // Let go for two blocks first, so a strike on a held note counts as a new one. The shortest tap is 10 ms.
        in.trigger = ! s.drones && low == 0 && (down || tap > 0) ? 1.0f : 0.0f;
        low = std::max (0, low - 1);
        tap = std::max (0, tap - 1);

        stmlib::Random::Seed (dice);
        auto& engine = *made;
        engine.Render (patch, in, out.data(), blockFrames);
        dice = stmlib::Random::state();
        const auto silent = std::all_of (out.begin(), out.end(), [] (const auto& x) { return std::abs (x.out - 1) <= 1 && std::abs (x.aux - 1) <= 1; });
        quiet = silent ? quiet + 1 : 0;
        picked = model >= 2 && model <= 4 ? engine.six_op_engine_.patch_index_quantizer_.quantized_value() : model == 6 ? engine.string_machine_engine_.chords_.chord_index()
               : model == 7 ? engine.chiptune_engine_.chords_.chord_index() : model == 14 ? engine.chord_engine_.chords_.chord_index() : -1;
    }

    bool asleep (const Settings& s) const noexcept
    {
        return quiet >= blocksToSleep && low == 0 && tap == 0 && ! s.drones && static_cast<std::size_t> (s.model) == model;
    }

    Frame step (const Settings& s, const Moves& m) noexcept
    {
        if (place == blockFrames)
            run (s, m);
        // Her output is upside down for the module's last stage, and one step off the middle.
        const auto& x = out[place++];
        loud += 0.02f * (force - loud);
        const auto by = loud / -32768.0f;
        return { static_cast<float> (x.out - 1) * by, static_cast<float> (x.aux - 1) * by };
    }
};

SynthVoice::SynthVoice() = default;
SynthVoice::~SynthVoice() = default;
SynthVoice::SynthVoice (SynthVoice&&) noexcept = default;
SynthVoice& SynthVoice::operator= (SynthVoice&&) noexcept = default;

void SynthVoice::prepare (double rate, Random random)
{
    inside = std::make_unique<Inside>();
    auto& i = *inside;
    auto* zeros = std::calloc (1, sizeof (plaits::Voice));
    if (zeros == nullptr)
    {
        inside.reset();
        return;
    }
    i.made.reset (new (zeros) plaits::Voice);
    i.rate = std::clamp (isSane (rate) ? rate : 48000.0, 8000.0, 384000.0);
    i.bridge.prepare (i.rate);
    // Her module runs at 47872 Hz and is tuned for that. At 48000 it would be 4.6 cents sharp.
    i.tuning = static_cast<float> (-12.0 * std::log2 (48000.0 / static_cast<double> (plaits::kCorrectedSampleRate)));
    i.dice = random.bits();
    stmlib::Random::Seed (i.dice);
    stmlib::BufferAllocator allocator (i.memory.data(), i.memory.size());
    i.made->Init (&allocator);
    i.dice = stmlib::Random::state();
    i.smooth = Inside::aims (settings);
    i.out.fill ({ 1, 1 });
    i.place = blockFrames;
}

void SynthVoice::set (const Settings& s) noexcept { settings = s; }
void SynthVoice::move (const Moves& m) noexcept { moves = m; }

void SynthVoice::strike (double hz, double force) noexcept
{
    if (inside == nullptr || ! isSane (hz) || hz <= 0.0)
        return;
    auto& i = *inside;
    const auto midi = std::clamp (69.0 + 12.0 * std::log2 (hz / 440.0), 0.0, 127.0);
    i.above = static_cast<float> (midi) - Inside::aims (settings)[frequency];
    i.force = static_cast<float> (isSane (force) ? std::clamp (force, 0.0, 1.0) : 1.0);
    if (settings.drones)
        return;
    i.down = true;
    i.low = 2;
    i.tap = 42;
}

void SynthVoice::release() noexcept
{
    if (inside != nullptr)
        inside->down = false;
}

Frame SynthVoice::tick() noexcept
{
    if (inside == nullptr)
        return {};
    auto& i = *inside;
    if (i.asleep (settings))
    {
        i.slept = true;
        return {};
    }
    if (std::exchange (i.slept, false))
        i.smooth = Inside::aims (settings);   // knobs turned meanwhile are where they were left
    const auto x = i.bridge.tick ({}, [&] (Frame) { return i.step (settings, moves); });
    return { std::clamp (x.left, -1.0f, 1.0f), std::clamp (x.right, -1.0f, 1.0f) };
}

double SynthVoice::lateBy() const noexcept
{
    if (inside == nullptr)
        return 0.0;
    // Up to a block until it is seen, two let go, and the 1 ms she waits so a note is there before its strike.
    return static_cast<double> ((2 + plaits::kTriggerDelay) * blockFrames) * inside->rate / OneRate::inside + 0.5 * inside->bridge.lateBy();
}

int SynthVoice::picked() const noexcept { return inside == nullptr ? -1 : inside->picked; }
}
