// The library's synth voice (sound/SynthVoice.h) against the engine as Emilie Gillet published it: the same settings, strikes and
// random numbers into both. check-voice.sh builds and runs it. With a file name, it also writes the take for tests/SynthVoice.cpp.
//
// The engine is hers (MIT licence, https://github.com/pichenettes/eurorack, folder plaits), unchanged.
#include "../sound/SynthVoice.h"
#include "plaits/dsp/voice.h"
#include "stmlib/utils/random.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

namespace
{
using rumination::SynthVoice;
constexpr int block = 12, every = 1900;   // sooner than the part would rest
constexpr double tune[] { 48.0, 55.0, 51.0, 60.0, 43.0 };
double struckAt (int b) { return tune[b / every % 5]; }

SynthVoice::Settings at (int model, bool drones, bool still, int b)
{
    const auto wave = [b, still] (double turns, double from) { return 0.5 - 0.5 * std::cos (6.283185307179586 * (from + (still ? 0.0 : turns * b / 16000.0))); };
    SynthVoice::Settings s;
    s.model = static_cast<SynthVoice::Model> (model);
    s.harmonics = wave (1.0, 0.17);
    if (model == 15 && ! still)   // on words all the way: turned to sounds in mid word, hers reads past a table (synth-voice/README.md)
        s.harmonics = 0.55 + 0.45 * s.harmonics;
    s.timbre = wave (1.3, 0.25);
    s.morph = wave (1.7, 0.2);
    s.decay = 0.6;
    s.colour = 0.3;
    s.timbreByStrike = 0.4;
    s.pitchByStrike = -0.1;
    s.morphByStrike = 0.3;
    s.drones = drones;
    return s;
}

std::vector<rumination::Frame> ours (int model, bool drones, bool still, int blocks)
{
    SynthVoice v;
    v.set (at (model, drones, still, 0));
    v.prepare (48000.0, rumination::Random { 5 });
    std::vector<rumination::Frame> out;
    for (int b = 0; b < blocks; ++b)
    {
        v.set (at (model, drones, still, b));
        if (b % every == 0)
            v.strike (440.0 * std::exp2 ((struckAt (b) - 69.0) / 12.0));
        if (b % every == 1000)
            v.release();
        for (int i = 0; i < block; ++i)
            out.push_back (v.tick());
    }
    return out;
}

// As ui.cc and plaits.cc run it on the module.
std::vector<rumination::Frame> hers (int model, bool drones, bool still, int blocks)
{
    auto* const place = std::calloc (1, sizeof (plaits::Voice));   // all 0, as the module's memory is
    alignas (16) static char memory[16384];
    auto& voice = *new (place) plaits::Voice;
    std::memset (memory, 0, sizeof memory);
    stmlib::Random::Seed (rumination::Random { 5 }.bits());
    stmlib::BufferAllocator allocator (memory, sizeof memory);
    voice.Init (&allocator);
    const auto first = at (model, drones, still, 0);
    float pot[3] = { static_cast<float> (first.harmonics), static_cast<float> (first.timbre), static_cast<float> (first.morph) };
    std::vector<rumination::Frame> out;
    for (int b = 0; b < blocks; ++b)
    {
        const auto s = at (model, drones, still, b);
        const float aim[3] = { static_cast<float> (s.harmonics), static_cast<float> (s.timbre), static_cast<float> (s.morph) }, speed[3] = { 0.005f, 0.01f, 0.01f };
        for (int k = 0; k < 3; ++k)
            pot[k] += speed[k] * (aim[k] - pot[k]);
        plaits::Patch patch {};
        patch.note = 48.0f + static_cast<float> (-12.0 * std::log2 (48000.0 / static_cast<double> (plaits::kCorrectedSampleRate)));
        patch.harmonics = pot[0];
        patch.timbre = pot[1];
        patch.morph = pot[2];
        patch.timbre_modulation_amount = static_cast<float> (s.timbreByStrike);
        patch.frequency_modulation_amount = static_cast<float> (s.pitchByStrike);
        patch.morph_modulation_amount = static_cast<float> (s.morphByStrike);
        patch.decay = static_cast<float> (s.decay);
        patch.lpg_colour = static_cast<float> (s.colour);
        patch.engine = model;
        plaits::Modulations in {};
        in.note = static_cast<float> (struckAt (b) - 48.0);
        in.trigger_patched = ! drones;
        in.trigger = ! drones && b % every >= 2 && b % every < 1000 ? 1.0f : 0.0f;
        plaits::Voice::Frame frames[block];
        voice.Render (patch, in, frames, block);
        for (const auto& f : frames)
            out.push_back ({ static_cast<float> (f.out - 1) / -32768.0f, static_cast<float> (f.aux - 1) / -32768.0f });
    }
    std::free (place);
    return out;
}
}

int main (int count, char** names)
{
    auto worst = -400.0;
    std::FILE* take = count > 1 ? std::fopen (names[1], "w") : nullptr;
    if (take != nullptr)
        std::fprintf (take, "#pragma once\n\n#include <array>\n\n// What Emilie Gillet's own engine plays (MIT licence, see sound/SynthVoice.h): every 479th sample, left and right, of half a second of\n// each model, struck and then droning. Made by sketch/check-voice.sh from the original, not by hand.\ninline constexpr int synthVoiceTakeEvery = 479;\ninline constexpr std::array<float, 4896> synthVoiceTake {\n");
    for (int model = 0; model < static_cast<int> (SynthVoice::models); ++model)
        for (const auto drones : { false, true })
        {
            const auto a = ours (model, drones, false, 16000), b = hers (model, drones, false, 16000);
            double apart = 0.0, all = 0.0, peak = 0.0;
            for (std::size_t i = 0; i < b.size(); ++i)
                for (const auto side : { &rumination::Frame::left, &rumination::Frame::right })
                {
                    const double x = a[i].*side, y = b[i].*side;
                    apart += (x - y) * (x - y);
                    all += y * y;
                    peak = std::max (peak, std::abs (x));
                }
            const auto db = 10.0 * std::log10 (apart / all + 1.0e-40);
            worst = std::max (worst, db);
            std::printf ("%-17s %s: difference %.0f dB, peak %.2f\n", SynthVoice::about[static_cast<std::size_t> (model)].name, drones ? "droning" : "struck ", db, peak);
            if (take != nullptr)
            {
                const auto still = hers (model, drones, true, 2000);
                for (std::size_t i = 0; i < 24000; i += 479)
                    std::fprintf (take, "%s%.6ff, %.6ff,%s", i / 479 % 6 == 0 ? "    " : " ", static_cast<double> (still[i].left), static_cast<double> (still[i].right), i / 479 % 6 == 5 || i + 479 >= 24000 ? "\n" : "");
            }
        }
    if (take != nullptr)
    {
        std::fprintf (take, "};\n");
        std::fclose (take);
    }
    std::printf ("Worst: %.0f dB\n", worst);
    return worst < -60.0 ? 0 : 1;
}
