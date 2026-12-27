#pragma once

#include "Frame.h"
#include "Glide.h"
#include "Random.h"
#include "Wander.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

// A reverb to play like an instrument, and not a room: from separate echoes to a wash, from one repeat to a tail that never ends,
// and past that into a howl. Reverb.h is for rooms. Played on sketch/wash.html.
//
//   Size   0 to 1: 30 ms to 1.5 s. It glides, bending the pitch by little more than an octave
//   Dense  0 echoes, 1 wash
//   Regen  0 one repeat, 0.5 is 100%: the tail stays. Above that it runs away, up to 250% a trip, into overload. Past 3 o'clock
//          (0.83) new sound knocks it down, and it roars back in the gaps
//   Tone   -1 takes the highs out on every trip, 1 the lows, 0 nothing
//   Move   the delays move, so the tail bends in pitch: -1 at random, 1 in a smooth sine, 0 still. Further is more
//   Mix    0 dry, 1 wet
//   Tail   clean, dirty, or octave: some of it climbs an octave on every trip
//   Hold   100% (or Regen, if that is more), and nothing new gets in
//
//   wash.prepare (rate, random.stream ("wash"));
//   wash.set ({ .size = 0.5, .regen = 0.6 });      // as often as you like: everything glides
//   out = wash.tick (in);
//
// Sockets: sound in and out. For movement, set it again with the movement added.
// Running away it goes up to about 8 dB over full scale: put a Limiter after it.
//
// How it works. Eight delays feed each other through a mix that neither adds nor loses level (a Householder reflection, turned
// over so that eight equal delays are one plain echo). With Dense down that is what they are. Dense smears each trip round, with
// three allpasses in each. When nothing moves, every delay is a whole number of samples, so at 100% a trip round loses nothing.
// Whatever takes level out of the loop does it to all eight alike: a part of the tail that missed it would outlast the rest.
namespace rumination
{
class Wash
{
public:
    enum Tail { clean, dirty, octave };
    struct Settings
    {
        double size = 0.5, dense = 0.6, regen = 0.35, tone = 0.0, move = 0.0, mix = 0.5;
        int tail = clean;
        bool hold = false;
    };

    static double secondsOf (double size) noexcept { return 0.03 * std::pow (50.0, std::clamp (size, 0.0, 1.0)); }
    // How much of the level is left after one trip.
    static double feedbackOf (double regen) noexcept
    {
        if (regen < 0.485)
        {
            const auto left = 1.0 - regen / 0.485;
            return 1.0 - left * left;
        }
        return regen <= 0.515 ? 1.0 : 1.0 + 1.5 * std::pow ((regen - 0.515) / 0.485, 1.6);
    }

    void prepare (double newRate, Random random = Random {})
    {
        rate = newRate;
        makeReader();
        for (std::size_t i = 0; i < lines; ++i)
        {
            delay[i].prepare (static_cast<std::size_t> (1.56 * rate) + 64);
            for (std::size_t k = 0; k < smears; ++k)
                smear[i][k].line.prepare (static_cast<std::size_t> (0.13 * rate) + 64);
            wander[i].set ({ 0.75, 0.0 });
            wander[i].start (random.stream ("move").stream (i));
        }
        for (std::size_t i = 0; i < lines; ++i)
        {
            auto& c = climbs[i];
            c.line.prepare (static_cast<std::size_t> (0.07 * rate) + 64);
            c.window = 2 * static_cast<std::size_t> (0.03 * rate);
            c.phase = c.window * i / lines;   // so their joins never come together
        }
        fade.resize (climbs[0].window);
        for (std::size_t i = 0; i < fade.size(); ++i)
        {
            const auto v = std::sin (std::numbers::pi * static_cast<double> (i) / static_cast<double> (fade.size()));
            fade[i] = static_cast<float> (v * v);
        }
        clear();
        turn = 0.0;
        fresh = true;
        count = 0;
    }

    void clear() noexcept
    {
        for (std::size_t i = 0; i < lines; ++i)
        {
            delay[i].clear();
            for (auto& s : smear[i])
                s.line.clear();
            low[i] = high[i] = top[i] = warm[i] = rumble[i] = rough[i] = sub[i] = sub2[i] = 0.0;
        }
        for (auto& c : climbs)
        {
            c.line.clear();
            c.a = c.b = c.c = c.d = c.e = c.f = 0.0;
        }
        steady = kept = news = quiet = pushed = loud = before = after = highPart = 0.0;
        guard = keep = 1.0;
    }

    void set (const Settings& s) noexcept
    {
        aim (size, s.size, 0.0, 1.0);
        aim (dense, s.dense, 0.0, 1.0);
        aim (regen, s.regen, 0.0, 1.0);
        aim (tone, s.tone, -1.0, 1.0);
        aim (move, s.move, -1.0, 1.0);
        aim (mix, s.mix, 0.0, 1.0);
        dirt.to = s.tail == dirty ? 1.0 : 0.0;
        climb.to = s.tail == octave ? 1.0 : 0.0;
        held.to = s.hold ? 1.0 : 0.0;
    }

    double level() const noexcept { return std::sqrt (loud * 0.25); }
    double holdsBack() const noexcept { return guard; }

    Frame tick (Frame in) noexcept
    {
        if (reader.empty())
            return in;   // not prepared
        if (count == 0)
            work();
        count = (count + 1) % tickSamples;

        const auto safe = [] (float v) { return isSane (v) ? std::clamp (static_cast<double> (v), -4.0, 4.0) : 0.0; };
        const auto inL = safe (in.left), inR = safe (in.right);
        held.tick (quick);
        const auto open = 1.0 - held.now;

        // What comes out of each delay, then its smearing.
        std::array<double, lines> x;
        auto sum = 0.0;
        for (std::size_t i = 0; i < lines; ++i)
        {
            x[i] = read (delay[i], spot[i] += spotStep[i]);
            for (std::size_t k = 0; k < smears; ++k)
            {
                auto& s = smear[i][k];
                const auto was = read (s.line, s.at += s.step);
                const auto into = x[i] + blur * was;
                s.line.write (static_cast<float> (into));
                x[i] = was - blur * into;
            }
            sum += x[i];
        }
        const auto wetL = 0.5 * (x[0] + x[1] + x[2] + x[3]), wetR = 0.5 * (x[4] + x[5] + x[6] + x[7]);

        // The mix, then Tone.
        sum *= 2.0 / static_cast<double> (lines);
        for (std::size_t i = 0; i < lines; ++i)
        {
            auto y = sum - x[i];
            low[i] += (y - low[i]) * lowStep;
            y += (low[i] - y) * darker;
            high[i] += (y - high[i]) * highStep;
            y -= high[i] * thinner;
            top[i] += (y - top[i]) * roughStep;
            y -= (y - top[i]) * settle;
            x[i] = y;
        }

        if (dirt.now > 1.0e-4 || climb.now > 1.0e-4)
            colour (x);

        // New sound goes in here, so the limiter turns the tail down to make room for it.
        const auto newL = 0.5 * inL * open * lift, newR = 0.5 * inR * open * lift;

        news = std::max (news, newL * newL + newR * newR);
        const auto fresher = std::abs (newL) + std::abs (newR);
        pushed += (fresher - pushed) * (fresher > pushed ? attack : pushRelease);
        const auto down = pushes * pushed / (pushed + 0.05);
        const auto loops = keep * (1.0 - down * (1.0 - 0.6 / std::max (0.6, gain[0].now)));
        auto energy = 0.0;
        for (std::size_t i = 0; i < lines; ++i)
        {
            gain[i].tick (quick);
            x[i] = x[i] * gain[i].now * loops + (i < 4 ? newL : newR);
            energy += x[i] * x[i];
        }
        steady += (energy - steady) * steadyStep;
        loud += (energy - loud) * (energy > loud ? attack : release);
        const auto most = ceiling * (1.0 + 7.0 * heat);
        guard = loud > most ? std::sqrt (most / loud) : 1.0;

        for (std::size_t i = 0; i < lines; ++i)
        {
            auto y = x[i] * guard;
            if (heat > 0.0)
            {
                // Running away: each delay overloads by itself. The strongest notes win and fight, so it howls and never settles.
                // The very top and bottom are kept out, or it would end as hiss.
                warm[i] += (y - warm[i]) * warmStep;
                auto hot = std::tanh (1.5 * warm[i]) / 1.15;
                rumble[i] += (hot - rumble[i]) * rumbleStep;
                hot -= rumble[i];
                y += (hot - y) * heat;
            }
            // Under a few Hz nothing goes round again, or an offset would never leave.
            sub[i] += (y - sub[i]) * subStep;
            y -= sub[i];
            sub2[i] += (y - sub2[i]) * subStep;
            y -= sub2[i];
            // Never reached in use: the limiter sits well under it.
            y = std::abs (y) > 1.5 ? std::copysign (1.5 + std::tanh (std::abs (y) - 1.5), y) : y;
            delay[i].write (static_cast<float> (y));
        }

        mix.tick (slow);
        const auto angle = mix.now * std::numbers::pi * 0.5, dry = std::cos (angle), wet = std::sin (angle) * (1.0 - 0.6 * down);
        return { static_cast<float> (inL * dry + wetL * wet), static_cast<float> (inR * dry + wetR * wet) };
    }

private:
    static constexpr std::size_t lines = 8, smears = 3, taps = 16, places = 512;
    static constexpr double ceiling = 0.36;   // of all eight together, squared: about 0.3 RMS out of each side

    // With Dense up the eight lengths part a little, long next to short on each side, or a short Size would ring at one pitch.
    static constexpr std::array<double, lines> apart { 1.0, 0.607, 0.783, 0.449, 0.891, 0.531, 0.697, 0.373 };
    // The smears, as parts of the longest delay and at most so many seconds.
    static constexpr double parts[smears][lines] = { { 0.131, 0.113, 0.139, 0.121, 0.127, 0.109, 0.134, 0.118 },
                                                     { 0.083, 0.097, 0.077, 0.091, 0.079, 0.095, 0.087, 0.073 },
                                                     { 0.053, 0.047, 0.061, 0.043, 0.057, 0.049, 0.041, 0.059 } };
    static constexpr double mostSeconds = 0.9;   // Size past which the smears stop growing

    struct Line
    {
        std::vector<float> data { 0.0f };
        std::size_t mask = 0, at = 0;
        void prepare (std::size_t longest)
        {
            std::size_t n = 1;
            while (n < longest + 16)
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
    struct Smear
    {
        Line line;
        double at = 16.0, step = 0.0;
    };
    struct Climb
    {
        Line line;
        std::size_t window = 2880, phase = 0;
        double a = 0.0, b = 0.0, c = 0.0, d = 0.0, e = 0.0, f = 0.0;
    };

    // Between samples: the 16 nearest, a windowed sinc (Blackman's window), so a moving tail keeps its highs. On a sample it is exact.
    void makeReader()
    {
        reader.resize ((places + 1) * taps);
        for (std::size_t p = 0; p <= places; ++p)
        {
            const auto part = static_cast<double> (p) / static_cast<double> (places);
            auto sum = 0.0;
            for (std::size_t k = 0; k < taps; ++k)
            {
                const auto d = static_cast<double> (k) - 7.0 - part;
                const auto sinc = std::abs (d) < 1.0e-9 ? 1.0 : std::sin (std::numbers::pi * d) / (std::numbers::pi * d);
                const auto turned = std::numbers::pi * d / 8.0;
                const auto window = 0.42 + 0.5 * std::cos (turned) + 0.08 * std::cos (2.0 * turned);
                reader[p * taps + k] = static_cast<float> (sinc * window);
                sum += sinc * window;
            }
            for (std::size_t k = 0; k < taps; ++k)
                reader[p * taps + k] = static_cast<float> (reader[p * taps + k] / sum);
        }
    }
    // What was written this many samples ago. Called before this sample's own write.
    double read (const Line& line, double ago) const noexcept
    {
        ago -= 1.0;
        const auto whole = static_cast<std::size_t> (ago);
        const auto part = ago - static_cast<double> (whole);
        if (part < 1.0e-9)
            return line.data[(line.at - whole) & line.mask];
        const auto place = part * static_cast<double> (places);
        const auto p = static_cast<std::size_t> (place);
        const auto f = static_cast<float> (place - static_cast<double> (p));
        const auto* a = &reader[p * taps];
        const auto* b = a + taps;
        auto sum = 0.0f;
        for (std::size_t k = 0; k < taps; ++k)
            sum += line.data[(line.at - (whole + k - 7)) & line.mask] * (a[k] + (b[k] - a[k]) * f);
        return sum;
    }

    // An octave up: two overlapping pieces, read twice as fast. Nothing over 5 kHz goes in, or it would fold back.
    double up (Climb& c, double in) noexcept
    {
        // Nor anything under 90 Hz: a piece is too short to hold it, and in a short loop it would build up.
        c.c += (in - c.c) * floorStep;
        c.d += (in - c.c - c.d) * floorStep;
        in -= c.c + c.d;
        c.a += (in - c.a) * climbStep;
        c.b += (c.a - c.b) * climbStep;
        c.line.write (static_cast<float> (c.b));
        c.phase = c.phase + 1 == c.window ? 0 : c.phase + 1;
        const auto one = [&] (std::size_t p) { return static_cast<double> (fade[p] * c.line.data[(c.line.at - (c.window - p)) & c.line.mask]); };
        const auto other = c.phase + c.window / 2;
        auto out = one (c.phase) + one (other >= c.window ? other - c.window : other);
        // The joins between pieces make lows that weren't there.
        for (auto* v : { &c.e, &c.f })
        {
            *v += (out - *v) * joinStep;
            out -= *v;
        }
        return out;
    }

    // Dirty and Octave up. Each gives back the level it took, so 100% stays 100%. And the brighter the tail already is, the less of
    // it they do, or in a few minutes it would all be hash or a whistle.
    void colour (std::array<double, lines>& x) noexcept
    {
        auto into = 0.0, out = 0.0, bright = 0.0;
        const auto share = highPart / (before + 1.0e-9);
        const auto dirtNow = dirt.now * std::clamp (2.0 - 5.0 * share, 0.0, 1.0);
        const auto climbNow = climb.now * 0.3 * std::clamp (1.6 - 3.2 * share, 0.0, 1.0);
        for (std::size_t i = 0; i < lines; ++i)
        {
            const auto was = x[i];
            into += was * was;
            split[i] += (was - split[i]) * splitStep;
            bright += (was - split[i]) * (was - split[i]);
            if (dirt.now > 1.0e-4)
            {
                // Only what the distortion changes is rounded off: the rest goes by untouched.
                const auto change = std::tanh (was * push) / push - was;
                rough[i] += (change - rough[i]) * roughStep;
                x[i] += rough[i] * dirtNow;
            }
        }
        if (climb.now > 1.0e-4)
        {
            // The same on all eight: a part of the tail that missed it would outlast the rest.
            const auto stays = std::sqrt (1.0 - climbNow * climbNow);
            for (std::size_t i = 0; i < lines; ++i)
                x[i] = x[i] * stays + up (climbs[i], x[i]) * climbNow;
        }
        for (const auto v : x)
            out += v * v;
        highPart += (bright - highPart) * listen;
        before += (into - before) * listen;
        after += (out - after) * listen;
        const auto back = std::clamp (std::sqrt ((before + 1.0e-12) / (after + 1.0e-12)), 0.8, 1.5);
        for (auto& v : x)
            v *= back;
    }

    // Every tickSamples: where everything is going.
    void work() noexcept
    {
        const auto ticks = static_cast<double> (tickSamples);
        const auto ease = [&] (double seconds) { return 1.0 - std::exp (-ticks / (seconds * rate)); };
        const auto target = secondsOf (size.to) * rate;
        const auto flush = [] (double& v) { if (std::abs (v) < 1.0e-30) v = 0.0; };
        for (auto* all : { &low, &high, &top, &rough, &sub, &sub2, &split, &warm, &rumble })
            for (auto& v : *all)
                flush (v);
        for (auto& c : climbs)
            for (auto* v : { &c.a, &c.b, &c.c, &c.d, &c.e, &c.f })
                flush (*v);
        for (auto* v : { &loud, &steady, &before, &after, &highPart, &pushed })
            flush (*v);
        if (fresh)
        {
            for (auto* g : { &size, &dense, &regen, &tone, &move, &mix, &dirt, &climb, &held })
                g->jump();
            length = target;
            quick = glideOver (0.006, rate);
            slow = glideOver (0.02, rate);
            attack = glideOver (0.004, rate);
            release = glideOver (0.15, rate);
            listen = glideOver (0.1, rate);
            steadyStep = glideOver (2.0, rate);
            roughStep = filterAt (5000.0, rate);
            climbStep = filterAt (5000.0, rate);
            floorStep = filterAt (90.0, rate);
            pushRelease = glideOver (0.12, rate);
            warmStep = filterAt (5000.0, rate);
            rumbleStep = filterAt (70.0, rate);
            joinStep = filterAt (180.0, rate);
            splitStep = filterAt (2500.0, rate);
        }
        for (auto* g : { &regen, &tone, &move, &dirt, &climb })
        {
            g->tick (ease (0.03));
            if (std::abs (g->now - g->to) < 1.0e-5)
                g->jump();
        }
        // Slow enough that lengths moving apart bend and don't chirp.
        dense.now += std::clamp ((dense.to - dense.now) * ease (0.12), -ticks / rate, ticks / rate);
        if (std::abs (dense.now - dense.to) < 1.0e-5)
            dense.jump();
        // Size bends the pitch as tape does: little more than an octave up on the way down, a fifth or so down on the way up.
        length += std::clamp ((target - length) * ease (0.16), -1.0 * ticks, 0.4 * ticks);
        if (std::abs (length - target) < 0.4)
            length = target;

        heat = std::clamp ((regen.now - 0.53) / 0.27, 0.0, 1.0);

        // Move: both ways, further is deeper and a little faster.
        const auto far = std::abs (move.now), seconds = length / rate;
        const auto depth = far * far * std::min (0.007, 0.12 * seconds) * rate;
        // Running away, the delays come loose too, each by itself: the howl bends and won't sit on one note.
        const auto loose = heat * heat * std::min (0.004, 0.1 * seconds) * rate;
        turn += (0.15 + 0.75 * far) * ticks / rate;
        turn -= std::floor (turn);

        blur = 0.72 * std::min (1.0, dense.now * 1.15);
        const auto feedback = feedbackOf (regen.now);
        const auto full = std::max (1.0, feedback);
        // Past 3 o'clock new sound goes in harder, up to twice, and so pushes the tail further down.
        pushes = std::clamp ((regen.now - 0.76) / 0.1, 0.0, 1.0);
        lift = 1.0 + std::clamp ((regen.now - 0.78) / 0.22, 0.0, 1.0);
        for (std::size_t i = 0; i < lines; ++i)
        {
            const auto part = 1.0 + 0.09 * dense.now * (apart[i] - 1.0);
            auto rest = length * part;
            for (std::size_t k = 0; k < smears; ++k)
            {
                const auto want = std::max (12.0, std::round (parts[k][i] * std::min (length, mostSeconds * rate)));
                rest -= want;
                aimAt (smear[i][k].at, smear[i][k].step, want);
            }
            wander[i].advance (ticks / rate);
            const auto swing = move.now < 0.0 ? wander[i].now() : std::sin (2.0 * std::numbers::pi * (turn + static_cast<double> ((i * 3) % lines) / lines));
            // Whole samples when nothing moves. The matrix's own trip is a sample less.
            const auto want = depth + loose > 1.0e-3 ? rest + depth * swing + loose * wander[i].now() : std::round (rest);
            aimAt (spot[i], spotStep[i], std::max (12.0, want));
            const auto own = feedback < 1.0 ? std::pow (feedback, part) : feedback;
            gain[i].to = own + (full - own) * held.to;
            if (fresh || std::abs (gain[i].now - gain[i].to) < 1.0e-9)
                gain[i].jump();
        }

        // Lower for short delays, which go round more often: or 100% would lose its lows there.
        subStep = filterAt (3.0 * std::sqrt (seconds / 1.5), rate);
        // Reading between samples can lift the very top by a hair. Over hours that would be all there is, so Move takes a little more.
        settle = std::min (1.0, far * 20.0) * 0.0006;

        // Moving, distorting and climbing all cost a little. At 100% with nothing new coming in, it is given back,
        // so the tail stays as loud as it was left. Not against Tone: that is meant to take things out.
        quiet = news > 1.0e-7 || full > 1.0 || (feedback < 1.0 && held.to < 0.5) ? 0.0 : quiet + ticks / rate;
        news = 0.0;
        if (quiet < 2.0 + 2.0 * seconds)
            kept = steady;
        const auto missing = kept > 1.0e-9 && steady < kept ? 1.0 - steady / kept : 0.0;
        keep = 1.0 + std::min (0.01, 0.1 * missing) * std::max (0.0, 1.0 - 20.0 * std::abs (tone.now));

        const auto dark = std::max (0.0, -tone.now), thin = std::max (0.0, tone.now);
        darker = std::min (1.0, dark * 8.0);
        thinner = std::min (1.0, thin * 8.0);
        lowStep = filterAt (std::min (0.45 * rate, 16000.0 * std::pow (0.02, dark)), rate);
        highStep = filterAt (20.0 * std::pow (120.0, thin), rate);
        fresh = false;
    }
    void aimAt (double& at, double& step, double want) const noexcept
    {
        if (fresh)
            at = want;
        if (std::abs (want - at) < 1.0e-7)
        {
            at = want;
            step = 0.0;
        }
        else
            step = (want - at) / static_cast<double> (tickSamples);
    }

    static constexpr double push = 3.0;

    double rate = 48000.0;
    std::vector<float> reader, fade;
    std::array<Line, lines> delay;
    std::array<std::array<Smear, smears>, lines> smear;
    std::array<Climb, lines> climbs;
    std::array<Wander, lines> wander;
    std::array<double, lines> spot {}, spotStep {}, low {}, high {}, top {}, rough {}, warm {}, rumble {}, sub {}, sub2 {};
    std::array<double, lines> split {};
    std::array<Glide, lines> gain;
    Glide size, dense, regen, tone, move, mix, dirt, climb, held;
    double length = 0.0, turn = 0.0, blur = 0.0, darker = 0.0, thinner = 0.0, lowStep = 1.0, highStep = 0.0;
    double quick = 0.0, slow = 0.0, attack = 0.0, release = 0.0, listen = 0.0, pushRelease = 0.0, warmStep = 0.0, rumbleStep = 0.0, steadyStep = 0.0, subStep = 0.0, settle = 0.0, roughStep = 0.0, climbStep = 0.0, floorStep = 0.0, joinStep = 0.0, splitStep = 0.0;
    double steady = 0.0, kept = 0.0, keep = 1.0, news = 0.0, quiet = 0.0;
    double loud = 0.0, guard = 1.0, lift = 1.0, heat = 0.0, pushes = 0.0, pushed = 0.0, before = 0.0, after = 0.0, highPart = 0.0;
    int count = 0;
    bool fresh = true;
};
}
