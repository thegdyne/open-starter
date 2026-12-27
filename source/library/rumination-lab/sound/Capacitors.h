#pragma once

#include "../../timelooper/TickMath.h"
#include "Lorenz.h"
#include "Random.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace rumination
{
// One capacitor per head. Each time the head goes round its window the capacitor charges, more
// when what it plays or the input is loud. Full, it fires a burst: the head is wavefolded and fed
// through two short resonators, its position, size, pitch and pan are thrown about, and the Lorenz
// attractor is kicked. The burst dies away over two or three seconds. The numbers are v25's, given
// in time rather than samples or screen frames.
class Capacitors
{
public:
    static constexpr std::size_t count = 4;

    // How far a burst throws a head's controls, in the looper's units.
    struct Throw
    {
        float position = 0.0f, size = 0.0f, semitones = 0.0f, pan = 0.0f;
    };
    struct Settings
    {
        std::array<bool, count> fire {};
        bool reset = false;
        float mix = 1.0f;   // how much a burst does, to the sound, the head and the attractor. 0 is off
    };

    // Its own random numbers (Random.h), so two of these never move alike. Call it whenever they should begin again.
    // Never called, it is as it always was: every one the same.
    void start (Random from) noexcept { seed = from.bits() | 1u; }

    void prepare (double rate)
    {
        // Their lengths at 48 kHz: each head rings at its own pair of pitches.
        static constexpr std::array<double, count> fifths { 587.0, 739.0, 881.0, 1091.0 }, octaves { 1103.0, 1481.0, 1759.0, 2179.0 };
        const auto scale = rate / 48000.0;
        for (std::size_t h = 0; h < count; ++h)
        {
            auto& c = capacitors[h];
            c.fifthLength = static_cast<int> (fifths[h] * scale);
            c.octaveLength = static_cast<int> (octaves[h] * scale);
            c.fifth = timelooper::TickLine (c.fifthLength + 1);
            c.octave = timelooper::TickLine (c.octaveLength + 1);
        }
        attack = static_cast<float> (1.0 - std::pow (1.0 - 0.04, 1.0 / scale));
        release = static_cast<float> (1.0 - std::pow (1.0 - 0.0008, 1.0 / scale));
    }

    // Every few samples: the buttons, and the bursts dying away.
    void advance (double seconds, const Settings& now, Lorenz& lorenz) noexcept
    {
        mix = now.mix;
        // Reset empties them and keeps them empty while it is held. So does Mix at 0.
        const bool off = now.reset || mix < 0.001f;
        if (off)
            for (auto& c : capacitors)
            {
                if (!wasOff)
                    c.empty();
                c.charge = c.burst = 0.0f;
            }
        else
            for (std::size_t h = 0; h < count; ++h)
                if ((now.fire[h] && !was.fire[h]) || capacitors[h].charge >= 1.0f)
                    fire (h, lorenz);
        was = now;
        wasOff = off;

        for (sinceStep += seconds; sinceStep >= stepSeconds; sinceStep -= stepSeconds)
            for (auto& c : capacitors)
                settle (c);
    }

    // The input, for how loud it is.
    void listen (float in) noexcept
    {
        const auto size = std::abs (in);
        loudness += (size - loudness) * (size > loudness ? attack : release);
    }

    // One sample of head h, before its pan. wentRound: it has just reached the end of its window.
    float process (std::size_t h, float sample, bool wentRound) noexcept
    {
        auto& c = capacitors[h];
        if (wentRound && c.burst < 0.15f)
            c.charge += 0.16f + 0.42f * std::min (1.0f, std::max (loudness, std::abs (sample)));
        if (c.burst <= quiet)
            return sample;

        // v25 folds and rings a head at about a third of full level.
        constexpr float level = 0.35f;
        const auto in = sample * level;
        const auto folded = std::tanh (std::sin (in * (1.0f + c.fold * c.burst * 5.2f)) * 1.45f) * 0.62f;
        const auto ringFifth = c.fifth.read (c.fifthLength - 1), ringOctave = c.octave.read (c.octaveLength - 1);
        const auto feedback = std::min (0.84f, c.ring * c.burst * 0.88f);
        c.fifth.write (std::tanh (folded + ringFifth * feedback));
        c.octave.write (std::tanh (folded * 0.8f + ringOctave * feedback * 0.92f));
        const auto ringing = ringFifth * 0.55f + ringOctave * 0.45f;
        const auto amount = c.burst * mix;
        toEffects += ringing * amount * 0.48f * makeUp;
        return sample * (1.0f - 0.35f * amount) + (folded * 0.58f + ringing * 0.68f) * amount * makeUp;
    }

    // What the bursts send to the effects, since the last call. Once a sample.
    float takeSend() noexcept
    {
        const auto send = toEffects;
        toEffects = 0.0f;
        return send;
    }

    Throw thrown (std::size_t h) const noexcept
    {
        const auto& c = capacitors[h];
        if (c.burst <= quiet)
            return {};
        return { c.thrown.position * mix, c.thrown.size * mix, c.thrown.semitones * mix, c.thrown.pan * mix };
    }
    float charge (std::size_t h) const noexcept { return std::min (1.0f, capacitors[h].charge); }
    float burst (std::size_t h) const noexcept { return capacitors[h].burst; }
    // All of them together, as far as Mix lets them act.
    float bursts() const noexcept
    {
        auto sum = 0.0f;
        for (const auto& c : capacitors)
            sum += c.burst;
        return sum * mix;
    }

private:
    static constexpr float quiet = 0.005f;
    static constexpr float makeUp = 2.0f;
    static constexpr double stepSeconds = 1.0 / 60.0;

    struct Capacitor
    {
        float charge = 0.0f, burst = 0.0f, fold = 0.0f, ring = 0.0f;
        Throw thrown;
        int fifthLength = 587, octaveLength = 1103;
        timelooper::TickLine fifth { 588 }, octave { 1104 };

        void empty() noexcept
        {
            charge = burst = fold = ring = 0.0f;
            thrown = {};
            fifth.clear();
            octave.clear();
        }
    };

    // -1 to 1.
    float random() noexcept
    {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return static_cast<float> (seed) / 2147483648.0f - 1.0f;
    }

    void fire (std::size_t h, Lorenz& lorenz) noexcept
    {
        auto& c = capacitors[h];
        c.charge = 0.0f;
        c.burst = 1.0f;
        c.thrown.position = random() * 0.25f;
        c.thrown.size = random() * 0.45f;
        c.thrown.semitones = random() * 9.0f;
        c.thrown.pan = random() * 0.9f;
        c.fold = 1.0f + random() * 0.3f;
        c.ring = 0.8f + random() * 0.2f;
        // Each head pushes the attractor its own way.
        const auto push = 3.0 * static_cast<double> (mix);
        lorenz.kick (h == 0 ? push : h == 1 ? -push : 0.0, h == 2 ? push : h == 3 ? -push : 0.0);
    }

    void settle (Capacitor& c) noexcept
    {
        if (c.burst <= quiet)
        {
            c.burst = c.fold = c.ring = 0.0f;
            c.thrown = {};
            return;
        }
        c.burst *= 0.968f;
        const auto shake = 0.035f * c.burst;
        c.thrown.position = c.thrown.position * 0.955f + random() * shake * 0.6f;
        c.thrown.size = c.thrown.size * 0.962f + random() * shake * 1.1f;
        c.thrown.semitones = c.thrown.semitones * 0.950f + random() * shake * 18.0f;
        c.thrown.pan = c.thrown.pan * 0.958f + random() * shake * 2.2f;
        c.fold = std::max (0.0f, c.fold * 0.955f + random() * shake * 0.5f);
        c.ring = std::max (0.0f, c.ring * 0.952f + random() * shake * 0.4f);
    }

    std::array<Capacitor, count> capacitors;
    Settings was;
    bool wasOff = false;
    float mix = 1.0f, loudness = 0.0f, toEffects = 0.0f, attack = 0.04f, release = 0.0008f;
    double sinceStep = 0.0;
    std::uint32_t seed = 0x9e3779b9u;
};
}
