#pragma once

#include "Frame.h"
#include "Glide.h"
#include "Random.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

// A reverb to play like an instrument, and not a room. Built from measurements of a hardware reverb module: a computer turned its
// knobs, played clicks, tones and sweeps through it and recorded what came back. The code is our own.
// Reverb.h is for rooms. Played on sketch/wash.html.
//
//   Size   0 to 1: one step of the echoes, 4 to 336 ms. The first echo comes after two steps
//   Dense  0 every echo lands on the beat of Size. Up, the same echoes come sooner, each by its own amount, and part into a reverb.
//          It adds none and blurs none, and takes about four seconds to settle
//   Regen  0 a few repeats. From 0.5 to 0.65 the tail never fades. Above that it grows, into the ceiling
//   Tone   -1 takes the highs out on every trip, 1 the lows, 0 nothing
//   Index  the delays move: 1 a smooth wobble, -1 a wandering that comes round again every few seconds, 0 still
//   Speed  how fast they move. It gets no faster past the middle
//   Mix    0 dry, 1 wet
//   Style  limit, distort, or shimmer: an octave up that builds as the tail goes round
//   Change what the tail does when Size or Dense moves: blend, glide (bends the pitch, as tape does) or jump
//   Hold   shuts the input, drops in a short burst of noise and turns the feedback right up, for as long as it is held
//
//   wash.prepare (rate, random.stream ("wash"));
//   wash.set ({ .size = 0.5, .regen = 0.3 });      // as often as you like
//   out = wash.tick (in);
//
// Sockets: sound in and out. For movement, set it again with the movement added.
//
// How it works. Sixteen delays feed each other through a mix that neither adds nor loses level. Each side goes in at its own place
// and comes out at its own place, so the first echo has been through two delays. Between samples the delays are read along a
// straight line, which is what takes the highs off the tail, a little on every trip, as on the module.
namespace rumination
{
class Wash
{
public:
    enum Style { limit, distort, shimmer };
    enum Change { blend, glide, jump };
    struct Settings
    {
        double size = 0.5, dense = 0.0, regen = 0.3, tone = 0.0, index = 0.0, speed = 0.5, mix = 0.5;
        int style = limit, change = glide;
        bool hold = false;
    };

    // One step of the echoes, as measured at 17 places on the knob.
    static double secondsOf (double size) noexcept
    {
        static constexpr double ms[] { 3.81, 4.55, 8.01, 14.06, 22.75, 34.09, 48.09, 65.3, 84.86, 106.7, 131.37, 158.7, 188.67, 222.35, 257.71, 295.72, 336.38 };
        return 0.001 * along (ms, std::clamp (size, 0.0, 1.0));
    }
    // What is left after each delay.
    static double feedbackOf (double regen) noexcept
    {
        static constexpr double dB[] { -9.35, -9.3, -8.75, -7.4, -4.85, -1.45, -0.72, -0.37, -0.18, -0.06, 0.0, 0.0, 0.0, 0.0, 0.17, 0.33, 0.47, 0.57, 0.64, 0.67, 0.68 };
        return std::pow (10.0, 0.05 * along (dB, std::clamp (regen, 0.0, 1.0)));
    }
    static double wobblesOf (double speed) noexcept
    {
        static constexpr double hz[] { 3.43, 4.39, 5.46, 6.67, 8.03, 9.54, 11.15, 12.83, 14.64, 15.53, 15.53, 15.53, 15.53, 15.53, 15.53, 15.53, 15.53 };
        return along (hz, std::clamp (speed, 0.0, 1.0));
    }

    void prepare (double newRate, Random random = Random {})
    {
        rate = newRate;
        noise = random.stream ("hold");
        auto places = random.stream ("wander");
        for (auto& w : wandering)
            w = places.between (-1.0, 1.0);
        for (auto& l : delay)
            l.prepare (static_cast<std::size_t> (0.45 * rate) + 64);
        climbLine.prepare (static_cast<std::size_t> (0.1 * rate) + 64);
        window = 2 * static_cast<std::size_t> (0.04 * rate);
        clear();
        turn = 0.0;
        fresh = true;
        count = 0;
    }

    void clear() noexcept
    {
        for (auto& l : delay)
            l.clear();
        climbLine.clear();
        poles = {};
        sub = peak = {};
        base = round = {};
        climbA = climbB = lowA = lowB = loud = burst = soft = 0.0;
        guard = 1.0;
        climbAt = 0;
    }

    void set (const Settings& s) noexcept
    {
        aim (size, s.size, 0.0, 1.0);
        aim (dense, s.dense, 0.0, 1.0);
        aim (regen, s.regen, 0.0, 1.0);
        aim (tone, s.tone, -1.0, 1.0);
        aim (index, s.index, -1.0, 1.0);
        aim (speed, s.speed, 0.0, 1.0);
        aim (mix, s.mix, 0.0, 1.0);
        dirt.to = s.style == distort ? 1.0 : 0.0;
        climb.to = s.style == shimmer ? 1.0 : 0.0;
        change = s.change;
        if (s.hold && held.to < 0.5)
            burst = 1.0;
        held.to = s.hold ? 1.0 : 0.0;
    }

    double level() const noexcept { return loud; }
    double holdsBack() const noexcept { return guard; }

    Frame tick (Frame in) noexcept
    {
        if (delay[0].data.size() < 2)
            return in;   // not prepared
        if (count == 0)
            work();
        count = (count + 1) % tickSamples;

        const auto safe = [] (float v) { return isSane (v) ? std::clamp (static_cast<double> (v), -4.0, 4.0) : 0.0; };
        const auto dryL = safe (in.left), dryR = safe (in.right);
        held.tick (quick);
        const auto open = 1.0 - held.now;
        auto inL = dryL * open, inR = dryR * open;
        if (burst > 1.0e-4)
        {
            soft += (noise.between (-1.0, 1.0) - soft) * softStep;
            inL += soft * burst * burstLevel;
            inR += soft * burst * burstLevel;
            burst *= burstFade;
        }

        // Out of the delays.
        moved += movedStep;
        gain.tick (quick);
        if (fading > 0.0)
            fading = std::max (0.0, fading - fadeStep);
        std::array<double, lines> x;
        for (std::size_t i = 0; i < lines; ++i)
        {
            length[i] += lengthStep[i];
            auto v = read (delay[i], length[i] + moved);
            if (fading > 0.0)
                v += (read (delay[i], before[i] + moved) - v) * fading;
            x[i] = v * gain.now;
        }

        if (climb.now > 1.0e-4)
        {
            // Heard after one delay, as on the module, and on the right first.
            auto heard = 0.0;
            for (std::size_t i = 0; i < lines; ++i)
                heard += x[i] * hears[i];
            const auto risen = up (heard) * climb.now * climbShare;
            for (std::size_t i = 0; i < lines; ++i)
                x[i] += risen * says[i];
        }

        auto wetL = 0.0, wetR = 0.0;
        for (std::size_t i = 0; i < lines; ++i)
        {
            wetL += x[i] * outOf[i];
            wetR += x[i] * outOf[lines + i];
        }

        // The mix, the new sound, Tone, and the ceiling.
        std::array<double, lines> y;
        auto energy = 0.0;
        for (std::size_t i = 0; i < lines; ++i)
        {
            auto v = 0.0;
            const auto* m = &even[i * lines];
            for (std::size_t k = 0; k < lines; ++k)
                v += m[k] * x[k];
            v = v * keep + into[i] * inL + into[lines + i] * inR;
            if (darker || thinner)
            {
                // Two poles, as flat as they go (a state variable filter, after Simper).
                auto& a = poles[i][0];
                auto& b = poles[i][1];
                const auto high = (v - (damp + bend) * a - b) * under;
                const auto band = bend * high + a, low = bend * band + b;
                a = bend * high + band;
                b = bend * band + low;
                v += ((darker ? low : high) - v) * much;
            }
            sub[i] += (v - sub[i]) * subStep;
            y[i] = v - sub[i];
            energy = std::max (energy, std::abs (y[i]));
        }
        loud += (energy - loud) * (energy > loud ? 1.0 : release);
        guard = 1.0;
        for (std::size_t i = 0; i < lines; ++i)
        {
            // Each delay has a ceiling of its own, so a loud note takes room from the rest and new sound from old.
            const auto tall = std::abs (y[i]);
            peak[i] = tall > peak[i] ? tall : peak[i] + (tall - peak[i]) * release;
            const auto room = peak[i] > most ? most / peak[i] : 1.0;
            guard = std::min (guard, room);
            auto v = y[i] * (room + (1.0 - room) * dirt.now);
            if (dirt.now > 0.0)
                v += (std::tanh (v * push) / push - v) * dirt.now;
            v = std::abs (v) > 3.0 ? std::copysign (3.0 + std::tanh (std::abs (v) - 3.0), v) : v;   // never reached in use
            delay[i].write (static_cast<float> (v));
        }

        wetL *= wetLevel * (1.0 - 0.316 * dirt.now);
        wetR *= wetLevel * (1.0 - 0.316 * dirt.now);
        // The module's output lets nothing under 15 Hz past, and rounds off the very top.
        for (auto* v : { &wetL, &wetR })
        {
            const auto side = static_cast<std::size_t> (v == &wetL ? 0 : 1);
            base[side] += (*v - base[side]) * baseStep;
            const auto was = round[side];
            round[side] += (*v - base[side] - was) * roundStep;
            *v = 0.52 * round[side] + 0.48 * was;
        }
        mix.tick (slow);
        const auto angle = mix.now * std::numbers::pi * 0.5, dry = std::cos (angle), wet = std::sin (angle);
        return { static_cast<float> (dryL * dry + wetL * wet), static_cast<float> (dryR * dry + wetR * wet) };
    }

private:
    static constexpr std::size_t lines = 16, wanders = 96;
    // Found by search: the wiring that gives the measured echoes. The first two rounds are theirs, the third nearly.
    static constexpr double wiring[lines * lines] {
        0.20518, 0.06336, 0.42915, 0.15639, 0.34140, -0.01149, 0.21289, -0.46301, -0.16176, -0.39720, 0.14939, 0.06570, 0.17609, 0.14803, -0.27465, -0.17306,
        0.55379, -0.08629, -0.14557, -0.40565, 0.29728, -0.28238, -0.13908, 0.35240, -0.21006, -0.27351, 0.02348, -0.22197, 0.00952, -0.13324, 0.00072, 0.04342,
        -0.14556, -0.42242, -0.04598, -0.10296, 0.04575, -0.24419, 0.27023, 0.16816, 0.34913, -0.22839, 0.41697, 0.51743, -0.04393, -0.03931, 0.04525, 0.05880,
        0.02958, 0.01168, 0.52214, -0.09002, 0.01957, -0.21869, 0.00245, -0.05726, -0.04111, 0.12892, 0.01564, -0.03206, 0.00065, 0.01522, 0.80252, -0.05396,
        0.15485, -0.13134, -0.33612, -0.05711, -0.01310, -0.33437, -0.20308, -0.61167, 0.35949, 0.06394, -0.01090, -0.15778, -0.26678, -0.00591, 0.05776, -0.28686,
        0.15713, 0.47717, -0.23031, 0.21291, 0.00215, -0.33849, 0.36740, 0.02963, 0.32758, -0.11337, -0.29385, 0.04958, 0.31562, 0.05617, 0.12892, 0.26542,
        -0.50464, 0.05011, 0.01892, -0.41752, 0.40612, 0.06684, 0.00631, -0.17388, 0.19611, -0.09282, 0.04087, -0.37591, 0.05323, 0.07156, -0.00989, 0.41275,
        -0.01803, -0.07630, -0.05249, 0.38518, -0.04315, -0.00952, 0.02379, -0.13731, -0.08949, -0.06081, 0.32394, -0.27139, 0.12088, -0.74572, 0.08528, 0.23039,
        -0.20602, 0.00071, 0.20968, 0.35169, 0.46803, -0.33460, -0.08647, 0.36793, 0.21714, 0.26613, -0.08605, -0.16120, -0.09173, -0.08582, -0.22140, -0.31604,
        -0.34560, 0.00901, -0.50919, 0.06629, 0.21847, -0.10330, 0.15652, -0.02054, -0.49394, -0.02765, 0.11602, 0.01067, 0.23081, 0.13862, 0.26598, -0.36323,
        -0.02822, 0.35543, -0.01350, -0.07467, 0.01323, -0.01066, 0.48245, 0.02877, -0.16584, -0.03385, 0.09142, -0.04791, -0.76150, -0.11580, -0.01184, -0.02263,
        0.21171, -0.15313, -0.19853, 0.38383, 0.51048, 0.35925, -0.15363, -0.03724, 0.02184, -0.00156, -0.11096, 0.21187, -0.27553, 0.14633, 0.28027, 0.31111,
        -0.11357, -0.16835, 0.03539, 0.36618, -0.29949, -0.33561, -0.14706, 0.10124, -0.15480, -0.31064, 0.12920, -0.32895, -0.19754, 0.47674, -0.01567, 0.27803,
        0.05222, -0.60769, 0.02587, 0.01184, -0.04072, 0.08130, 0.54918, -0.02266, -0.02609, 0.04663, -0.48013, -0.28498, 0.02636, -0.02282, -0.00127, -0.03123,
        -0.29457, 0.03587, 0.04530, 0.01520, -0.05742, 0.04164, -0.24900, 0.04530, 0.04198, -0.65935, -0.48065, 0.14140, -0.13083, -0.28712, 0.11442, -0.20102,
        -0.12490, -0.08897, 0.06280, -0.07459, 0.05857, -0.45712, -0.10914, -0.23441, -0.42143, 0.25145, -0.30028, 0.39069, -0.06645, -0.15002, -0.19838, 0.37123 };
    static constexpr double into[2 * lines] {
        -0.21607, 0.00019, -0.02350, 0.00157, -0.77698, -0.02238, -0.00685, 0.00782, 0.16760, -0.02554, -0.55863, -0.02577, 0.08184, 0.00371, -0.01347, 0.00873,
        0.00861, -0.63118, 0.30620, 0.02037, -0.01307, -0.20676, 0.42585, -0.00359, -0.00476, 0.02512, -0.01297, 0.01596, -0.01378, 0.00298, 0.53048, 0.02006 };
    static constexpr double outOf[2 * lines] {
        -1.22507, -0.02703, -0.02817, -0.06359, -0.01292, 0.02514, -0.06870, 0.01652, -1.56096, 0.02647, -0.00948, 0.07944, 0.03112, -0.05195, 0.00613, 0.20110,
        0.00393, -0.74655, 0.00077, -0.00527, 0.00046, -0.01332, -1.09893, 0.02339, 0.00901, -0.12431, 0.02519, -0.11041, 0.01929, 1.48396, -0.00482, 0.05806 };
    // Each delay's length at full Dense, as a part of its length with Dense down.
    static constexpr double drawnIn[lines] { 0.96296, 0.50294, 0.44945, 1.10386, 0.72055, 0.45036, 0.50311, 0.47206, 0.96273, 0.62301, 0.89740, 0.74486, 0.32903, 0.32711, 0.44971, 0.56752 };
    static constexpr double most = 0.72, push = 0.6, wetLevel = 0.5, burstLevel = 0.5, climbShare = 0.4;

    struct Line
    {
        std::vector<float> data { 0.0f };
        std::size_t mask = 0, at = 0;
        void prepare (std::size_t longest)
        {
            std::size_t n = 1;
            while (n < longest + 4)
                n <<= 1;
            data.assign (n, 0.0f);
            mask = n - 1;
            at = 0;
        }
        void clear() noexcept { std::fill (data.begin(), data.end(), 0.0f); }
        void write (float v) noexcept
        {
            at = (at + 1) & mask;
            data[at] = std::abs (v) < 1.0e-15f ? 0.0f : v;   // numbers near nothing are slow to work with
        }
    };
    // What was written this many samples ago, along a straight line between the two nearest. Called before this sample's own write.
    static double read (const Line& line, double ago) noexcept
    {
        ago = std::max (ago - 1.0, 0.0);
        const auto whole = static_cast<std::size_t> (ago);
        const auto part = ago - static_cast<double> (whole);
        const auto a = line.data[(line.at - whole) & line.mask], b = line.data[(line.at - whole - 1) & line.mask];
        return a + (b - a) * part;
    }
    // A curve given at evenly spaced places, 0 to 1.
    template <std::size_t n>
    static double along (const double (&values)[n], double place) noexcept
    {
        const auto p = place * static_cast<double> (n - 1);
        const auto i = std::min (static_cast<std::size_t> (p), n - 2);
        return values[i] + (values[i + 1] - values[i]) * (p - static_cast<double> (i));
    }

    // An octave up: two overlapping pieces, read twice as fast.
    double up (double in) noexcept
    {
        climbA += (in - climbA) * climbStep;
        climbB += (climbA - climbB) * climbStep;
        climbLine.write (static_cast<float> (climbB));
        climbAt = climbAt + 1 == window ? 0 : climbAt + 1;
        const auto one = [&] (std::size_t p)
        {
            const auto s = std::sin (std::numbers::pi * static_cast<double> (p) / static_cast<double> (window));
            return s * s * climbLine.data[(climbLine.at - (window - p)) & climbLine.mask];
        };
        const auto other = climbAt + window / 2;
        auto out = one (climbAt) + one (other >= window ? other - window : other);
        // The joins between pieces make lows that weren't there.
        for (auto* v : { &lowA, &lowB })
        {
            *v += (out - *v) * joinStep;
            out -= *v;
        }
        return out;
    }

    // Every tickSamples: where everything is going.
    void work() noexcept
    {
        const auto ticks = static_cast<double> (tickSamples);
        const auto ease = [&] (double seconds) { return 1.0 - std::exp (-ticks / (seconds * rate)); };
        if (fresh)
        {
            for (auto* g : { &size, &dense, &regen, &tone, &index, &speed, &mix, &dirt, &climb, &held })
                g->jump();
            slowDense = dense.to;
            quick = glideOver (0.004, rate);
            slow = glideOver (0.02, rate);
            release = glideOver (0.06, rate);
            subStep = filterAt (1.0, rate);
            baseStep = filterAt (15.0, rate);
            roundStep = filterAt (14000.0, rate);
            softStep = filterAt (400.0, rate);
            climbStep = filterAt (9000.0, rate);
            joinStep = filterAt (60.0, rate);
            burstFade = std::exp (-1.0 / (0.045 * rate));
            makeEven();
        }
        for (auto* g : { &regen, &tone, &index, &speed, &dirt, &climb })
        {
            g->tick (ease (0.01));
            if (std::abs (g->now - g->to) < 1.0e-5)
                g->jump();
        }

        // Dense: most of the way at once, the last seventh over seconds.
        dense.tick (ease (0.03));
        slowDense += (dense.to - slowDense) * ease (1.3);
        static constexpr double drawn[] { 0.0, 0.0865, 0.189, 0.29, 0.3925, 0.495, 0.5935, 0.696, 0.799, 0.8995, 1.0 };
        const auto closer = along (drawn, std::clamp (0.854 * dense.now + 0.146 * slowDense, 0.0, 1.0));
        const auto step = secondsOf (size.to) * rate;

        std::array<double, lines> want;
        auto furthest = 0.0, shortest = 1.0e9;
        for (std::size_t i = 0; i < lines; ++i)
        {
            want[i] = std::max (4.0, step * (1.0 + closer * (drawnIn[i] - 1.0)));
            furthest = std::max (furthest, std::abs (want[i] - length[i]));
            shortest = std::min (shortest, want[i]);
        }
        if (fresh || (change == blend && furthest > 1.0))
        {
            // Two sets of delays, the old fading into the new.
            if (fresh || fading <= 0.0)
            {
                before = length;
                length = want;
                fading = fresh ? 0.0 : 1.0;
                fadeStep = 1.0 / (0.1 * rate);
            }
            lengthStep = {};
        }
        else
        {
            const auto part = ease (change == glide ? 0.11 : 0.035);
            for (std::size_t i = 0; i < lines; ++i)
            {
                const auto far = want[i] - length[i];
                lengthStep[i] = (std::abs (far) < 0.001 ? far : far * part) / ticks;
            }
        }

        // Index and Speed. All the delays move together.
        const auto hz = wobblesOf (speed.now);
        turn += hz * ticks / rate;
        if (turn > 59.0 * wanders)
            turn -= 59.0 * wanders;
        static constexpr double wobbleMs[] { 0.0, 0.0, 0.005, 0.037, 0.112, 0.255, 0.48, 0.78, 1.27, 1.86, 2.67 };
        static constexpr double wanderMs[] { 0.0, 0.05, 0.17, 0.3, 0.45, 0.57, 0.7, 0.83, 0.92, 1.02, 1.1 };
        auto to = 0.0;
        if (index.now > 0.0)
            to = along (wobbleMs, index.now) * std::sin (2.0 * std::numbers::pi * turn);
        else if (index.now < 0.0)
        {
            const auto place = turn / 59.0 * wanders, whole = std::floor (place), f = place - whole;
            const auto at = [&] (int k) { return wandering[static_cast<std::size_t> (whole + wanders + k) % wanders]; };
            const auto a = at (-1), b = at (0), c = at (1), d = at (2);
            to = wanderScale * along (wanderMs, -index.now) * (b + 0.5 * f * (c - a + f * (2.0 * a - 5.0 * b + 4.0 * c - d + f * (3.0 * (b - c) + d - a))));
        }
        const auto room = 0.45 * shortest;
        to = std::clamp (to * 0.001 * rate, -room, room);
        if (fresh)
            moved = to;
        movedStep = (to - moved) / ticks;

        const auto feedback = feedbackOf (regen.now);
        gain.to = feedback + (feedbackOf (1.0) - feedback) * held.to;
        gain.to *= 1.0 + 0.02 * dirt.now * std::clamp ((gain.to - 0.85) / 0.13, 0.0, 1.0);   // Distort feeds back a little harder
        if (fresh)
            gain.jump();

        // With Dense up, sound here goes round a little oftener than on the module. This gives back what that loses.
        keep = std::pow (std::min (1.0, gain.to), -0.25 * closer);

        // Tone, on every trip. The middle is a real middle: nothing is in the way.
        const auto t = tone.now;
        darker = t < -0.02;
        thinner = t > 0.02;
        if (darker || thinner)
        {
            static constexpr double dark[] { 119.0, 441.0, 1125.0, 2615.0, 4908.0, 9000.0 }, thin[] { 10.0, 25.0, 74.0, 275.0, 745.0, 1549.0 };
            damp = darker ? 1.414 : 1.7;
            bend = std::tan (std::numbers::pi * std::min (darker ? along (dark, 1.0 + t) : along (thin, t), 0.45 * rate) / rate);
            under = 1.0 / (1.0 + damp * bend + bend * bend);
            much = std::min (1.0, (std::abs (t) - 0.02) / 0.06);
        }
        else
            poles = {};
        for (auto& all : poles)
            for (auto& p : all)
                if (std::abs (p) < 1.0e-30)
                    p = 0.0;
        fresh = false;
    }

    // The table is rounded, and at 100% the tail must neither grow nor fade: so its rows are squared up again.
    void makeEven() noexcept
    {
        std::copy (std::begin (wiring), std::end (wiring), even.begin());
        for (std::size_t i = 0; i < lines; ++i)
        {
            auto* row = &even[i * lines];
            for (std::size_t j = 0; j < i; ++j)
            {
                const auto* other = &even[j * lines];
                auto same = 0.0;
                for (std::size_t k = 0; k < lines; ++k)
                    same += row[k] * other[k];
                for (std::size_t k = 0; k < lines; ++k)
                    row[k] -= same * other[k];
            }
            auto size2 = 0.0;
            for (std::size_t k = 0; k < lines; ++k)
                size2 += row[k] * row[k];
            for (std::size_t k = 0; k < lines; ++k)
                row[k] /= std::sqrt (size2);
        }
        auto h = 0.0, s = 0.0;
        for (std::size_t i = 0; i < lines; ++i)
        {
            hears[i] = into[i] + into[lines + i];
            says[i] = outOf[lines + i];
            h += hears[i] * hears[i];
            s += says[i] * says[i];
        }
        for (std::size_t i = 0; i < lines; ++i)
        {
            hears[i] /= std::sqrt (h);
            says[i] /= std::sqrt (s);
        }
    }

    static constexpr double wanderScale = 1.9;

    double rate = 48000.0;
    std::array<Line, lines> delay;
    Line climbLine;
    std::array<double, lines * lines> even {};
    std::array<double, lines> length {}, lengthStep {}, before {}, sub {}, peak {}, hears {}, says {};
    std::array<std::array<double, 2>, lines> poles {};
    std::array<double, wanders> wandering {};
    std::array<double, 2> base {}, round {};
    Random noise;
    Glide size, dense, regen, tone, index, speed, mix, dirt, climb, held, gain;
    double slowDense = 0.0, turn = 0.0, moved = 0.0, movedStep = 0.0, fading = 0.0, fadeStep = 0.0, bend = 0.0, under = 1.0, damp = 1.414, much = 0.0, keep = 1.0;
    double loud = 0.0, guard = 1.0, burst = 0.0, burstFade = 0.0, soft = 0.0, climbA = 0.0, climbB = 0.0, lowA = 0.0, lowB = 0.0;
    double quick = 0.0, slow = 0.0, release = 0.0, subStep = 0.0, baseStep = 0.0, softStep = 0.0, climbStep = 0.0, joinStep = 0.0, roundStep = 0.84;
    std::size_t window = 3840, climbAt = 0;
    int count = 0, change = glide;
    bool fresh = true, darker = false, thinner = false;
};
}
