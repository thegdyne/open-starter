#pragma once

#include "../sound/Filter.h"
#include "../sound/Fold.h"
#include "../sound/LevelFollower.h"
#include "../sound/MatrixMixer.h"
#include "../sound/Onset.h"
#include "../sound/Seed.h"
#include "../sound/Spaces.h"
#include "../sound/TapeEcho.h"
#include "systems.h"
#include <vector>

// systems.html's sound: whichever system is chosen plays along with what comes in. The test riff is in A minor and F, at 120, and
// so are the notes and the echo here.
namespace rumination
{
// A plucked string: noise going round a short line, losing its top as it goes.
class HarpString
{
public:
    void prepare (double newRate)
    {
        rate = newRate;
        line.assign (static_cast<std::size_t> (rate / 50.0) + 4, 0.0f);
    }
    void pluck (double hz, float howHard, float bright, float side, Chance& chance) noexcept
    {
        const auto want = rate / hz - 0.5;   // the averaging below is half a sample
        length = static_cast<std::size_t> (want);
        part = static_cast<float> (want - static_cast<double> (length));
        keeps = static_cast<float> (std::pow (0.001, 1.0 / (hz * 2.6)));   // gone in 2.6 s
        auto dull = 0.0f, mean = 0.0f;
        for (std::size_t i = 0; i < length; ++i)
        {
            dull += (0.25f + 0.6f * bright) * (static_cast<float> (chance.between (-1.0, 1.0)) - dull);
            line[i] = dull;
            mean += dull / static_cast<float> (length);
        }
        for (std::size_t i = 0; i < length; ++i)
            line[i] = (line[i] - mean) * howHard;
        at = 0;
        before = last = 0.0f;
        left = 0.707f * std::sqrt (1.0f - side);
        right = 0.707f * std::sqrt (1.0f + side);
        fresh = 0.0f;
    }
    void add (Frame& to) noexcept
    {
        if (length == 0)
            return;
        const auto now = line[at];
        const auto read = now + part * (last - now);
        last = now;
        line[at] = keeps * 0.5f * (read + before);
        before = read;
        if (++at >= length)
            at = 0;
        fresh = std::min (1.0f, fresh + 0.01f);
        to.left += left * fresh * read;
        to.right += right * fresh * read;
    }

private:
    std::vector<float> line;
    double rate = 48000.0;
    std::size_t length = 0, at = 0;
    float part = 0.0f, keeps = 0.99f, before = 0.0f, last = 0.0f, left = 0.7f, right = 0.7f, fresh = 1.0f;
};

class SystemsSketch
{
public:
    static constexpr std::size_t systems = 6, steps = 13;
    struct Settings
    {
        int which = 0;
        double speed = 0.6;
        System::Knobs knobs { 0.5, 0.5, 0.5, 0.5 };
        double hits = 0.25;                                          // how hard what comes in pushes it
        double filter = 0.7, harp = 0.7, swell = 0.5, echo = 0.6;   // how much each does. At 0 it leaves the sound alone
        int clicks = 0;
        double x = 0.0, y = 0.0;                                     // where it was clicked
    };

    SystemsSketch() = default;
    explicit SystemsSketch (System& only) { all.fill (&only); }   // for a page about one thing
    SystemsSketch (const SystemsSketch&) = delete;
    SystemsSketch& operator= (const SystemsSketch&) = delete;

    void prepare (double newRate)
    {
        rate = newRate;
        for (auto* s : all)
            s->start();
        onset.prepare (rate);
        follower.prepare (rate);
        follower.set ({ 0.05, 1.2, 0.5 });
        fold.prepare (rate);
        low.prepare (rate);
        tape.prepare (rate);
        room.prepare (rate);
        for (auto& s : strings)
            s.prepare (rate);
        glide = static_cast<float> (glideOver (0.02, rate));
    }
    void set (const Settings& s) noexcept
    {
        if (s.which != settings.which)
        {
            now = static_cast<std::size_t> (std::clamp (s.which, 0, static_cast<int> (systems) - 1));
            shoves = {};
        }
        if (s.clicks != settings.clicks)
        {
            shove (1.0, s.x, s.y);
            ++pushes;
        }
        settings = s;
    }

    Frame tick (Frame in) noexcept
    {
        const auto loud = static_cast<double> (std::max (std::abs (in.left), std::abs (in.right)));
        follower.tick (loud);
        if (onset.tick (loud, 0.5))
            hit();
        if (left-- <= 0)
        {
            left = tickSamples - 1;
            control();
        }

        for (std::size_t k = 0; k < 4; ++k)
            heard[k] += glide * (wanted[k] - heard[k]);
        // The riff, folded so there is something to filter, then the filter, leaning from side to side.
        auto riff = low.tick (fold.tick ({ in.left * push, in.right * push }));
        riff.left /= back;
        riff.right /= back;
        riff.left *= 1.0f - std::max (0.0f, heard[3]);
        riff.right *= 1.0f + std::min (0.0f, heard[3]);

        Frame harp;
        for (auto& s : strings)
            s.add (harp);
        const auto played = static_cast<float> (1.4 * settings.harp);
        harp.left *= played;
        harp.right *= played;

        // Four held notes, each as loud as its movement is up.
        Frame held;
        for (std::size_t k = 0; k < 4; ++k)
        {
            choir[k] += glide * 0.3f * (swells[k] - choir[k]);
            const auto wave = [&] (std::size_t v, double hz) {
                auto& p = turns[k][v];
                p += hz / rate;
                p -= p >= 1.0 ? 1.0 : 0.0;
                return static_cast<float> (2.0 * p - 1.0);
            };
            const auto hz = pitch (chord[k]);
            const auto open = 0.02f + 0.12f * choir[k];   // brighter as it comes up
            auto& soft = softened[k];
            const auto a = wave (0, hz * 0.9965), b = wave (1, hz * 1.0035);
            soft[0] += open * (a - soft[0]);
            soft[1] += open * (b - soft[1]);
            soft[2] += open * (soft[0] - soft[2]);
            soft[3] += open * (soft[1] - soft[3]);
            held.left += choir[k] * soft[2];
            held.right += choir[k] * soft[3];
        }

        const Frame both { riff.left + 0.9f * harp.left, riff.right + 0.9f * harp.right };
        const auto wet = tape.tick ({ heard[2] * both.left, heard[2] * both.right });
        const auto far = room.tick ({ 0.5f * harp.left + 0.6f * held.left + 0.35f * wet.left, 0.5f * harp.right + 0.6f * held.right + 0.35f * wet.right });
        return Ceiling::ceiling (Frame { 0.8f * (riff.left + harp.left + 0.35f * held.left + wet.left + 0.5f * far.left),
                                         0.8f * (riff.right + harp.right + 0.35f * held.right + wet.right + 0.5f * far.right) });
    }

    const System& chosen() const noexcept { return *all[now]; }
    int pushed() const noexcept { return pushes; }
    int plucked (std::size_t k) const noexcept { return plucks[k]; }                                // how many notes each movement has played
    double note (std::size_t k) const noexcept { return 57.0 + scale (static_cast<int> (stood[k])); }   // and the last of them

private:
    using Ceiling = MatrixMixer<1, 1, 1>;
    static double pitch (double note) noexcept { return 440.0 * std::exp2 ((note - 69.0) / 12.0); }
    // A minor pentatonic up from A3: every note of it sits over both of the riff's chords.
    static double scale (int step) noexcept
    {
        constexpr std::array<double, 5> notes { 0.0, 3.0, 5.0, 7.0, 10.0 };
        return 12.0 * (step / 5) + notes[static_cast<std::size_t> (step % 5)];
    }
    int stepNow (std::size_t k) const noexcept { return std::clamp (static_cast<int> (std::lround ((all[now]->level (k) * 0.55 + 0.5) * (steps - 1))), 0, static_cast<int> (steps) - 1); }

    // Each note that comes in: the movement that has gone furthest since it last played plays where it is now, in time. If nothing
    // has moved, nothing plays. A big jump brings a second one with it.
    void hit() noexcept
    {
        if (settings.hits > 0.005)
        {
            const auto turn = 2.4 * (pushes++ % 1000);
            shove (0.5 * settings.hits, std::cos (turn), std::sin (turn));
        }
        for (int n = 0; n < 2; ++n)
        {
            std::size_t one = 0;
            auto far = 0;
            for (std::size_t k = 0; k < 4; ++k)
                if (const auto moved = std::abs (stepNow (k) - stood[k]); moved > far)
                {
                    far = moved;
                    one = k;
                }
            if (far < (n == 0 ? 2 : 5))
                return;
            stood[one] = stepNow (one);
            ++plucks[one];
            const auto hard = std::min (1.0f, 0.55f + 0.06f * static_cast<float> (far));
            constexpr std::array<float, 4> sides { -0.65f, 0.65f, -0.25f, 0.3f };
            strings[string++ % strings.size()].pluck (pitch (note (one)), hard, std::min (1.0f, 0.12f * static_cast<float> (far)), sides[one], chance);
        }
    }
    // A push arrives over about a tenth of a second, so it bends the movement and never jolts it.
    struct Shove { double left = 0.0, x = 0.0, y = 0.0; };
    void shove (double hard, double x, double y) noexcept { shoves[shoved++ % shoves.size()] = { hard, x, y }; }

    void control() noexcept
    {
        auto& s = *all[now];
        s.set (settings.knobs);
        for (auto& p : shoves)
            if (p.left > 0.001)
            {
                const auto part = p.left * (1.0 - std::exp (-25.0 * tickSamples / rate));
                s.push (part, p.x, p.y);
                p.left -= part;
            }
        const auto time = s.pace() * std::clamp (settings.speed, 0.01, 30.0) * tickSamples / rate;
        const auto parts = 1 + static_cast<int> (time / s.longest());
        for (int i = 0; i < parts; ++i)
            s.step (time / parts);

        // The filter: at 0 wide open, and by the middle of the knob sweeping four octaves and more.
        const auto f = std::clamp (settings.filter, 0.0, 1.0), depth = std::min (1.0, 1.6 * f);
        const auto up = (1.0 - depth) * std::log2 (18000.0) + depth * (std::log2 (700.0) + (1.6 + 1.6 * f) * s.level (0));
        Fold::Settings d;
        d.amount = static_cast<float> (f * (0.6 + 0.4 * s.level (1)));
        push = static_cast<float> (1.0 + 2.5 * f);   // the harder it is pushed in the more it folds, and it comes back as loud
        back = static_cast<float> (1.0 + 1.1 * f);
        d.mix = static_cast<float> (std::min (1.0, 1.5 * f));
        fold.set (d);
        Filter::Settings l;
        l.hz = static_cast<float> (std::clamp (std::exp2 (up), 40.0, 19000.0));
        l.resonance = static_cast<float> (f * (0.6 + 0.25 * s.level (1)));
        l.drive = static_cast<float> (0.35 * f);
        low.set (l);

        const auto e = std::clamp (settings.echo, 0.0, 1.0), throws = 0.5 + 0.5 * s.level (2);
        TapeEcho::Settings t;
        t.seconds = 0.375f;   // three sixteenths at 120
        t.feedback = static_cast<float> (0.35 + 0.5 * e * throws);
        t.tone = 0.7f;
        tape.set (t);
        wanted[2] = static_cast<float> (3.2 * e * throws * throws);
        wanted[3] = static_cast<float> (0.75 * f * s.level (3));

        const auto here = std::min (1.0, 2.0 * follower.level());   // it goes when the sound does
        for (std::size_t k = 0; k < 4; ++k)
        {
            const auto v = std::clamp (0.35 + 0.8 * s.level (k), 0.0, 1.0);
            swells[k] = static_cast<float> (0.95 * settings.swell * here * v * v);
        }
        Spaces::Settings r;
        r.type = 3;
        r.decay = 1.2f;
        room.set (r);
    }

    static constexpr std::array<double, 4> chord { 57.0, 64.0, 67.0, 72.0 };   // A E G C: A minor 7 on the first bar, F major 9 on the second
    Waterwheel wheel;
    MagnetPendulum magnets;
    SloshTray tray;
    ThreeBodies bodies;
    SteelStrip strip;
    WonkySystem wonky;
    std::array<System*, systems> all { &wheel, &magnets, &tray, &bodies, &strip, &wonky };
    std::size_t now = 0, string = 0;
    Settings settings;
    Onset onset;
    LevelFollower follower;
    Fold fold;
    Filter low;
    TapeEcho tape;
    Spaces room;
    Chance chance { 11 };
    std::array<HarpString, 10> strings;
    std::array<Shove, 8> shoves {};
    std::size_t shoved = 0;
    std::array<int, 4> stood { 6, 6, 6, 6 }, plucks {};
    std::array<float, 4> wanted {}, heard {}, swells {}, choir {};
    std::array<std::array<double, 2>, 4> turns {};
    std::array<std::array<float, 4>, 4> softened {};
    double rate = 48000.0;
    float glide = 0.001f, push = 1.0f, back = 1.0f;
    int left = 0, pushes = 0;
};
}
