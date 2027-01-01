// The matrix mixer (source/library/rumination-lab/sound/MatrixMixer.h) on its own, with parts so plain that every number is known.

#include "../source/library/rumination-lab/sketch/matrix-mixer.h"
#include "../source/library/rumination-lab/sound/MatrixMixer.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <utility>
#include <vector>

namespace
{
enum Source : std::size_t { fromInput, fromA, fromB, soundCount, fromDrift = soundCount, sourceCount };
enum Target : std::size_t { toOutput, toA, toB, toDial, targetCount };
constexpr std::array<rumination::Travel, targetCount> travels { {
    { 0.0, 1.0, 1.0, 0.0, 1.0, 0.0, 1.0 },
    { 0.0, 1.0, 1.0, 0.0, 1.0, 0.0, 1.0 },
    { 0.0, 1.0, 1.0, 0.0, 1.0, 0.0, 1.0 },
    { 0.0, 1.0, 1.0, 0.0, 0.5, 0.0, 1.0 } } };
using Mixer = rumination::MatrixMixer<sourceCount, targetCount, soundCount>;
using Signals = std::array<rumination::Signal, sourceCount>;
constexpr double rate = 48000.0;

Mixer::Settings opening()
{
    Mixer::Settings s;
    s.set = { 1.0, 1.0, 1.0, 0.4 };
    s.sources = { fromInput, fromA, fromB, fromDrift };
    s.targets = { toOutput, toA, toB, toDial };
    return s;
}

// The mixer with an effect at A and another at B: each gives back what goes in, times its gain.
struct Rig
{
    Mixer mixer { travels };
    Mixer::Settings settings = opening();
    double drift = 0.0;
    float gainA = 1.0f, gainB = 1.0f;
    int at = 0;

    Rig() { mixer.prepare (rate); }

    float tick (float in)
    {
        if (at++ % rumination::tickSamples == 0)
        {
            Signals signals {};
            signals[fromDrift].now = drift;
            mixer.control (settings, signals);
        }
        mixer.arrives (fromInput, { in, in });
        const auto& into = mixer.mix();
        const auto a = into[toA], b = into[toB];
        const auto out = Mixer::ceiling (into[toOutput]);
        mixer.returns (fromA, { gainA * a.left, gainA * a.right });
        mixer.returns (fromB, { gainB * b.left, gainB * b.right });
        return out.left;
    }

    // The loudest it gets over this long, of a sine at this level.
    float loudest (double seconds, float level)
    {
        auto most = 0.0f;
        for (int i = 0; i < static_cast<int> (seconds * rate); ++i)
            most = std::max (most, std::abs (tick (level * std::sin (0.1f * static_cast<float> (at % 62832)))));
        return most;
    }
};

bool close (double a, double b, double by) { return std::abs (a - b) < by; }
}

TEST_CASE ("MatrixMixer: silent with its knobs at 0, and a sound goes through as far as its knob is turned", "[library][mixer]")
{
    Rig rig;
    CHECK (rig.loudest (0.5, 0.5f) <= 0.0f);

    rig.settings.sends[0][0] = 0.5;
    rig.loudest (0.3, 0.5f);
    CHECK (close (static_cast<double> (rig.loudest (0.3, 0.5f)), 0.25, 0.002));

    // The way in's own level is over all that goes there.
    rig.settings.set[toOutput] = 0.5;
    rig.loudest (0.3, 0.5f);
    CHECK (close (static_cast<double> (rig.loudest (0.3, 0.5f)), 0.125, 0.002));
    CHECK (close (rig.mixer.value (toDial), 0.4, 1.0e-9));
}

TEST_CASE ("MatrixMixer: any column can follow any sound and any row go to any way in", "[library][mixer]")
{
    Rig rig;
    rig.gainB = 0.5f;
    rig.settings.sources = { fromDrift, fromB, fromInput, fromA };
    rig.settings.targets = { toDial, toB, toOutput, toA };
    rig.settings.sends[2][1] = 1.0;   // the input into B
    rig.settings.sends[1][2] = 1.0;   // B into the output
    rig.loudest (0.5, 0.5f);
    CHECK (close (static_cast<double> (rig.loudest (0.3, 0.5f)), 0.25, 0.003));

    // The same sound into the same place twice adds up, to 1 at most.
    rig.settings.sources = { fromInput, fromInput, fromInput, fromA };
    rig.settings.targets = { toOutput, toOutput, toDial, toA };
    rig.settings.sends = {};
    rig.settings.sends[0][0] = rig.settings.sends[1][1] = 0.3;
    rig.loudest (0.5, 0.5f);
    CHECK (close (static_cast<double> (rig.loudest (0.3, 0.5f)), 0.3, 0.003));
    rig.settings.sends[0][0] = rig.settings.sends[1][1] = 0.9;
    rig.loudest (0.3, 0.5f);
    CHECK (close (static_cast<double> (rig.loudest (0.3, 0.5f)), 0.5, 0.003));
}

TEST_CASE ("MatrixMixer: a movement into a way in moves its level, and into a control moves that", "[library][mixer]")
{
    Rig rig;
    rig.settings.sends[0][0] = 1.0;
    rig.settings.sends[3][0] = 0.5;
    rig.settings.sends[3][3] = 1.0;
    rig.drift = -1.0;
    rig.loudest (0.3, 0.5f);
    CHECK (close (static_cast<double> (rig.loudest (0.3, 0.5f)), 0.25, 0.003));
    CHECK (close (rig.mixer.value (toDial), 0.0, 1.0e-9));
    rig.drift = 1.0;
    rig.loudest (0.3, 0.5f);
    CHECK (close (static_cast<double> (rig.loudest (0.3, 0.5f)), 0.5, 0.003));
    CHECK (close (rig.mixer.value (toDial), 0.9, 1.0e-9));
}

TEST_CASE ("MatrixMixer: a sound moves a control by how loud it is, the same from two columns", "[library][mixer]")
{
    Rig rig;
    rig.settings.sources = { fromInput, fromInput, fromB, fromDrift };
    rig.settings.sends[0][3] = 1.0;
    rig.loudest (0.5, 0.0f);
    CHECK (close (rig.mixer.value (toDial), 0.4, 1.0e-9));
    rig.loudest (0.5, 0.5f);   // -6 dB is all the way up
    CHECK (rig.mixer.value (toDial) > 0.88);
    CHECK (close (rig.mixer.sending()[0], rig.mixer.sending()[1], 1.0e-12));
    CHECK (rig.loudest (0.1, 0.5f) <= 0.0f);   // it moves it, and isn't heard
}

TEST_CASE ("MatrixMixer: effects hear each other one sample later, so a loop has no block of delay", "[library][mixer]")
{
    Rig rig;
    rig.settings.sends[0][1] = 1.0;   // in > A > B > out
    rig.settings.sends[1][2] = 1.0;
    rig.settings.sends[2][0] = 1.0;
    rig.loudest (0.5, 0.0f);
    std::array<float, 8> heard {};
    for (std::size_t i = 0; i < heard.size(); ++i)
        heard[i] = rig.tick (i == 0 ? 0.5f : 0.0f);
    CHECK (std::abs (heard[0]) + std::abs (heard[1]) < 1.0e-6f);
    CHECK (close (static_cast<double> (heard[2]), 0.5, 0.003));
}

TEST_CASE ("MatrixMixer: with every knob up and effects that double, it stays under 1 and in the middle", "[library][mixer]")
{
    Rig rig;
    rig.gainA = rig.gainB = 2.0f;
    for (auto& column : rig.settings.sends)
        column.fill (1.0);
    auto most = 0.0f;
    auto sum = 0.0;
    constexpr int length = 5 * 48000;
    for (int i = 0; i < length; ++i)
    {
        const auto out = rig.tick (0.9f * std::sin (0.05f * static_cast<float> (i % 125664)) + 0.1f);
        REQUIRE (std::isfinite (out));
        most = std::max (most, std::abs (out));
        sum += static_cast<double> (out);
    }
    CHECK (most <= 1.0f);
    CHECK (std::abs (sum / length) < 0.15);
}

TEST_CASE ("MatrixMixer: a bad number from an effect or outside doesn't stay", "[library][mixer]")
{
    Rig rig;
    for (auto& column : rig.settings.sends)
        column.fill (0.4);
    rig.loudest (0.2, 0.3f);
    const auto bad = std::numeric_limits<float>::quiet_NaN();
    rig.gainA = bad;
    rig.tick (bad);
    rig.tick (std::numeric_limits<float>::infinity());
    rig.gainA = 1.0f;
    for (int i = 0; i < 4800; ++i)
        REQUIRE (std::isfinite (rig.tick (0.1f)));
    CHECK (rig.loudest (0.2, 0.3f) > 0.05f);
}

TEST_CASE ("MatrixMixer: patching it while it plays doesn't click", "[library][mixer]")
{
    Rig rig;
    rig.settings.sends[0][0] = 1.0;
    rig.loudest (0.3, 0.0f);
    auto was = 0.0f, jump = 0.0f;
    for (int i = 0; i < 48000; ++i)
    {
        if (i == 12000)
            rig.settings.sources[0] = fromDrift;
        if (i == 24000)
            rig.settings.sources[0] = fromInput;
        if (i == 36000)
            rig.settings.targets[0] = toDial;
        const auto out = rig.tick (0.5f);   // a steady level, so any step is the mixer's
        if (i > rig.mixer.latencySamples())
            jump = std::max (jump, std::abs (out - was));
        was = out;
    }
    CHECK (jump < 0.003f);
}

namespace
{
// Two effects that change nothing but are late, A by 48 samples and B by 96.
struct LateRig
{
    static constexpr std::size_t lateA = 48, lateB = 96;
    Mixer mixer { travels, { 0, static_cast<int> (lateA), static_cast<int> (lateB) } };
    Mixer::Settings settings = opening();
    std::array<float, lateA> a {};
    std::array<float, lateB> b {};
    std::size_t at = 0;

    LateRig() { mixer.prepare (rate); }

    float tick (float in)
    {
        if (at % static_cast<std::size_t> (rumination::tickSamples) == 0)
            mixer.control (settings, Signals {});
        mixer.arrives (fromInput, { in, in });
        const auto& into = mixer.mix();
        const auto intoA = into[toA].left, intoB = into[toB].left;
        const auto out = Mixer::ceiling (into[toOutput]).left;
        const auto fromTheA = std::exchange (a[at % lateA], intoA), fromTheB = std::exchange (b[at % lateB], intoB);
        mixer.returns (fromA, { fromTheA, fromTheA });
        mixer.returns (fromB, { fromTheB, fromTheB });
        ++at;
        return out;
    }

    // How loud a sine comes out, against how loud it goes in.
    double gain (double hz)
    {
        auto sum = 0.0;
        for (int i = 0; i < 48000; ++i)
        {
            const auto out = static_cast<double> (tick (0.1f * static_cast<float> (std::sin (6.283185307179586 * hz * i / rate))));
            sum += i >= 24000 ? out * out : 0.0;
        }
        return std::sqrt (sum / 24000.0) / (0.1 * std::sqrt (0.5));
    }
};
constexpr std::array hzs { 100.0, 250.0, 500.0, 1000.0, 1500.0, 5000.0 };
}

TEST_CASE ("MatrixMixer: a late effect mixed with the dry sound, or another path, cancels nothing", "[library][mixer]")
{
    LateRig rig;
    CHECK (rig.mixer.latencySamples() == 48 + 96 + 2);
    using Route = std::array<std::size_t, 2>;   // a column (input, A, B) into a row (output, A, B)
    const auto adds = [&rig] (std::initializer_list<Route> whole, std::initializer_list<Route> half) {
        rig.settings.sends = {};
        for (const auto& [from, to] : whole)
            rig.settings.sends[from][to] = 1.0;
        for (const auto& [from, to] : half)
            rig.settings.sends[from][to] = 0.5;
        rig.gain (200.0);
        for (const auto hz : hzs)
        {
            CAPTURE (hz);
            CHECK (close (rig.gain (hz), 0.5 * static_cast<double> (half.size()), 0.02));
        }
    };
    adds ({ { 0, 1 } }, { { 0, 0 }, { 1, 0 } });                                // dry and A
    adds ({ { 0, 1 }, { 0, 2 } }, { { 0, 0 }, { 1, 0 }, { 2, 0 } });            // dry, A and B side by side
    adds ({ { 0, 1 }, { 1, 2 } }, { { 0, 0 }, { 2, 0 } });                      // dry, and A into B
    adds ({ { 0, 2 }, { 2, 1 } }, { { 0, 0 }, { 1, 0 }, { 2, 0 } });            // the other way round, and B by itself
}

TEST_CASE ("MatrixMixer: it is as late as it says, whatever is patched", "[library][mixer]")
{
    const auto lateness = [] (std::initializer_list<std::array<std::size_t, 2>> on) {
        LateRig rig;
        for (const auto& [from, to] : on)
            rig.settings.sends[from][to] = 1.0;
        for (int i = 0; i < 48000; ++i)
            rig.tick (0.0f);
        for (int i = 0; i < 1000; ++i)
            if (std::abs (rig.tick (i == 0 ? 0.5f : 0.0f)) > 0.25f)
                return i;
        return -1;
    };
    CHECK (lateness ({ { 0, 0 } }) == 146);
    CHECK (lateness ({ { 0, 1 }, { 1, 0 } }) == 146);
    CHECK (lateness ({ { 0, 1 }, { 1, 2 }, { 2, 0 } }) == 146);
    CHECK (lateness ({ { 0, 2 }, { 2, 1 }, { 1, 0 } }) == 146);
}

TEST_CASE ("MatrixMixer: how heavy it is", "[library][load]")
{
    Rig rig;
    for (auto& column : rig.settings.sends)
        column.fill (0.3);
    constexpr int seconds = 4;
    const auto from = std::chrono::steady_clock::now();
    const auto most = rig.loudest (seconds, 0.3f);
    const auto took = std::chrono::duration<double> (std::chrono::steady_clock::now() - from).count();
    std::printf ("LOAD %-20s %5.2f%% of a core\n", "Matrix Mixer", 100.0 * took / seconds);
    CHECK (most > 0.0f);
    CHECK (took < 0.25 * seconds);
}

TEST_CASE ("MatrixMixer: a small knob moves a dial or a way in, by a movement or by how loud a sound is", "[library][mixer][direct]")
{
    Rig rig;
    rig.settings.direct[toDial] = { 0.5, fromDrift };
    rig.drift = 1.0;
    rig.loudest (0.1, 0.0f);
    CHECK (std::abs (rig.mixer.value (toDial) - 0.65) < 1.0e-9);
    rig.settings.direct[toDial].amount = -0.5;
    rig.loudest (0.1, 0.0f);
    CHECK (std::abs (rig.mixer.value (toDial) - 0.15) < 1.0e-9);
    rig.settings.direct[toDial] = { 1.0, fromInput };
    rig.loudest (0.1, 0.5f);
    CHECK (std::abs (rig.mixer.value (toDial) - 0.9) < 0.01);

    // Into a way in: it shuts it, and no sound goes through the small knob itself.
    rig.settings.sends[0][0] = 1.0;
    const auto open = rig.loudest (0.1, 0.5f);
    rig.settings.direct[toOutput] = { -1.0, fromDrift };
    rig.loudest (0.2, 0.5f);
    CHECK (open > 0.4f);
    CHECK (rig.loudest (0.1, 0.5f) < 0.001f);
    rig.settings.sends[0][0] = 0.0;
    rig.settings.direct[toOutput] = { 1.0, fromInput };
    rig.loudest (0.2, 0.5f);
    CHECK (rig.loudest (0.1, 0.5f) < 0.001f);
}

TEST_CASE ("MatrixMixer: a small knob on a send opens and closes it, from where its knob is set", "[library][mixer][direct]")
{
    Rig rig;
    rig.settings.sendDirect[0][0] = { 1.0, fromDrift };   // the input into the output, from shut
    const auto heard = [&] (double drift) {
        rig.drift = drift;
        rig.loudest (0.1, 0.5f);
        return static_cast<double> (rig.loudest (0.1, 0.5f));
    };
    CHECK (heard (0.0) < 0.001);
    CHECK (close (heard (0.6), 0.3, 0.003));
    CHECK (close (rig.mixer.sends()[0][0], 0.6, 1.0e-9));
    CHECK (heard (-1.0) < 0.001);
    rig.settings.sends[0][0] = 0.8;
    rig.settings.sendDirect[0][0].amount = -0.5;   // and upside down, from open
    CHECK (close (heard (1.0), 0.15, 0.003));
    CHECK (close (heard (-1.0), 0.5, 0.003));   // it stops at full

    // On a knob that moves a dial it turns that up and down.
    rig.settings.sendDirect = {};
    rig.settings.sources[1] = fromDrift;
    rig.settings.sends[1][3] = 0.2;
    rig.settings.sendDirect[1][3] = { 0.5, fromDrift };
    heard (1.0);
    CHECK (close (rig.mixer.value (toDial), 0.4 + 0.5 * 0.7, 1.0e-9));
}

TEST_CASE ("MatrixMixer: a send that a mover has keeps up with a fast one", "[library][mixer][direct]")
{
    // A steady level through one send, half open, moved right up and down 60 times a second.
    Rig rig;
    rig.settings.sends[0][0] = 0.5;
    rig.settings.sendDirect[0][0] = { 0.5, fromDrift };
    auto low = 1.0f, high = 0.0f;
    for (int i = 0; i < 48000; ++i)
    {
        rig.drift = std::sin (6.283185307179586 * 60.0 * i / rate);
        const auto out = rig.tick (0.5f);
        if (i > 24000)
        {
            low = std::min (low, out);
            high = std::max (high, out);
        }
    }
    INFO ("from " << low << " to " << high);
    CHECK (high - low > 0.35f);   // all of it is 0.5
}

TEST_CASE ("MatrixMixer: a send that opens and shuts doesn't shift what is held back to meet it", "[library][mixer][direct]")
{
    // The dry sound waits for A, which is 48 samples late, while A's way in is opened and shut. Alone, the dry sound has to come out the same all through.
    using Late = rumination::MatrixMixer<sourceCount, targetCount, soundCount>;
    Late mixer { travels, { 0, 48, 0 } };
    mixer.prepare (rate);
    auto s = opening();
    s.sends[0][2] = 1.0;                       // in > B > out, beside A > B
    s.sends[2][0] = 1.0;
    s.sendDirect[1][2] = { 1.0, fromDrift };   // A into B, from shut
    s.sends[0][1] = 0.0;                       // and nothing goes into A, so only the timing can be heard
    std::vector<float> all;
    for (int i = 0; i < 24000; ++i)
    {
        if (i % rumination::tickSamples == 0)
        {
            Signals signals {};
            signals[fromDrift].now = i / 2400 % 2 == 0 ? 1.0 : -1.0;
            mixer.control (s, signals);
        }
        const auto x = 0.4f * std::sin (0.2f * static_cast<float> (i));
        mixer.arrives (fromInput, { x, x });
        const auto& into = mixer.mix();
        const auto b = into[toB];
        all.push_back (into[toOutput].left);
        mixer.returns (fromA, {});
        mixer.returns (fromB, b);
    }
    auto most = 0.0f;
    for (std::size_t i = 12001; i < all.size(); ++i)
        most = std::max (most, std::abs (all[i] - 2.0f * std::cos (0.2f) * all[i - 1] + all[i - 2]));   // 0 for a steady sine
    CHECK (most < 0.002f);
}

TEST_CASE ("MatrixMixer: Drift in several columns moves each in its own time", "[library][grid][drift]")
{
    // How alike two columns are over three minutes: 1 is the same, 0 is nothing to do with each other, -1 is opposites.
    const auto alike = [] (std::size_t columns) {
        rumination::MixerSketch sketch;
        rumination::MixerSketch::Settings s;
        s.grid.set.fill (0.5);
        s.grid.set[rumination::MixerSketch::speed] = 1.0;
        for (std::size_t c = 0; c < 4; ++c)
            s.grid.sources[c] = c < columns ? rumination::MixerSketch::drift : rumination::MixerSketch::input;
        sketch.prepare (4000.0);
        sketch.set (s);
        std::array<double, 4> sum {};
        std::array<std::array<double, 4>, 4> product {};
        constexpr int count = 4000 * 180;
        for (int i = 0; i < count; ++i)
        {
            sketch.tick ({});
            const auto& now = sketch.where().sending();
            for (std::size_t a = 0; a < columns; ++a)
            {
                sum[a] += now[a];
                for (std::size_t b = 0; b < columns; ++b)
                    product[a][b] += now[a] * now[b];
            }
        }
        std::array<std::array<double, 4>, 4> result {};
        const auto spread = [&] (std::size_t a, std::size_t b) { return product[a][b] / count - sum[a] / count * sum[b] / count; };
        for (std::size_t a = 0; a < columns; ++a)
            for (std::size_t b = 0; b < columns; ++b)
                result[a][b] = spread (a, b) / std::sqrt (spread (a, a) * spread (b, b));
        return result;
    };
    const auto two = alike (2), three = alike (3), four = alike (4);
    CHECK (two[0][1] < -0.99);             // 0 and 180: opposites
    for (const auto& [a, b] : { std::pair { 0, 1 }, { 0, 2 }, { 1, 2 } })   // 0, 120 and 240: they take turns
    {
        CHECK (three[static_cast<std::size_t> (a)][static_cast<std::size_t> (b)] < -0.3);
        CHECK (three[static_cast<std::size_t> (a)][static_cast<std::size_t> (b)] > -0.7);
    }
    for (const auto& [a, b] : { std::pair { 0, 1 }, { 1, 2 }, { 2, 3 }, { 0, 3 } })   // a quarter apart: nothing to do with each other
        CHECK (std::abs (four[static_cast<std::size_t> (a)][static_cast<std::size_t> (b)]) < 0.3);
    CHECK (four[0][2] < -0.99);
    CHECK (four[1][3] < -0.99);
}
