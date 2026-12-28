#include "../source/library/rumination-lab/sound/Whalesong.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <numbers>

// Whalesong: the filter that sings.

using rumination::Frame;
using rumination::Whalesong;

namespace
{
constexpr double tau = 2.0 * std::numbers::pi;

Whalesong ready (const Whalesong::Settings& s, double rate = 48000.0)
{
    Whalesong w;
    w.set (s);
    w.prepare (rate);
    return w;
}

// How loud one pitch comes out, against how loud it went in.
double gain (Whalesong::Settings s, double hz, float size = 0.01f)
{
    constexpr double rate = 48000.0;
    auto w = ready (s);
    double real = 0.0, other = 0.0;
    for (int i = 0; i < 48000; ++i)
    {
        const auto x = size * static_cast<float> (std::sin (tau * hz * i / rate));
        const auto y = static_cast<double> (w.tick ({ x, x }).left);
        if (i >= 24000)
        {
            real += y * std::cos (tau * hz * i / rate);
            other += y * std::sin (tau * hz * i / rate);
        }
    }
    return std::hypot (real, other) / 12000.0 / static_cast<double> (size) * 12.0 / 16.0;
}

struct Heard
{
    double peak = 0.0, hz = 0.0;
};

// What it does with nothing coming in, after two seconds to get going.
Heard alone (Whalesong::Settings s, double rate = 48000.0)
{
    s.input = 0.0f;
    auto w = ready (s, rate);
    Heard h;
    double was = 0.0, first = 0.0, last = 0.0;
    int count = 0;
    for (int i = 0; i < static_cast<int> (rate * 3.0); ++i)
    {
        const auto y = static_cast<double> (w.tick ({}).left);
        if (i > static_cast<int> (rate * 2.0))
        {
            h.peak = std::max (h.peak, std::abs (y));
            if (was < 0.0 && y >= 0.0)
            {
                last = i - y / (y - was);
                first = count++ == 0 ? last : first;
            }
        }
        was = y;
    }
    h.hz = count > 1 ? (count - 1) * rate / (last - first) : 0.0;
    return h;
}
}

TEST_CASE ("Whalesong: each output lets its own part through", "[library][whalesong]")
{
    CHECK (gain ({ 1.0f, 1000.0f, 0.4f, false, 1.0f, 0.0f, 0.0f, 0.0f }, 100.0) > 0.95);
    CHECK (gain ({ 1.0f, 1000.0f, 0.4f, false, 1.0f, 0.0f, 0.0f, 0.0f }, 8000.0) < 0.03);
    CHECK (gain ({ 1.0f, 1000.0f, 0.4f, false, 0.0f, 0.0f, 1.0f, 0.0f }, 100.0) < 0.03);
    CHECK (gain ({ 1.0f, 1000.0f, 0.4f, false, 0.0f, 0.0f, 1.0f, 0.0f }, 8000.0) > 0.4);
    const Whalesong::Settings band { 1.0f, 1000.0f, 0.4f, false, 0.0f, 1.0f, 0.0f, 0.0f };
    CHECK (gain (band, 1000.0) > 2.0 * gain (band, 250.0));
    CHECK (gain (band, 1000.0) > 2.0 * gain (band, 4000.0));
}

TEST_CASE ("Whalesong: it sings by itself at the top of Resonance, and not below", "[library][whalesong]")
{
    CHECK (alone ({ 0.0f, 400.0f, 0.88f }).peak < 0.01);
    CHECK (alone ({ 0.0f, 400.0f, 0.93f }).peak > 0.5);
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
        for (const float hz : { 100.0f, 400.0f, 2000.0f })
        {
            const auto song = alone ({ 0.0f, hz, 1.0f }, rate);
            CHECK (song.peak > 0.7);
            CHECK (song.peak < 1.2);
            // As loud as it goes, it sags below where it is set, by the same share at any pitch and rate.
            CHECK (song.hz / static_cast<double> (hz) > 0.80);
            CHECK (song.hz / static_cast<double> (hz) < 0.87);
        }
    // Wild sings sooner.
    CHECK (alone ({ 0.0f, 400.0f, 0.82f, true }).peak > 0.7);
}

TEST_CASE ("Whalesong: wild settings stay in bounds, and it comes back from them", "[library][whalesong]")
{
    auto random = 7u;
    const auto next = [&] {
        random = random * 1664525u + 1013904223u;
        return static_cast<float> (random >> 8) / 16777216.0f;
    };
    auto w = ready ({});
    auto loudest = 0.0f;
    for (int i = 0; i < 48000 * 6; ++i)
    {
        if (i % 2400 == 0)
            w.set ({ next(), 20.0f * std::pow (1000.0f, next()), next(), next() > 0.5f, 1.0f, 0.0f, 0.0f, 0.0f });
        const auto y = w.tick ({ 2.0f * next() - 1.0f, 2.0f * next() - 1.0f }, static_cast<double> (4.0f * next() - 2.0f));
        loudest = std::max ({ loudest, std::abs (y.left), std::abs (y.right) });
        if (! rumination::isSane (static_cast<double> (y.left)) || ! rumination::isSane (static_cast<double> (y.right)))
            FAIL ("not a number");
    }
    CHECK (loudest < 3.0f);
    w.set ({ 0.0f, 400.0f, 0.3f });
    auto after = 0.0f;
    for (int i = 0; i < 48000 * 3; ++i)
    {
        const auto y = w.tick ({});
        after = i > 96000 ? std::max (after, std::abs (y.left)) : 0.0f;
    }
    CHECK (after < 0.001f);
}

TEST_CASE ("Whalesong: what comes in mono stays mono", "[library][whalesong]")
{
    auto w = ready ({ 0.6f, 300.0f, 1.0f });
    for (int i = 0; i < 24000; ++i)
    {
        const auto x = 0.4f * std::sin (0.02f * static_cast<float> (i));
        const auto y = w.tick ({ x, x });
        if (std::abs (y.left - y.right) > 0.0f)
            FAIL ("the sides came apart");
    }
}
