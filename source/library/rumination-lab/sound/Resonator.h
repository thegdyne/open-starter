#pragma once

#include "Frame.h"
#include "Glide.h"
#include "OneRate.h"
#include "Random.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

// A resonator: a thing that rings when something hits it. Sound sets it ringing, or a note plucks it with nothing going in.
//
//   sockets: sound in, notes in, movement in, sound out. No clock
//
// It is Emilie Gillet's, from the module she designed, written again in this library's way: the same sums in the same order, in
// single precision. sketch/check-resonator.sh runs both and compares them; tests/Resonator.cpp holds it to a take of the original.
// So it is the C++ here that is wrong if they ever differ. Two things are ours: any rate (OneRate.h), and strike's force.
// Its name isn't used for things made from it: this is a resonator. The chords are Bryan Noll's.
//
//   Copyright 2015 Emilie Gillet (emilie.o.gillet@gmail.com)
//
//   Permission is hereby granted, free of charge, to any person obtaining a copy
//   of this software and associated documentation files (the "Software"), to deal
//   in the Software without restriction, including without limitation the rights
//   to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
//   copies of the Software, and to permit persons to whom the Software is
//   furnished to do so, subject to the following conditions:
//
//   The above copyright notice and this permission notice shall be included in
//   all copies or substantial portions of the Software.
//
//   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
//   IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
//   FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
//   AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
//   LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
//   OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
//   THE SOFTWARE.
//
//   See http://creativecommons.org/licenses/MIT/ for more information.
//   (https://github.com/pichenettes/eurorack, folder rings, and https://github.com/pichenettes/stmlib)
//
//   resonator.prepare (rate, random.stream ("resonator"));
//   resonator.set ({ .type = Resonator::Type::bars, .notes = 2 });
//   resonator.strike (hz, force);              // Melody's events, or keys. It has no release: Damping says how long it rings
//   resonator.move ({ .bend = semitones });    // movement, as often as you like
//   out = resonator.tick (in);
//
// What the settings do in each type:
//             Structure                                   Position
//   bars      how the overtones spread: bells and plates  where it is hit. The middle is hollow
//   strings   how the other strings are tuned to it       where it is hit
//   string    it goes out of tune with itself, either     where it is hit
//             side of 0.25
//   fm        the ratio                                   feedback, either side of the middle
//   chords    which of 11 chords                          where it is hit
//   stringInRoom   as string                              where it is hit, and how wide. Damping is the room's length too
//
// Sound comes out as a pair. One note: two halves of it, which add up to all of it. More: the notes take turns, left and right.
// Changing the type or how many notes there are starts it again from silence, as on the module.
// It never allocates, locks or throws. It is big (about 220 KB): keep it in the plugin, not on the stack.
namespace rumination
{
class Resonator
{
public:
    enum class Type { bars, strings, string, fm, chords, stringInRoom };
    static constexpr int types = 6, mostNotes = 4;

    struct Settings
    {
        Type type = Type::bars;
        int notes = 1;               // how many ring at once, 1 to 4. A new one takes the next place, so the last rings on
        double frequency = 48.0;     // a MIDI note: where it rings until it is struck, and what Strings keeps to. Turned later, what rings goes with it
        double structure = 0.25, brightness = 0.5, damping = 0.6, position = 0.3;   // all 0 to 1
        bool fed = false;            // sound sets it ringing, and a strike only moves it to a note. Off, a strike plucks it
        bool hearsStarts = false;    // when fed: a sharp start in the sound goes to the next place, as a strike does
    };
    // Added to the settings. bend is in semitones, up to 48 either way.
    struct Moves
    {
        double bend = 0.0, structure = 0.0, brightness = 0.0, damping = 0.0, position = 0.0;
    };

    void prepare (double newRate, Random newRandom) noexcept
    {
        dice = newRandom;
        bridge.prepare (newRate);
        rate = std::clamp (newRate, 8000.0, 384000.0);
        incoming.fill (0.0f);
        outgoing.fill ({});
        place = 0;
        gate = 0.0f;
        jump();
        moved = {};
        bend = 0.0f;
        chord = 0;
        played = 0.0f;
        strikes = {};
        waiting = 0;
        untilNext = 0;
        starts.prepare();
        filtered.prepare();
        voices.fill ({});
        active = turn = 0;
        limitPeak = 0.5f;
        room.prepare();
        begin();
    }

    void set (const Settings& s) noexcept
    {
        const auto keep = [] (double value, double lowest, double highest, double was) {
            return isSane (value) ? std::clamp (value, lowest, highest) : was;
        };
        goal.type = static_cast<Type> (std::clamp (static_cast<int> (s.type), 0, types - 1));
        goal.notes = std::clamp (s.notes, 1, mostNotes);
        goal.frequency = keep (s.frequency, 0.0, 127.0, goal.frequency);
        goal.structure = keep (s.structure, 0.0, 1.0, goal.structure);
        goal.brightness = keep (s.brightness, 0.0, 1.0, goal.brightness);
        goal.damping = keep (s.damping, 0.0, 1.0, goal.damping);
        goal.position = keep (s.position, 0.0, 1.0, goal.position);
        goal.fed = s.fed;
        goal.hearsStarts = s.hearsStarts;
    }

    void move (const Moves& m) noexcept
    {
        const auto keep = [] (double value, double most, double was) { return isSane (value) ? std::clamp (value, -most, most) : was; };
        moves.bend = keep (m.bend, 48.0, moves.bend);
        moves.structure = keep (m.structure, 1.0, moves.structure);
        moves.brightness = keep (m.brightness, 1.0, moves.brightness);
        moves.damping = keep (m.damping, 1.0, moves.damping);
        moves.position = keep (m.position, 1.0, moves.position);
    }

    // A note, 0 to 1 hard. Struck together, as a chord is, they follow each other 10 ms apart: the engine needs that long.
    void strike (double hz, double force = 1.0) noexcept
    {
        if (! isSane (hz) || ! isSane (force) || hz <= 0.0)
            return;
        const auto midi = std::clamp (69.0 + 12.0 * std::log2 (hz / 440.0), 0.0, 127.0);
        // With one note only the last can be heard. With no room left, the oldest goes.
        if (goal.notes == 1)
            waiting = 0;
        if (waiting == strikes.size())
        {
            std::move (strikes.begin() + 1, strikes.end(), strikes.begin());
            --waiting;
        }
        strikes[waiting++] = { midi, static_cast<float> (std::clamp (force, 0.0, 1.0)) };
    }

    // Mono in: the middle of the two sides.
    Frame tick (Frame in) noexcept
    {
        const auto safe = [] (float x) { return isSane (static_cast<double> (x)) ? std::clamp (x, -4.0f, 4.0f) : 0.0f; };
        const auto middle = 0.5f * (safe (in.left) + safe (in.right));
        const auto out = bridge.tick ({ middle, 0.0f }, [this] (Frame x) { return inside (x.left); });
        // Clipped where the module's output is. Only a sudden blast gets there.
        return { std::clamp (out.left, -1.0f, 1.0f), std::clamp (out.right, -1.0f, 1.0f) };
    }

    // How late what comes out is, in samples: half a millisecond at 48 kHz, just under 2 at others.
    int lateBy() const noexcept { return static_cast<int> (std::lround (bridge.lateBy() + block * rate / OneRate::inside)); }
    // For the panel: how many times it has been struck, by notes or by sharp starts, and which of the 11 chords Structure is on.
    int strikesSoFar() const noexcept { return struckSoFar; }
    int chordNow() const noexcept { return chord; }

private:
    // From here on it is the engine: 48 kHz, 24 samples at a time, single precision.
    static constexpr int block = 24, strings = 2 * mostNotes, modes = 64;
    static constexpr float engineRate = 48000.0f, a440 = 440.0f / engineRate;
    using Sound = std::array<float, block>;

    template <std::size_t size>
    static float look (const std::array<float, size>& table, float at) noexcept
    {
        const auto i = std::clamp (static_cast<int> (at), 0, static_cast<int> (size) - 2);
        const auto a = table[static_cast<std::size_t> (i)], b = table[static_cast<std::size_t> (i) + 1];
        return a + (b - a) * (at - static_cast<float> (i));
    }
    static void slope (float& now, float to, float up, float down) noexcept
    {
        const auto error = to - now;
        now += (error > 0.0f ? up : down) * error;
    }
    // A dying sound gets down to numbers so small that a processor slows to a crawl on them, up to 30 times the work.
    // The module's doesn't. Nothing 400 dB down can be heard, so it becomes 0.
    static void rest (float& x) noexcept
    {
        if (std::abs (x) < 1.0e-20f)
            x = 0.0f;
    }

    struct Tables
    {
        std::array<float, 256> octaves {}, cents {};
        std::array<float, 257> decades {}, shift {}, stiffness {};
        std::array<float, 129> ratios {};
        std::array<float, 4097> sine {};

        Tables() noexcept
        {
            const auto pi = 3.141592653589793;
            for (std::size_t i = 0; i < 256; ++i)
            {
                octaves[i] = static_cast<float> (std::pow (2.0, (static_cast<double> (i) - 128.0) / 12.0));
                cents[i] = static_cast<float> (std::pow (2.0, static_cast<double> (i) / 3072.0));
            }
            for (std::size_t i = 0; i < 257; ++i)
            {
                const auto x = static_cast<double> (i) / 256.0;
                decades[i] = static_cast<float> (std::pow (10.0, 4.0 * x));
                shift[i] = static_cast<float> (std::atan (std::pow (2.0, -static_cast<double> (i) / 12.0)) / pi);
                const auto last = (x - 0.9) / 0.1;
                stiffness[i] = static_cast<float> (x < 0.25 ? -0.25 * (0.25 - x)
                                                   : x < 0.3 ? 0.0
                                                   : x < 0.9 ? 0.01 * std::pow (10.0, (x - 0.3) / 0.6 * 2.005) - 0.01
                                                             : 1.5 - std::cos (last * last * pi) / 2.0);
            }
            stiffness[255] = stiffness[256] = 2.0f;
            for (std::size_t i = 0; i < sine.size(); ++i)
            {
                // To ten figures, as the original's table was written. FM feeds back on itself, so the last one is heard in the end.
                const auto x = std::sin (2.0 * pi * static_cast<double> (i) / 4096.0);
                const auto figures = x == 0.0 ? 1.0 : std::pow (10.0, 9.0 - std::floor (std::log10 (std::abs (x))));
                sine[i] = static_cast<float> (std::round (x * figures) / figures);
            }

            // The ratios FM settles on, three places each, with the rest of the places put into the widest gaps.
            const auto two = std::sqrt (2.0), near = std::pow (2.0, 16.0 / 1200.0);
            const std::array<double, 23> settles { 0.5, 0.5 * near, two / 2.0, pi / 4.0, 1.0, near, two, pi / 2.0, 1.75, 2.0, 2.0 * near, 2.25,
                2.75, 2.0 * two, 3.0, pi, std::sqrt (3.0) * 2.0, 4.0, two * 3.0, pi * 1.5, 5.0, two * 4.0, 8.0 };
            std::array<double, 128> scale {};
            std::size_t count = 0;
            for (const auto ratio : settles)
                for (int i = 0; i < 3; ++i)
                    scale[count++] = 12.0 * std::log2 (ratio);
            for (; count < scale.size(); ++count)
            {
                std::size_t gap = 0;
                for (std::size_t i = 1; i + 1 < count; ++i)
                    if (scale[i + 1] - scale[i] > scale[gap + 1] - scale[gap] + 1.0e-9)
                        gap = i;
                for (auto i = count; i > gap + 1; --i)
                    scale[i] = scale[i - 1];
                scale[gap + 1] = 0.5 * (scale[gap] + scale[gap + 2]);
            }
            for (std::size_t i = 0; i < 128; ++i)
                ratios[i] = static_cast<float> (scale[i]);
            ratios[128] = ratios[127];
        }
    };
    inline static const Tables tables {};

    // How many times higher so many semitones is.
    static float ratio (float semitones) noexcept
    {
        const auto pitch = std::clamp (semitones + 128.0f, 0.0f, 255.99f);
        const auto whole = static_cast<int> (pitch);
        const auto part = static_cast<int> ((pitch - static_cast<float> (whole)) * 256.0f);
        return tables.octaves[static_cast<std::size_t> (whole)] * tables.cents[static_cast<std::size_t> (part)];
    }

    // Eases across a block to where it is sent.
    struct Ramp
    {
        float now = 0.0f, step = 0.0f;
        void to (float value) noexcept { step = (value - now) / static_cast<float> (block); }
        float next() noexcept { return now += step; }
    };

    // A cosine, 0 to 1, roughly and cheaply.
    struct Cosine
    {
        Cosine (float speed = 0.0f) noexcept
        {
            auto sign = 16.0f, frequency = speed;
            frequency -= 0.25f;
            if (frequency < 0.0f)
                frequency = -frequency;
            else if (frequency > 0.5f)
                frequency -= 0.5f;
            else
                sign = -16.0f;
            turn = sign * frequency * (1.0f - 2.0f * frequency);
            before = turn * 0.25f;
        }
        float value() const noexcept { return before + 0.5f; }
        float next() noexcept
        {
            const auto was = now;
            now = turn * now - before;
            before = was;
            return was + 0.5f;
        }
        float turn, before, now = 0.5f;
    };

    static constexpr double pi1 = 3.14159265358979323846, pi3 = pi1 * pi1 * pi1, pi5 = pi3 * pi1 * pi1, pi7 = pi5 * pi1 * pi1,
                            pi9 = pi7 * pi1 * pi1, pi11 = pi9 * pi1 * pi1;

    struct Filter
    {
        // Three ways to tune it, from rough to true, each where the original uses it.
        void rough (float f, float q) noexcept
        {
            constexpr auto a = static_cast<float> (static_cast<double> (3.736e-01f) * pi3);
            tune (f * (static_cast<float> (pi1) + a * f * f), q);
        }
        void fair (float f, float q) noexcept
        {
            constexpr auto a = static_cast<float> (static_cast<double> (3.260e-01f) * pi3), b = static_cast<float> (static_cast<double> (1.823e-01f) * pi5);
            const auto f2 = f * f;
            tune (f * (static_cast<float> (pi1) + f2 * (a + b * f2)), q);
        }
        void exact (float f, float q) noexcept
        {
            constexpr auto a = static_cast<float> (static_cast<double> (3.333314036e-01f) * pi3), b = static_cast<float> (static_cast<double> (1.333923995e-01f) * pi5),
                           c = static_cast<float> (static_cast<double> (5.33740603e-02f) * pi7), d = static_cast<float> (static_cast<double> (2.900525e-03f) * pi9),
                           e = static_cast<float> (static_cast<double> (9.5168091e-03f) * pi11);
            const auto f2 = f * f;
            tune (f * (static_cast<float> (pi1) + f2 * (a + f2 * (b + f2 * (c + f2 * (d + f2 * e))))), q);
        }
        void tune (float newG, float q) noexcept
        {
            g = newG;
            r = 1.0f / q;
            h = 1.0f / (1.0f + r * g + g * g);
        }
        float band (float in) noexcept
        {
            const auto high = (in - r * one - g * one - two) * h, middle = g * high + one;
            one = g * high + middle;
            two = g * middle + (g * middle + two);
            return middle;
        }
        float low (float in) noexcept
        {
            const auto high = (in - r * one - g * one - two) * h, middle = g * high + one;
            one = g * high + middle;
            const auto bottom = g * middle + two;
            two = g * middle + bottom;
            return bottom;
        }
        void settle() noexcept
        {
            rest (one);
            rest (two);
        }
        float g = 0.0f, r = 0.0f, h = 0.0f, one = 0.0f, two = 0.0f;
    };

    // The plainer filter the followers split a sound with.
    struct Split
    {
        void tune (float f) noexcept
        {
            by = 2.0f * static_cast<float> (pi1) * std::min (f, 0.158f);
            low = band = 0.0f;
        }
        float high (float in) noexcept
        {
            const auto notch = in - band * 2.0f;
            low += by * band;
            const auto top = notch - low;
            band += by * top;
            return top;
        }
        float by = 0.0f, low = 0.0f, band = 0.0f;
    };

    struct Blocker   // keeps a sound centred
    {
        float tick (float in, float pole) noexcept
        {
            out = out * pole + in - was;
            was = in;
            return out;
        }
        float was = 0.0f, out = 0.0f;
    };

    template <std::size_t size>
    struct Line
    {
        void write (float x) noexcept
        {
            samples[at] = x;
            at = (at + size - 1) % size;
        }
        float back (std::size_t delay) const noexcept { return samples[(at + delay) % size]; }
        float back (float delay) const noexcept
        {
            const auto whole = static_cast<std::size_t> (delay);
            const auto a = back (whole), b = back (whole + 1);
            return a + (b - a) * (delay - static_cast<float> (whole));
        }
        float backSmooth (float delay) const noexcept
        {
            const auto whole = static_cast<std::size_t> (delay);
            const auto before = back (whole + size - 1), x0 = back (whole), x1 = back (whole + 1), x2 = back (whole + 2);
            const auto c = (x1 - before) * 0.5f, v = x0 - x1, w = c + v, a = w + v + (x2 - x0) * 0.5f, b = w + a, f = delay - static_cast<float> (whole);
            return (((a * f) - b) * f + c) * f + x0;
        }
        float allPass (float in, std::size_t delay, float amount) noexcept
        {
            const auto read = back (delay), written = in + amount * read;
            write (written);
            return -written * amount + read;
        }
        std::array<float, size> samples {};
        std::size_t at = 0;
    };

    // Bars, plates and bells: up to 60 tuned resonances.
    struct Bars
    {
        std::array<Filter, modes> f {};
        Ramp where;

        void run (const Sound& in, Sound& odd, Sound& even, float frequency, float shape, float bright, float damp, float position, int most) noexcept
        {
            auto stiffness = look (tables.stiffness, shape * 256.0f), harmonic = frequency, stretch = 1.0f;
            auto q = 500.0f * look (tables.decades, damp * 256.0f);
            auto less = 1.0f - shape;
            less *= less;
            less *= less;
            less *= less;
            const auto brightness = bright * (1.0f - 0.2f * less);
            auto loss = brightness * (2.0f - brightness) * 0.85f + 0.15f;
            const auto lossRate = shape * (2.0f - shape) * 0.1f;
            auto count = 0;
            for (int i = 0; i < most; ++i)
            {
                auto partial = harmonic * stretch;
                if (partial >= 0.49f)
                    partial = 0.49f;
                else
                    count = i + 1;
                f[static_cast<std::size_t> (i)].fair (partial, 1.0f + partial * q);
                stretch += stiffness;
                stiffness *= stiffness < 0.0f ? 0.93f : 0.98f;
                loss += lossRate * (1.0f - loss);
                harmonic += frequency;
                q *= loss;
            }
            where.to (position);
            for (std::size_t s = 0; s < block; ++s)
            {
                Cosine loud (where.next());
                const auto x = in[s] * 0.125f;
                auto a = 0.0f, b = 0.0f;
                for (std::size_t i = 0; i < static_cast<std::size_t> (count); i += 2)
                {
                    a += loud.next() * f[i].band (x);
                    b += loud.next() * f[i + 1].band (x);
                }
                odd[s] = a;
                even[s] = b;
            }
            for (auto& filter : f)
                filter.settle();
        }
    };

    struct String
    {
        Line<2048> line;
        Line<1024> stretch;
        Filter dulls;
        Blocker centre;
        Cosine sway;
        Ramp delay { engineRate / 220.0f }, where, spread, shorter, bright, damp;
        float frequency = 220.0f / engineRate, noise = 0.0f, bridge = 0.0f, x1 = 0.0f, x2 = 0.0f, phase = 0.0f;
        std::array<float, 2> heard {}, heardThere {};

        struct Now
        {
            float frequency, glide, dispersion, brightness, damping, position;
            bool bends;
        };

        void run (const Sound& in, Sound& out, Sound& aux, const Now& now, Random& random) noexcept
        {
            frequency += now.glide * (now.frequency - frequency);
            const auto length = std::clamp (1.0f / frequency, 4.0f, 2044.0f);
            // Under 24 Hz the line isn't long enough, so it runs slower and is filled in between.
            auto step = length * frequency;
            if (step >= 0.9999f)
            {
                phase = 1.0f;
                step = 1.0f;
            }
            delay.to (length);
            where.to (0.5f - 0.98f * std::abs (now.position - 0.5f));
            spread.to (now.dispersion);

            const auto low = now.damping * (2.0f - now.damping);
            const auto rings = 0.07f * ratio (low * 96.0f) * engineRate;
            auto keeps = ratio (std::max (-120.0f * length / step / rings, -127.0f));
            auto brightness = now.brightness * now.brightness;
            const auto noiseBy = ratio ((now.brightness - 1.0f) * 48.0f);
            auto cutoff = std::min (24.0f + now.damping * now.damping * 48.0f + now.brightness * now.brightness * 24.0f, 84.0f);
            auto f = std::min (frequency * ratio (cutoff), 0.499f);
            // The top of Damping goes on to for ever.
            if (now.damping >= 0.95f)
            {
                const auto ever = 20.0f * (now.damping - 0.95f);
                keeps += ever * (1.0f - keeps);
                brightness += ever * (1.0f - brightness);
                f += ever * (0.4999f - f);
                cutoff += ever * (128.0f - cutoff);
            }
            constexpr auto each = 1.0f / static_cast<float> (block);
            damp.step = (keeps - damp.now) * each;
            bright.step = (brightness - bright.now) * each;
            dulls.exact (f, 0.5f);
            shorter.to (1.0f - look (tables.shift, cutoff));

            for (std::size_t i = 0; i < block; ++i)
            {
                phase += step;
                if (phase > 1.0f)
                {
                    phase -= 1.0f;
                    auto back = delay.next();
                    const auto there = back * where.next();
                    back *= shorter.next();
                    back -= 1.0f;
                    const auto s = again (back, now.bends, noiseBy, random) + in[i];

                    // Dulled a little on each trip round.
                    const auto h0 = (1.0f + bright.now) * 0.5f, h1 = (1.0f - bright.now) * 0.25f;
                    auto y = damp.now * (h0 * x1 + h1 * (s + x2));
                    x2 = x1;
                    x1 = s;
                    bright.next();
                    damp.next();
                    y = dulls.low (y);
                    rest (y);
                    line.write (y);
                    heard = { y, heard[0] };
                    heardThere = { line.back (there), heardThere[0] };
                }
                out[i] += heard[1] + (heard[0] - heard[1]) * phase;
                aux[i] += heardThere[1] + (heardThere[0] - heardThere[1]) * phase;
            }
            dulls.settle();
            rest (x1);
            rest (x2);
            rest (centre.out);
        }

        // What comes back round. Bent, the string is stiff one side of the middle, and lies on a curved bridge the other.
        float again (float back, bool bends, float noiseBy, Random& random) noexcept
        {
            if (! bends)
                return line.backSmooth (back);
            auto hiss = 2.0f * (static_cast<float> (random.bits()) / 4294967296.0f) - 1.0f;
            hiss *= 1.0f / (0.2f + noiseBy);
            noise += noiseBy * (hiss - noise);

            const auto bent = spread.next();
            const auto stiff = bent <= 0.0f ? 0.0f : bent * (2.0f - bent) * 0.475f;
            auto rough = bent > 0.75f ? 4.0f * (bent - 0.75f) : 0.0f;
            const auto curve = bent < 0.0f ? -bent : 0.0f;
            rough = rough * rough * 0.025f;
            const auto amount = -0.618f * bent / (0.15f + std::abs (bent));
            auto pull = 1.0f;
            pull += noise * rough;
            pull -= bridge * (curve * curve * 0.01f);
            // Far louder than it is ever played, the bridge would pull it past either end of the line.
            back = std::clamp (back * pull, 0.0f, 2044.0f);

            const auto part = back * stiff, rest = back - part;
            auto s = 0.0f;
            if (part >= 4.0f && rest >= 4.0f)
                s = stretch.allPass (line.backSmooth (rest), static_cast<std::size_t> (part), amount);
            else
                s = line.backSmooth (back);
            const auto centred = centre.tick (s, 1.0f - 20.0f / engineRate);
            s += curve * (centred - s);
            const auto over = std::abs (s) - 0.025f;
            bridge = (std::abs (over) + over) * (s > 0.0f ? 1.0f : -1.5f);
            return s;
        }
    };

    // How loud and how bright a sound is.
    struct Follower
    {
        static constexpr float low = 8.0f / engineRate, middle = 160.0f / engineRate, top = 1600.0f / engineRate;
        Split lower, upper;
        std::array<float, 3> up {}, down {}, bands {};
        float centre = 0.0f;

        Follower() noexcept
        {
            lower.tune (middle);
            upper.tune (top);
            up = { middle, std::sqrt (middle * top), std::sqrt (top * 0.5f) };
            down = { std::sqrt (middle * low), middle, std::sqrt (top * middle) };
        }
        // Gives how loud. How bright is centre.
        float tick (float in) noexcept
        {
            const auto high = upper.high (in), mid = lower.high (upper.low);
            const std::array<float, 3> now { lower.low, mid, high };
            auto weighed = 0.0f, total = 0.0f, much = 0.0f;
            for (std::size_t i = 0; i < 3; ++i)
            {
                slope (bands[i], std::abs (now[i]), up[i], down[i]);
                weighed += bands[i] * much;
                total += bands[i];
                much += 0.5f;
            }
            const auto error = weighed / (total + 0.001f) - centre;
            centre += error * (error > 0.0f ? 0.05f : 0.001f);
            return total;
        }
        void settle() noexcept
        {
            for (auto* x : { &lower.low, &lower.band, &upper.low, &upper.band, &bands[0], &bands[1], &bands[2], &centre })
                rest (*x);
        }
    };

    struct Fm
    {
        Follower follower;
        Ramp carrier { 220.0f / engineRate }, modulator { 220.0f / engineRate }, bright { 0.5f }, feedback;
        float loud = 0.0f, brightness = 0.0f, gain = 0.0f, amount = 0.0f, before = 0.0f;
        std::uint32_t carrierAt = 0, modulatorAt = 0;

        // By way of 64 bits, so a phase that goes past the end comes round again on every processor.
        static std::uint32_t turns (float phase) noexcept { return static_cast<std::uint32_t> (static_cast<std::int64_t> (4294967296.0f * phase)); }
        static float sine (std::uint32_t at, float fm) noexcept
        {
            at += static_cast<std::uint32_t> (static_cast<std::int64_t> ((fm + 4.0f) * 536870912.0f)) << 3;
            const auto i = static_cast<std::size_t> (at >> 20);
            const auto part = static_cast<float> (at << 12) / 4294967296.0f;
            return tables.sine[i] + (tables.sine[i + 1] - tables.sine[i]) * part;
        }

        void run (const Sound& in, Sound& out, Sound& aux, float frequency, float shape, float brightTo, float damp, float back) noexcept
        {
            const auto fades = damp < 0.9f ? 1.0f : (1.0f - damp) * 10.0f;
            const auto fall = [] (float seconds) { return 1.0f - std::pow (0.001f, 1.0f / seconds); };
            const auto loudFall = fall (0.1f * ratio (damp * 96.0f) * engineRate), brightFall = fall (0.1f * ratio (damp * 84.0f) * engineRate);
            const auto to = (back - 0.5f) * 2.0f;
            carrier.to (frequency);
            modulator.to (std::min (frequency * ratio (look (tables.ratios, shape * 128.0f)), 0.5f));
            bright.to (brightTo);
            feedback.to (to);
            const auto own = to < 0.0f ? 0.5f * to * to : 0.0f;

            for (std::size_t i = 0; i < block; ++i)
            {
                const auto heard = follower.tick (in[i]);
                const auto heardBright = follower.centre * (2.0f * heard * (2.0f - heard));
                slope (loud, heard, 0.05f, loudFall);
                slope (brightness, heardBright, 0.01f, brightFall);

                auto b = bright.next();
                b *= b;
                const auto least = b < 0.5f ? 0.0f : b * 2.0f - 1.0f, most = b < 0.5f ? 2.0f * b : 1.0f;
                const auto wanted = (least + most * (0.5f + fades * (brightness - 0.5f))) * 2.0f, quick = 0.005f + most * 0.015f;
                amount += std::clamp (wanted - amount, -quick, quick);

                modulatorAt += turns (modulator.next() * (1.0f + before * own));
                carrierAt += turns (carrier.next());
                const auto f = feedback.next();
                const auto m = sine (modulatorAt, (f > 0.0f ? 0.25f * f * f : 0.0f) * before);
                const auto c = sine (carrierAt, amount * m);
                before += 0.1f * (c - before);
                gain += (0.005f + 0.045f * amount) * (1.0f + fades * (loud - 1.0f) - gain);
                out[i] = (c + 0.5f * m) * gain;
                aux[i] = 0.5f * m * gain;
            }
            follower.settle();
            rest (loud);
            rest (brightness);
            rest (gain);
        }
    };

    // A burst of noise, as short as where it is hit is near the end.
    struct Pluck
    {
        Filter soft;
        Line<256> comb;
        std::size_t left = 0;
        float period = 0.0f, amount = 0.0f, force = 1.0f;

        void strike (float frequency, float cutoff, float position, float newForce) noexcept
        {
            auto length = 1.0f / frequency * (position * 0.9f + 0.05f);
            left = static_cast<std::size_t> (length);
            while (length >= 255.0f)
                length *= 0.5f;
            period = length;
            amount = (1.0f - position) * 0.8f;
            force = newForce;
            soft.rough (std::min (cutoff, 0.499f), 1.0f);
        }
        void add (Sound& to, Random& random) noexcept
        {
            for (auto& x : to)
            {
                auto in = 0.0f;
                if (left > 0)
                {
                    in = force * (2.0f * (static_cast<float> (random.bits()) / 4294967296.0f) - 1.0f);
                    --left;
                }
                auto y = in + amount * comb.back (period);
                rest (y);
                comb.write (y);
                x += soft.low (y);
            }
            soft.settle();
        }
    };

    // The room of the last type: a tank after Griesinger and Dattorro, in 16 bits as on the module.
    struct Room
    {
        std::array<std::int16_t, 32768> memory {};
        std::array<Cosine, 2> sways { Cosine (0.5f / engineRate * 32.0f), Cosine (0.3f / engineRate * 32.0f) };
        int at = 0;
        float dullLeft = 0.0f, dullRight = 0.0f;

        void prepare() noexcept { *this = {}; }

        std::int16_t& cell (int where) noexcept { return memory[static_cast<std::size_t> ((at + where) & 32767)]; }
        float read (int where) noexcept { return static_cast<float> (cell (where)) / 32768.0f; }
        void write (int where, float x) noexcept { cell (where) = static_cast<std::int16_t> (std::clamp (static_cast<int> (std::clamp (x, -2.0f, 2.0f) * 32768.0f), -32768, 32767)); }
        float readSwaying (int start, float where) noexcept
        {
            const auto whole = static_cast<int> (where);
            const auto a = read (start + whole), b = read (start + whole + 1);
            return a + (b - a) * (where - static_cast<float> (whole));
        }
        float allPass (int start, int length, float x, float amount) noexcept
        {
            const auto was = read (start + length - 1);
            x += was * amount;
            write (start, x);
            return x * -amount + was;
        }

        void run (Sound& left, Sound& right, float wetness, float keeps, float dull) noexcept
        {
            constexpr auto k = 0.625f;
            // Where each delay starts in the memory: one after another, a sample apart.
            constexpr int one = 0, two = one + 151, three = two + 215, four = three + 320, a1 = four + 528, a2 = a1 + 2183, long1 = a2 + 2691,
                          b1 = long1 + 4502, b2 = b1 + 2526, long2 = b2 + 2198;
            for (std::size_t i = 0; i < block; ++i)
            {
                at = (at + 32767) & 32767;
                if ((at & 31) == 0)
                    for (auto& sway : sways)
                        sway.next();
                auto x = (left[i] + right[i]) * 0.2f;
                x = allPass (one, 150, x, k);
                x = allPass (two, 214, x, k);
                x = allPass (three, 319, x, k);
                x = allPass (four, 527, x, k);
                const auto diffused = x;

                x = diffused + readSwaying (long2, 6261.0f + 50.0f * sways[1].value()) * keeps;
                dullLeft += dull * (x - dullLeft);
                x = allPass (a1, 2182, dullLeft, -k);
                x = allPass (a2, 2690, x, k);
                write (long1, x);
                left[i] += (x * 2.0f - left[i]) * wetness;

                x = diffused + readSwaying (long1, 4460.0f + 40.0f * sways[0].value()) * keeps;
                dullRight += dull * (x - dullRight);
                x = allPass (b1, 2525, dullRight, k);
                x = allPass (b2, 2197, x, -k);
                write (long2, x);
                right[i] += (x * 2.0f - right[i]) * wetness;
            }
            rest (dullLeft);
            rest (dullRight);
        }
    };

    // Hears sharp starts in a sound, once a block.
    struct Starts
    {
        static constexpr float each = 1.0f / (0.01f * 2000.0f);
        static constexpr int wait = 20;
        Split lower, upper;
        float level = 0.0f, change = 0.0f, mean = 0.0f, variance = 0.0f, over = 0.0f;
        std::array<float, 3> energy {}, envelope {};
        int waits = 0;

        void prepare() noexcept
        {
            *this = {};
            lower.tune (160.0f / engineRate);
            upper.tune (1600.0f / engineRate);
        }
        bool hears (const Sound& in) noexcept
        {
            std::array<Sound, 3> bands;
            for (std::size_t i = 0; i < block; ++i)
            {
                slope (level, std::abs (in[i]), each * 10.0f, each * 0.05f);
                bands[2][i] = upper.high (in[i] / (1.0f / 40.0f + level));
                bands[1][i] = lower.high (upper.low);
                bands[0][i] = lower.low;
            }
            auto rises = 0.0f, total = 0.0f;
            for (std::size_t b = 0; b < 3; ++b)
            {
                const auto every = std::size_t { 4 } >> b;
                auto sum = 0.0f;
                for (std::size_t i = 0; i < block; i += every)
                {
                    slope (envelope[b], bands[b][i] * bands[b][i], 160.0f / engineRate, 8.0f / engineRate * 0.25f);
                    sum += envelope[b];
                }
                sum = std::sqrt (sum) * static_cast<float> (every);
                const auto by = sum - energy[b];
                rises += by + std::abs (by);
                energy[b] = sum;
                total += sum;
            }
            change += 0.05f * (rises - change);
            constexpr auto slow = each * 0.05f;
            const auto apart = change - mean;
            mean += slow * apart;
            variance += slow * (apart * apart - variance);
            const auto start = apart > std::sqrt (variance) && apart > 0.01f && total >= over && waits == 0;
            if (start)
            {
                over = total * 1.5f;
                waits = wait;
            }
            else
            {
                over -= each * over;
                waits = std::max (0, waits - 1);
            }
            for (auto* x : { &lower.low, &lower.band, &upper.low, &upper.band, &level, &change, &mean, &variance, &over, &envelope[0], &envelope[1], &envelope[2] })
                rest (*x);
            return start;
        }
    };

    // Follows a note at once when it leaps and gently when it doesn't, and remembers what it was a moment ago, for the note
    // that is left to ring on.
    struct Notes
    {
        static constexpr float fast = 1.0f / (0.001f * 2000.0f), slow = 1.0f / (0.010f * 2000.0f), lag = 1.0f / (0.050f * 2000.0f);
        std::array<float, 4> last {};
        std::array<float, 16> steady {};
        std::size_t at = 0;
        float now = 69.0f, stable = 69.0f, by = fast, stableBy = slow;

        void prepare() noexcept
        {
            *this = {};
            last.fill (69.0f);
        }
        void run (float note, bool struck) noexcept
        {
            if (std::abs (note - now) > 0.4f || struck)
            {
                now = stable = note;
                by = fast;
                stableBy = slow;
                last.fill (note);
                return;
            }
            last = { last[1], last[2], last[3], note };
            auto sorted = last;
            std::sort (sorted.begin(), sorted.end());
            now += by * (0.5f * (sorted[1] + sorted[2]) - now);
            stable += stableBy * (now - stable);
            by += lag * (slow - by);
            stableBy += lag * (lag - stableBy);
            steady[at] = stable;
            at = (at + 15) % 16;
        }
        float before() const noexcept { return steady[(at + 8) % 16]; }
    };

    struct Strike
    {
        double midi = 48.0;
        float force = 1.0f;
    };
    struct Voice
    {
        Bars bars;
        Fm fm;
        Filter hit;
        Blocker centre;
        Pluck pluck;
        float note = 0.0f;
    };
    struct Knobs
    {
        float structure = 0.0f, brightness = 0.0f, damping = 0.0f, position = 0.0f;
    };

    Frame inside (float in) noexcept
    {
        const auto out = outgoing[place];
        incoming[place] = in;
        if (++place == block)
        {
            place = 0;
            run();
        }
        return out;
    }

    void jump() noexcept
    {
        root = static_cast<float> (goal.frequency);
        knobs = { static_cast<float> (goal.structure), static_cast<float> (goal.brightness), static_cast<float> (goal.damping), static_cast<float> (goal.position) };
    }

    // Starts the type and the number of notes that are wanted.
    void begin() noexcept
    {
        for (int v = notes; v < goal.notes; ++v)
            voices[static_cast<std::size_t> (v)].note = voices[0].note + static_cast<float> (v) * 0.05f;
        type = goal.type;
        notes = goal.notes;
        constexpr std::array<float, strings> speeds { 0.5f, 0.4f, 0.35f, 0.23f, 0.211f, 0.2f, 0.171f, 0.0f };
        for (std::size_t v = 0; v < static_cast<std::size_t> (notes); ++v)
        {
            if (type == Type::bars)
                voices[v].bars = {};
            else if (type == Type::fm)
            {
                const auto before = voices[v].fm.before;
                voices[v].fm = {};
                voices[v].fm.before = before;
            }
            else
                voices[v].pluck = {};
        }
        if (type != Type::bars && type != Type::fm)
            for (std::size_t s = 0; s < strings; ++s)
            {
                all[s] = {};
                all[s].sway = Cosine (static_cast<float> (block) / engineRate * speeds[s]);
            }
        if (active >= notes)
            active = 0;
    }

    void run() noexcept
    {
        if (goal.type != type || goal.notes != notes)
            begin();

        // The module's own smoothing: knobs over 50 ms, movement over 5 to 50.
        const auto ease = [] (float& x, double to, float by) { x += by * (static_cast<float> (to) - x); };
        ease (root, goal.frequency, 0.01f);
        ease (knobs.structure, goal.structure, 0.01f);
        ease (knobs.brightness, goal.brightness, 0.01f);
        ease (knobs.damping, goal.damping, 0.01f);
        ease (knobs.position, goal.position, 0.01f);
        ease (moved.structure, moves.structure, 0.1f);
        ease (moved.brightness, moves.brightness, 0.1f);
        ease (moved.damping, moves.damping, 0.05f);
        ease (moved.position, moves.position, 0.01f);
        const auto leap = static_cast<float> (moves.bend) - bend;
        bend += std::abs (leap) >= 0.8f ? leap : 0.02f * leap;
        panel = { std::clamp (knobs.structure + moved.structure, 0.0f, 0.9995f), std::clamp (knobs.brightness + moved.brightness, 0.0f, 1.0f),
            std::clamp (knobs.damping + moved.damping, 0.0f, 1.0f), std::clamp (knobs.position + moved.position, 0.0f, 1.0f) };
        const auto wanted = (knobs.structure + static_cast<float> (moves.structure)) * 10.0f;
        chord = std::clamp (static_cast<int> (wanted + (wanted - static_cast<float> (chord) > 0.0f ? -0.1f : 0.1f) + 0.5f), 0, 10);

        // The module's noise gate, so a hum left in the input doesn't ring for ever.
        Sound in;
        for (std::size_t i = 0; i < block; ++i)
        {
            constexpr auto quiet = 0.00003f;
            const auto x = goal.fed ? incoming[i] : 0.0f;
            const auto error = x * x - gate;
            gate += error * (error > 0.0f ? 0.1f : 0.0001f);
            in[i] = (gate <= quiet ? (1.0f / quiet) * gate : 1.0f) * x;
        }
        rest (gate);

        const auto heard = starts.hears (in);
        auto struck = false;
        if (untilNext > 0)
            --untilNext;
        else if (waiting > 0)
        {
            played = static_cast<float> (strikes[0].midi - goal.frequency);
            hardness = strikes[0].force;
            std::move (strikes.begin() + 1, strikes.end(), strikes.begin());
            --waiting;
            struck = true;
            untilNext = 20;
        }
        else if (heard && goal.fed && goal.hearsStarts)
        {
            struck = true;
            untilNext = 80;
        }
        ring (in, struck);
    }

    void ring (const Sound& in, bool struck) noexcept
    {
        filtered.run (played, struck);
        if (struck)
        {
            struckSoFar = (struckSoFar + 1) & 0xffffff;
            voices[static_cast<std::size_t> (active)].note = filtered.before();
            if (notes == 3)
            {
                constexpr std::array<int, 8> order { 1, 0, 2, 1, 0, 2, 1, 0 };
                active = order[static_cast<std::size_t> (turn)];
                turn = (turn + 1) % 8;
            }
            else
                active = (active + 1) % notes;
        }
        voices[static_cast<std::size_t> (active)].note = filtered.now;

        const auto plucks = ! goal.fed;
        Sound left {}, right {};
        for (int v = 0; v < notes; ++v)
        {
            auto& voice = voices[static_cast<std::size_t> (v)];
            const auto on = v == active;
            const auto open = panel.brightness * (2.0f - panel.brightness);
            const auto hz = ratio (voice.note + root + bend - 69.0f) * a440;
            const auto edge = plucks ? hz * ratio ((open - 0.5f) * 96.0f) : 0.4f * ratio ((open - 1.0f) * 108.0f);
            const auto cutoff = std::min (on ? edge : 10.0f / engineRate, 0.499f);
            voice.hit.rough (cutoff, plucks ? 1.5f : 0.8f);
            Sound x {}, odd {}, even {};
            if (on)
                x = in;

            if (type == Type::bars)
            {
                if (plucks && on && struck)
                    x[0] += hardness * (0.25f * ratio (cutoff * cutoff * 24.0f) / cutoff);
                for (auto& s : x)
                    s = voice.hit.low (s);
                voice.bars.run (x, odd, even, hz, panel.structure, panel.brightness * panel.brightness, panel.damping, panel.position, evenCount (64 / notes - 4));
            }
            else if (type == Type::fm)
            {
                if (plucks && on && struck)
                    voice.fm.loud = voice.fm.brightness = hardness;
                voice.fm.run (x, odd, even, hz, panel.structure, panel.brightness, panel.damping, panel.position);
            }
            else
                pluckStrings (voice, v, x, odd, even, hz, cutoff, plucks, on && struck);
            voice.hit.settle();

            for (std::size_t i = 0; i < block; ++i)
            {
                if (notes == 1)
                {
                    left[i] += odd[i];
                    right[i] += even[i];
                }
                else
                    (v & 1 ? right : left)[i] += odd[i] - even[i];
            }
        }

        if (type == Type::stringInRoom)
        {
            for (std::size_t i = 0; i < block; ++i)
            {
                const auto l = left[i], r = right[i];
                left[i] = l * panel.position + (1.0f - panel.position) * r;
                right[i] = r * panel.position + (1.0f - panel.position) * l;
            }
            room.run (left, right, 0.1f + panel.damping * 0.5f, 0.35f + 0.63f * panel.damping, 0.3f + panel.brightness * 0.6f);
            for (auto& r : right)
                r = -r;
        }

        // Held under 1, gently.
        constexpr std::array<float, types> gains { 1.4f, 1.0f, 1.4f, 0.7f, 1.0f, 1.4f };
        const auto soft = [] (float x) { return x * (27.0f + x * x) / (27.0f + 9.0f * x * x); };
        for (std::size_t i = 0; i < block; ++i)
        {
            const auto l = left[i] * gains[static_cast<std::size_t> (type)], r = right[i] * gains[static_cast<std::size_t> (type)];
            slope (limitPeak, std::max (std::max (std::abs (l), std::abs (r)), std::abs (r - l)), 0.05f, 0.00002f);
            const auto gain = limitPeak <= 1.0f ? 1.0f : 1.0f / limitPeak;
            outgoing[i] = { soft (l * gain * 0.8f), soft (r * gain * 0.8f) };
        }
        rest (limitPeak);
    }

    static int evenCount (int n) noexcept { return n - (n & 1); }

    void pluckStrings (Voice& voice, int v, Sound& x, Sound& odd, Sound& even, float hz, float cutoff, bool plucks, bool struck) noexcept
    {
        const auto many = type == Type::strings || type == Type::chords;
        const auto count = many ? strings / notes : 1;
        std::array<float, strings> pitches {};
        pitches[0] = hz;
        if (many)
        {
            tuneStrings (root + bend, root + voice.note + bend, count, pitches);
            for (auto& p : pitches)
                p = ratio (p - 69.0f) * a440;
        }
        if (v == active)
        {
            const auto gain = 1.0f / std::sqrt (static_cast<float> (count) * 2.0f);
            for (auto& s : x)
                s *= gain;
        }
        for (auto& s : x)
            s = voice.hit.low (s);
        if (plucks)
        {
            if (struck)
                voice.pluck.strike (hz, cutoff * 8.0f, panel.position, hardness);
            voice.pluck.add (x, dice);
        }
        for (auto& s : x)
            s = voice.centre.tick (s, 1.0f - 10.0f / engineRate);
        rest (voice.centre.out);

        const auto shape = panel.structure;
        const auto bends = shape < 0.24f ? (shape - 0.24f) * 4.166f : shape > 0.26f ? (shape - 0.26f) * 1.35135f : 0.0f;
        Sound shaken {};
        for (int s = 0; s < count; ++s)
        {
            auto& string = all[static_cast<std::size_t> (v + s * notes)];
            const auto sway = string.sway.next();
            const auto along = static_cast<float> (s) / static_cast<float> (count);
            auto brightness = panel.brightness, damping = panel.damping, position = panel.position, glide = 1.0f;
            if (type == Type::stringInRoom)
                damping *= 2.0f - damping;
            // Plucked, the first string is the one struck and shakes the others. Fed, the sound shakes them all.
            const auto follows = s > 0 && plucks;
            if (follows)
            {
                brightness *= 2.0f - brightness;
                brightness *= 2.0f - brightness;
                damping = 0.7f + panel.damping * 0.27f;
                position = panel.position + sway * ((0.5f - std::abs (0.5f - panel.position)) * 0.9f);
                glide = ratio ((brightness - 1.0f) * 36.0f);
            }
            string.run (follows ? shaken : x, odd, even,
                { pitches[static_cast<std::size_t> (s)], glide, bends, brightness, damping + along * (0.95f - damping), position, ! many }, dice);
            if (s == 0)
                for (std::size_t i = 0; i < block; ++i)
                    shaken[i] = 0.2f / static_cast<float> (count) * (odd[i] - even[i]);
        }
    }

    // What each string is tuned to, as a note.
    void tuneStrings (float tonic, float struck, int count, std::array<float, strings>& to) const noexcept
    {
        if (type == Type::chords)
        {
            for (int i = 0; i < count; ++i)
                to[static_cast<std::size_t> (i)] = chordTable()[static_cast<std::size_t> (notes - 1)][static_cast<std::size_t> (chord)][static_cast<std::size_t> (i)] + struck;
            return;
        }
        const std::array<float, 9> places { tonic, struck - 12.0f, struck - 7.01955f, struck, struck + 7.01955f, struck + 12.0f, struck + 19.01955f, struck + 24.0f, struck + 24.0f };
        constexpr std::array<float, 4> apart { 0.013f, 0.011f, 0.007f, 0.017f };
        const auto first = count - ((count - 1) >> 1);
        auto shape = panel.structure;
        for (int i = 0; i < first; ++i)
        {
            auto at = 3.0f;
            if (i != 0)
            {
                at = shape * 7.0f;
                shape += (1.0f - shape) * 0.2f;
            }
            const auto whole = static_cast<std::size_t> (at);
            // It rests on each place, and is quick between them.
            auto part = at - static_cast<float> (whole);
            const auto under = part < 0.5f;
            part = under ? 2.0f * part : 2.0f - 2.0f * part;
            for (int k = 0; k < 4; ++k)
                part *= part;
            part = under ? 0.5f * part : 1.0f - 0.5f * part;
            const auto pitch = places[whole] + (places[whole + 1] - places[whole]) * part;
            to[static_cast<std::size_t> (i)] = pitch;
            if (i + first < count)
                to[static_cast<std::size_t> (i + first)] = pitch + apart[static_cast<std::size_t> (i & 3)];
        }
    }

    using Chords = std::array<std::array<std::array<float, strings>, 11>, mostNotes>;
    static const Chords& chordTable() noexcept
    {
        // By Bryan Noll: octaves, 5, sus4, m, m7, m9, m11, 6/9, M9, M7, M. With 3 or 4 notes there are two strings each, so an interval.
        static constexpr std::array<std::array<float, strings>, 11> pairs { {
            { 0.0f, -12.0f }, { 0.0f, 2.0f }, { 0.0f, 3.0f }, { 0.0f, 4.0f }, { 0.0f, 5.0f }, { 0.0f, 7.0f }, { 0.0f, 9.0f }, { 0.0f, 10.0f }, { 0.0f, 11.0f }, { 0.0f, 12.0f }, { -12.0f, 12.0f } } };
        static constexpr Chords table { {
            { { { -12.0f, -0.01f, 0.0f, 0.01f, 0.02f, 11.98f, 11.99f, 12.0f }, { -12.0f, -5.0f, 0.0f, 6.99f, 7.0f, 11.99f, 12.0f, 19.0f },
                { -12.0f, -5.0f, 0.0f, 5.0f, 7.0f, 11.99f, 12.0f, 17.0f }, { -12.0f, -5.0f, 0.0f, 3.0f, 7.0f, 3.01f, 12.0f, 19.0f },
                { -12.0f, -5.0f, 0.0f, 3.0f, 7.0f, 3.01f, 10.0f, 19.0f }, { -12.0f, -5.0f, 0.0f, 3.0f, 14.0f, 3.01f, 10.0f, 19.0f },
                { -12.0f, -5.0f, 0.0f, 3.0f, 7.0f, 3.01f, 10.0f, 17.0f }, { -12.0f, -5.0f, 0.0f, 2.0f, 7.0f, 9.0f, 16.0f, 19.0f },
                { -12.0f, -5.0f, 0.0f, 4.0f, 7.0f, 11.0f, 14.0f, 19.0f }, { -12.0f, -5.0f, 0.0f, 4.0f, 7.0f, 11.0f, 10.99f, 19.0f },
                { -12.0f, -5.0f, 0.0f, 4.0f, 7.0f, 11.99f, 12.0f, 19.0f } } },
            { { { -12.0f, 0.0f, 0.01f, 12.0f }, { -12.0f, 6.99f, 7.0f, 12.0f }, { -12.0f, 5.0f, 7.0f, 12.0f }, { -12.0f, 3.0f, 11.99f, 12.0f },
                { -12.0f, 3.0f, 10.0f, 12.0f }, { -12.0f, 3.0f, 10.0f, 14.0f }, { -12.0f, 3.0f, 10.0f, 17.0f }, { -12.0f, 2.0f, 9.0f, 16.0f },
                { -12.0f, 4.0f, 11.0f, 14.0f }, { -12.0f, 4.0f, 7.0f, 11.0f }, { -12.0f, 4.0f, 7.0f, 12.0f } } },
            pairs, pairs } };
        return table;
    }

    Random dice;
    OneRate bridge;
    Settings goal;
    Moves moves;
    Knobs knobs, moved, panel;
    std::array<Voice, mostNotes> voices {};
    std::array<String, strings> all {};
    Room room;
    Starts starts;
    Notes filtered;
    Sound incoming {};
    std::array<Frame, block> outgoing {};
    std::array<Strike, mostNotes> strikes {};
    std::size_t waiting = 0, place = 0;
    Type type = Type::bars;
    double rate = OneRate::inside;
    int notes = 1, active = 0, turn = 0, chord = 0, untilNext = 0, struckSoFar = 0;
    float root = 48.0f, bend = 0.0f, played = 0.0f, hardness = 1.0f, gate = 0.0f, limitPeak = 0.5f;
};
}
