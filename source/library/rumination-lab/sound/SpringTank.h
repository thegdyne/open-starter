#pragma once

#include "Frame.h"
#include "Glide.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

// A real spring tank, for the drip and the jangle: a long one with two springs, built from measurements of a 4FB3A1B in a Eurorack
// reverb. The recordings and what they showed are in github.com/thegdyne/module-capture, modules/big-room.md. `Spaces.h` has the
// older spring, which plugins use.
//
//   SpringTank tank;
//   tank.prepare (rate);
//   out = tank.tick (in);
//
// How it works, from what was measured:
//   - Sound runs along each spring and bounces off its ends, turned over once each time there and back. One takes 32.2 ms from
//     end to end and the other 40.6.
//   - The higher the pitch the later it arrives, along t = t0 / sqrt (1 - (f / 5950)^2), so nothing gets through above about 5.9 kHz.
//     That is the drip. Two kinds of allpass give it to within a tenth of a millisecond up to 4.6 kHz.
//   - No spring is even. At nine places along each there is a small lump and a small step, and each sends a little of the sound
//     back, the highs more. That scatters the echoes into a haze: the jangle. Where they are and how big were found by search, to
//     match the recording's first half second. They aren't a survey of the real coils.
//   - The tone is the tank's coils and their capacitor: a hump at 250 Hz, falling 12 dB an octave on both sides.
//   - A little dry sound leaks straight across, highs only.
// The spring's own sound comes 2 ms late, on top of its 32, from the filters that take it down to the springs' rate and back.
//
// Only the clean spring so far: what being hit hard does, feedback and knocks aren't in it yet. Mono, as the tank is: both sides
// come out the same. The springs run at about 12 kHz inside, whatever the host's rate, as there is nothing in them above 6.
// It never allocates after prepare, locks or throws.
namespace rumination
{
class SpringTank
{
public:
    struct Settings
    {
        float mix = 1.0f;    // 0 dry, 1 only the spring
        float leak = 1.0f;   // the dry highs that get straight across: 1 as measured, 0 none
    };

    void prepare (double newRate)
    {
        rate = std::clamp (newRate, 8000.0, 384000.0);
        every = std::max<std::size_t> (1, static_cast<std::size_t> (std::lround (rate / 12000.0)));
        const auto slow = rate / static_cast<double> (every);

        // Down to the springs' rate and back up: a sinc with a Kaiser window, 60 dB down from 6.7 kHz.
        const auto length = taps * every;
        down.assign (length, 0.0f);
        in.assign (length, 0.0f);
        const auto bessel = [] (double x) {
            auto sum = 1.0, term = 1.0;
            for (int k = 1; k < 30; ++k)
            {
                term *= x * x / (4.0 * k * k);
                sum += term;
            }
            return sum;
        };
        auto total = 0.0;
        const auto middle = 0.5 * static_cast<double> (length - 1);
        for (std::size_t i = 0; i < length; ++i)
        {
            const auto x = (static_cast<double> (i) - middle) / static_cast<double> (every) * 0.98, side = (static_cast<double> (i) - middle) / (middle + 1.0);
            const auto wave = std::abs (x) < 1.0e-9 ? 1.0 : std::sin (3.141592653589793 * x) / (3.141592653589793 * x);
            down[i] = static_cast<float> (wave * bessel (5.65 * std::sqrt (1.0 - side * side)));
            total += static_cast<double> (down[i]);
        }
        for (auto& v : down)
            v = static_cast<float> (static_cast<double> (v) / total);

        for (std::size_t k = 0; k < coils.size(); ++k)
            coils[k].prepare (measured[k], slow);

        lowEnd.highPass (280.6, 0.769, rate);
        topEnd.lowPass (239.3, 1.369, rate);
        leakBy = 0.0928 * rate / 48000.0 / toneGain;
        step = glideOver (0.02, rate);
        mix.jump();
        leak.jump();
        clear();
    }

    void set (const Settings& s) noexcept
    {
        aim (mix, s.mix, 0.0, 1.0);
        aim (leak, s.leak, 0.0, 4.0);
    }

    void clear() noexcept
    {
        std::fill (in.begin(), in.end(), 0.0f);
        out.fill (0.0f);
        for (auto& c : coils)
            c.clear();
        lowEnd.clear();
        topEnd.clear();
        inAt = outAt = phase = 0;
        before = 0.0;
    }

    Frame tick (Frame x) noexcept
    {
        mix.tick (step);
        leak.tick (step);
        const auto safe = [] (float v) { return isSane (static_cast<double> (v)) ? v : 0.0f; };
        x = { safe (x.left), safe (x.right) };
        const auto mono = 0.5f * (x.left + x.right);

        inAt = inAt == 0 ? in.size() - 1 : inAt - 1;
        in[inAt] = mono;
        if (++phase >= every)
        {
            phase = 0;
            auto sum = 0.0f;
            for (std::size_t i = 0, at = inAt; i < in.size(); ++i)
            {
                sum += down[i] * in[at];
                at = at + 1 == in.size() ? 0 : at + 1;
            }
            outAt = outAt == 0 ? taps - 1 : outAt - 1;
            out[outAt] = coils[0].tick (sum) + coils[1].tick (sum);
        }
        auto wet = 0.0f;
        for (std::size_t k = 0, at = outAt; k < taps; ++k)
        {
            wet += down[k * every + phase] * out[at];
            at = at + 1 == taps ? 0 : at + 1;
        }
        const auto across = static_cast<double> (mono) - before;
        before = static_cast<double> (mono);
        const auto spring = topEnd.tick (lowEnd.tick (static_cast<double> (wet) * static_cast<double> (every))) + leak.now * leakBy * across;
        const auto heard = static_cast<float> (outputGain * spring * mix.now), dry = static_cast<float> (1.0 - mix.now);
        return { dry * x.left + heard, dry * x.right + heard };
    }

private:
    static constexpr std::size_t sections = 10, joins = sections - 1, taps = 24;
    static constexpr double toneGain = 0.5967, outputGain = 1.3582;

    // One spring as it was measured. The numbers of allpasses are from end to end, the delay in samples at 12 kHz.
    struct Measured
    {
        std::size_t gentle, steep;   // allpasses at 0.30 and 0.78
        double delay;
        float level;
        std::array<float, joins> place, lump, bend;
    };
    static constexpr std::array<Measured, 2> measured { {
        { 156, 114, 286, 1.0000f,
          { 0.0461f, 0.1349f, 0.2008f, 0.2014f, 0.2027f, 0.2154f, 0.3602f, 0.4800f, 0.8284f },
          { 0.0707f, 0.1208f, 0.0097f, 0.0392f, 0.2243f, 0.1122f, 0.0356f, 0.2099f, 0.1356f },
          { -0.1010f, 0.0262f, 0.0114f, -0.0117f, 0.0970f, 0.0105f, 0.0004f, 0.0864f, -0.0463f } },
        { 197, 140, 366, 0.8728f,
          { 0.0312f, 0.0648f, 0.3237f, 0.4707f, 0.4871f, 0.4973f, 0.5294f, 0.7288f, 0.9575f },
          { 0.0276f, 0.1809f, 0.0619f, 0.1119f, 0.1429f, 0.2627f, 0.2781f, 0.0306f, 0.0451f },
          { -0.2211f, -0.1014f, 0.0146f, -0.0259f, -0.0791f, 0.0097f, 0.0080f, 0.0046f, 0.0655f } }
    } };
    static constexpr float kept = 0.94499f, dull = 0.06665f;   // what is left after a bounce, and how much duller it is

    class Coil
    {
    public:
        void prepare (const Measured& m, double slow)
        {
            shape = &m;
            // The same length in ms at any rate. The allpasses hold a sound up too, by this many samples in the lows.
            const auto held = static_cast<double> (m.gentle) * (0.7 / 1.3) + static_cast<double> (m.steep) * (0.22 / 1.78);
            const auto whole = (m.delay + held) * slow / 12000.0 - held;
            std::size_t gentle = 0, steep = 0, line = 0;
            for (std::size_t i = 0; i < sections; ++i)
            {
                const auto to = i < joins ? static_cast<double> (m.place[i]) : 1.0;
                const auto upTo = [to] (double all) { return static_cast<std::size_t> (std::lround (to * all)); };
                auto& s = parts[i];
                s.gentle.resize (upTo (static_cast<double> (m.gentle)) - gentle);
                s.steep.resize (upTo (static_cast<double> (m.steep)) - steep);
                s.line.resize (std::max<std::size_t> (1, upTo (whole) - line));
                gentle += s.gentle.size();
                steep += s.steep.size();
                line += s.line.size();
            }
            clear();
        }
        void clear() noexcept
        {
            for (auto& s : parts)
            {
                std::fill (s.gentle.begin(), s.gentle.end(), Both {});
                std::fill (s.steep.begin(), s.steep.end(), Both {});
                std::fill (s.line.begin(), s.line.end(), Both {});
                s.at = 0;
            }
            sumBefore.fill (0.0f);
            moveBefore.fill (0.0f);
            nearEnd = farEnd = 0.0f;
        }
        float tick (float hit) noexcept
        {
            std::array<Both, sections> from, to;
            for (std::size_t i = 0; i < sections; ++i)
                from[i] = parts[i].line[parts[i].at];
            nearEnd += (1.0f - dull) * (from[0].back - nearEnd);
            farEnd += (1.0f - dull) * (from[joins].on - farEnd);
            to[0].on = hit - kept * nearEnd;
            to[joins].back = kept * farEnd;
            // Each join is a step, which sends some of everything back, and a lump just after it, which sends back the highs.
            for (std::size_t j = 0; j < joins; ++j)
            {
                const auto r = from[j].on, l = from[j + 1].back, k = shape->bend[j], c = std::sqrt (1.0f - k * k), g = shape->lump[j];
                const auto h = 1.0f / (1.0f + g), m = h * (sumBefore[j] - (1.0f - g) * moveBefore[j]);
                const auto q = ((h - 1.0f) * c * r + h * l + m) / (1.0f - (h - 1.0f) * k), after = c * r + k * q, move = q + after;
                sumBefore[j] = after + l;
                moveBefore[j] = move;
                to[j + 1].on = move - l;
                to[j].back = c * q - k * r;
            }
            for (std::size_t i = 0; i < sections; ++i)
            {
                auto& s = parts[i];
                auto x = to[i];
                for (auto& z : s.gentle)
                    x = pass (z, 0.30f, x);
                for (auto& z : s.steep)
                    x = pass (z, 0.78f, x);
                s.line[s.at] = x;
                s.at = s.at + 1 >= s.line.size() ? 0 : s.at + 1;
            }
            return shape->level * from[joins].on;
        }

    private:
        // The sound going on to the far end, and the sound coming back.
        struct Both
        {
            float on = 0.0f, back = 0.0f;
        };
        struct Section
        {
            std::vector<Both> gentle, steep, line;
            std::size_t at = 0;
        };
        static Both pass (Both& z, float a, Both x) noexcept
        {
            const Both y { a * x.on + z.on, a * x.back + z.back };
            z = { x.on - a * y.on, x.back - a * y.back };
            return y;
        }
        const Measured* shape = &measured[0];
        std::array<Section, sections> parts;
        std::array<float, joins> sumBefore {}, moveBefore {};
        float nearEnd = 0.0f, farEnd = 0.0f;
    };

    struct Filter
    {
        void highPass (double hz, double q, double rate) noexcept { shape (hz, q, rate, true); }
        void lowPass (double hz, double q, double rate) noexcept { shape (hz, q, rate, false); }
        void clear() noexcept { one = two = 0.0; }
        double tick (double x) noexcept
        {
            const auto y = b0 * x + one;
            one = b1 * x - a1 * y + two;
            two = b0 * x - a2 * y;
            return y;
        }
        void shape (double hz, double q, double rate, bool high) noexcept
        {
            const auto w = 6.283185307179586 * std::min (hz / rate, 0.45), c = std::cos (w), a = std::sin (w) / (2.0 * q), n = 1.0 / (1.0 + a);
            b0 = 0.5 * (high ? 1.0 + c : 1.0 - c) * n;
            b1 = (high ? -2.0 : 2.0) * b0;
            a1 = -2.0 * c * n;
            a2 = (1.0 - a) * n;
        }
        double b0 = 1.0, b1 = 0.0, a1 = 0.0, a2 = 0.0, one = 0.0, two = 0.0;
    };

    double rate = 48000.0, leakBy = 0.0, step = 0.001, before = 0.0;
    std::size_t every = 4, inAt = 0, outAt = 0, phase = 0;
    std::vector<float> down, in;
    std::array<float, taps> out {};
    std::array<Coil, 2> coils;
    Filter lowEnd, topEnd;
    Glide mix { 1.0, 1.0 }, leak { 1.0, 1.0 };
};
}
