// An original voice engine, unchanged, for voice.html: a page to play next to the module, before the library gets a part of its own.
// The engine is Emilie Gillet's (MIT licence, https://github.com/pichenettes/eurorack, folder plaits). build-voice.sh fetches it.
// Only this file is ours: it turns knobs and cables into the engine's settings as ui.cc and pot_controller.h do on the module.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <type_traits>

// Lets this file read which chord or preset the engine has picked, to show it. It changes nothing in her code.
#define private public
#include "plaits/dsp/voice.h"
#undef private
#include "stmlib/utils/random.h"

namespace
{
constexpr int rate = 48000, blockSize = int (plaits::kBlockSize), mostFrames = 4096;
enum Knob { frequency, harmonics, timbre, morph, timbreAmount, pitchAmount, morphAmount, decay, colour, knobs };
// How fast the module follows each knob (ui.cc). Decay and Colour are set through Morph and Timbre there.
constexpr float speed[knobs] = { 0.005f, 0.005f, 0.01f, 0.01f, 0.005f, 0.005f, 0.005f, 0.01f, 0.01f };
// The module runs at 47872 Hz and is tuned for that. At 48000 it would be 4.6 cents sharp, so the note goes down by as much.
const float tuning = -12.0f * std::log2 (float (rate) / plaits::kCorrectedSampleRate);

plaits::Voice voice;
char memory[16384];
int engine = 8, held = blockSize, repeatEvery = 0, untilRepeat = 0, low = 0, repeatGate = 0;
float knob[knobs], smooth[knobs], note = 0, left[mostFrames], right[mostFrames], report[3];
bool cable = true, down = false;
plaits::Voice::Frame waiting[blockSize];

// Lets go for two blocks first, so that a strike always counts as a new one.
void strike()
{
    low = 2;
    report[0] += 1.0f;
}

// ui.cc, Poll, and plaits.cc, FillBuffer.
void block()
{
    if (repeatEvery > 0 && (untilRepeat -= blockSize) <= 0)
    {
        untilRepeat += repeatEvery;
        repeatGate = repeatEvery / 2;
        strike();
    }
    for (int k = 0; k < knobs; ++k) smooth[k] += speed[k] * (knob[k] - smooth[k]);
    plaits::Patch patch {};
    // Its range as it leaves the factory: 4 octaves either side of C4.
    patch.note = 60.0f + (smooth[frequency] * 2.0f - 1.0f) * 48.0f + tuning;
    patch.harmonics = smooth[harmonics];
    patch.timbre = smooth[timbre];
    patch.morph = smooth[morph];
    patch.timbre_modulation_amount = smooth[timbreAmount] * 2.0f - 1.0f;
    patch.frequency_modulation_amount = smooth[pitchAmount] * 2.0f - 1.0f;
    patch.morph_modulation_amount = smooth[morphAmount] * 2.0f - 1.0f;
    patch.decay = smooth[decay];
    patch.lpg_colour = smooth[colour];
    patch.engine = engine;

    plaits::Modulations in {};
    in.note = note;
    in.trigger_patched = cable;
    const bool gate = low == 0 && (down || repeatGate > 0);
    in.trigger = cable && gate ? 1.0f : 0.0f;
    if (low > 0) --low;
    // A quick tap still gives a gate long enough to be heard as one, 10 ms.
    if (repeatGate > 0) repeatGate -= blockSize;
    voice.Render (patch, in, waiting, blockSize);

    report[1] = engine == 6 ? float (voice.string_machine_engine_.chords_.chord_index()) : engine == 7 ? float (voice.chiptune_engine_.chords_.chord_index())
              : engine == 14 ? float (voice.chord_engine_.chords_.chord_index()) : -1.0f;
    report[2] = engine >= 2 && engine <= 4 ? float (voice.six_op_engine_.patch_index_quantizer_.quantized_value()) : -1.0f;
    held = 0;
}
}

#ifdef __wasm__
 #define OUT(name) extern "C" __attribute__ ((export_name (#name)))
#else
 #define OUT(name) extern "C"
#endif

OUT (prepare) void prepare (uint32_t seed)
{
    stmlib::Random::Seed (seed);
    stmlib::BufferAllocator allocator (memory, sizeof memory);
    voice.Init (&allocator);
    for (int k = 0; k < knobs; ++k) smooth[k] = knob[k];
}
OUT (set) void set (int k, float v) { knob[k] = v; }
OUT (model) void model (int m) { engine = m; }
OUT (trig) void trig (int in) { cable = in != 0; }
OUT (key) void key (float semitones)
{
    note = semitones;
    down = true;
    repeatGate = std::max (repeatGate, rate / 100);
    untilRepeat = repeatEvery;
    strike();
}
OUT (move) void move (float semitones) { note = semitones; }
OUT (release) void release() { down = false; }
OUT (repeat) void repeat (float seconds)
{
    repeatEvery = int (seconds * rate);
    untilRepeat = 0;
    if (repeatEvery == 0) repeatGate = 0;
}
OUT (look) float* look() { return report; }
OUT (lefts) float* lefts() { return left; }
OUT (rights) float* rights() { return right; }
OUT (render) void render (int n)
{
    for (int i = 0; i < n; ++i)
    {
        if (held >= blockSize) block();
        // The module's output stage turns the sound upside down, and the engine allows for it. Turned back here.
        left[i] = float (waiting[held].out) / -32768.0f;
        right[i] = float (waiting[held++].aux) / -32768.0f;
    }
}
