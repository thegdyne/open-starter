// SynthVoice.h (source/library/rumination-lab/sound). Its engine is Emilie Gillet's own code: these hold it to a take of the
// original, and hold what is round it.
#if defined (__clang__)
    #pragma float_control(precise, on)
    #pragma clang fp contract(off)
#endif

#include "../source/library/rumination-lab/sound/Glide.h"
#include "../source/library/rumination-lab/sound/SynthVoice.h"
#include "helpers/synth_voice_take.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

using namespace rumination;

namespace
{
using Model = SynthVoice::Model;
using Sound = std::vector<Frame>;

double noteHz (double midi) { return 440.0 * std::exp2 ((midi - 69.0) / 12.0); }
const char* nameOf (std::size_t model) { return SynthVoice::about[model].name; }

SynthVoice::Settings plain (std::size_t model)
{
    SynthVoice::Settings s;
    s.model = static_cast<Model> (model);
    return s;
}

SynthVoice made (const SynthVoice::Settings& s, double rate = 48000.0, std::uint32_t seed = 5)
{
    SynthVoice v;
    v.set (s);
    v.prepare (rate, Random { seed });
    return v;
}

Sound play (SynthVoice& v, double seconds, double rate = 48000.0)
{
    Sound out (static_cast<std::size_t> (seconds * rate));
    for (auto& x : out)
        x = v.tick();
    return out;
}

double power (const Sound& x)
{
    auto sum = 0.0;
    for (const auto& f : x)
        sum += static_cast<double> (f.left) * static_cast<double> (f.left) + static_cast<double> (f.right) * static_cast<double> (f.right);
    return sum / static_cast<double> (std::max<std::size_t> (1, x.size()));
}
double decibels (double ratio) { return 10.0 * std::log10 (ratio + 1.0e-30); }

double at (const Sound& x, double hz, double rate)
{
    auto c = 0.0, s = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const auto turn = 6.283185307179586 * hz * static_cast<double> (i) / rate, fade = 0.5 - 0.5 * std::cos (6.283185307179586 * static_cast<double> (i) / static_cast<double> (x.size()));
        c += fade * std::cos (turn) * static_cast<double> (x[i].left);
        s += fade * std::sin (turn) * static_cast<double> (x[i].left);
    }
    return 4.0 * std::sqrt (c * c + s * s) / static_cast<double> (x.size());
}
}

TEST_CASE ("SynthVoice: it is the original, held to a take of it", "[synthvoice]")
{
    std::size_t next = 0;
    for (std::size_t model = 0; model < SynthVoice::models; ++model)
        for (const auto drones : { false, true })
        {
            const auto wave = [] (double from) { return 0.5 - 0.5 * std::cos (6.283185307179586 * from); };
            auto s = plain (model);
            s.harmonics = wave (0.17);
            s.timbre = wave (0.25);
            s.morph = wave (0.2);
            s.decay = 0.6;
            s.colour = 0.3;
            s.timbreByStrike = 0.4;
            s.pitchByStrike = -0.1;
            s.morphByStrike = 0.3;
            s.drones = drones;
            auto v = made (s);
            v.strike (noteHz (48.0));
            // The snare's other side, droning, is two oscillators that reset each other: a last digit rounded another way, as on a Mac,
            // and they are out of step in 30 ms, as loud as before. So that one is held to its loudness.
            const auto drifts = drones && static_cast<Model> (model) == Model::snareDrum;
            auto apart = 0.0, all = 0.0, loud = 0.0, wasLoud = 0.0;
            for (int i = 0; i < 24000; ++i)
            {
                if (i == 12000)
                    v.release();
                if (i == 22800)
                    v.strike (noteHz (55.0));
                const auto x = v.tick();
                if (i % synthVoiceTakeEvery != 0)
                    continue;
                for (const auto right : { false, true })
                {
                    const auto y = right ? x.right : x.left;
                    const auto was = static_cast<double> (synthVoiceTake[next++]);
                    if (drifts && right)
                    {
                        loud += static_cast<double> (y) * static_cast<double> (y);
                        wasLoud += was * was;
                        continue;
                    }
                    apart += (static_cast<double> (y) - was) * (static_cast<double> (y) - was);
                    all += was * was;
                }
            }
            INFO (nameOf (model) << (drones ? ", droning: " : ", struck: ") << decibels (apart / all) << " dB apart");
            // Where the last digits differ from one machine to the next, what feeds back on itself drifts a little.
            CHECK (decibels (apart / all) < -30.0);
            if (drifts)
                CHECK (std::abs (decibels (loud / wasLoud)) < 1.0);
        }
    CHECK (next == synthVoiceTake.size());
}

TEST_CASE ("SynthVoice: every model sounds when struck and when it drones, as loud at any rate", "[synthvoice]")
{
    for (std::size_t model = 0; model < SynthVoice::models; ++model)
        for (const auto drones : { false, true })
        {
            const auto loud = [&] (double rate) {
                auto s = plain (model);
                s.drones = drones;
                auto v = made (s, rate);
                v.strike (noteHz (48.0));
                return power (play (v, 2.0, rate));
            };
            const auto base = loud (48000.0);
            INFO (nameOf (model) << (drones ? ", droning, " : ", struck, ") << decibels (base) << " dB");
            CHECK (decibels (base) > -60.0);
            for (const auto rate : { 44100.0, 96000.0 })
                CHECK (std::abs (decibels (loud (rate) / base)) < 0.5);
        }
}

TEST_CASE ("SynthVoice: a note is in tune at any rate, bends, and goes with Frequency", "[synthvoice]")
{
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
    {
        auto s = plain (static_cast<std::size_t> (Model::fm));
        s.timbre = 0.0;   // a sine
        s.drones = true;
        auto v = made (s, rate);
        const auto heard = [&] (double midi) {
            play (v, 0.3, rate);
            const auto x = play (v, 2.0, rate);
            INFO (rate << ' ' << midi);
            CHECK (at (x, noteHz (midi), rate) > 0.4);
            // Two seconds tell 2 Hz apart, so 5 cents either way of C6 show.
            CHECK (at (x, noteHz (midi), rate) > 1.5 * at (x, noteHz (midi + 0.06), rate));
            CHECK (at (x, noteHz (midi), rate) > 1.5 * at (x, noteHz (midi - 0.06), rate));
        };
        v.strike (noteHz (84.0));
        heard (84.0);
        v.move ({ .bend = 7.0 });
        heard (91.0);
        v.move ({});
        s.frequency += 5.0;
        v.set (s);
        heard (89.0);
    }
}

TEST_CASE ("SynthVoice: a strike comes when it says, again on a held note, and force is how loud", "[synthvoice]")
{
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
    {
        auto v = made (plain (static_cast<std::size_t> (Model::folder)), rate);
        CHECK (power (play (v, 0.2, rate)) < 1.0e-9);
        v.strike (noteHz (60.0));
        const auto first = play (v, 1.0, rate);
        auto most = 0.0f;
        for (const auto& f : first)
            most = std::max (most, std::abs (f.left));
        const auto began = static_cast<double> (std::find_if (first.begin(), first.end(), [&] (const Frame& f) { return std::abs (f.left) > 0.01f * most; }) - first.begin());
        INFO (rate << ": began at " << began << ", says " << v.lateBy());
        CHECK (began >= v.lateBy() - 0.0015 * rate);
        CHECK (began <= v.lateBy() + 0.0015 * rate);
        play (v, 1.0, rate);
        const auto before = power (play (v, 0.1, rate));
        v.strike (noteHz (60.0));
        CHECK (power (play (v, 0.1, rate)) > 100.0 * before);
    }
    const auto loud = [] (double force) {
        auto v = made (plain (static_cast<std::size_t> (Model::struckBars)));
        play (v, 0.1);
        v.strike (noteHz (60.0), force);
        return power (play (v, 0.5));
    };
    CHECK (std::abs (decibels (loud (0.5) / loud (1.0)) + 6.0) < 1.0);
    CHECK (loud (0.0) < 0.001 * loud (1.0));
}

TEST_CASE ("SynthVoice: what is picked is told, and only where there is something to pick", "[synthvoice]")
{
    for (std::size_t model = 0; model < SynthVoice::models; ++model)
    {
        auto s = plain (model);
        const auto kind = static_cast<Model> (model);
        const auto fm = kind == Model::fmBass || kind == Model::fmKeys || kind == Model::fmPads;
        const auto chord = kind == Model::stringMachine || kind == Model::chip || kind == Model::chords;
        for (const auto turn : { 0.0, 1.0 })
        {
            s.harmonics = turn;
            auto v = made (s);
            v.strike (noteHz (48.0));
            play (v, 0.05);
            INFO (nameOf (model) << ' ' << turn);
            CHECK (v.picked() == (fm ? (turn > 0.5 ? 31 : 0) : chord ? (turn > 0.5 ? 10 : 0) : -1));
        }
    }
}

TEST_CASE ("SynthVoice: the same seed is the same sound, prepared again it is new, and two don't disturb each other", "[synthvoice]")
{
    const auto apart = [] (const Sound& a, const Sound& b) {
        auto sum = 0.0;
        for (std::size_t i = 0; i < a.size(); ++i)
            sum += static_cast<double> (std::abs (a[i].left - b[i].left));
        return sum;
    };
    for (std::size_t model = 0; model < SynthVoice::models; ++model)
    {
        INFO (nameOf (model));
        auto one = made (plain (model), 48000.0, 1), other = made (plain (model), 48000.0, 2);
        one.strike (noteHz (50.0));
        const auto alone = play (one, 0.5);
        one.prepare (48000.0, Random { 1 });
        one.strike (noteHz (50.0));
        other.strike (noteHz (57.0));
        Sound beside;
        for (std::size_t i = 0; i < alone.size(); ++i)
        {
            beside.push_back (one.tick());
            other.tick();
        }
        CHECK (apart (alone, beside) == 0.0);
    }
    auto noise = made (plain (static_cast<std::size_t> (Model::noise)), 48000.0, 1), another = made (plain (static_cast<std::size_t> (Model::noise)), 48000.0, 2);
    noise.strike (noteHz (50.0));
    another.strike (noteHz (50.0));
    CHECK (apart (play (noise, 0.5), play (another, 0.5)) > 1.0);
}

TEST_CASE ("SynthVoice: it rests when silent, and wakes as if it hadn't", "[synthvoice]")
{
    for (const auto rate : { 44100.0, 48000.0 })
        for (const auto model : { Model::twoWaves, Model::struckBars, Model::snareDrum, Model::wavetable })
        {
            auto s = plain (static_cast<std::size_t> (model));
            auto v = made (s, rate);
            v.strike (noteHz (48.0));   // and never let go
            play (v, 12.0, rate);
            CHECK (power (play (v, 1.0, rate)) == 0.0);
            // The knobs are turned while it rests, and it wakes with them where they are now.
            s.timbre = 0.9;
            s.frequency = 60.0;
            v.set (s);
            play (v, 1.0, rate);
            auto fresh = made (s, rate);
            play (fresh, 0.2, rate);
            v.strike (noteHz (55.0));
            fresh.strike (noteHz (55.0));
            INFO (nameOf (static_cast<std::size_t> (model)) << " at " << rate);
            const auto woken = power (play (v, 0.5, rate)), first = power (play (fresh, 0.5, rate));
            CHECK (std::abs (decibels (woken / first)) < 1.5);
        }
}

TEST_CASE ("SynthVoice: whatever goes in, what comes out is sound and never past 1", "[synthvoice]")
{
    SynthVoice unprepared;
    unprepared.strike (440.0);
    unprepared.release();
    CHECK (unprepared.tick().left == 0.0f);

    const auto nan = std::numeric_limits<double>::quiet_NaN(), infinity = std::numeric_limits<double>::infinity();
    const std::array nasty { nan, infinity, -infinity, 1.0e300, -1.0e300, 0.0, 1.0, 1.0, -1.0, 0.5, 40.0, 127.0, 20000.0 };
    for (std::size_t model = 0; model < SynthVoice::models; ++model)
    {
        auto v = made (plain (model), model % 2 == 0 ? 48000.0 : 44100.0);
        Random random { static_cast<std::uint32_t> (model) };
        const auto any = [&] { return random.chance (0.3) ? random.next() : nasty[random.pick (nasty.size())]; };
        auto sane = true;
        auto peak = 0.0f;
        for (int i = 0; i < 200000; ++i)
        {
            if (i % 500 == 0)
            {
                auto s = plain (random.chance (0.05) ? random.pick (SynthVoice::models) : model);
                for (auto* const x : { &s.frequency, &s.harmonics, &s.timbre, &s.morph, &s.decay, &s.colour, &s.timbreByStrike, &s.pitchByStrike, &s.morphByStrike })
                    *x = any();
                s.drones = random.chance (0.3);
                v.set (s);
                v.move ({ any(), any(), any(), any() });
                if (random.chance (0.3))
                    v.release();
                else
                    v.strike (any(), any());
            }
            const auto y = v.tick();
            sane = sane && isSane (static_cast<double> (y.left)) && isSane (static_cast<double> (y.right));
            peak = std::max ({ peak, std::abs (y.left), std::abs (y.right) });
        }
        INFO (nameOf (model) << ", peak " << static_cast<double> (peak));
        CHECK (sane);
        CHECK (peak <= 1.0f);
        // And it still works.
        v.set (plain (model));
        v.move ({});
        play (v, 1.0);
        v.strike (noteHz (60.0));
        CHECK (power (play (v, 0.3)) > 1.0e-7);
    }
}

TEST_CASE ("SynthVoice: what it takes of a processor core, sounding and long after", "[synthvoice][load]")
{
    for (std::size_t model = 0; model < SynthVoice::models; ++model)
    {
        auto v = made (plain (model));
        const auto weigh = [&] {
            const auto start = std::chrono::steady_clock::now();
            const auto x = play (v, 2.0);
            CHECK (x.size() == 96000);
            return 50.0 * std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
        };
        v.strike (noteHz (48.0));
        const auto sounding = weigh();
        auto most = 0.0, after = 0.0;
        for (int k = 0; k < 6; ++k)
        {
            after = weigh();
            most = std::max (most, after);
        }
        std::printf ("%-17s %.1f%% of a core, at most %.1f%% as it dies away, %.1f%% long after\n", nameOf (model), sounding, most, after);
        CHECK (most < 4.0 * sounding + 1.0);
    }
}
