// The library's resonator (sound/Resonator.h) against the original engine it was written from: the same settings, sound in, strikes and
// random numbers into both. check-resonator.sh builds and runs it. With a file name, it also writes the take for tests/Resonator.cpp.
//
// The engine is Emilie Gillet's (MIT licence, https://github.com/pichenettes/eurorack, folder rings), unchanged but for where its
// random numbers come from.
#include "../sound/Resonator.h"

// In place of her random.h, so both roll the same.
#define STMLIB_UTILS_RANDOM_H_
namespace stmlib
{
struct Random
{
    static float GetFloat() { return static_cast<float> (dice.bits()) / 4294967296.0f; }
    static inline rumination::Random dice { 1 };
};
}
#include "rings/dsp/part.h"
#include "rings/dsp/strummer.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace
{
constexpr int block = 24;

struct Case
{
    int type, notes;
    bool fed, hears, still = false;
    rumination::Resonator::Settings at (int b) const   // the knobs, moving through the take
    {
        const auto wave = [b] (double turns, double from) { return 0.5 - 0.5 * std::cos (6.283185307179586 * (from + turns * b / 8000.0)); };
        rumination::Resonator::Settings s;
        s.type = static_cast<rumination::Resonator::Type> (type);
        s.notes = notes;
        s.structure = wave (1.0, 0.17);
        s.brightness = wave (1.3, 0.25);
        s.damping = wave (0.7, 0.3);
        s.position = wave (1.7, 0.2);
        if (still)   // for the take: moving knobs make a last digit grow, and those differ from one machine to the next
        {
            s.structure = 0.35;
            s.brightness = 0.6;
            s.damping = 0.5;
            s.position = type == 3 ? 0.5 : 0.3;
        }
        s.fed = fed;
        s.hearsStarts = hears;
        return s;
    }
    rumination::Resonator::Moves moves (int b) const
    {
        if (still)
            return {};
        return { b > 5000 ? 3.0 * std::sin (b * 0.01) : 0.0, 0.1 * std::sin (b * 0.02), 0.0, 0.05 * std::sin (b * 0.013), 0.0 };
    }
};

// Bursts and a held note: something to ring and something to start.
float sound (int i)
{
    const auto t = i % 14000, u = i % 90000;
    return static_cast<float> (0.5 * std::exp (-t / 1500.0) * std::sin (i * 0.031) + (u > 60000 ? 0.1 * std::sin (i * 0.0171) : 0.0));
}
constexpr int every = 620;   // blocks between strikes
double struckAt (int b) { return 48.0 + std::array { 0, 7, 3, 12, -5, 10, 5 }[static_cast<std::size_t> (b / every % 7)]; }

std::vector<rumination::Frame> ours (const Case& c, int blocks)
{
    auto r = std::make_unique<rumination::Resonator>();
    r->set (c.at (0));
    r->prepare (48000.0, rumination::Random { 5 });
    std::vector<rumination::Frame> out;
    for (int b = 0; b < blocks; ++b)
    {
        r->set (c.at (b));
        r->move (c.moves (b));
        if (! c.hears && b % every == 0)
            r->strike (440.0 * std::exp2 ((struckAt (b) - 69.0) / 12.0));
        for (int i = 0; i < block; ++i)
        {
            const auto x = sound (b * block + i);
            out.push_back (r->tick ({ x, x }));
        }
    }
    return out;
}

// As rings.cc and cv_scaler.cc run it on the module.
std::vector<rumination::Frame> hers (const Case& c, int blocks)
{
    static std::uint16_t memory[32768];
    static rings::Part part;
    static rings::Strummer strummer;
    std::memset (static_cast<void*> (&part), 0, sizeof part);
    std::memset (static_cast<void*> (&strummer), 0, sizeof strummer);
    stmlib::Random::dice = rumination::Random { 5 };
    strummer.Init (0.01f, rings::kSampleRate / rings::kMaxBlockSize);
    part.Init (memory);
    part.set_polyphony (c.notes);
    part.set_model (static_cast<rings::ResonatorModel> (c.type));
    const auto first = c.at (0);
    float pot[4] = { static_cast<float> (first.structure), static_cast<float> (first.brightness), static_cast<float> (first.damping), static_cast<float> (first.position) };
    float cv[4] {}, level = 0.0f, fm = 0.0f, note = 0.0f;
    int chord = 0;
    std::vector<rumination::Frame> out;
    for (int b = 0; b < blocks; ++b)
    {
        const auto s = c.at (b);
        const auto m = c.moves (b);
        const double pots[4] = { s.structure, s.brightness, s.damping, s.position }, cvs[4] = { m.structure, m.brightness, m.damping, m.position };
        const float speed[4] = { 0.1f, 0.1f, 0.05f, 0.01f };
        for (int k = 0; k < 4; ++k)
        {
            pot[k] += 0.01f * (static_cast<float> (pots[k]) - pot[k]);
            cv[k] += speed[k] * (static_cast<float> (cvs[k]) - cv[k]);
        }
        const rings::Patch patch { std::clamp (pot[0] + cv[0], 0.0f, 0.9995f), std::clamp (pot[1] + cv[1], 0.0f, 1.0f), std::clamp (pot[2] + cv[2], 0.0f, 1.0f), std::clamp (pot[3] + cv[3], 0.0f, 1.0f) };
        const auto error = static_cast<float> (m.bend) - fm;
        fm = std::fabs (error) >= 0.8f ? static_cast<float> (m.bend) : fm + 0.02f * error;
        const auto picked = (pot[0] + static_cast<float> (cvs[0])) * 10.0f;
        chord = std::clamp (static_cast<int> (picked + (picked - static_cast<float> (chord) > 0.0f ? -0.1f : 0.1f) + 0.5f), 0, 10);

        rings::PerformanceState state;
        state.strum = ! c.hears && b % every == 0;
        if (state.strum)
            note = static_cast<float> (struckAt (b) - 48.0);
        state.internal_exciter = ! c.fed;
        state.internal_strum = state.internal_note = c.hears;
        state.tonic = 48.0f;
        state.note = note;
        state.fm = fm;
        state.chord = chord;
        float in[block], left[block], right[block];
        for (int i = 0; i < block; ++i)
        {
            const auto x = c.fed ? sound (b * block + i) : 0.0f, off = x * x - level;
            level += off * (off > 0.0f ? 0.1f : 0.0001f);
            in[i] = (level <= 0.00003f ? (1.0f / 0.00003f) * level : 1.0f) * x;
        }
        strummer.Process (in, block, &state);
        part.Process (state, patch, in, left, right, block);
        for (int i = 0; i < block; ++i)
            out.push_back ({ left[i], right[i] });
    }
    return out;
}
}

int main (int count, char** names)
{
    auto worst = -400.0;
    std::FILE* take = count > 1 ? std::fopen (names[1], "w") : nullptr;
    if (take != nullptr)
        std::fprintf (take, "#pragma once\n\n#include <array>\n\n// What Emilie Gillet's own engine plays (MIT licence, see sound/Resonator.h): every 503rd sample, left and right, of a second of\n// each type, plucked and then fed, with 2 notes. Made by sketch/check-resonator.sh from the original, not by hand.\ninline constexpr int resonatorTakeEvery = 503;\ninline constexpr std::array<float, 2304> resonatorTake {\n");
    for (int type = 0; type < 6; ++type)
        for (int notes = 1; notes <= 4; ++notes)
            for (int way = 0; way < 3; ++way)
            {
                const Case c { type, notes, way > 0, way == 2 };
                const auto a = ours (c, 16000), b = hers (c, 15999);
                double apart = 0.0, all = 0.0, peak = 0.0;
                // Ours is a block late.
                for (std::size_t i = 0; i < b.size(); ++i)
                    for (const auto side : { &rumination::Frame::left, &rumination::Frame::right })
                    {
                        const double x = a[i + block].*side, y = b[i].*side;
                        apart += (x - y) * (x - y);
                        all += y * y;
                        peak = std::max (peak, std::abs (x));
                    }
                const auto db = 10.0 * std::log10 (apart / all + 1.0e-40);
                worst = std::max (worst, db);
                std::printf ("type %d, %d notes, %s: difference %.0f dB, peak %.2f\n", type, notes, way == 0 ? "plucked" : way == 1 ? "fed" : "fed, hears starts", db, peak);
                if (take != nullptr && notes == 2 && way < 2)
                {
                    const auto still = hers ({ type, notes, way > 0, false, true }, 2000);
                    for (std::size_t i = 0; i < 48000; i += 503)
                        std::fprintf (take, "%s%.8ef, %.8ef,%s", i % 4 == 0 ? "    " : " ", static_cast<double> (still[i].left), static_cast<double> (still[i].right), i % 4 == 3 || i + 503 >= 48000 ? "\n" : "");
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
