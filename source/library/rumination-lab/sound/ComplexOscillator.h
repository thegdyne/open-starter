#pragma once

#include "Glide.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

// Two oscillators, A and B, that push, burst or build on each other, then fold: one voice with a great many sounds in it. Built from
// measurements of a hardware oscillator, a Loquelic Iteritas, starting from what its maker prints in the manual. The recordings, and how each
// number was found, are in github.com/thegdyne/module-capture, modules/loquelic-iteritas.md. None of the maker's code is in here.
//
//   ComplexOscillator voice;
//   voice.prepare (rate);
//   voice.set ({ .hzA = 110.0f, .hzB = 178.0f, .mod = 0.3f });
//   voice.restart();                  // both from the same place, as a note can
//   sample = voice.tick();            // mono, up to about 1 either way
//
// Three ways for the two to meet:
//   - push: each pushes the other's phase. Damp goes from A to B, by way of the two multiplied. As Mod goes up B pushes A, up to a whole cycle
//     at a quarter; then A pushes back, more and more, as B lets go. At the top only A pushes. So with Damp at 0 the top of Mod is plain A.
//   - stack: a sine with a stack of others above it, worked out in one go (James Moorer's summation formula, 1976). Damp is how tall
//     the stack is. B is two octaves up, and a third oscillator runs at the difference, starting anywhere. Mod: B pushes A.
//   - burst: B starts a burst of A over and over, and Damp is how long it lasts. A is an octave up. Mod: each burst bends its own pitch.
// Morph takes every wave in it from a sine to a triangle to a falling saw. Fold turns the wave back on itself.
//
// The false notes are part of it. Each oscillator only moves a set number of times in a cycle and waits in between, so what a digital
// oscillator gets wrong lands on or near its own notes. That is done here as it was measured, at any host rate. What isn't in the original, the
// host's own false notes, is kept out: every step is drawn band limited.
//
// Its limits are part of it too. In burst, B goes no higher than 1527 Hz, and in stack no higher than 3055. Two moves can't come out less than
// about three millionths of a second apart, so the second waits, and that adds false notes of its own. With Damp up, a burst goes a little past
// the top before it falls, and the next starts from wherever that one got to. So bursts can settle into patterns of two, three or five.
//
// Measured from 55 to 3100 Hz for A, and 89 to 5000 for B. Two things the real one does are left out: its third oscillator sometimes stops for
// about 21 seconds, and in burst it goes silent with B at its limit and Damp near 0. Everything is `latencySamples` late. It never allocates
// after prepare, locks or throws.
namespace rumination
{
class ComplexOscillator
{
public:
    enum class Way
    {
        push,
        stack,
        burst
    };
    // Who starts the other again at every cycle.
    enum class Master
    {
        none,
        a,
        b
    };
    struct Settings
    {
        float hzA = 110.0f, hzB = 178.0f;                        // 0.05 to 12000
        float morph = 0.0f, fold = 0.0f, mod = 0.0f, damp = 0.0f;   // 0 to 1
        Way way = Way::push;
        Master master = Master::none;
    };

    void prepare (double newRate)
    {
        rate = std::clamp (newRate, 8000.0, 384000.0);
        // One step of the wave, band limited: a windowed sinc, ready worked out for 256 places between two samples. It reaches the same
        // pitch at every host rate, so it has more taps at the faster ones.
        const auto reach = static_cast<std::size_t> (std::max (1.0, std::ceil (rate / 48000.0))) * 12;
        taps = 2 * reach;
        latency = static_cast<int> (reach);
        const auto top = std::min (20500.0 / rate, 0.45) * 2.0;
        table.assign ((places + 1) * taps, 0.0f);
        for (std::size_t p = 0; p <= places; ++p)
        {
            const auto between = static_cast<double> (p) / static_cast<double> (places);
            auto total = 0.0;
            std::array<double, 24 * 8> one {};
            for (std::size_t i = 0; i < taps; ++i)
            {
                const auto x = static_cast<double> (i) + 1.0 - static_cast<double> (reach) - between, across = x / static_cast<double> (reach);
                const auto angle = 3.141592653589793 * top * x, sinc = std::abs (angle) < 1.0e-9 ? 1.0 : std::sin (angle) / angle;
                const auto lean = 3.141592653589793 * across;
                one[i] = std::abs (across) >= 1.0 ? 0.0 : sinc * (0.42 + 0.5 * std::cos (lean) + 0.08 * std::cos (2.0 * lean));
                total += one[i];
            }
            for (std::size_t i = 0; i < taps; ++i)
                table[p * taps + i] = static_cast<float> (one[i] / total);
        }
        coming.assign (taps + 1 + mostWait, 0.0f);
        settle = std::exp (-6.283185307179586 * lowEnd / rate);
        apart = 3.1e-6 * rate;
        ease = glideOver (0.004, rate);
        for (auto* g : { &morph, &fold, &mod, &damp })
            g->jump();
        third.phase = 0.0;
        third.wait = 1.0e9;
        restart();
        clear();
    }
    int latencySamples() const noexcept { return latency; }

    void set (const Settings& s) noexcept
    {
        if (isSane (static_cast<double> (s.hzA)))
            hzA = std::clamp (static_cast<double> (s.hzA), 0.05, 12000.0);
        if (isSane (static_cast<double> (s.hzB)))
            hzB = std::clamp (static_cast<double> (s.hzB), 0.05, 12000.0);
        aim (morph, static_cast<double> (s.morph), 0.0, 1.0);
        aim (fold, static_cast<double> (s.fold), 0.0, 1.0);
        aim (mod, static_cast<double> (s.mod), 0.0, 1.0);
        aim (damp, static_cast<double> (s.damp), 0.0, 1.0);
        way = s.way;
        master = s.master;
        due = 0;
    }

    // Both start their cycle again. The third one, in stack, goes on from where it was, as the real one does.
    void restart() noexcept
    {
        work();
        a.phase = b.phase = 0.0;
        a.push = b.push = burst = 0.0;
        rising = true;
        a.wait = a.gap;
        b.wait = b.gap;
        hearA();
        hearB();
        third.now = wave (third.phase);
        level();
    }

    // Silence, with nothing left over.
    void clear() noexcept
    {
        std::fill (coming.begin(), coming.end(), 0.0f);
        at = 0;
        held = out = 0.0;
        last = -1.0;
    }

    float tick() noexcept
    {
        for (auto* g : { &morph, &fold, &mod, &damp })
            g->tick (ease);
        if (due <= 0)
        {
            work();
            due = tickSamples;
        }
        --due;
        last -= 1.0;
        // Everything that falls before the next sample, in the order it falls.
        for (auto left = 1.0;;)
        {
            auto* next = a.wait <= b.wait ? &a : &b;
            if (way == Way::stack && third.wait < next->wait)
                next = &third;
            const auto gone = next->wait;
            if (gone >= left)
            {
                a.wait -= left;
                b.wait -= left;
                third.wait -= left;
                break;
            }
            left -= gone;
            a.wait -= gone;
            b.wait -= gone;
            third.wait -= gone;
            move (*next);
            next->wait = next->gap;
            last = std::max (1.0 - left, last + apart);
            step (last);
        }
        const auto change = static_cast<double> (coming[at]);
        coming[at] = 0.0f;
        at = at + 1 == coming.size() ? 0 : at + 1;
        out = settle * (out + change);   // the output passes nothing slow or steady, and neither did the real one
        return static_cast<float> (out);
    }

private:
    static constexpr std::size_t places = 256, mostWait = 8;   // samples
    static constexpr double lowEnd = 4.11;   // Hz
    static constexpr double fastest = 100.0e6 / 1023.0;   // the most moves in a second

    // One oscillator. It moves `steps` times in a cycle, and `gap` samples go by between.
    struct One
    {
        double phase = 0.0, now = 0.0, push = 0.0, wait = 1.0, gap = 1.0, move = 0.01;
        bool round = false;   // its last move began a new cycle
    };

    // The curve that nearly everything here is made with.
    static double curve (double x) noexcept { return x * (2.0 - std::abs (x)); }

    // A wave at a place in its cycle. It starts from the middle, going down.
    double wave (double phase) const noexcept
    {
        const auto m = morph.now;
        const auto p = phase + 0.5 - std::floor (phase + 0.5);
        if (m <= 0.5)
        {
            const auto t = p < 0.25 ? 4.0 * p : p < 0.75 ? 2.0 - 4.0 * p : 4.0 * p - 4.0;
            return 2.0 * m * t + (1.0 - 2.0 * m) * curve (t);
        }
        const auto tip = std::max (1.0e-9, 0.5 * (1.0 - m));
        return p < tip ? p / tip : p < 1.0 - tip ? 1.0 - 2.0 * (p - tip) / (1.0 - 2.0 * tip) : (p - 1.0) / tip;
    }

    // Straight lines between five points, a quarter apart.
    static double along (const std::array<double, 5>& points, double x) noexcept
    {
        const auto i = std::min<std::size_t> (3, static_cast<std::size_t> (x * 4.0));
        return points[i] + (points[i + 1] - points[i]) * (x * 4.0 - static_cast<double> (i));
    }

    // How often one at this pitch moves: a power of two times its own pitch, always within the same octave, and never fewer than 8.
    void pace (One& o, double hz, double most) const noexcept
    {
        const auto steps = std::exp2 (std::clamp (std::floor (std::log2 (most / hz)), 3.0, 20.0));
        o.move = 1.0 / steps;
        o.gap = rate / (hz * steps);
    }

    // What only needs working out now and then.
    void work() noexcept
    {
        const auto m = morph.now, d = damp.now, q = mod.now;
        turn = 1.0 / (1.0 - 0.9 * fold.now);
        const auto most = way == Way::stack ? 0.5 * fastest : fastest;
        const auto insideA = std::min (fastest / 8.0, way == Way::burst ? 2.0 * hzA : hzA);
        const auto insideB = std::min (fastest / (way == Way::burst ? 64.0 : 8.0), way == Way::stack ? 4.0 * hzB : hzB);
        pace (a, insideA, most);
        pace (b, insideB, most);
        if (way == Way::push)
        {
            onA = along ({ 0.0, 1.0, 0.5, 0.25, 0.0 }, q);
            onB = along ({ 0.0, 0.0, 0.25, 0.75, 1.0 }, q);
            partA = curve (1.0 - d);
            partB = curve (d);
        }
        else if (way == Way::stack)
        {
            pace (third, std::max (0.05, 1.0015 * std::abs (insideB - insideA)), most);   // a hair sharp, so it drifts
            onA = q;
            height = 0.875 * d;
            gain = (1.0 + 5.0 * m) / 3.0;
        }
        else
        {
            onA = q;
            gain = 1.0 + 1.79 * m * (1.0 - d);
            if (insideB >= fastest / 64.0)   // at its limit it moves half as often
            {
                b.move = 1.0 / 32.0;
                b.gap = 2.0 * rate / fastest;
            }
            // The burst's rise and fall, in cycles of B.
            const auto rise = 0.011 + 0.2137 * d - 0.035 * d * d, fall = 0.0394 + 2.277 * d * d;
            up = 1.0 - std::exp (-b.move / rise);
            down = std::exp (-b.move / fall);
        }
        a.wait = std::min (a.wait, a.gap);
        b.wait = std::min (b.wait, b.gap);
        third.wait = way == Way::stack ? std::min (third.wait, third.gap) : 1.0e9;
    }

    void hearA() noexcept
    {
        const auto pushed = way == Way::push ? a.push : way == Way::stack ? onA * b.now : onA * (2.0 * std::min (burst, 1.0) - 1.0);
        a.now = wave (a.phase + pushed);
    }
    void hearB() noexcept
    {
        if (way != Way::burst)
            b.now = wave (b.phase + (way == Way::push ? b.push : 0.25 + 0.5 * morph.now));
    }

    // One of them moves a step on. The master holds the other at its start until the master's next move.
    void move (One& o) noexcept
    {
        if (way == Way::burst && &o == &a && a.round && master == Master::a)
        {
            b.phase = 0.0;
            rising = true;
        }
        o.phase += o.move;
        o.round = o.phase >= 1.0;
        if (o.round)
            o.phase -= 1.0;
        if (&o == &third)
            third.now = wave (third.phase);
        else if (&o == &a)
            hearA();
        else
        {
            hearB();
            if (way == Way::burst)
                shape();
        }
        if (master == Master::a && a.round && way != Way::burst)
            b.phase = 0.0;
        if (master == Master::b && b.round && (way != Way::burst || &o == &b))
            a.phase = 0.0;
        if (way == Way::push)
        {
            a.push += (onA * b.now - a.push) * 0.125;
            b.push += (onB * a.now - b.push) * 0.125;
        }
        level();
    }

    // The burst, one move of B on. Up to 1, then down. With Damp high it goes one move past 1 and the next burst starts from where that led.
    // Both are as measured, but where one gives way to the other is only known to be somewhere above half way.
    void shape() noexcept
    {
        if (b.round)
            rising = true;
        if (! rising)
        {
            burst *= down;
            return;
        }
        const auto past = burst >= 1.0;
        burst += (1.5225 - burst) * up;
        if (damp.now > 0.7)
            rising = ! past;
        else if (burst >= 1.0)
        {
            burst = 1.0;
            rising = false;
        }
    }

    // Up to 1, back down to -1, and so on.
    double folded (double x) const noexcept
    {
        const auto u = 0.25 * (x * turn + 1.0), p = 4.0 * (u - std::floor (u));
        return 1.0 - std::abs (p - 2.0);
    }

    // Where the output is now.
    void level() noexcept
    {
        const auto kept = [] (double x) { return curve (std::clamp (x, -1.0, 1.0)); };
        if (way == Way::push)
        {
            const auto one = partA * a.now, two = partB * b.now;
            now = folded (kept (one + two + one * two));
        }
        else if (way == Way::stack)
            now = folded (kept (gain * (a.now - height * third.now) / (1.0078125 + height * height - 2.0 * height * b.now)));
        else
            now = kept (gain * burst * folded (a.now));
    }

    // Draws the step from where the output was, `when` samples on from the last one.
    void step (double when) noexcept
    {
        const auto by = now - held;
        if (by == 0.0)
            return;
        held = now;
        const auto on = std::clamp (when, 0.0, static_cast<double> (mostWait)), whole = std::min (std::floor (on), static_cast<double> (mostWait - 1));
        const auto place = (on - whole) * static_cast<double> (places);
        const auto p = std::min (places - 1, static_cast<std::size_t> (place));
        const auto between = static_cast<float> (place - static_cast<double> (p)), size = static_cast<float> (by);
        const auto* one = &table[p * taps];
        const auto* two = one + taps;
        auto to = (at + static_cast<std::size_t> (whole)) % coming.size();
        for (std::size_t i = 0; i < taps; ++i)
        {
            coming[to] += size * (one[i] + between * (two[i] - one[i]));
            to = to + 1 == coming.size() ? 0 : to + 1;
        }
    }

    double rate = 48000.0, hzA = 110.0, hzB = 178.0;
    Way way = Way::push;
    Master master = Master::none;
    Glide morph, fold, mod, damp;
    One a, b, third;
    double onA = 0.0, onB = 0.0, partA = 1.0, partB = 0.0, height = 0.0, gain = 1.0, up = 0.1, down = 0.99, turn = 1.0;
    double burst = 0.0, now = 0.0, held = 0.0, out = 0.0, settle = 0.9995, ease = 0.005, last = -1.0, apart = 0.15;
    bool rising = true;
    int due = 0, latency = 12;
    std::size_t taps = 24, at = 0;
    std::vector<float> table, coming;
};
}
