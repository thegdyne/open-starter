// The complex oscillator (source/library/rumination-lab/sound/ComplexOscillator.h): it is in tune, each way of meeting has the notes it was
// measured to have, each master starts the other, and none of it depends on the host's rate. How near it is to the recordings isn't tested here:
// sketch/complex.html is for that, and github.com/thegdyne/module-capture has the scores.

#include "../source/library/rumination-lab/sound/ComplexOscillator.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <vector>

namespace
{
using rumination::ComplexOscillator;
using Settings = ComplexOscillator::Settings;
using Way = ComplexOscillator::Way;
using Master = ComplexOscillator::Master;

std::vector<double> play (Settings s, double rate = 48000.0, double seconds = 1.0)
{
    ComplexOscillator voice;
    voice.set (s);
    voice.prepare (rate);
    for (int i = 0; i < static_cast<int> (0.2 * rate); ++i)
        voice.tick();
    std::vector<double> out (static_cast<std::size_t> (seconds * rate));
    for (auto& v : out)
        v = static_cast<double> (voice.tick());
    return out;
}

// How loud one pitch is, in dB.
double heard (const std::vector<double>& x, double rate, double hz)
{
    auto along = 0.0, across = 0.0, all = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const auto turn = 2.0 * std::numbers::pi * hz * static_cast<double> (i) / rate;
        const auto window = 1.0 - std::cos (2.0 * std::numbers::pi * static_cast<double> (i) / static_cast<double> (x.size()));
        along += window * x[i] * std::cos (turn);
        across += window * x[i] * std::sin (turn);
        all += window;
    }
    return 20.0 * std::log10 (2.0 * std::hypot (along, across) / all + 1.0e-9);
}

constexpr float a = 110.0f, b = 178.0f;
constexpr double hzA = 110.0, hzB = 178.0;
}

TEST_CASE ("Complex oscillator: at rest it is A alone, in tune, with odd harmonics as measured", "[complex]")
{
    const auto x = play ({ .hzA = a, .hzB = b });
    const auto one = heard (x, 48000.0, hzA);
    CHECK (std::abs (one - 1.35) < 0.5);
    CHECK (std::abs (heard (x, 48000.0, 3.0 * hzA) - one + 15.0) < 0.5);    // the module's, from the recordings
    CHECK (std::abs (heard (x, 48000.0, 5.0 * hzA) - one + 27.7) < 0.7);
    CHECK (heard (x, 48000.0, 2.0 * hzA) < one - 60.0);
    CHECK (heard (x, 48000.0, hzB) < one - 60.0);
}

TEST_CASE ("Complex oscillator: Damp goes from A to B when they push", "[complex]")
{
    const auto half = play ({ .hzA = a, .hzB = b, .damp = 0.5f }), whole = play ({ .hzA = a, .hzB = b, .damp = 1.0f });
    CHECK (std::abs (heard (half, 48000.0, hzA) - heard (half, 48000.0, hzB)) < 1.0);
    CHECK (heard (half, 48000.0, hzA + hzB) > -25.0);
    CHECK (heard (whole, 48000.0, hzB) > 0.0);
    CHECK (heard (whole, 48000.0, hzA) < -60.0);
}

TEST_CASE ("Complex oscillator: the top of Mod leaves A alone, and pushes B", "[complex]")
{
    const auto plain = play ({ .hzA = a, .hzB = b }), top = play ({ .hzA = a, .hzB = b, .mod = 1.0f });
    CHECK (std::abs (heard (plain, 48000.0, hzA) - heard (top, 48000.0, hzA)) < 0.1);
    CHECK (heard (top, 48000.0, hzA + hzB) < -55.0);
    CHECK (heard (play ({ .hzA = a, .hzB = b, .mod = 0.2f }), 48000.0, hzA + hzB) > -30.0);
    CHECK (heard (play ({ .hzA = a, .hzB = b, .mod = 1.0f, .damp = 1.0f }), 48000.0, hzB + 2.0 * hzA) > -30.0);
}

TEST_CASE ("Complex oscillator: the stack builds up from A in steps of four times B", "[complex]")
{
    const auto low = play ({ .hzA = a, .hzB = b, .way = Way::stack }), high = play ({ .hzA = a, .hzB = b, .damp = 0.5f, .way = Way::stack });
    CHECK (std::abs (heard (low, 48000.0, hzA) + 4.6) < 0.5);   // a third of full, through the curve
    CHECK (heard (low, 48000.0, hzA + 4.0 * hzB) < -60.0);
    CHECK (heard (high, 48000.0, hzA + 4.0 * hzB) > -20.0);
    CHECK (heard (high, 48000.0, hzA + 8.0 * hzB) > -32.0);
}

TEST_CASE ("Complex oscillator: a burst for every cycle of B, longer with Damp", "[complex]")
{
    const auto shortOnes = play ({ .hzA = 300.0f, .hzB = 20.0f, .damp = 0.1f, .way = Way::burst });
    const auto longOnes = play ({ .hzA = 300.0f, .hzB = 20.0f, .damp = 1.0f, .way = Way::burst });
    const auto loudFor = [] (const std::vector<double>& x) { return static_cast<double> (std::count_if (x.begin(), x.end(), [] (double v) { return std::abs (v) > 0.1; })) / static_cast<double> (x.size()); };
    CHECK (loudFor (shortOnes) < 0.3);
    CHECK (loudFor (longOnes) > 0.8);
    CHECK (heard (longOnes, 48000.0, 600.0) > heard (longOnes, 48000.0, 300.0) + 30.0);   // A is an octave up
}

TEST_CASE ("Complex oscillator: whichever is master, the sound repeats at its pitch", "[complex]")
{
    for (const auto way : { Way::push, Way::burst })
    {
        const auto byA = play ({ .hzA = a, .hzB = b, .mod = 0.15f, .damp = 0.6f, .way = way, .master = Master::a });
        const auto byB = play ({ .hzA = a, .hzB = b, .mod = 0.15f, .damp = 0.6f, .way = way, .master = Master::b });
        const auto master = way == Way::burst ? 2.0 * hzA : hzA;
        CHECK (heard (byA, 48000.0, master) > -20.0);
        CHECK (heard (byA, 48000.0, master * 2.0) > heard (byA, 48000.0, hzB + 7.0) + 20.0);
        CHECK (heard (byB, 48000.0, hzB) > -20.0);
        CHECK (heard (byB, 48000.0, 2.0 * hzB) > heard (byB, 48000.0, hzA + 5.0) + 20.0);
    }
}

TEST_CASE ("Complex oscillator: the same at every rate", "[complex]")
{
    for (const auto way : { Way::push, Way::stack, Way::burst })
    {
        const Settings s { .hzA = a, .hzB = b, .morph = 0.4f, .fold = 0.35f, .mod = 0.12f, .damp = 0.45f, .way = way, .master = Master::none };
        const auto at48 = play (s);
        for (const auto rate : { 44100.0, 96000.0, 192000.0 })
        {
            CAPTURE (static_cast<int> (way), rate);
            const auto other = play (s, rate);
            for (const auto hz : { hzA, hzB, hzA + hzB, 2.0 * hzA, 3.0 * hzA, 4.0 * hzB + hzA, 4.0 * hzB - hzA, 4.0 * hzA })
                if (const auto want = heard (at48, 48000.0, hz); want > -40.0)
                    CHECK (std::abs (heard (other, rate, hz) - want) < 0.5);
        }
    }
}

TEST_CASE ("Complex oscillator: nothing it is given breaks it", "[complex]")
{
    const auto nan = std::numeric_limits<float>::quiet_NaN(), huge = std::numeric_limits<float>::infinity();
    for (const auto rate : { 8000.0, 44100.0, 192000.0 })
        for (const auto way : { Way::push, Way::stack, Way::burst })
            for (const auto master : { Master::none, Master::a, Master::b })
            {
                ComplexOscillator voice;
                voice.prepare (rate);
                auto most = 0.0f;
                for (int i = 0; i < 40; ++i)
                {
                    const auto odd = i % 5 == 0 ? nan : i % 5 == 1 ? huge : i % 5 == 2 ? -3.0f : static_cast<float> (i) / 40.0f;
                    voice.set ({ .hzA = i % 3 == 0 ? odd : 12000.0f, .hzB = i % 4 == 0 ? odd : 0.05f, .morph = odd, .fold = odd, .mod = odd, .damp = odd, .way = way, .master = master });
                    if (i % 7 == 0)
                        voice.restart();
                    for (int k = 0; k < 500; ++k)
                        most = std::max (most, std::abs (voice.tick()));
                }
                CHECK (most > 0.0f);
                CHECK (most < 4.0f);   // and so not NaN either
            }
}

TEST_CASE ("Complex oscillator: B stops going up where the real one does", "[complex]")
{
    const Settings low { .hzA = 220.0f, .hzB = 1600.0f, .damp = 0.5f, .way = Way::burst }, high { .hzA = 220.0f, .hzB = 5000.0f, .damp = 0.5f, .way = Way::burst };
    CHECK (play (low) == play (high));
    // Lower down it still follows.
    CHECK (play ({ .hzA = 220.0f, .hzB = 700.0f, .damp = 0.5f, .way = Way::burst }) != play (low));
}

TEST_CASE ("Complex oscillator: bursts can repeat over more than one cycle", "[complex]")
{
    // A at 220 and B at 562: a burst that is the same every time has nothing at half of B, up and down from A.
    const auto x = play ({ .hzA = 111.0f, .hzB = 562.0f, .mod = 0.81f, .damp = 1.0f, .way = Way::burst }, 48000.0, 2.0);
    CHECK (heard (x, 48000.0, 562.0 / 2.0 + 222.0) > -45.0);
}
