#pragma once

#include "../../timelooper/TickMath.h"
#include "../../timelooper/reverbs/SlotStages.h"
#include "Frame.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

// Rumination Lab's reverb spaces: Room, Chamber, Hall, Plate, Spring and Shimmer, each voiced to measure like the
// space it is named for. Built on Jon Dattorro's plate ("Effect Design, Part 1", J. Audio Eng. Soc., 1997), the
// same figure-of-eight tank as Time Looper's, run at the host's rate with one tank and the paper's stereo taps,
// and with one change: in each half of the tank a crossover sets how long the lows, mids and highs ring, so a
// hall's lows outlast its mids and a plate's are shorter, as they measure. A space is a pre-delay, its early
// reflections (the walls), the tank and, for Shimmer, an octave climbing in the tail.
//
// The Spring is its own model, after Välimäki, Parker and Abel, "Parametric spring reverberation effect"
// (J. Audio Eng. Soc., 2010): three springs, each with the drip (stretched allpasses holding back the highs
// under about 4 kHz, so every repeat comes back as a falling chirp) and the jangle (the highs above it,
// dispersed the other way in a shorter loop), and a coil's unevenness smearing each trip.
//
// The targets each space is tuned to are in spacePresets; tests/Library.cpp measures them.
namespace rumination
{
namespace spaces
{
// A delay line at the host rate. read (k) is the sample written k writes ago, 0 the latest.
class Line
{
public:
    void prepare (std::size_t longest)
    {
        std::size_t n = 1;
        while (n < longest + 4)
            n <<= 1;
        buffer.assign (n, 0.0f);
        mask = n - 1;
        at = 0;
    }
    void clear() noexcept { std::fill (buffer.begin(), buffer.end(), 0.0f); }
    void write (float x) noexcept
    {
        at = (at + 1) & mask;
        buffer[at] = x;
    }
    float read (std::size_t ago) const noexcept { return buffer[(at - ago) & mask]; }
    float read (double ago) const noexcept
    {
        const auto whole = static_cast<std::size_t> (ago);
        const auto a = read (whole), b = read (whole + 1);
        return a + (b - a) * static_cast<float> (ago - static_cast<double> (whole));
    }

private:
    std::vector<float> buffer { 0.0f };
    std::size_t mask = 0, at = 0;
};

// What a space is. Times in seconds; decay times are RT60, 60 dB down.
struct Space
{
    double preDelay = 0.0;
    double lowRt = 2.0, midRt = 2.0, highRt = 1.0;   // below 250 Hz, the middle, above 3 kHz
    double size = 1.0;                                // the tank: 1 is the paper's plate
    double inputHz = 9000.0;                          // the input's top end
    double diffusion = 1.0;                           // the input diffusers: 1 is the paper's
    double wobble = 1.0;                              // the tank's slow pitch drift: 1 is the paper's 16 samples
    double width = 1.0;                               // stereo: 0 mono, 1 the plate's own
    // The walls: first reflections spread from earlyFrom to earlyTo seconds, count of them, louder the earlier.
    double early = 0.0, earlyFrom = 0.0, earlyTo = 0.0;
    int earlyCount = 0;
    double tank = 1.0;                                // how loud the tail is against the reflections
    double level = 1.0;                               // output trim, so every space is as loud
    bool spring = false;
};

// The decay times below are set so each space measures as its target (tests/Library.cpp checks them), and the
// levels so every space is as loud. Targets, from how these spaces measure:
// - Room: a live room about 5 x 4 x 3 m. Reflections from the first millisecond, dense by 20 ms; RT60 about
//   0.5 s, the lows a little longer, the highs gone in 0.3 s.
// - Chamber: a hard-walled echo chamber (Capitol, Abbey Road). A short gap, strong dense reflections; 1.6 s,
//   flat in the lows, the highs dying sooner.
// - Hall: a concert hall. A clear 20 ms gap, sparse reflections out to 80 ms, wide; 2.1 s in the middle, the
//   lows 1.25 times that, the highs about half.
// - Plate: an EMT 140 at a medium damper. No gap, no walls, dense at once and bright; 2.4 s in the middle and
//   highs, the lows shorter (a plate's lows die first).
// - Spring: a long Accutronics tank (two springs, about 33 and 41 ms a trip). Band-limited to about 90 Hz to
//   4.5 kHz, about 2.5 s, every repeat a falling chirp.
// - Shimmer: a long, bright tail (8 s) in which part of every trip round the tank is shifted up an octave,
//   so the octaves overtake the note within a second and a second octave follows; the shimmer setting sets
//   how fast.
inline constexpr std::size_t count = 7;   // 0 is Pedal, the old voicing, played by Reverb.h
inline Space spacePreset (std::size_t type) noexcept
{
    Space s;
    switch (type)
    {
        case 1:   // Room
            s = { 0.0, 0.741, 0.444, 0.236, 0.28, 7000.0, 0.9, 0.6, 0.8, 0.85, 0.0007, 0.022, 14, 0.55, 0.934, false };
            break;
        case 2:   // Chamber
            s = { 0.006, 1.465, 1.578, 0.936, 0.75, 8000.0, 1.0, 0.8, 0.85, 0.55, 0.0008, 0.03, 12, 0.85, 0.936, false };
            break;
        case 3:   // Hall
            s = { 0.020, 2.388, 2.035, 1.080, 1.55, 7000.0, 1.0, 1.2, 1.0, 0.4, 0.0008, 0.065, 8, 1.0, 0.911, false };
            break;
        case 4:   // Plate
            s = { 0.0, 1.365, 2.411, 1.997, 1.0, 16000.0, 1.0, 1.0, 1.0, 0.0, 0.0, 0.0, 0, 1.0, 0.692, false };
            break;
        case 5:   // Spring
            s.spring = true;
            s.lowRt = s.midRt = 2.585;
            s.level = 1.88;
            break;
        case 6:   // Shimmer
            s = { 0.015, 5.0, 8.0, 7.0, 1.6, 14000.0, 1.0, 1.3, 1.0, 0.2, 0.0008, 0.05, 6, 1.0, 0.72, false };
            break;
        default:
            break;
    }
    return s;
}

// A one-pole low-pass's step for a corner at hz.
inline float onePole (double hz, double rate) noexcept { return static_cast<float> (1.0 - std::exp (-6.283185307179586 * hz / rate)); }

// Dattorro's tank, with a three-band decay in each half.
class Tank
{
public:
    static constexpr double paperRate = 29761.0, largest = 3.2;

    void prepare (double newRate)
    {
        rate = newRate;
        const auto most = [&] (double paper) { return static_cast<std::size_t> (paper * rate / paperRate * largest) + 64; };
        for (std::size_t i = 0; i < 4; ++i)
            input[i].prepare (static_cast<std::size_t> (inputLength[i] * rate / paperRate) + 8);
        for (std::size_t i = 0; i < 4; ++i)
        {
            halfA[i].prepare (most (lengthA[i]));
            halfB[i].prepare (most (lengthB[i]));
        }
        step = 6.283185307179586 * 1.0 / rate;   // the wobble: about 1 Hz, as in the paper
        glide = 1.0 - std::exp (-1.0 / (0.1 * rate));   // Size moves over about 0.1 s
        clear();
    }

    void clear() noexcept
    {
        for (auto& l : input)
            l.clear();
        for (auto& l : halfA)
            l.clear();
        for (auto& l : halfB)
            l.clear();
        bandwidth = 0.0f;
        for (auto* b : { &bandsA, &bandsB })
            b->low.z1 = b->low.z2 = b->high.z1 = b->high.z2 = 0.0;
        outA = outB = 0.0f;
        fresh = true;
        octave.clear();
        carriedB = carriedUp = 0.0f;
    }

    // size is the tank's scale; rt in seconds; frozen holds the tail.
    void set (double size, double lowRt, double midRt, double highRt, double inputHz, double diffusion, double wobble, bool frozen) noexcept
    {
        targetScale = std::clamp (size, 0.25, largest);
        if (fresh)
        {
            scale = targetScale;   // a new space starts at its size; a change of Size glides
            fresh = false;
        }
        const auto ratio = rate / paperRate;
        // One half's trip, in seconds, at the target size.
        const auto half = (lengthA[0] + lengthA[1] + lengthA[2] + lengthA[3]) * ratio * targetScale / rate;
        const auto gain = [&] (double rt) { return frozen ? 1.0f : static_cast<float> (std::min (0.9995, std::pow (10.0, -3.0 * half / std::max (rt, 0.05)))); };
        gLow = gain (lowRt);
        gMid = gain (midRt);
        gHigh = gain (highRt);
        for (auto* bands : { &bandsA, &bandsB })
        {
            bands->low.set (true, 250.0, gLow / gMid, rate);
            bands->high.set (false, 3000.0, gHigh / gMid, rate);
        }
        bw = frozen ? 0.0f : onePole (inputHz, rate);
        hold = frozen;
        const auto d = static_cast<float> (std::clamp (diffusion, 0.0, 1.13));
        for (std::size_t i = 0; i < 4; ++i)
            inputGain[i] = inputGainFull[i] * d;
        diffusion1 = std::min (0.85f, 0.7f * d);
        diffusion2 = std::clamp (std::sqrt (gMid) + 0.15f, 0.25f, 0.5f) * std::min (1.0f, d);
        excursion = static_cast<float> (16.0 * ratio * wobble);
    }

    // How much of every trip climbs an octave (Shimmer); 0 for none.
    void setClimb (float amount) noexcept { climb = std::clamp (amount, 0.0f, 0.6f); }
    static constexpr float shifterMakeUp = 1.33f;   // the octave shifter's grains lose about 2.5 dB a pass

    // Mono in; the plate's left and right out.
    void tick (float in, float& left, float& right) noexcept
    {
        scale += glide * (targetScale - scale);
        const auto ratio = rate / paperRate * scale;
        phase += step;
        if (phase > 6.283185307179586)
            phase -= 6.283185307179586;
        const auto wobA = static_cast<float> (std::sin (phase)) * excursion, wobB = static_cast<float> (std::cos (phase)) * excursion;

        bandwidth += bw * ((hold ? 0.0f : in) - bandwidth);
        auto x = bandwidth;
        for (std::size_t i = 0; i < 4; ++i)
            x = allpass (input[i], x, inputLength[i] * rate / paperRate, inputGain[i]);

        const auto len = [&] (double paper) { return std::max (2.0, paper * ratio); };
        const auto feedA = safety (x + outB), feedB = safety (x + outA);

        auto a = allpass (halfA[0], feedA, len (lengthA[0]) + wobA, -diffusion1, true);
        a = delay (halfA[1], a, len (lengthA[1]));
        a = bandsA.tick (a, gMid);
        if (climb > 0.0f)
        {
            // Shimmer: part of every trip is shifted up an octave, so the tail climbs, trip by trip.
            float ua = 0.0f, ub = 0.0f;
            octave.tick (a, carriedB, ua, ub);
            a = (1.0f - climb) * a + climb * shifterMakeUp * ua;
            carriedUp = shifterMakeUp * ub;
        }
        a = allpass (halfA[2], a, len (lengthA[2]), diffusion2);
        outA = delay (halfA[3], a, len (lengthA[3]));

        auto b = allpass (halfB[0], feedB, len (lengthB[0]) + wobB, -diffusion1, true);
        b = delay (halfB[1], b, len (lengthB[1]));
        b = bandsB.tick (b, gMid);
        if (climb > 0.0f)
        {
            carriedB = b;
            b = (1.0f - climb) * b + climb * carriedUp;
        }
        b = allpass (halfB[2], b, len (lengthB[2]), diffusion2);
        outB = delay (halfB[3], b, len (lengthB[3]));

        // The paper's output taps (Table 2), scaled with the tank.
        const auto at = [&] (double paper) { return static_cast<std::size_t> (std::max (1.0, paper * ratio)); };
        left = halfB[1].read (at (266.0)) + halfB[1].read (at (2974.0)) - halfB[2].read (at (1913.0)) + halfB[3].read (at (1996.0))
               - halfA[1].read (at (1990.0)) - halfA[2].read (at (187.0)) - halfA[3].read (at (1066.0));
        right = halfA[1].read (at (353.0)) + halfA[1].read (at (3627.0)) - halfA[2].read (at (1228.0)) + halfA[3].read (at (2673.0))
                - halfB[1].read (at (2111.0)) - halfB[2].read (at (335.0)) - halfB[3].read (at (121.0));
        left *= 0.6f;
        right *= 0.6f;
    }

private:
    // A shelf (RBJ's cookbook): gain at one end, unity at the other, so a band's gain is exact.
    struct Shelf
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1 = 0, z2 = 0;
        void set (bool low, double hz, double gain, double sampleRate) noexcept
        {
            const auto A = std::sqrt (std::max (gain, 1e-6)), w = 6.283185307179586 * hz / sampleRate, c = std::cos (w);
            const auto alpha = std::sin (w) / 2.0 * std::sqrt (2.0), r = 2.0 * std::sqrt (A) * alpha;
            double n0, n1, n2, d0, d1, d2;
            if (low)
            {
                n0 = A * ((A + 1) - (A - 1) * c + r); n1 = 2 * A * ((A - 1) - (A + 1) * c); n2 = A * ((A + 1) - (A - 1) * c - r);
                d0 = (A + 1) + (A - 1) * c + r; d1 = -2 * ((A - 1) + (A + 1) * c); d2 = (A + 1) + (A - 1) * c - r;
            }
            else
            {
                n0 = A * ((A + 1) + (A - 1) * c + r); n1 = -2 * A * ((A - 1) + (A + 1) * c); n2 = A * ((A + 1) + (A - 1) * c - r);
                d0 = (A + 1) - (A - 1) * c + r; d1 = 2 * ((A - 1) - (A + 1) * c); d2 = (A + 1) - (A - 1) * c - r;
            }
            b0 = n0 / d0; b1 = n1 / d0; b2 = n2 / d0; a1 = d1 / d0; a2 = d2 / d0;
        }
        float tick (float x) noexcept
        {
            const auto y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return static_cast<float> (y);
        }
    };
    // In each half: how long the lows, mids and highs ring. The mids' gain per trip through the half, and a low
    // shelf (250 Hz) and a high shelf (3 kHz) taking the lows and highs to theirs.
    struct Bands
    {
        Shelf low, high;
        float tick (float x, float gm) noexcept { return gm * high.tick (low.tick (x)); }
    };

    // Only the two that wobble read between samples, as in the paper: reading between them dulls the highs a
    // little on every pass, by an amount that depends on the rate.
    static float allpass (Line& line, float in, double length, float gain, bool moving = false) noexcept
    {
        const auto back = std::max (1.0, length) - 1.0;
        const auto delayed = moving ? line.read (back) : line.read (static_cast<std::size_t> (std::lround (back)));
        const auto v = in + gain * delayed;
        line.write (v);
        return delayed - gain * v;
    }
    static float delay (Line& line, float in, double length) noexcept
    {
        const auto out = line.read (static_cast<std::size_t> (length) - 1);
        line.write (in);
        return out;
    }
    static float safety (float x) noexcept
    {
        const auto size = std::abs (x);
        if (size <= 0.6f)
            return x;
        const auto bent = 0.6f + 0.4f * std::tanh ((size - 0.6f) / 0.4f);
        return x < 0.0f ? -bent : bent;
    }

    static constexpr std::array<double, 4> inputLength { 142.0, 107.0, 379.0, 277.0 };
    static constexpr std::array<float, 4> inputGainFull { 0.75f, 0.75f, 0.625f, 0.625f };
    static constexpr std::array<double, 4> lengthA { 672.0, 4453.0, 1800.0, 3720.0 };
    static constexpr std::array<double, 4> lengthB { 908.0, 4217.0, 2656.0, 3163.0 };

    double rate = 48000.0, scale = 1.0, targetScale = 1.0, phase = 0.0, step = 0.0, glide = 0.0002;
    bool fresh = true;
    std::array<Line, 4> input, halfA, halfB;
    Bands bandsA, bandsB;
    std::array<float, 4> inputGain {};
    float bandwidth = 0.0f, bw = 0.5f, outA = 0.0f, outB = 0.0f;
    float gLow = 0.5f, gMid = 0.5f, gHigh = 0.5f;
    float diffusion1 = 0.7f, diffusion2 = 0.5f, excursion = 0.0f;
    bool hold = false;
    timelooper::slot::OctaveShimmer octave;
    float climb = 0.0f, carriedB = 0.0f, carriedUp = 0.0f;
};

// The walls: count reflections between from and to seconds, louder the earlier, alternately off the left and the
// right wall, each a little darker than the last. Fixed by a seed, so a space always sounds the same.
class Walls
{
public:
    static constexpr std::size_t most = 16;

    void prepare (double newRate)
    {
        rate = newRate;
        line.prepare (static_cast<std::size_t> (0.2 * rate * 2.0));
    }
    void clear() noexcept
    {
        line.clear();
        dark = 0.0f;
    }

    void set (double level, double from, double to, int howMany, double size, double darkHz) noexcept
    {
        n = static_cast<std::size_t> (std::clamp (howMany, 0, static_cast<int> (most)));
        std::uint32_t seed = 0x9e3779b9u;
        for (std::size_t i = 0; i < n; ++i)
        {
            seed = seed * 1664525u + 1013904223u;
            const auto jitter = (static_cast<double> (seed >> 8) / 16777216.0 - 0.5) * 0.6;
            const auto along = (static_cast<double> (i) + 0.5 + jitter) / static_cast<double> (n);
            const auto t = (from + (to - from) * along * along) * size;   // closer together early
            taps[i] = std::max (1.0, t * rate);
            const auto g = static_cast<float> (level * std::pow (0.82, static_cast<double> (i)));
            const auto side = (i % 2 == 0) ? 1.0f : 0.35f;
            gainL[i] = g * side;
            gainR[i] = g * (1.35f - side);
        }
        darkStep = onePole (darkHz, rate);
    }

    void tick (float in, float& left, float& right) noexcept
    {
        dark += darkStep * (in - dark);
        line.write (dark);
        left = right = 0.0f;
        for (std::size_t i = 0; i < n; ++i)
        {
            const auto v = line.read (taps[i]);
            left += gainL[i] * v;
            right += gainR[i] * v;
        }
    }

private:
    double rate = 48000.0;
    Line line;
    std::array<double, most> taps {};
    std::array<float, most> gainL {}, gainR {};
    std::size_t n = 0;
    float dark = 0.0f, darkStep = 0.5f;
};

// One spring, after Välimäki, Parker and Abel. Two loops share its input:
// - the drip: every trip goes through 100 stretched allpasses that hold back the highs under about 4.3 kHz,
//   so each repeat comes back as a falling chirp;
// - the jangle: above 5.5 kHz, 120 plain allpasses dispersing the other way, in a shorter loop of its own,
//   quieter: the metallic shimmer over the top.
// A slow random wobble in the length smears every trip, as a real coil's unevenness does.
class Spring
{
public:
    static constexpr std::size_t stages = 100, highStages = 120;
    static constexpr std::size_t widest = 16;   // the most an allpass is stretched

    void prepare (double newRate, double tripSeconds, std::uint32_t seed)
    {
        rate = newRate;
        trip = tripSeconds;
        random = seed;
        // Stretched so the chirps sit under about 4.3 kHz.
        stretch = std::clamp<std::size_t> (static_cast<std::size_t> (std::lround (rate / (2.0 * 4300.0))), 1, widest);
        loop.prepare (static_cast<std::size_t> (0.09 * rate * 2.0));
        highLoop.prepare (static_cast<std::size_t> (0.05 * rate * 2.0));
        lowStep = onePole (5200.0, rate);
        splitStep = onePole (5500.0, rate);
        wobbleStep = onePole (3.0, rate);
        clear();
    }
    void clear() noexcept
    {
        loop.clear();
        highLoop.clear();
        for (auto& s : xs)
            s.fill (0.0f);
        for (auto& s : ys)
            s.fill (0.0f);
        highX.fill (0.0f);
        highY.fill (0.0f);
        at = 0;
        low = dc = back = highBack = wobble = wobbleTarget = 0.0f;
        split.fill (0.0f);
        untilWobble = 0;
    }

    void set (double rt, double size, bool frozen, float jangleBy = 1.0f) noexcept
    {
        const auto t = trip * std::sqrt (size);
        length = std::max (8.0, t * rate);
        highLength = std::max (8.0, t / 2.3 * rate);
        gain = frozen ? 1.0f : static_cast<float> (std::pow (10.0, -3.0 * t / std::max (rt, 0.1)));
        highGain = frozen ? 1.0f : static_cast<float> (std::pow (10.0, -3.0 * t / 2.3 / std::max (rt * 0.6, 0.1)));
        hold = frozen;
        jangle = jangleLevel * jangleBy;
    }

    float tick (float in) noexcept
    {
        const auto fed = hold ? 0.0f : 0.5f * in;

        // The drip. y[n] = a x[n] + x[n-K] - a y[n-K]: each stage holds the highs under 4.3 kHz back.
        auto x = fed + gain * back;
        const auto k = (at + 1) % stretch;
        for (std::size_t i = 0; i < stages; ++i)
        {
            const auto y = dripCoefficient * x + xs[i][k] - dripCoefficient * ys[i][k];
            xs[i][k] = x;
            ys[i][k] = y;
            x = y;
        }
        at = k;
        const auto drip = x;
        low += lowStep * (x - low);   // a little darker on every trip
        const auto shaped = low - dc;
        dc += 0.0005f * shaped;
        loop.write (std::tanh (shaped));

        // The jangle: only what is above 4.3 kHz, through allpasses that disperse the other way.
        auto above = fed;   // four one-pole high-passes at 5.5 kHz: the drip keeps everything under it
        for (auto& state : split)
        {
            state += splitStep * (above - state);
            above -= state;
        }
        auto h = above + highGain * highBack;
        for (std::size_t i = 0; i < highStages; ++i)
        {
            const auto y = jangleCoefficient * h + highX[i] - jangleCoefficient * highY[i];
            highX[i] = h;
            highY[i] = y;
            h = y;
        }
        highLoop.write (std::tanh (h));

        // The coil's unevenness: the length wanders by up to about 0.3 ms, slowly.
        if (untilWobble-- <= 0)
        {
            random = random * 1664525u + 1013904223u;
            wobbleTarget = (static_cast<float> (random >> 8) / 16777216.0f - 0.5f) * 0.0006f * static_cast<float> (rate);
            untilWobble = static_cast<int> (0.05 * rate);
        }
        wobble += wobbleStep * (wobbleTarget - wobble);
        back = loop.read (length + static_cast<double> (wobble));
        highBack = highLoop.read (highLength + 0.5 * static_cast<double> (wobble));
        return drip + jangle * h;
    }

private:
    static constexpr float dripCoefficient = 0.7f, jangleCoefficient = -0.6f, jangleLevel = 0.22f;
    double rate = 48000.0, trip = 0.035, length = 1600.0, highLength = 700.0;
    std::size_t stretch = 6, at = 0;
    Line loop, highLoop;
    std::array<std::array<float, widest>, stages> xs {}, ys {};
    std::array<float, highStages> highX {}, highY {};
    float jangle = jangleLevel, gain = 0.9f, highGain = 0.9f, lowStep = 0.4f, splitStep = 0.4f, wobbleStep = 0.001f;
    float low = 0.0f, dc = 0.0f, back = 0.0f, highBack = 0.0f, wobble = 0.0f, wobbleTarget = 0.0f;
    std::array<float, 4> split {};
    std::uint32_t random = 1;
    int untilWobble = 0;
    bool hold = false;
};

// A long tank's three springs, a little different in length, band-limited as its pickup is.
class Springs
{
public:
    void prepare (double newRate)
    {
        rate = newRate;
        springs[0].prepare (rate, 0.0331, 11u);
        springs[1].prepare (rate, 0.0373, 23u);
        springs[2].prepare (rate, 0.0413, 37u);
        lowCut = onePole (90.0, rate);
        topCut = onePole (6500.0, rate);
        clear();
    }
    void clear() noexcept
    {
        for (auto& s : springs)
            s.clear();
        lowL = lowR = topL = topR = top2L = top2R = 0.0f;
    }
    void set (double rt, double size, bool frozen, double topHz, float jangleBy) noexcept
    {
        for (auto& s : springs)
            s.set (rt, size, frozen, jangleBy);
        topCut = onePole (std::min (topHz, rate * 0.45), rate);
    }
    void tick (float in, float& outL, float& outR) noexcept
    {
        const auto a = springs[0].tick (in), b = springs[1].tick (in), c = springs[2].tick (in);
        const auto l = a + 0.5f * b, r = c + 0.5f * b;
        lowL += lowCut * (l - lowL);
        lowR += lowCut * (r - lowR);
        topL += topCut * ((l - lowL) - topL);   // the pickup's top end, two poles
        topR += topCut * ((r - lowR) - topR);
        top2L += topCut * (topL - top2L);
        top2R += topCut * (topR - top2R);
        outL = 0.67f * top2L;
        outR = 0.67f * top2R;
    }

private:
    std::array<Spring, 3> springs;
    double rate = 48000.0;
    float lowCut = 0.01f, topCut = 0.5f, lowL = 0.0f, lowR = 0.0f, topL = 0.0f, topR = 0.0f, top2L = 0.0f, top2R = 0.0f;
};
}

// A space, from its preset, moved by the player's Size, Decay, Hi Cut and Pre-delay.
class Spaces
{
public:
    struct Settings
    {
        float size = 1.0f, decay = 1.0f;   // times the space's own
        float preDelayMs = -1.0f;          // below 0: the space's own
        float highCut = 0.5f;              // Bright: 0 dark (about 1.2 kHz), 0.5 the space's own, 1 fully open
        float shimmer = 0.4f;              // the Shimmer space only
        int type = 3;
        bool freeze = false;
    };

    void prepare (double newRate)
    {
        rate = newRate;
        tank.prepare (rate);
        walls.prepare (rate);
        springs.prepare (rate);
        pre.prepare (static_cast<std::size_t> (0.2 * rate));
        set (settings);
    }

    void set (const Settings& s) noexcept
    {
        settings = s;
        const auto type = static_cast<std::size_t> (std::clamp (s.type, 1, static_cast<int> (spaces::count) - 1));
        if (type != current)
        {
            tank.clear();
            walls.clear();
            springs.clear();
            current = type;
        }
        space = own ? custom : spaces::spacePreset (type);
        const auto size = std::clamp (static_cast<double> (s.size), 0.5, 2.0);
        const auto decay = std::clamp (static_cast<double> (s.decay), 0.25, 4.0);
        // Bright: the middle is the space's own. Down, the top end closes to about 1.2 kHz and the highs die
        // quickly; up, it opens fully and the highs ring as long as the mids.
        const auto k = std::clamp (static_cast<double> (s.highCut), 0.0, 1.0);
        const auto toward = [k] (double mine, double dark, double open) {
            return k < 0.5 ? mine * std::pow (dark / mine, 1.0 - 2.0 * k) : mine * std::pow (open / mine, 2.0 * k - 1.0);
        };
        const auto mid = space.midRt * decay;
        const auto high = std::min (toward (space.highRt * decay, 0.15 * mid, mid), mid * 1.05);
        if (space.spring)
            springs.set (mid, size, s.freeze, toward (6500.0, 2500.0, 14000.0), static_cast<float> (toward (1.0, 0.2, 2.2)));
        else
            tank.set (space.size * size, space.lowRt * decay, mid, high, std::min (toward (space.inputHz, 1200.0, 20000.0), rate * 0.45), space.diffusion, space.wobble, s.freeze);
        walls.set (s.freeze ? 0.0 : space.early, space.earlyFrom, space.earlyTo, space.earlyCount, size, std::min (toward (6000.0, 1500.0, 18000.0), rate * 0.45));
        preDelay = std::clamp ((s.preDelayMs < 0.0f ? space.preDelay : s.preDelayMs / 1000.0) * rate, 0.0, 0.19 * rate);
        tank.setClimb (type == 6 ? 0.12f + 0.4f * std::clamp (s.shimmer, 0.0f, 1.0f) : 0.0f);
    }

    // A pedal's own space in place of the type's (Settings still move it); none to go back to the types.
    void use (const spaces::Space* chosen) noexcept
    {
        own = chosen != nullptr;
        if (own)
            custom = *chosen;
        set (settings);
    }

    Frame tick (Frame in) noexcept
    {
        const auto mono = 0.5f * (in.left + in.right);
        pre.write (mono);
        const auto late = preDelay >= 1.0 ? pre.read (preDelay - 1.0) : mono;
        float l = 0.0f, r = 0.0f;
        if (space.spring)
            springs.tick (late, l, r);
        else
        {
            tank.tick (late, l, r);
            const auto w = static_cast<float> (space.width);
            const auto mid = 0.5f * (l + r), side = 0.5f * (l - r) * w;
            l = static_cast<float> (space.tank) * (mid + side);
            r = static_cast<float> (space.tank) * (mid - side);
            float wl = 0.0f, wr = 0.0f;
            walls.tick (late, wl, wr);
            l += wl;
            r += wr;
        }
        const auto level = static_cast<float> (space.level);
        return { level * l, level * r };
    }

private:
    double rate = 48000.0, preDelay = 0.0;
    Settings settings;
    spaces::Space space, custom;
    std::size_t current = 0;
    bool own = false;
    spaces::Tank tank;
    spaces::Walls walls;
    spaces::Springs springs;
    spaces::Line pre;

};
}
