// The shared sound blocks (source/library/), on their own. The example capsule uses none of them,
// so this is what builds and runs them here.

#include "../source/library/rumination-lab/sound/Breakup.h"
#include "../source/library/rumination-lab/sound/Buffer.h"
#include "../source/library/rumination-lab/sound/Capacitors.h"
#include "../source/library/rumination-lab/sound/Chorus.h"
#include "../source/library/rumination-lab/sound/Compressor.h"
#include "../source/library/rumination-lab/sound/FineLine.h"
#include "../source/library/rumination-lab/sound/Flanger.h"
#include "../source/library/rumination-lab/sound/Crush.h"
#include "../source/library/rumination-lab/sound/Isolator.h"
#include "../source/library/rumination-lab/sound/Limiter.h"
#include "../source/library/rumination-lab/sound/Deck.h"
#include "../source/library/rumination-lab/sound/Drive.h"
#include "../source/library/rumination-lab/sound/DualFilter.h"
#include "../source/library/rumination-lab/sound/Echo.h"
#include "../source/library/rumination-lab/sound/Filter.h"
#include "../source/library/rumination-lab/sound/Fold.h"
#include "../source/library/rumination-lab/sound/Freeze.h"
#include "../source/library/rumination-lab/sound/Heat.h"
#include "../source/library/rumination-lab/sound/Input.h"
#include "../source/library/rumination-lab/sound/Looper.h"
#include "../source/library/rumination-lab/sound/Lorenz.h"
#include "../source/library/rumination-lab/sound/Modulation.h"
#include "../source/library/rumination-lab/sound/Onset.h"
#include "../source/library/rumination-lab/sound/Reverb.h"
#include "../source/library/rumination-lab/sound/Rossler.h"
#include "../source/library/rumination-lab/sound/Seed.h"
#include "../source/library/rumination-lab/sound/Sloths.h"
#include "../source/library/rumination-lab/sound/Spaces.h"
#include "../source/library/rumination-lab/sound/Slip.h"
#include "../source/library/rumination-lab/sound/SpectralNodes.h"
#include "../source/library/rumination-lab/sound/TapeEcho.h"
#include "../source/library/rumination-lab/sound/Window.h"
#include "engine/DryDelay.h"
#include <algorithm>
#include <array>
#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <vector>

namespace
{
constexpr double rate = 48000.0;
constexpr int second = 48000;

// A tenth of a second of 220 Hz, then silence.
float burstAt (int i)
{
    return i < second / 10 ? 0.5f * std::sin (6.2831853f * 220.0f * static_cast<float> (i) / 48000.0f) : 0.0f;
}

// What came out: how loud it got, and whether every sample was a sensible number.
struct Heard
{
    float peak = 0.0f;
    bool sensible = true;

    void add (float sample)
    {
        sensible = sensible && std::abs (sample) < 8.0f;   // false for a NaN too
        peak = std::max (peak, std::abs (sample));
    }
    void add (rumination::Frame frame)
    {
        add (frame.left);
        add (frame.right);
    }
};
}

TEST_CASE ("Library: the effects sound, and stay in bounds", "[library]")
{
    Heard reverb, echo, slip;
    const auto rev = std::make_unique<rumination::Reverb>();
    rumination::Echo dly;
    rumination::Slip slp;
    rev->prepare (rate);
    rev->set ({});
    dly.prepare (rate);
    dly.set ({});
    slp.prepare (rate);
    slp.set ({});
    for (int i = 0; i < second; ++i)
    {
        const auto in = burstAt (i);
        reverb.add (rev->tick ({ in, in }));
        echo.add (dly.tick ({ in, in }));
        slip.add (slp.tick (in));
    }
    for (const auto& heard : { reverb, echo, slip })
    {
        CHECK (heard.sensible);
        CHECK (heard.peak > 0.001f);
    }
}

TEST_CASE ("Library: the looper plays back what it recorded", "[library]")
{
    const auto looper = std::make_unique<rumination::Looper>();
    looper->prepare (rate);
    rumination::Looper::Settings settings;
    settings.heads[0].loop = true;
    Heard whileRecording, after;
    for (int i = 0; i < second; ++i)
    {
        settings.record = i < second / 2;
        if (i % 32 == 0)
            looper->update (settings);
        (settings.record ? whileRecording : after).add (looper->play ([] (std::size_t, float sample, bool) { return sample; }));
        looper->record (burstAt (i), std::abs (burstAt (i)));
    }
    CHECK (whileRecording.sensible);
    CHECK (whileRecording.peak < 0.001f);
    CHECK (after.sensible);
    CHECK (after.peak > 0.05f);
}

namespace
{
// A second of a steady 0.5 recorded, which goes on coming in, and head 1 playing it.
struct SteadyLoop
{
    std::unique_ptr<rumination::Looper> looper = std::make_unique<rumination::Looper>();
    rumination::Looper::Settings settings;

    SteadyLoop()
    {
        looper->prepare (rate);
        settings.heads[0].volume = 1.0f;
        settings.heads[0].loop = true;
        run (4800);
        settings.record = true;
        run (second);
        settings.record = false;
    }

    struct Played
    {
        std::vector<float> out;
        float from = 1.0f, to = 0.0f;   // where head 1 has been, parts of the loop
    };
    Played run (int samples)
    {
        Played played;
        for (int i = 0; i < samples; ++i)
        {
            if (i % 32 == 0)
                looper->update (settings);
            played.out.push_back (looper->play ([] (std::size_t, float sample, bool) { return sample; }).left);
            looper->record (0.5f, 0.5f);
            looper->publish();
            played.from = std::min (played.from, looper->headAt (0));
            played.to = std::max (played.to, looper->headAt (0));
        }
        return played;
    }
};
}

TEST_CASE ("Library: a looper head's window starts at Position, and Size grows it to the right", "[library][looper]")
{
    SteadyLoop loop;
    loop.settings.heads[0].position = 0.5f;
    loop.settings.heads[0].size = 1.0f;
    loop.run (second);
    // Size at full: squeezed to what is left, the second half. It starts up to a 20 ms join early.
    const auto half = loop.run (2 * second);
    CHECK (half.from > 0.47f);
    CHECK (half.from < 0.51f);
    CHECK (half.to > 0.95f);

    // Half the loop long, from a quarter in: up to three quarters.
    loop.settings.heads[0].position = 0.25f;
    loop.settings.heads[0].size = 0.86756f;
    loop.run (second);
    const auto middle = loop.run (2 * second);
    CHECK (middle.from > 0.22f);
    CHECK (middle.from < 0.26f);
    CHECK (middle.to > 0.70f);
    CHECK (middle.to < 0.76f);
}

TEST_CASE ("Library: a looper head fades in over 15 ms, and its joins are even on the whole loop and equal power on less", "[library][looper]")
{
    SteadyLoop loop;
    const auto whole = loop.run (3 * second).out;
    CHECK (whole[240] < 0.25f);   // 5 ms in
    const auto [low, high] = std::minmax_element (whole.begin() + 800, whole.end());
    CHECK (*low > 0.499f);        // three times round: no dip or swell
    CHECK (*high < 0.501f);

    // Different sound either side of a smaller window's join, so equal power: on a steady level that is 3 dB up, half way.
    loop.settings.heads[0].position = 0.5f;
    loop.run (second);
    const auto part = loop.run (2 * second).out;
    const auto loudest = *std::max_element (part.begin(), part.end());
    CHECK (loudest > 0.70f);
    CHECK (loudest < 0.71f);
}

TEST_CASE ("Library: the Lorenz sources move, and a capacitor fires", "[library]")
{
    rumination::Lorenz lorenz;
    auto lowest = lorenz.sources(), highest = lowest;
    for (int i = 0; i < 20000; ++i)
    {
        lorenz.advance (0.001, 1.0);
        const auto now = lorenz.sources();
        for (std::size_t q = 0; q < now.size(); ++q)
        {
            lowest[q] = std::min (lowest[q], now[q]);
            highest[q] = std::max (highest[q], now[q]);
        }
    }
    for (std::size_t q = 0; q < lowest.size(); ++q)
    {
        CHECK (highest[q] - lowest[q] > 0.1f);
        CHECK (lowest[q] >= -1.0f);
        CHECK (highest[q] <= 1.0f);
    }

    rumination::Capacitors capacitors;
    capacitors.prepare (rate);
    rumination::Capacitors::Settings settings;
    capacitors.advance (0.001, settings, lorenz);
    CHECK (capacitors.burst (0) < 0.001f);
    settings.fire[0] = true;
    capacitors.advance (0.001, settings, lorenz);
    CHECK (capacitors.burst (0) > 0.5f);
    Heard burst;
    for (int i = 0; i < second / 10; ++i)
    {
        capacitors.listen (burstAt (i));
        burst.add (capacitors.process (0, burstAt (i), false));
    }
    CHECK (burst.sensible);
    CHECK (burst.peak > 0.001f);
}

TEST_CASE ("Library: drive is untouched at 0 dB, turns down below it, and stays under its ceiling above", "[library]")
{
    const auto play = [] (float db, float level) {
        rumination::Drive drive;
        drive.set ({ db });
        drive.prepare (rate);
        Heard heard;
        for (int i = 0; i < second / 10; ++i)
            heard.add (drive.tick ({ level * burstAt (i), level * burstAt (i) }));
        return heard;
    };

    rumination::Drive drive;
    engine::DryDelay dry;
    drive.prepare (rate);
    dry.prepare (rumination::Drive::latencySamples);
    auto furthest = 0.0f;
    for (int i = 0; i < second / 5; ++i)
    {
        const auto out = drive.tick ({ burstAt (i), -0.5f * burstAt (i + 50) });
        const auto [left, right] = dry.tick (burstAt (i), -0.5f * burstAt (i + 50));
        furthest = std::max ({ furthest, std::abs (out.left - left), std::abs (out.right - right) });
    }
    CHECK (furthest < 0.00001f);

    // The burst peaks at 0.5. Quietly, 12 dB up is 4 times; loudly, 24 dB up meets the ceiling.
    CHECK (std::abs (play (-12.0f, 1.0f).peak - 0.5f * 0.2512f) < 0.002f);
    CHECK (std::abs (play (12.0f, 0.01f).peak - 0.005f * 3.981f) < 0.0005f);
    const auto loud = play (24.0f, 2.0f);
    CHECK (loud.sensible);
    CHECK (loud.peak > 0.9f);
    CHECK (loud.peak < 1.3f);   // the filter overshoots a little on an almost square wave
}

TEST_CASE ("Library: the drive wakes and rests without a click", "[library]")
{
    // A loud low tone, 0 dB for long enough to rest, then 12 dB, then back. What it held from before is not heard.
    rumination::Drive drive;
    drive.prepare (rate);
    auto last = 0.0f, resting = 0.0f, waking = 0.0f, loudest = 0.0f, after = 0.0f;
    engine::DryDelay dry;
    dry.prepare (rumination::Drive::latencySamples);
    for (int i = 0; i < 4 * second; ++i)
    {
        drive.set ({ i / second == 1 || i / second == 3 ? 12.0f : 0.0f });
        const auto in = 0.8f * std::sin (6.2831853f * 100.0f * static_cast<float> (i % 480) / 48000.0f);
        const auto out = drive.tick ({ in, in }).left;
        const auto plain = dry.tick (in, in).first;
        const auto step = std::abs (out - last);
        last = out;
        const auto at = i % second;
        if (i / second == 0 && at > 100)
            resting = std::max (resting, step);
        if (i / second == 3 && at < 400)
            waking = std::max (waking, step);
        if (i / second == 3 && at > second / 2)
            loudest = std::max (loudest, std::abs (out));
        if (i / second == 2 && at > second / 2)
            after = std::max (after, std::abs (out - plain));
    }
    CHECK (after < 0.00001f);               // back at 0 dB: the sound itself, as near as its level settles
    CHECK (loudest > 0.95f);                // driven again after the rest
    CHECK (waking < 4.0f * resting);        // 12 dB is 4 times as steep, and nothing jumps further than that
}

TEST_CASE ("Library: the drive's harmonics don't fold back as wrong notes", "[library]")
{
    // 7 kHz, 12 dB up. Its fifth harmonic, 35 kHz, would fold to 13 kHz.
    const auto tone = [] (int i, float hz) { return 6.2831853f * static_cast<float> (i % 480) * hz / 48000.0f; };
    rumination::Drive drive;
    drive.set ({ 12.0f });
    drive.prepare (rate);
    std::array<float, 2> plain {}, ours {};
    for (int i = 0; i < 9600; ++i)
    {
        const auto in = std::sin (tone (i, 7000.0f));
        const auto out = drive.tick ({ in, in }).left;
        if (i < 4800)
            continue;
        const auto folded = std::tanh (3.981f * in);
        const std::array at { std::cos (tone (i, 13000.0f)), std::sin (tone (i, 13000.0f)) };
        for (std::size_t k = 0; k < at.size(); ++k)
        {
            plain[k] += folded * at[k] / 2400.0f;
            ours[k] += out * at[k] / 2400.0f;
        }
    }
    CHECK (std::hypot (plain[0], plain[1]) > 0.05f);
    CHECK (std::hypot (ours[0], ours[1]) < 0.001f);
}

namespace
{
// A second of a tone through a block, after a second to settle.
template <typename Block>
std::vector<float> toneThrough (Block& block, double hz, float level, double atRate = rate)
{
    const auto n = static_cast<int> (atRate);
    std::vector<float> out;
    out.reserve (static_cast<std::size_t> (n));
    for (int i = 0; i < 2 * n; ++i)
    {
        const auto in = level * static_cast<float> (std::sin (6.283185307179586 * hz * i / atRate));
        const auto heard = block.tick ({ in, in }).left;
        if (i >= n)
            out.push_back (heard);
    }
    return out;
}
// How much of one whole number of Hz is in a second of sound.
double partOf (const std::vector<float>& sound, int hz)
{
    auto a = 0.0, b = 0.0;
    const auto n = static_cast<double> (sound.size());
    for (std::size_t i = 0; i < sound.size(); ++i)
    {
        const auto turn = 6.283185307179586 * hz * static_cast<double> (i) / n;
        a += static_cast<double> (sound[i]) * std::cos (turn);
        b += static_cast<double> (sound[i]) * std::sin (turn);
    }
    return 2.0 * std::hypot (a, b) / n;
}
double loudness (const std::vector<float>& sound)
{
    auto sum = 0.0;
    for (const auto s : sound)
        sum += static_cast<double> (s) * static_cast<double> (s);
    return 10.0 * std::log10 (sum / static_cast<double> (sound.size()) + 1.0e-12);
}
rumination::Heat heatAt (int circuit, float drive, float low = 0.0f, float high = 0.0f, float mix = 1.0f, double atRate = rate)
{
    rumination::Heat heat;
    heat.set ({ circuit, drive, low, high, mix });
    heat.prepare (atRate);
    return heat;
}
}

TEST_CASE ("Library: heat and fold at Mix 0 are the sound as it came, 48 samples late", "[library][heat]")
{
    auto heat = heatAt (rumination::Heat::fuzz, 1.0f, 12.0f, 12.0f, 0.0f);
    rumination::Fold fold;
    fold.set ({ 1.0f, 1.0f, 0.0f });
    fold.prepare (rate);
    auto same = true;
    for (int i = 0; i < second / 5; ++i)
    {
        const rumination::Frame in { burstAt (i), -0.5f * burstAt (i + 50) };
        const auto a = heat.tick (in), b = fold.tick (in);
        const auto was = i - rumination::Heat::latencySamples;
        const auto left = was < 0 ? 0.0f : burstAt (was), right = was < 0 ? 0.0f : -0.5f * burstAt (was + 50);
        same = same && std::bit_cast<std::uint32_t> (a.left + 0.0f) == std::bit_cast<std::uint32_t> (left + 0.0f) && std::abs (a.right - right) < 1.0e-9f
               && std::abs (b.left - left) < 1.0e-9f && std::abs (b.right - right) < 1.0e-9f;
    }
    CHECK (same);
}

TEST_CASE ("Library: each heat circuit bends the sound its own way", "[library][heat]")
{
    // 200 Hz at -12 dB: what is in the overtones, the even ones and the odd, against the note.
    std::array<double, rumination::Heat::count> even {}, odd {};
    for (int k = 0; k < rumination::Heat::count; ++k)
    {
        auto heat = heatAt (k, 0.6f);
        const auto out = toneThrough (heat, 200.0, 0.25f);
        const auto note = partOf (out, 200);
        const auto at = static_cast<std::size_t> (k);
        for (int h = 2; h <= 9; ++h)
            (h % 2 == 0 ? even : odd)[at] += std::pow (partOf (out, 200 * h) / note, 2.0);
        INFO ("circuit " << k << " even " << even[at] << " odd " << odd[at]);
        CHECK (even[at] + odd[at] > 0.02);   // none of them is subtle
        auto dc = 0.0;
        for (const auto s : out)
            dc += static_cast<double> (s);
        CHECK (std::abs (dc / static_cast<double> (out.size())) < 0.0005);
    }
    CHECK (even[rumination::Heat::tape] < 1.0e-6);                                    // Tape bends both sides the same
    CHECK (even[rumination::Heat::tube] > 0.02);                                      // Tube leans
    CHECK (odd[rumination::Heat::crunch] > 20.0 * even[rumination::Heat::crunch]);    // Crunch is nearly all odd
    CHECK (even[rumination::Heat::fuzz] > 0.04);                                      // Fuzz has its octave
}

TEST_CASE ("Library: heat's Drive changes the sound, not how loud it is", "[library][heat]")
{
    for (int k = 0; k < rumination::Heat::count; ++k)
    {
        auto quietest = 100.0, loudest = -100.0;
        for (const auto drive : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
        {
            auto heat = heatAt (k, drive);
            const auto level = loudness (toneThrough (heat, 200.0, 0.18f));
            quietest = std::min (quietest, level);
            loudest = std::max (loudest, level);
        }
        INFO ("circuit " << k << " from " << quietest << " to " << loudest);
        CHECK (loudest - quietest < 7.0);   // its gain moves by 24 to 28 dB
    }
}

TEST_CASE ("Library: heat's and fold's overtones don't fold back as wrong notes", "[library][heat]")
{
    // 5 kHz at half scale, everything up full: what is left between its overtones, up to 20 kHz.
    const auto wrong = [] (const std::vector<float>& out) {
        auto most = 0.0;
        for (int hz = 500; hz < 20000; hz += 499)
            if (hz % 5000 > 40 && hz % 5000 < 4960)
                most = std::max (most, partOf (out, hz));
        // Where the overtones that are too high for it would land: 5 kHz tones only fold onto each other at 48 kHz, so 4999 is played.
        for (int h = 5; h < 60; ++h)
        {
            const auto folded = std::abs (h * 4999 - 48000 * static_cast<int> (std::lround (h * 4999 / 48000.0)));
            if (folded > 200 && folded < 20000 && folded % 4999 != 0)
                most = std::max (most, partOf (out, folded));
        }
        return 20.0 * std::log10 (most + 1.0e-9) - loudness (out);
    };
    for (int k = 0; k < rumination::Heat::count; ++k)
    {
        auto heat = heatAt (k, 1.0f);
        const auto left = wrong (toneThrough (heat, 4999.0, 0.5f));
        INFO ("circuit " << k << " " << left);
        CHECK (left < -50.0);
    }
    rumination::Fold fold;
    fold.set ({ 1.0f, 0.5f, 1.0f });
    fold.prepare (rate);
    CHECK (wrong (toneThrough (fold, 4999.0, 0.5f)) < -50.0);
}

TEST_CASE ("Library: heat's Low and High work on every circuit, both ways", "[library][heat]")
{
    for (int k = 0; k < rumination::Heat::count; ++k)
    {
        const auto level = [k] (double hz, float low, float high) {
            auto heat = heatAt (k, 0.3f, low, high);
            return 20.0 * std::log10 (partOf (toneThrough (heat, hz, 0.05f), static_cast<int> (hz)) + 1.0e-9);
        };
        INFO ("circuit " << k);
        CHECK (level (100.0, 12.0f, 0.0f) - level (100.0, 0.0f, 0.0f) > 5.0);
        CHECK (level (100.0, -12.0f, 0.0f) - level (100.0, 0.0f, 0.0f) < -5.0);
        CHECK (level (5000.0, 0.0f, 12.0f) - level (5000.0, 0.0f, 0.0f) > 5.0);
        CHECK (level (5000.0, 0.0f, -12.0f) - level (5000.0, 0.0f, 0.0f) < -5.0);
    }
}

TEST_CASE ("Library: heat and fold stay in bounds and don't click, whatever is moved, at any rate", "[library][heat]")
{
    for (const auto atRate : { 44100.0, 48000.0, 96000.0 })
    {
        auto heat = heatAt (rumination::Heat::tape, 0.0f, 0.0f, 0.0f, 1.0f, atRate);
        rumination::Fold fold;
        fold.prepare (atRate);
        Heard loud;
        auto last = 0.0f, step = 0.0f;
        const auto part = static_cast<int> (atRate / 5.0);
        for (int i = 0; i < part * 24; ++i)
        {
            if (i % part == 0)
            {
                const auto n = i / part;
                heat.set ({ n % 4, n % 3 == 0 ? 1.0f : 0.0f, n % 2 == 0 ? 12.0f : -12.0f, n % 5 < 2 ? 12.0f : -12.0f, 1.0f });
                fold.set ({ n % 2 == 0 ? 1.0f : 0.0f, n % 3 == 0 ? 1.0f : -1.0f, n % 4 == 0 ? 0.0f : 1.0f });
            }
            // A low, quiet note: what the curves make of it is smooth, so a jump would show.
            const auto in = 0.02f * static_cast<float> (std::sin (6.283185307179586 * 60.0 * i / atRate));
            const auto out = heat.tick ({ in, in });
            loud.add (out);
            loud.add (fold.tick ({ 40.0f * in, in }));
            step = std::max (step, std::abs (out.left - last));
            last = out.left;
        }
        INFO ("rate " << atRate << " step " << step);
        CHECK (loud.sensible);
        CHECK (loud.peak < 4.0f);
        CHECK (step < 0.25f);
    }
    // Silence in is silence out, after something very loud.
    for (int k = 0; k < rumination::Heat::count; ++k)
    {
        auto heat = heatAt (k, 1.0f);
        for (int i = 0; i < second; ++i)
            heat.tick ({ 4.0f, -4.0f });
        auto left = 0.0f;
        for (int i = 0; i < 6 * second; ++i)
        {
            const auto out = heat.tick ({});
            if (i > 5 * second)
                left = std::max (left, std::abs (out.left) + std::abs (out.right));
        }
        INFO ("circuit " << k << " left " << left);
        CHECK (left < 0.0001f);
    }
}

TEST_CASE ("Library: crush at 4 bits is the Gloop's, sample for sample", "[library][crush]")
{
    // The Gloop firmware's core/Crush.h, as Gareth settled it on 26 Dec 2026. That sound stays.
    const auto convert = [] (float x) {
        const auto a = std::abs (x), top = a < 0.7f ? a : 0.7f + 0.3f * std::tanh ((a - 0.7f) / 0.3f);
        const auto code = std::floor (std::log1p (8.0f * top) / std::log1p (8.0f) * 7.0f + 0.5f) / 7.0f;
        return std::copysign ((std::pow (9.0f, code) - 1.0f) / 8.0f, x);
    };
    for (const auto hz : { 500.0f, 3000.0f, 11025.0f, 44100.0f })
    {
        rumination::Crush crush;
        crush.set ({ hz });
        crush.prepare (rate);
        const auto step = std::min (1.0, static_cast<double> (hz) / rate);
        auto phase = 0.0;
        auto last = 0.0f, held = 0.0f, furthest = 0.0f;
        for (int i = 0; i < second / 5; ++i)
        {
            const auto in = burstAt (i);
            phase += step;
            const auto due = phase >= 1.0;
            if (due)
                phase -= 1.0;
            const auto since = due ? static_cast<float> (phase / step) : 0.0f;
            auto out = held;
            if (due)
            {
                const auto now = convert (2.8f * (in + (last - in) * since));
                out = held + (now - held) * since;
                held = now;
            }
            last = in;
            furthest = std::max (furthest, std::abs (crush.tick ({ in, in }).left - out / 2.8f));
        }
        INFO ("rate " << hz);
        CHECK (furthest < 0.000001f);
    }
}

TEST_CASE ("Library: crush is heard at every setting, quiet or loud, and is the sound as it came at Mix 0", "[library][crush]")
{
    const auto play = [] (rumination::Crush::Settings s, float level) {
        rumination::Crush crush;
        crush.set (s);
        crush.prepare (rate);
        return loudness (toneThrough (crush, 220.0, level));
    };
    // Noise Engine's went silent at the full rate, and at 2 bits lost anything under -18 dB.
    for (const auto hz : { 500.0f, 8000.0f, 44100.0f })
        for (const auto bits : { 2.0f, 2.5f, 3.0f, 4.0f, 8.0f, 12.0f })
        {
            const auto loud = play ({ hz, bits }, 0.35f), quiet = play ({ hz, bits }, 0.035f);
            INFO (hz << " Hz, " << bits << " bits: " << loud << " and " << quiet);
            CHECK (std::abs (loud - 20.0 * std::log10 (0.35 / std::sqrt (2.0))) < 6.0);
            CHECK (quiet > 20.0 * std::log10 (0.035 / std::sqrt (2.0)) - 6.0);
        }
    CHECK (play ({ 8000.0f, 4.0f, 1.0f }, 0.0f) > -45.0);   // Hiss is there with nothing coming in
    CHECK (play ({ 8000.0f, 4.0f, 0.0f }, 0.0f) < -100.0);

    rumination::Crush crush;
    crush.set ({ 500.0f, 2.0f, 1.0f, 0.0f, 0.0f });
    crush.prepare (rate);
    auto furthest = 0.0f;
    for (int i = 0; i < second / 5; ++i)
        furthest = std::max (furthest, std::abs (crush.tick ({ burstAt (i), 0.0f }).left - burstAt (i)));
    CHECK (furthest < 0.000001f);
}

TEST_CASE ("Library: tape echo repeats on time, from each head, and gives none of the input", "[library][tape]")
{
    for (const auto seconds : { 0.01f, 0.3f, 1.0f, 3.0f })
        for (const auto heads : { 1, 2, 4 })
        {
            auto echo = std::make_unique<rumination::TapeEcho>();
            echo->set ({ seconds, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, heads });
            echo->prepare (rate);
            const auto along = heads == 1 ? 1.0 / 3.0 : heads == 2 ? 2.0 / 3.0 : 1.0;
            const auto want = static_cast<double> (seconds) * along * rate;
            auto most = 0.0f, early = 0.0f;
            auto where = 0;
            for (int i = 0; i < static_cast<int> (want) + 2400; ++i)
            {
                const auto out = std::abs (echo->tick ({ i == 0 ? 0.1f : 0.0f, 0.0f }).left);
                if (out > most)
                {
                    most = out;
                    where = i;
                }
                if (i < static_cast<int> (want) - 60)
                    early = std::max (early, out);
            }
            INFO (seconds << " s, heads " << heads << ": " << where << " for " << want);
            CHECK (std::abs (where - want) < 5.0);
            CHECK (early < 0.001f);
        }
}

TEST_CASE ("Library: tape echo dies away under 90% and is held by the tape past it, whatever the heads and tone", "[library][tape]")
{
    for (const auto heads : { 1, 4, 5, 7 })
        for (const auto tone : { 0.3f, 1.0f })
        {
            const auto after = [&] (float feedback) {
                auto echo = std::make_unique<rumination::TapeEcho>();
                echo->set ({ 0.25f, feedback, tone, 0.5f, 0.5f, 0.3f, 0.3f, 0.0f, 0.0f, heads });
                echo->prepare (rate);
                Heard late;
                for (int i = 0; i < 20 * second; ++i)
                {
                    const auto out = echo->tick ({ burstAt (i), burstAt (i) });
                    if (i > 19 * second)
                        late.add (out);
                }
                CHECK (late.sensible);
                return late.peak;
            };
            INFO ("heads " << heads << " tone " << tone);
            CHECK (after (0.8f) < 0.002f);
            const auto held = after (1.1f);
            CHECK (held > 0.05f);
            CHECK (held < 2.5f);
        }
}

TEST_CASE ("Library: tape echo's wow, wear and spring are each heard, and nothing clicks as they move", "[library][tape]")
{
    const auto play = [] (rumination::TapeEcho::Settings s, double hz) {
        auto echo = std::make_unique<rumination::TapeEcho>();
        echo->set (s);
        echo->prepare (rate);
        std::vector<float> out;
        for (int i = 0; i < 9 * second; ++i)
        {
            const auto in = 0.1f * static_cast<float> (std::sin (6.283185307179586 * hz * i / rate));
            const auto heard = echo->tick ({ in, in }).left;
            if (i >= second)
                out.push_back (heard);
        }
        return out;
    };
    // How uneven it is, a hundredth of a second at a time.
    const auto uneven = [] (const std::vector<float>& sound) {
        auto least = 100.0, most = -100.0;
        for (std::size_t i = 0; i + 480 <= sound.size(); i += 480)
        {
            const auto level = loudness ({ sound.begin() + static_cast<std::ptrdiff_t> (i), sound.begin() + static_cast<std::ptrdiff_t> (i + 480) });
            least = std::min (least, level);
            most = std::max (most, level);
        }
        return most - least;
    };
    const rumination::TapeEcho::Settings still { 0.3f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 4 };
    CHECK (uneven (play (still, 1000.0)) < 0.2);
    auto worn = still;
    worn.wear = 1.0f;
    CHECK (uneven (play (worn, 1000.0)) > 10.0);
    // A note that wavers has less of itself at its own pitch.
    auto wavy = still;
    wavy.wow = 1.0f;
    const auto part = [] (std::vector<float> sound) { return partOf ({ sound.begin(), sound.begin() + second }, 1000); };
    CHECK (part (play (wavy, 1000.0)) < 0.5 * part (play (still, 1000.0)));

    auto echo = std::make_unique<rumination::TapeEcho>();
    echo->prepare (rate);
    Heard heard;
    auto last = 0.0f, step = 0.0f;
    for (int i = 0; i < 12 * second; ++i)
    {
        if (i % (second / 4) == 0)
        {
            const auto n = i / (second / 4);
            const auto k = [n] (int m) { return static_cast<float> (n % m) / static_cast<float> (m - 1); };
            echo->set ({ 0.05f + 0.6f * k (4), 0.6f * k (3), 1.0f, k (2), k (3), k (4), k (5), k (3), k (2), 1 + n % 7 });
        }
        const auto in = 0.1f * static_cast<float> (std::sin (6.283185307179586 * 60.0 * i / rate));
        const auto out = echo->tick ({ in, in });
        heard.add (out);
        step = std::max (step, std::abs (out.left - last));
        last = out.left;
    }
    INFO ("biggest step " << step);
    CHECK (heard.sensible);
    CHECK (step < 0.1f);
}

namespace
{
// How a block answers a click, at some frequencies, in dB. The click is quiet, so nothing gives way.
template <typename Block>
std::vector<double> answerOf (Block& block, const std::vector<double>& at)
{
    std::vector<float> out;
    for (int i = 0; i < second; ++i)
    {
        const auto in = i == 100 ? 0.02f : 0.0f;
        out.push_back (block.tick ({ in, in }).left);
    }
    std::vector<double> levels;
    for (const auto hz : at)
    {
        auto a = 0.0, b = 0.0;
        for (std::size_t i = 0; i < out.size(); ++i)
        {
            const auto turn = 6.283185307179586 * hz * static_cast<double> (i) / rate;
            a += static_cast<double> (out[i]) * std::cos (turn);
            b += static_cast<double> (out[i]) * std::sin (turn);
        }
        levels.push_back (20.0 * std::log10 (std::hypot (a, b) / 0.02 + 1.0e-9));
    }
    return levels;
}
rumination::Filter filterWith (rumination::Filter::Settings s, double atRate = rate)
{
    rumination::Filter filter;
    filter.set (s);
    filter.prepare (atRate);
    return filter;
}
}

TEST_CASE ("Library: the filter's slopes are 24 and 12 dB an octave, and true to its cutoff", "[library][filter]")
{
    using Core = rumination::FilterCore;
    for (const auto steep : { true, false })
    {
        const auto fall = steep ? 24.0 : 12.0;
        auto low = filterWith ({ Core::low, 1000.0f, 0.0f, 0.0f, 0.0f, steep }), high = filterWith ({ Core::high, 1000.0f, 0.0f, 0.0f, 0.0f, steep });
        auto notch = filterWith ({ Core::notch, 1000.0f, 0.0f, 0.0f, 0.0f, steep });
        const auto l = answerOf (low, { 100.0, 1000.0, 2000.0, 4000.0 }), h = answerOf (high, { 250.0, 500.0, 1000.0, 10000.0 });
        CHECK (std::abs (l[0]) < 0.2);
        CHECK (std::abs (l[1] + 3.0) < 0.3);
        CHECK (std::abs (l[2] - l[3] - fall) < 1.0);
        CHECK (std::abs (h[1] - h[0] - fall) < 1.0);
        CHECK (std::abs (h[2] + 3.0) < 0.3);
        CHECK (std::abs (h[3]) < 0.3);
        CHECK (answerOf (notch, { 1000.0 })[0] < -60.0);
    }
}

TEST_CASE ("Library: the filter sings in tune at the top of Resonance, at a steady level, and not below", "[library][filter]")
{
    for (const auto hz : { 110, 880, 4000 })
    {
        auto quiet = filterWith ({ rumination::FilterCore::low, static_cast<float> (hz), 0.8f });
        CHECK (loudness (toneThrough (quiet, 100.0, 0.0f)) < -100.0);
        auto sings = filterWith ({ rumination::FilterCore::low, static_cast<float> (hz), 1.0f });
        std::vector<float> note;
        for (int i = 0; i < 4 * second; ++i)
        {
            const auto out = sings.tick ({}).left;
            if (i >= 3 * second)
                note.push_back (out);
        }
        const auto level = loudness (note);
        auto rises = 0;
        for (std::size_t i = 1; i < note.size(); ++i)
            rises += note[i - 1] <= 0.0f && note[i] > 0.0f ? 1 : 0;
        INFO (hz << " Hz sang " << rises << " at " << level);
        CHECK (std::abs (1200.0 * std::log2 (static_cast<double> (rises) / hz)) < 20.0);
        CHECK (level > -20.0);
        CHECK (level < -8.0);
    }
}

TEST_CASE ("Library: filters fully open, or at Mix 0, are the sound as it came, and Mix never combs", "[library][filter]")
{
    const std::vector<double> across { 30.0, 75.0, 100.0, 1000.0, 5000.0, 12000.0 };
    for (const auto mix : { 0.0f, 0.5f, 1.0f })
    {
        auto filter = filterWith ({ rumination::FilterCore::low, 20000.0f, 0.0f, 0.0f, 0.0f, true, mix });
        for (const auto level : answerOf (filter, across))
            CHECK (std::abs (level) < 0.3);
        // Noise Engine's was 20 ms late when mixed, so it was hollow all the way up.
        for (const auto routing : { 0.0f, 1.0f })
        {
            rumination::DualFilter::Settings s;
            s.hz1 = s.hz2 = 20000.0f;
            s.resonance1 = s.resonance2 = 0.0f;
            s.routing = routing;
            s.mix = mix;
            auto dual = std::make_unique<rumination::DualFilter>();
            dual->set (s);
            dual->prepare (rate);
            for (const auto level : answerOf (*dual, across))
                CHECK (std::abs (level) < 0.3);
        }
    }
}

TEST_CASE ("Library: the filter's Drive is dirt, not loudness, and Follow opens it", "[library][filter]")
{
    const auto dirt = [] (float drive) {
        auto filter = filterWith ({ rumination::FilterCore::low, 2000.0f, 0.3f, drive });
        const auto out = toneThrough (filter, 200.0, 0.25f);
        return std::pair { partOf (out, 600) / partOf (out, 200), loudness (out) };
    };
    const auto [cleanly, cleanLevel] = dirt (0.0f);
    const auto [dirtily, dirtyLevel] = dirt (1.0f);
    CHECK (cleanly < 0.001);
    CHECK (dirtily > 0.2);
    CHECK (std::abs (dirtyLevel - cleanLevel) < 5.0);

    const auto bright = [] (float follow, float level) {
        auto filter = filterWith ({ rumination::FilterCore::low, 300.0f, 0.0f, 0.0f, follow });
        return loudness (toneThrough (filter, 2000.0, level)) - 20.0 * std::log10 (static_cast<double> (level));
    };
    CHECK (bright (1.0f, 0.5f) - bright (0.0f, 0.5f) > 30.0);
    CHECK (bright (1.0f, 0.5f) - bright (1.0f, 0.005f) > 15.0);   // the louder, the more
}

TEST_CASE ("Library: the dual filter tracks, sweeps with the beat, and never breaks", "[library][filter]")
{
    using Dual = rumination::DualFilter;
    auto dual = std::make_unique<Dual>();
    Dual::Settings s;
    s.hz1 = 1000.0f;
    s.track = 9;   // three times as high
    s.sweep1 = -0.5f;
    s.rate1 = rumination::Division::quarter;
    s.shape = Dual::steps;
    dual->set (s);
    dual->prepare (rate);
    rumination::Clock clock;   // 120, with no song
    clock.prepare (rate);
    clock.alone (120.0);
    std::vector<double> places;
    for (int i = 0; i < 2 * second; ++i)
    {
        if (i % rumination::tickSamples == 0)
        {
            clock.block ({}, true);
            dual->time (clock.tick (rumination::tickSamples));
        }
        dual->tick ({});
        if (i % 6000 == 5999)
            places.push_back (dual->hz (0));
        if (i % 6000 == 5999)
            CHECK (std::abs (dual->hz (1) / dual->hz (0) - 3.0) < 0.01);
    }
    // 24000 samples a beat: three octaves down for the first half of each, back for the second.
    for (std::size_t k = 0; k + 1 < places.size(); ++k)
        CHECK (std::abs (places[k] - (k % 4 < 2 ? 125.0 : 1000.0)) < 30.0);

    // Everything at its ends and thrown about, at three rates. Noise Engine's gave NaN at 20 Hz.
    for (const auto atRate : { 44100.0, 48000.0, 96000.0 })
    {
        auto wild = std::make_unique<Dual>();
        wild->prepare (atRate);
        auto filter = filterWith ({}, atRate);
        Heard heard;
        for (int i = 0; i < static_cast<int> (atRate) * 6; ++i)
        {
            if (i % 4000 == 0)
            {
                const auto n = i / 4000;
                const auto k = [n] (int m) { return static_cast<float> (n % m) / static_cast<float> (m - 1); };
                wild->set ({ n % 4, k (3), n % 4, (n / 2) % 4, n % 2 == 0 ? 20.0f : 20000.0f, k (2), n % 3 == 0 ? 20.0f : 20000.0f, k (3), n % 14, k (4),
                             n % 16, (n + 5) % 16, 2.0f * k (3) - 1.0f, 2.0f * k (4) - 1.0f, n % 4, 2.0f * k (5) - 1.0f, k (3), k (5), k (3), k (4) });
                filter.set ({ n % 4, n % 2 == 0 ? 20.0f : 20000.0f, k (3), k (4), 2.0f * k (5) - 1.0f, n % 3 == 0, 1.0f });
            }
            const auto in = 0.9f * static_cast<float> (std::sin (6.283185307179586 * 110.0 * i / atRate));
            heard.add (wild->tick ({ in, -in }));
            heard.add (filter.tick ({ in, in }));
        }
        INFO ("rate " << atRate << " peak " << heard.peak);
        CHECK (heard.sensible);
        CHECK (heard.peak < 4.0f);
    }
}

TEST_CASE ("Library: the dual filter's Grain, Shake and Ring each change the sound a lot, not how loud it is", "[library][filter]")
{
    using Dual = rumination::DualFilter;
    // A 110 Hz saw, made of its harmonics, through both filters. What is heard at some pitches, and how loud it all is.
    const auto play = [] (auto change) {
        Dual::Settings s;
        s.hz1 = 300.0f;
        s.track = 1;
        s.resonance1 = s.resonance2 = 0.5f;
        change (s);
        auto dual = std::make_unique<Dual>();
        dual->set (s);
        dual->prepare (rate);
        std::vector<float> out;
        for (int i = 0; i < 2 * second; ++i)
        {
            auto in = 0.0;
            for (int k = 1; k <= 40; ++k)
                in += std::sin (6.283185307179586 * 110.0 * k * i / rate) / k;
            const auto heard = dual->tick ({ static_cast<float> (0.2 * in), 0.0f }).left;
            if (i >= second)
                out.push_back (heard);
        }
        return out;
    };
    // The share of the sound that lies above `hz`, in dB.
    const auto above = [] (const std::vector<float>& out, double hz) {
        const auto a = 1.0 - std::exp (-6.283185307179586 * hz / rate);
        std::vector<float> top;
        auto one = 0.0, two = 0.0;
        for (const auto x : out)
        {
            one += a * (static_cast<double> (x) - one);
            const auto high = static_cast<double> (x) - one;
            two += a * (high - two);
            top.push_back (static_cast<float> (high - two));
        }
        return loudness (top) - loudness (out);
    };
    const auto middle = [] (const std::vector<float>& out) {
        auto sum = 0.0;
        for (const auto x : out)
            sum += static_cast<double> (x);
        return std::abs (sum / static_cast<double> (out.size()));
    };
    const auto plain = play ([] (Dual::Settings&) {});
    const auto grain = play ([] (Dual::Settings& s) { s.grain = 0.7f; });
    const auto shake = play ([] (Dual::Settings& s) { s.shake = 0.7f; });
    const auto ring = play ([] (Dual::Settings& s) { s.ring = 1.0f; });
    INFO ("above 2 kHz: plain " << above (plain, 2000.0) << " grain " << above (grain, 2000.0) << " shake " << above (shake, 2000.0));
    INFO ("loud: plain " << loudness (plain) << " grain " << loudness (grain) << " shake " << loudness (shake) << " ring " << loudness (ring));
    INFO ("220 Hz against 330: plain " << partOf (plain, 220) / partOf (plain, 330) << " ring " << partOf (ring, 220) / partOf (ring, 330));
    INFO ("off centre: plain " << middle (plain) << " grain " << middle (grain) << " shake " << middle (shake) << " ring " << middle (ring));
    CHECK (above (grain, 2000.0) - above (plain, 2000.0) > 10.0);
    CHECK (above (shake, 2000.0) - above (plain, 2000.0) > 10.0);
    CHECK (partOf (ring, 110) / partOf (ring, 330) < 0.5 * partOf (plain, 110) / partOf (plain, 330));
    for (const auto* out : { &grain, &shake, &ring })
    {
        CHECK (std::abs (loudness (*out) - loudness (plain)) < 6.0);
        CHECK (middle (*out) < 0.01);
    }
}

namespace
{
template <typename Block>
Block with (const typename Block::Settings& s, double atRate = rate)
{
    Block block;
    block.set (s);
    block.prepare (atRate);
    return block;
}
double inDb (double x) { return 20.0 * std::log10 (std::max (x, 1.0e-9)); }
}

TEST_CASE ("Library: the isolator adds up flat wherever its crossovers are, and its kills leave the rest alone", "[library][dynamics]")
{
    using rumination::Isolator;
    const std::vector<double> across { 40.0, 100.0, 180.0, 250.0, 400.0, 700.0, 1000.0, 1800.0, 2500.0, 4000.0, 10000.0 };
    for (const auto& [low, high] : { std::pair { 250.0f, 2500.0f }, std::pair { 1000.0f, 1000.0f }, std::pair { 60.0f, 10000.0f } })
    {
        Isolator::Settings s;
        s.lowHz = low;
        s.highHz = high;
        auto isolator = with<Isolator> (s);
        for (const auto level : answerOf (isolator, across))
            CHECK (std::abs (level) < 0.1);
    }
    Isolator::Settings s;
    s.killLow = true;
    auto lowless = with<Isolator> (s);
    const auto l = answerOf (lowless, { 40.0, 177.0, 1000.0, 10000.0 });
    CHECK (l[0] < -55.0);
    CHECK (l[1] < -6.0);   // Noise Engine's channel one turned this up
    CHECK (std::abs (l[2]) < 0.3);
    CHECK (std::abs (l[3]) < 0.1);
    s.killLow = false;
    s.killMid = true;
    auto hollow = with<Isolator> (s);
    CHECK (answerOf (hollow, { 790.0 })[0] < -30.0);
    s.killMid = false;
    s.killHigh = true;
    s.low = 1.0f;
    s.mid = -0.5f;
    auto dull = with<Isolator> (s);
    const auto d = answerOf (dull, { 40.0, 790.0, 12000.0 });
    CHECK (std::abs (d[0] - 12.0) < 0.3);
    CHECK (std::abs (d[1] + 12.0) < 2.0);
    CHECK (d[2] < -45.0);
    Isolator::Settings cut;
    cut.cutHz = 100.0f;
    auto thin = with<Isolator> (cut);
    const auto t = answerOf (thin, { 50.0, 100.0, 300.0 });
    CHECK (t[0] < -22.0);
    CHECK (std::abs (t[1] + 3.0) < 0.4);
    CHECK (std::abs (t[2]) < 0.2);
}

TEST_CASE ("Library: the compressor's curve and times are what they say", "[library][dynamics]")
{
    using rumination::Compressor;
    Compressor::Settings s;
    s.threshold = -20.0f;
    s.knee = 0.0f;
    s.autoRelease = false;
    s.autoMakeup = false;
    for (const auto ratio : { 2.0f, 4.0f, 20.0f })
        for (const auto level : { -30.0, -10.0, 0.0 })
        {
            s.ratio = ratio;
            auto compressor = with<Compressor> (s);
            const auto out = toneThrough (compressor, 1000.0, static_cast<float> (std::pow (10.0, level / 20.0)));
            const auto less = std::max (0.0, level + 20.0) * (1.0 - 1.0 / static_cast<double> (ratio));
            CAPTURE (ratio, level);
            CHECK (std::abs (inDb (partOf (out, 1000)) - (level - less)) < 0.4);
        }

    // How long to get 63% of the way down when it turns loud, and back when it turns quiet.
    const auto times = [&] (float attackMs, float release, bool isAuto, double loudFor) {
        s.ratio = 4.0f;
        s.attackMs = attackMs;
        s.release = release;
        s.autoRelease = isAuto;
        auto compressor = with<Compressor> (s);
        const auto loud = static_cast<int> (loudFor * rate);
        auto down = -1, back = -1;
        auto most = 0.0;
        for (int i = 0; i < loud + 5 * second; ++i)
        {
            const auto x = static_cast<float> ((i < loud ? 1.0 : 0.01) * std::sin (6.283185307179586 * 1000.0 * i / rate));
            compressor.tick ({ x, x });
            most = std::max (most, compressor.reduction());
            if (down < 0 && compressor.reduction() > 15.0 * 0.632)
                down = i;
            if (i > loud && back < 0 && compressor.reduction() < most * 0.368)
                back = i - loud;
        }
        return std::pair { 1000.0 * down / rate, 1000.0 * back / rate };
    };
    for (const auto attack : { 1.0f, 3.0f, 10.0f, 30.0f })
    {
        const auto took = times (attack, 0.3f, false, 1.0).first;
        INFO ("attack " << attack << " took " << took);
        CHECK (std::abs (took - static_cast<double> (attack)) < 0.15 * static_cast<double> (attack) + 0.3);
    }
    for (const auto release : { 0.1f, 0.3f, 1.2f })
    {
        const auto took = times (1.0f, release, false, 1.0).second;
        INFO ("release " << release << " took " << took);
        CHECK (std::abs (took - 1000.0 * static_cast<double> (release)) < 20.0);
    }
    // Auto: a hit is let go of quickly, a long loud stretch slowly.
    const auto hit = times (1.0f, 0.3f, true, 0.05).second, stretch = times (1.0f, 0.3f, true, 4.0).second;
    INFO ("auto: a hit " << hit << " ms, a stretch " << stretch);
    CHECK (hit < 150.0);
    CHECK (stretch > 600.0);

    // Low notes don't buzz at the fastest settings.
    s.attackMs = 0.1f;
    s.release = 0.1f;
    s.autoRelease = false;
    auto quick = with<Compressor> (s);
    const auto bass = toneThrough (quick, 50.0, 1.0f);
    CHECK (inDb (partOf (bass, 150) / partOf (bass, 50)) < -50.0);
}

TEST_CASE ("Library: the compressor squashes a lot, stays as loud, mixes without combing, and ducks", "[library][dynamics]")
{
    using rumination::Compressor;
    // Hits, twice a second, over a quiet bed. The bed's level against the hits' is what a compressor changes.
    const auto beat = [] (int i) {
        const auto t = std::fmod (i / rate, 0.5);
        return static_cast<float> (0.8 * std::exp (-18.0 * t) * std::sin (6.283185307179586 * 90.0 * t) + 0.03 * std::sin (6.283185307179586 * 700.0 * i / rate));
    };
    const auto play = [&] (const Compressor::Settings& s) {
        auto compressor = with<Compressor> (s);
        std::vector<float> out;
        for (int i = 0; i < 8 * second; ++i)
        {
            const auto x = beat (i), y = compressor.tick ({ x, x }).left;
            if (i >= 6 * second)
                out.push_back (y);
        }
        return out;
    };
    Compressor::Settings none, all;
    none.ratio = 1.0f;
    all.threshold = -40.0f;
    all.ratio = 20.0f;
    all.attackMs = 0.5f;
    all.autoRelease = false;
    all.release = 0.08f;
    const auto as = play (none), flat = play (all);
    const auto bed = [] (const std::vector<float>& out) { return inDb (partOf (out, 1400)); };
    INFO ("loud: " << loudness (as) << " then " << loudness (flat) << ", bed " << bed (as) << " then " << bed (flat));
    CHECK (std::abs (loudness (as) - loudness (flat)) < 3.0);
    CHECK (bed (flat) - bed (as) > 6.0);

    all.mix = 0.0f;
    auto dry = with<Compressor> (all);
    auto same = true;
    for (int i = 0; i < second; ++i)
        same = same && std::abs (dry.tick ({ beat (i), 0.0f }).left - beat (i)) < 1.0e-9f;
    CHECK (same);

    // It listens to a kick, and a steady tone goes down with it.
    Compressor::Settings duck;
    duck.threshold = -30.0f;
    duck.ratio = 10.0f;
    duck.autoMakeup = false;
    auto ducked = with<Compressor> (duck);
    for (int i = 0; i < second; ++i)
        ducked.tick ({ 0.1f, 0.1f }, { 0.0f, 0.0f });
    CHECK (ducked.reduction() < 0.1);
    for (int i = 0; i < second / 10; ++i)
        ducked.tick ({ 0.1f, 0.1f }, { 0.9f, 0.9f });
    CHECK (ducked.reduction() > 20.0);
}

TEST_CASE ("Library: nothing passes the limiter's ceiling, between the samples either", "[library][dynamics]")
{
    using rumination::Limiter;
    // The loudest between samples too: eight places from one to the next, by a long windowed sinc.
    const auto truly = [] (const std::vector<float>& out) {
        auto most = 0.0;
        for (std::size_t i = out.size() / 2; i < out.size() / 2 + 4800; ++i)
            for (int k = 0; k < 8; ++k)
            {
                auto sum = 0.0;
                for (int n = -31; n <= 32; ++n)
                {
                    const auto x = n - k / 8.0;
                    const auto w = std::abs (x) < 1.0e-9 ? 1.0 : std::sin (3.141592653589793 * x) / (3.141592653589793 * x) * (0.5 + 0.5 * std::cos (3.141592653589793 * x / 33.0));
                    sum += w * static_cast<double> (out[i + static_cast<std::size_t> (n + 40) - 40]);
                }
                most = std::max (most, std::abs (sum));
            }
        return most;
    };
    for (const auto atRate : { 44100.0, 48000.0, 96000.0 })
        for (const auto hz : { 50.0, 997.0, 7000.0, 12001.0 })
        {
            auto limiter = with<Limiter> ({ 18.0f, -1.0f, 0.05f }, atRate);
            const auto out = toneThrough (limiter, hz, 0.7f, atRate);
            CAPTURE (atRate, hz, inDb (truly (out)));
            CHECK (inDb (truly (out)) < -0.95);
            CHECK (inDb (truly (out)) > -2.0);
        }
    // Bursts, from nothing to four times too loud.
    auto limiter = with<Limiter> ({ 12.0f, -3.0f, 0.02f });
    auto most = 0.0f;
    for (int i = 0; i < 4 * second; ++i)
    {
        const auto x = i % 7000 < 3000 ? 0.99f * static_cast<float> (std::sin (0.7 * i) * std::cos (0.011 * i)) : 0.0f;
        const auto out = limiter.tick ({ x, -0.5f * x });
        most = std::max ({ most, std::abs (out.left), std::abs (out.right) });
    }
    CHECK (inDb (static_cast<double> (most)) < -2.99);

    // Under the ceiling it is the sound as it came, 72 samples late; and a NaN going in doesn't stay.
    auto alone = with<Limiter> ({ 0.0f, 0.0f, 0.1f });
    alone.tick ({ std::numeric_limits<float>::quiet_NaN(), 0.0f });
    auto furthest = 0.0f;
    for (int i = 0; i < second; ++i)
    {
        const auto out = alone.tick ({ 0.5f * burstAt (i), 0.0f }).left;
        if (i >= Limiter::latencySamples)
            furthest = std::max (furthest, std::abs (out - 0.5f * burstAt (i - Limiter::latencySamples)));
    }
    CHECK (furthest < 1.0e-5f);

    // Bass at the fastest release stays bass.
    auto low = with<Limiter> ({ 12.0f, -1.0f, 0.02f });
    const auto bass = toneThrough (low, 50.0, 0.9f);
    INFO ("bass " << inDb (partOf (bass, 150) / partOf (bass, 50)));
    CHECK (inDb (partOf (bass, 150) / partOf (bass, 50)) < -30.0);
}

TEST_CASE ("Library: every compressor knob does what it says, in dB", "[library][dynamics]")
{
    using rumination::Compressor;
    const auto amp = [] (double db) { return static_cast<float> (std::pow (10.0, db / 20.0)); };
    Compressor::Settings plain;
    plain.threshold = -20.0f;
    plain.knee = 0.0f;
    plain.autoRelease = false;
    plain.autoMakeup = false;

    // Knee: from half of it under the threshold to half of it over, a curve; past that, the straight line.
    for (const auto knee : { 0.0, 6.0, 12.0, 24.0 })
        for (const auto over : { -13.0, -6.0, -3.0, 0.0, 3.0, 6.0, 13.0 })
        {
            auto s = plain;
            s.knee = static_cast<float> (knee);
            auto compressor = with<Compressor> (s);
            toneThrough (compressor, 1000.0, amp (-20.0 + over));
            const auto into = over + 0.5 * knee;
            const auto due = 0.75 * (over <= -0.5 * knee ? 0.0 : over >= 0.5 * knee ? over : into * into / (2.0 * knee));
            CAPTURE (knee, over, due, compressor.reduction());
            CHECK (std::abs (compressor.reduction() - due) < 0.1);
        }

    // 0 dB in, 15 dB down.
    const auto levelWith = [&] (auto change) {
        auto s = plain;
        change (s);
        auto compressor = with<Compressor> (s);
        return inDb (partOf (toneThrough (compressor, 1000.0, 1.0f), 1000));
    };
    CHECK (std::abs (levelWith ([] (auto&) {}) + 15.0) < 0.2);
    CHECK (std::abs (levelWith ([] (auto& s) { s.makeup = 6.0f; }) + 9.0) < 0.2);
    CHECK (std::abs (levelWith ([] (auto& s) { s.mix = 0.5f; }) - inDb (0.5 + 0.5 * 0.17783)) < 0.2);

    // Listen Cut: at 200 Hz a loud 50 Hz no longer sets it off, and 1 kHz still does.
    auto deaf = plain;
    deaf.cutHz = 200.0f;
    auto low = with<Compressor> (deaf), mid = with<Compressor> (deaf), all = with<Compressor> (plain);
    toneThrough (low, 50.0, 1.0f);
    toneThrough (mid, 1000.0, 1.0f);
    toneThrough (all, 50.0, 1.0f);
    CAPTURE (low.reduction(), mid.reduction(), all.reduction());
    CHECK (low.reduction() < 0.1);
    CHECK (std::abs (mid.reduction() - 15.0) < 0.3);
    CHECK (std::abs (all.reduction() - 15.0) < 0.3);

    // Match: as loud as it came, once it has had time.
    auto matched = plain;
    matched.autoMakeup = true;
    auto match = with<Compressor> (matched);
    for (int k = 0; k < 4; ++k)
        toneThrough (match, 1000.0, 0.5f);
    CHECK (std::abs (inDb (partOf (toneThrough (match, 1000.0, 0.5f), 1000)) + 6.02) < 0.3);
}

TEST_CASE ("Library: every limiter knob does what it says, in dB", "[library][dynamics]")
{
    using rumination::Limiter;
    // Push is plain gain until it meets the ceiling.
    for (const auto push : { 0.0f, 6.0f, 12.0f, 24.0f })
    {
        auto limiter = with<Limiter> ({ push, -1.0f, 0.1f });
        const auto out = inDb (partOf (toneThrough (limiter, 1000.0, 0.01f), 1000));
        CAPTURE (push, out);
        CHECK (std::abs (out - (-40.0 + static_cast<double> (push))) < 0.05);
    }
    // Pushed far over, it sits at the ceiling, wherever that is.
    for (const auto ceiling : { -12.0f, -6.0f, -3.0f, -1.0f, 0.0f })
    {
        auto limiter = with<Limiter> ({ 24.0f, ceiling, 0.1f });
        const auto out = toneThrough (limiter, 1000.0, 0.7f);
        auto most = 0.0f;
        for (const auto v : out)
            most = std::max (most, std::abs (v));
        const auto top = inDb (static_cast<double> (most));
        CAPTURE (ceiling, top);
        CHECK (top <= static_cast<double> (ceiling) + 0.001);
        CHECK (top > static_cast<double> (ceiling) - 0.2);
    }
    // Release: how long until 63% of what was turned down is back.
    for (const auto release : { 0.05f, 0.2f, 1.0f })
    {
        auto limiter = with<Limiter> ({ 0.0f, -12.0f, release });
        toneThrough (limiter, 1000.0, 1.0f);
        const auto gain = [&] { return std::pow (10.0, -limiter.reduction() / 20.0); };
        const auto from = gain();
        auto took = -1.0;
        for (int i = 0; i < 4 * second && took < 0.0; ++i)
        {
            limiter.tick ({});
            if (gain() > from + 0.632 * (1.0 - from))
                took = i / rate;
        }
        CAPTURE (release, took);
        CHECK (std::abs (took - static_cast<double> (release)) < 0.015 + 0.02 * static_cast<double> (release));
    }
}

TEST_CASE ("Library: the isolator, compressor and limiter never break, whatever is thrown at them", "[library][dynamics]")
{
    for (const auto atRate : { 44100.0, 96000.0 })
    {
        auto isolator = with<rumination::Isolator> ({}, atRate);
        auto compressor = with<rumination::Compressor> ({}, atRate);
        auto limiter = with<rumination::Limiter> ({}, atRate);
        Heard heard;
        for (int i = 0; i < static_cast<int> (atRate) * 4; ++i)
        {
            if (i % 3000 == 0)
            {
                const auto n = i / 3000;
                const auto k = [n] (int m) { return static_cast<float> (n % m) / static_cast<float> (m - 1); };
                isolator.set ({ 2.0f * k (3) - 1.0f, 2.0f * k (4) - 1.0f, 2.0f * k (5) - 1.0f, n % 7 == 0, n % 5 == 0, n % 6 == 0, 60.0f + 940.0f * k (2), 1000.0f + 9000.0f * k (3), 20.0f + 180.0f * k (2) });
                compressor.set ({ -40.0f * k (3), 1.0f + 19.0f * k (4), 0.1f + 29.9f * k (2), 0.05f + k (3), n % 2 == 0, 24.0f * k (3), 300.0f * k (4), 24.0f * k (5), n % 3 != 0, k (3) });
                limiter.set ({ 24.0f * k (3), -12.0f * k (4), 0.02f + k (2) });
            }
            const auto in = 0.9f * static_cast<float> (std::sin (6.283185307179586 * 110.0 * i / atRate)) * (i % 20000 < 12000 ? 1.0f : 0.0f);
            heard.add (limiter.tick (compressor.tick (isolator.tick ({ in, -in }))));
        }
        INFO ("rate " << atRate << " peak " << heard.peak);
        CHECK (heard.sensible);
        CHECK (heard.peak <= 1.0001f);
    }
}

TEST_CASE ("Library: the fine line keeps the highs wherever it is read", "[library][chorus]")
{
    rumination::FineLine line;
    line.prepare (64);
    std::vector<float> between;
    auto same = true;
    for (int i = 0; i < 2 * second; ++i)
    {
        const auto at = [] (int k) { return static_cast<float> (std::sin (6.283185307179586 * 12000.5 * k / rate)); };
        line.write (at (i));
        same = same && (i < 100 || std::abs (line.read (20.0) - at (i - 20)) < 1.0e-6f);
        if (i >= second)
            between.push_back (line.read (20.5));
    }
    CHECK (same);
    CHECK (std::abs (loudness (between) + 3.01) < 0.2);
}

TEST_CASE ("Library: the chorus is as wide as Spread says, and as out of tune as Depth says at any Rate", "[library][chorus]")
{
    using rumination::Chorus;
    // How alike the two sides are, 1 for the same, from a rumble in the middle.
    const auto alike = [] (int voices, float spread) {
        Chorus::Settings s;
        s.voices = voices;
        s.spread = spread;
        s.mix = 1.0f;
        auto chorus = with<Chorus> (s);
        auto seed = 5u;
        auto low = 0.0, ll = 0.0, rr = 0.0, lr = 0.0;
        for (int i = 0; i < 8 * second; ++i)
        {
            seed = seed * 1664525u + 1013904223u;
            low += (static_cast<double> (seed >> 8) / 8388608.0 - 1.0 - low) * 0.04;
            const auto out = chorus.tick ({ static_cast<float> (low), static_cast<float> (low) });
            const auto l = static_cast<double> (out.left), r = static_cast<double> (out.right);
            ll += l * l;
            rr += r * r;
            lr += l * r;
        }
        return lr / std::sqrt (ll * rr);
    };
    for (const auto voices : { 1, 2, 3, 4 })
    {
        const auto none = alike (voices, 0.0f), half = alike (voices, 0.5f), full = alike (voices, 1.0f);
        CAPTURE (voices, none, half, full);
        CHECK (none > 0.9999);
        CHECK (half < none - 0.03);
        CHECK (full < half);
        CHECK (full < 0.6);
    }

    // The furthest a tone is bent, in cents, 10 ms at a time.
    const auto bent = [] (float hz, float cents) {
        Chorus::Settings s;
        s.voices = 1;
        s.mix = 1.0f;
        s.hz = hz;
        s.cents = cents;
        auto chorus = with<Chorus> (s);
        auto a = 0.0, b = 0.0, was = 0.0, most = 0.0;
        for (int i = 0; i < 6 * second; ++i)
        {
            const auto turn = 6.283185307179586 * 1000.0 * i / rate;
            const auto x = static_cast<double> (chorus.tick ({ static_cast<float> (std::sin (turn)), 0.0f }).left);
            a += x * std::sin (turn);
            b += x * std::cos (turn);
            if (i % 480 == 479)
            {
                const auto phase = std::atan2 (b, a);
                auto moved = phase - was;
                moved -= 6.283185307179586 * std::round (moved / 6.283185307179586);
                if (i > second)
                    most = std::max (most, std::abs (1200.0 * std::log2 (1.0 + moved / (6.283185307179586 * 10.0))));
                was = phase;
                a = b = 0.0;
            }
        }
        return most;
    };
    for (const auto hz : { 0.5f, 2.0f, 6.0f })
        for (const auto cents : { 10.0f, 30.0f, 60.0f })
        {
            const auto heard = bent (hz, cents);
            CAPTURE (hz, cents, heard);
            CHECK (heard > 0.75 * static_cast<double> (cents));
            CHECK (heard < 1.3 * static_cast<double> (cents));
        }

    Chorus::Settings off;
    off.mix = 0.0f;
    off.feedback = 0.9f;
    auto dry = with<Chorus> (off);
    auto same = true;
    for (int i = 0; i < second; ++i)
        same = same && std::abs (dry.tick ({ burstAt (i), 0.0f }).left - burstAt (i)) < 1.0e-9f;
    CHECK (same);
}

TEST_CASE ("Library: the tape flanger goes through zero, and Bounce swings past it again and again", "[library][chorus]")
{
    using rumination::Flanger;
    // Still, crossed over and turned upside down: the two are the same sound, and nothing is left.
    Flanger::Settings s;
    s.depth = 0.0f;
    s.flip = true;
    auto gone = with<Flanger> (s);
    CHECK (loudness (toneThrough (gone, 997.0, 0.5f)) < -100.0);
    s.flip = false;
    auto both = with<Flanger> (s);
    CHECK (std::abs (inDb (partOf (toneThrough (both, 997.0, 0.5f), 997)) - (-6.02 + 3.01)) < 0.1);
    s.mix = 0.0f;
    auto dry = with<Flanger> (s);
    auto same = true;
    for (int i = 0; i < second; ++i)
        same = same && std::abs (dry.tick ({ burstAt (i), 0.0f }).left - (i < Flanger::latencySamples ? 0.0f : burstAt (i - Flanger::latencySamples))) < 1.0e-9f;
    CHECK (same);

    // Swinging, it gets a millisecond in front and more than two behind.
    Flanger::Settings swings;
    swings.hz = 0.5f;
    auto swinging = with<Flanger> (swings);
    auto front = 0.0, behind = 0.0;
    for (int i = 0; i < 4 * second; ++i)
    {
        swinging.tick ({});
        front = std::min (front, swinging.apartMs());
        behind = std::max (behind, swinging.apartMs());
    }
    CAPTURE (front, behind);
    CHECK (front < -0.9);
    CHECK (behind > 2.0);

    // Most of the time its first notch is where it can be heard, under 5 kHz: more than 0.1 ms apart.
    const auto heardFor = [] (int shape, float bounce) {
        Flanger::Settings s2;
        s2.shape = shape;
        s2.hz = 0.5f;
        s2.bounce = bounce;
        auto flanger = with<Flanger> (s2);
        auto heard = 0;
        for (int i = 0; i < 6 * second; ++i)
        {
            flanger.tick ({});
            if (i >= 2 * second)
                heard += std::abs (flanger.apartMs()) > 0.1 ? 1 : 0;
        }
        return 100.0 * heard / (4.0 * second);
    };
    CAPTURE (heardFor (Flanger::swing, 0.0f), heardFor (Flanger::letGo, 0.0f), heardFor (Flanger::letGo, 0.7f));
    CHECK (heardFor (Flanger::swing, 0.0f) > 85.0);
    CHECK (heardFor (Flanger::letGo, 0.0f) > 60.0);
    CHECK (heardFor (Flanger::letGo, 0.7f) > 80.0);

    // Wide: what comes out of one sound in the middle is quite different on each side, and as loud on both.
    for (const auto kind : { Flanger::tape, Flanger::jet })
        for (const auto wide : { false, true })
        {
            Flanger::Settings s2;
            s2.kind = kind;
            s2.wide = wide;
            s2.hz = 0.5f;
            s2.feedback = 0.6f;
            auto flanger = with<Flanger> (s2);
            auto seed = 5u;
            auto ll = 0.0, rr = 0.0, lr = 0.0;
            for (int i = 0; i < 6 * second; ++i)
            {
                seed = seed * 1664525u + 1013904223u;
                const auto x = 0.3f * (static_cast<float> (seed >> 8) / 8388608.0f - 1.0f);
                const auto out = flanger.tick ({ x, x });
                const auto l = static_cast<double> (out.left), r = static_cast<double> (out.right);
                ll += l * l;
                rr += r * r;
                lr += l * r;
            }
            CAPTURE (kind, wide, lr / std::sqrt (ll * rr), 10.0 * std::log10 (ll / rr));
            CHECK ((wide ? lr / std::sqrt (ll * rr) < 0.6 : lr / std::sqrt (ll * rr) > 0.999));
            CHECK (std::abs (10.0 * std::log10 (ll / rr)) < 1.5);
        }

    // Let Go, once a bar at 120: pulled right back just before the bar line, let go on it. How often does it then cross?
    const auto crossings = [] (float bounce) {
        Flanger::Settings s2;
        s2.shape = Flanger::letGo;
        s2.every = rumination::Division::bar;
        s2.bounce = bounce;
        s2.bounceHz = 2.0f;   // a beat, at 120
        auto flanger = with<Flanger> (s2);
        rumination::Clock clock;
        clock.prepare (rate);
        clock.alone (120.0);
        auto count = 0;
        auto was = 0.0, before = 0.0;
        for (int i = 0; i < 5 * second; ++i)
        {
            if (i % rumination::tickSamples == 0)
            {
                clock.block ({}, true);
                flanger.time (clock.tick (rumination::tickSamples));
            }
            flanger.tick ({});
            if (i == 4 * second - 500)
                before = flanger.apartMs();
            if (i > 4 * second && was * flanger.apartMs() < 0.0)
                ++count;
            was = flanger.apartMs();
        }
        return std::pair { before, count };
    };
    const auto [pulled, plain] = crossings (0.0f);
    const auto [pulledToo, bounced] = crossings (0.8f);
    CAPTURE (pulled, plain, pulledToo, bounced);
    CHECK (pulled > 1.5);
    CHECK (plain == 0);
    CHECK (bounced >= 3);
}

TEST_CASE ("Library: the jet flanger rings, stays as loud, and neither flanger nor chorus ever breaks", "[library][chorus]")
{
    using rumination::Flanger;
    const auto swept = [] (float feedback, bool flip) {
        Flanger::Settings s;
        s.kind = Flanger::jet;
        s.depth = 0.0f;
        s.feedback = feedback;
        s.flip = flip;
        auto flanger = with<Flanger> (s);
        std::vector<double> at;
        for (auto hz = 400.0; hz < 1300.0; hz += 5.0)
            at.push_back (hz);
        const auto levels = answerOf (flanger, at);
        const auto top = std::max_element (levels.begin(), levels.end());
        return std::pair { *top - *std::min_element (levels.begin(), levels.end()), at[static_cast<std::size_t> (top - levels.begin())] };
    };
    const auto [mild, mildAt] = swept (0.0f, false);
    const auto [ringing, ringsAt] = swept (0.9f, false);
    const auto [flipped, flippedAt] = swept (0.9f, true);
    CAPTURE (mild, mildAt, ringing, ringsAt, flipped, flippedAt);
    // Ringing or not, the notches go all the way down: they were 11 dB when the copy was set against what came in.
    CHECK (ringing > 30.0);
    CHECK (flipped > 30.0);
    CHECK (std::abs (std::fmod (ringsAt / 422.6 + 0.5, 1.0) - 0.5) < 0.08);     // on the comb's teeth
    CHECK (std::abs (std::fmod (flippedAt / 422.6, 1.0) - 0.5) < 0.08);         // and, turned over, between them

    const auto loud = [] (float feedback) {
        Flanger::Settings s;
        s.kind = Flanger::jet;
        s.hz = 1.0f;
        s.feedback = feedback;
        auto flanger = with<Flanger> (s);
        std::vector<float> out;
        for (int i = 0; i < 3 * second; ++i)
        {
            auto in = 0.0;
            for (int k = 1; k <= 30; ++k)
                in += 0.2 * std::sin (6.283185307179586 * 110.0 * k * i / rate) / k;
            const auto x = flanger.tick ({ static_cast<float> (in), 0.0f }).left;
            if (i >= second)
                out.push_back (x);
        }
        return loudness (out);
    };
    CAPTURE (loud (0.0f), loud (0.6f), loud (0.95f));
    CHECK (std::abs (loud (0.6f) - loud (0.0f)) < 4.0);
    CHECK (std::abs (loud (0.95f) - loud (0.0f)) < 6.0);

    for (const auto atRate : { 44100.0, 48000.0, 96000.0 })
    {
        auto flanger = with<Flanger> ({}, atRate);
        auto chorus = with<rumination::Chorus> ({}, atRate);
        rumination::Clock clock;
        clock.prepare (atRate);
        Heard first, second2;
        for (int i = 0; i < static_cast<int> (atRate) * 6; ++i)
        {
            if (i % 4000 == 0)
            {
                const auto n = i / 4000;
                const auto k = [n] (int m) { return static_cast<float> (n % m) / static_cast<float> (m - 1); };
                clock.alone (60.0 + 140.0 * static_cast<double> (k (3)));
                flanger.set ({ (n / 3) % 2, 0.02f + 9.98f * k (2), k (3), k (4), 0.97f * k (3), n % 5 < 2, k (3), k (4), n % 17 - 1, n % 3, k (4), 2.0f * k (3) - 1.0f, n % 4 < 2, 0.4f + 5.6f * k (3) });
                chorus.set ({ 0.05f + 7.95f * k (2), 60.0f * k (4), k (3), k (4), 1.0f + 29.0f * k (3), 1 + n % 4, 0.9f * k (3), k (5), k (3), n % 17 - 1 });
            }
            if (i % rumination::tickSamples == 0)
            {
                clock.block ({}, true);
                const auto now = clock.tick (rumination::tickSamples);
                flanger.time (now);
                chorus.time (now);
            }
            const auto in = 0.9f * static_cast<float> (std::sin (6.283185307179586 * 110.0 * i / atRate));
            first.add (flanger.tick ({ in, -in }));
            second2.add (chorus.tick ({ in, -in }));
        }
        CAPTURE (atRate, first.peak, second2.peak);
        CHECK (first.sensible);
        CHECK (second2.sensible);
        CHECK (first.peak < 4.0f);
        CHECK (second2.peak < 4.0f);
    }
}

// Prints how much of a core each part from Noise Engine takes on this machine, at 48 kHz.
TEST_CASE ("Library: how heavy the parts are", "[library][load]")
{
    const auto weigh = [] (const char* name, auto& block) {
        constexpr int seconds = 4;
        auto sum = 0.0f;
        const auto from = std::chrono::steady_clock::now();
        for (int i = 0; i < seconds * second; ++i)
        {
            const auto in = 0.2f * std::sin (0.03f * static_cast<float> (i % 20944));
            const auto out = block.tick ({ in, -in });
            sum += out.left * out.left;
        }
        const auto took = std::chrono::duration<double> (std::chrono::steady_clock::now() - from).count();
        std::printf ("LOAD %-20s %5.2f%% of a core\n", name, 100.0 * took / seconds);
        CHECK (sum >= 0.0f);
        CHECK (took < 0.25 * seconds);   // far more than any takes; a slow part shows here first
    };
    const char* const circuits[] { "Heat, Tape", "Heat, Tube", "Heat, Crunch", "Heat, Fuzz" };
    for (int k = 0; k < rumination::Heat::count; ++k)
    {
        auto heat = heatAt (k, 0.6f);
        weigh (circuits[k], heat);
    }
    rumination::Fold fold;
    fold.prepare (rate);
    weigh ("Fold", fold);
    rumination::Crush crush;
    crush.prepare (rate);
    weigh ("Crush", crush);
    auto echo = std::make_unique<rumination::TapeEcho>();
    echo->prepare (rate);
    weigh ("Tape Echo", *echo);
    rumination::TapeEcho::Settings all;
    all.heads = 7;
    all.spring = 1.0f;
    echo->set (all);
    echo->prepare (rate);
    weigh ("Tape Echo, Spring", *echo);
    auto filter = filterWith ({ rumination::FilterCore::low, 1000.0f, 0.5f, 0.5f, 0.5f });
    weigh ("Filter", filter);
    auto dual = std::make_unique<rumination::DualFilter>();
    rumination::DualFilter::Settings both;
    both.drive = 0.5f;
    both.sweep1 = both.sweep2 = 0.5f;
    both.grain = both.shake = both.ring = 0.5f;
    dual->set (both);
    dual->prepare (rate);
    weigh ("Dual Filter", *dual);
    auto isolator = with<rumination::Isolator> ({});
    weigh ("Isolator", isolator);
    auto compressor = with<rumination::Compressor> ({});
    weigh ("Compressor", compressor);
    auto limiter = with<rumination::Limiter> ({ 12.0f, -1.0f, 0.1f });
    weigh ("Limiter", limiter);
    rumination::Chorus::Settings four;
    four.voices = 4;
    auto chorus = with<rumination::Chorus> (four);
    weigh ("Chorus, 4 voices", chorus);
    auto flanger = with<rumination::Flanger> ({});
    weigh ("Flanger, Tape", flanger);
    rumination::Flanger::Settings jet;
    jet.kind = rumination::Flanger::jet;
    jet.feedback = 0.8f;
    auto jets = with<rumination::Flanger> (jet);
    weigh ("Flanger, Jet", jets);
}

TEST_CASE ("Library: a spectrum left alone gives the sound back, its size late", "[library]")
{
    for (const auto size : { 512, 2048 })
    {
        rumination::Spectrum spectrum;
        engine::DryDelay dry;
        spectrum.prepare (size);
        dry.prepare (size);
        auto furthest = 0.0f;
        for (int i = 0; i < second / 2; ++i)
        {
            const rumination::Frame in { burstAt (i), -0.5f * burstAt (i + 50) };
            const auto out = spectrum.tick (in, [] (rumination::Bins, rumination::Bins) {});
            const auto [left, right] = dry.tick (in.left, in.right);
            furthest = std::max ({ furthest, std::abs (out.left - left), std::abs (out.right - right) });
        }
        CHECK (furthest < 0.0001f);
    }
}

TEST_CASE ("Library: the spectral gate shuts, and the freeze holds after the sound stops", "[library]")
{
    for (const auto size : { 512, 2048 })
    {
        rumination::Spectrum spectrum;
        rumination::SpectralTilt tilt;
        rumination::SpectralGate gate;
        rumination::SpectralFreeze freeze;
        spectrum.prepare (size);
        tilt.prepare (size, rate);
        gate.prepare (size, rate);
        freeze.prepare (size, rate);

        // The burst is frozen part way through. Near the end the freeze goes off and the gate shuts.
        Heard held, released;
        for (int i = 0; i < second; ++i)
        {
            const auto holding = i > second / 12 && i < second / 2;
            freeze.set ({ .freeze = holding, .blend = 1.0f });
            const auto out = spectrum.tick ({ burstAt (i), burstAt (i) }, [&] (rumination::Bins left, rumination::Bins right) {
                tilt.apply (left, right);
                gate.apply (left, right);
                freeze.apply (left, right);
            });
            if (i > second / 4 && i < second / 2)
                held.add (out);
            if (i > second / 2 + size)
                released.add (out);
        }
        CHECK (held.sensible);
        CHECK (held.peak > 0.1f);
        CHECK (released.peak < 0.0001f);

        gate.set ({ .thresholdDb = 12.0f });
        Heard shut;
        for (int i = 0; i < second / 10; ++i)
        {
            const auto out = spectrum.tick ({ burstAt (i), burstAt (i) }, [&] (rumination::Bins left, rumination::Bins right) { gate.apply (left, right); });
            if (i > 2 * size)
                shut.add (out);
        }
        CHECK (shut.peak < 0.01f);
    }
}

TEST_CASE ("Library: a frozen spectrum is still held when a host prepares it again at the same rate", "[library][again]")
{
    rumination::Spectrum spectrum;
    rumination::SpectralFreeze freeze;
    spectrum.prepare (512);
    freeze.prepare (512, rate);
    const auto play = [&] (int samples, float level, bool holding) {
        Heard heard;
        freeze.set ({ .freeze = holding, .blend = 1.0f });
        for (int i = 0; i < samples; ++i)
        {
            const auto in = level * std::sin (6.2831853f * 220.0f * static_cast<float> (i % 2400) / 48000.0f);
            heard.add (spectrum.tick ({ in, in }, [&] (rumination::Bins left, rumination::Bins right) { freeze.apply (left, right); }));
        }
        return heard;
    };
    play (second / 2, 0.5f, false);
    play (second / 10, 0.5f, true);
    play (second / 2, 0.0f, true);
    const auto before = play (second / 5, 0.0f, true).peak;
    CHECK (before > 0.1f);

    // The host's buffer size changes, or it restarts its audio.
    spectrum.prepare (512);
    freeze.prepare (512, rate);
    play (second / 10, 0.0f, true);
    const auto after = play (second / 5, 0.0f, true);
    CHECK (after.sensible);
    CHECK (after.peak > 0.5f * before);

    // Let go of, it is gone, and nothing old comes back with the next freeze.
    play (second / 10, 0.0f, false);
    spectrum.prepare (512);
    freeze.prepare (512, rate);
    play (second / 10, 0.0f, true);
    CHECK (play (second / 5, 0.0f, true).peak < 0.001f);
}

namespace
{
// Two notes a fifth apart, one on each side.
rumination::Frame chord (int i)
{
    const auto t = static_cast<float> (i) / 48000.0f;
    return { 0.5f * std::sin (6.2831853f * 220.0f * t), 0.5f * std::sin (6.2831853f * 330.0f * t) };
}

// How much of a sine at hz is in what came out, 0 to 1 for a sine of amplitude 0.5. Measured in tenths of a second
// and averaged, because each time the loop comes round the phase starts again.
struct Tone
{
    double hz, s = 0.0, c = 0.0, n = 0.0, total = 0.0, windows = 0.0;
    void add (float sample, int i)
    {
        const auto phase = 6.283185307179586 * hz * static_cast<double> (i) / 48000.0;
        s += sample * std::sin (phase);
        c += sample * std::cos (phase);
        if (++n < 4800.0)
            return;
        total += 4.0 * std::sqrt (s * s + c * c) / n;
        windows += 1.0;
        s = c = n = 0.0;
    }
    double amount() const { return windows > 0.0 ? total / windows : 0.0; }
};
}

TEST_CASE ("Library: freeze loops what was just played, each side its own, and the joins don't click", "[library]")
{
    rumination::Freeze freeze;
    freeze.prepare (rate, 4.0, 2);
    rumination::Freeze::Settings settings { .on = false, .position = 0.75, .length = 0.5 };
    int i = 0;
    for (; i < 2 * second; ++i)
    {
        freeze.set (settings);
        const auto out = freeze.tick (chord (i));
        CHECK (std::abs (out.left) < 1e-9f);
    }
    settings.on = true;
    Tone left220 { 220.0 }, left330 { 330.0 }, right330 { 330.0 };
    auto biggestJump = 0.0f, last = 0.0f;
    for (int k = 0; k < 3 * second; ++k, ++i)
    {
        freeze.set (settings);
        const auto out = freeze.tick ({});   // silence in: only the loop can be heard
        if (k > second / 10)
        {
            biggestJump = std::max (biggestJump, std::abs (out.left - last));
            left220.add (out.left, i);
            left330.add (out.left, i);
            right330.add (out.right, i);
        }
        last = out.left;
    }
    CHECK (left220.amount() > 0.3);
    CHECK (left330.amount() < 0.05);
    CHECK (right330.amount() > 0.3);
    CHECK (biggestJump < 0.05f);   // a sine of 0.5 at 220 Hz moves 0.014 a sample; a click is ten times that
}

TEST_CASE ("Library: freeze at 30 s stereo copies out before the spare is recorded over", "[library]")
{
    rumination::Freeze freeze;
    freeze.prepare (rate, 30.0, 2);
    rumination::Freeze::Settings settings { .on = false, .position = 0.0, .length = 30.0 };
    for (int i = 0; i < 31 * second; ++i)
    {
        freeze.set (settings);
        freeze.tick ({ 0.5f, -0.5f });
    }
    settings.on = true;
    Heard wrong;
    // Silence goes in for longer than the buffer: a copy that hadn't finished would loop it.
    for (int i = 0; i < 40 * second; ++i)
    {
        freeze.set (settings);
        const auto out = freeze.tick ({});
        if (i > second)
        {
            wrong.add (out.left < 0.49f ? 1.0f : 0.0f);
            wrong.add (out.right > -0.49f ? 1.0f : 0.0f);
            wrong.add (out);
        }
    }
    CHECK (wrong.sensible);
    CHECK (wrong.peak <= 0.75f);   // the joins add up to 0.71 of each side at most, and never 1 (a wrong sample)
}

TEST_CASE ("Library: Onset hears each hit once, within a few ms of its start", "[library]")
{
    rumination::Onset onset;
    onset.prepare (rate);
    // A hit every half second: 0.6 of a 180 Hz tone dying away, over a quiet hum that never counts.
    std::vector<int> heard;
    for (int i = 0; i < 4 * second; ++i)
    {
        const auto since = i % (second / 2);
        const auto t = static_cast<double> (since) / rate;
        const auto level = 0.6 * std::exp (-t * 12.0) * std::sin (2.0 * 3.141592653589793 * 180.0 * t) + 0.01 * std::sin (i * 0.05);
        if (onset.tick (level, 0.5))
            heard.push_back (i);
    }
    REQUIRE (heard.size() == 8);
    for (std::size_t k = 0; k < heard.size(); ++k)
        CHECK (heard[k] - static_cast<int> (k) * (second / 2) < static_cast<int> (0.003 * rate));
}

TEST_CASE ("Library: freeze snaps the loop's start to a hit, and restart sends the playhead back", "[library]")
{
    rumination::Freeze freeze;
    freeze.prepare (rate, 4.0, 2);
    // 2 s in: silence, a hit at 1.3 s, silence.
    const auto hitAt = static_cast<int> (1.3 * rate);
    rumination::Freeze::Settings settings { .on = false, .position = 0.6, .length = 0.5, .snap = true };
    for (int i = 0; i < 2 * second; ++i)
    {
        freeze.set (settings);
        const auto t = static_cast<double> (i - hitAt) / rate;
        const auto v = i >= hitAt ? static_cast<float> (0.8 * std::exp (-t * 20.0) * std::sin (2.0 * 3.141592653589793 * 200.0 * t)) : 0.0f;
        freeze.tick ({ v, v });
    }
    CHECK (freeze.takeHit());
    CHECK_FALSE (freeze.takeHit());
    settings.on = true;
    freeze.set (settings);
    // Position 0.6 of the 2 s recorded starts the loop at 3.2 s of the 4 s buffer; the hit is at 3.3 s, 6 ms earlier.
    const auto begin = freeze.shownBegin() * 4.0;
    CHECK (std::abs (begin - (3.3 - rumination::Onset::reactsWithin)) < 0.004);

    settings.snap = false;
    freeze.set (settings);
    for (int i = 0; i < 3 * second / 10; ++i)
        freeze.tick ({});
    CHECK (std::abs (freeze.shownBegin() * 4.0 - 3.2) < 0.002);   // the loop slides back to where Position puts it
    CHECK (freeze.shownHead() - freeze.shownBegin() > 0.05);   // the head carried on: about 0.4 s into the loop
    freeze.restart();
    for (int i = 0; i < second / 50; ++i)   // 20 ms: one join
        freeze.tick ({});
    CHECK (freeze.shownHead() - freeze.shownBegin() < 0.008);
}

TEST_CASE ("Library: freeze from the newest sound: Position 0 ends the loop at the freeze, and never squeezes it", "[library]")
{
    rumination::Freeze freeze;
    freeze.prepare (rate, 30.0, 2);
    rumination::Freeze::Settings settings { .on = false, .position = 0.0, .length = 1.0, .fromNewest = true };
    for (int i = 0; i < 10 * second; ++i)   // 10 s recorded: a burst at 9.5 s
    {
        freeze.set (settings);
        const auto loud = i >= static_cast<int> (9.5 * rate) && i < static_cast<int> (9.6 * rate) ? 0.8f : 0.0f;
        freeze.tick ({ loud, loud });
    }
    settings.on = true;
    freeze.set (settings);
    CHECK (std::abs (freeze.shownBegin() * 30.0 - 29.0) < 0.001);   // the last second
    CHECK (std::abs (freeze.shownLength() * 30.0 - 1.0) < 0.001);
    settings.position = 1.0;
    freeze.set (settings);
    for (int i = 0; i < second / 2; ++i)
        freeze.tick ({});
    CHECK (std::abs (freeze.shownBegin() * 30.0 - 20.0) < 0.01);   // as far back as was recorded, still 1 s long
    CHECK (std::abs (freeze.shownLength() * 30.0 - 1.0) < 0.001);
    settings.length = 30.0;
    freeze.set (settings);
    for (int i = 0; i < second / 2; ++i)
        freeze.tick ({});
    CHECK (std::abs (freeze.shownLength() * 30.0 - 10.0) < 0.01);   // all that was recorded, whatever Position says

    // The close-up around a short loop sees the burst; the whole buffer's waveform is too coarse to place it.
    settings.length = 1.0;
    settings.position = 0.0;
    freeze.set (settings);
    for (int i = 0; i < second / 2; ++i)
        freeze.tick ({});
    const auto around = freeze.zoomAround();
    const auto from = around.first, to = around.second;
    CHECK (std::abs (from * 30.0 - 28.75) < 0.01);
    CHECK (std::abs (to * 30.0 - 30.0) < 0.01);
    std::array<float, rumination::Freeze::columns> close {};
    freeze.zoom (close, from, to, true);
    const auto at = [&] (double seconds) { return close[static_cast<std::size_t> ((seconds - from * 30.0) / ((to - from) * 30.0) * 200.0)]; };
    CHECK (at (29.55) > 0.5f);   // the burst, 9.5 to 9.6 s into the 10 recorded: 29.5 to 29.6 s of the buffer
    CHECK (at (29.2) < 0.01f);
}

TEST_CASE ("Library: freeze clear fades a playing loop out, empties the buffer and waits for Freeze to be let go", "[library]")
{
    rumination::Freeze freeze;
    freeze.prepare (rate, 4.0, 2);
    rumination::Freeze::Settings settings { .on = false, .position = 0.0, .length = 4.0 };
    for (int i = 0; i < 2 * second; ++i)
    {
        freeze.set (settings);
        freeze.tick (chord (i));
    }
    settings.on = true;
    for (int i = 0; i < second / 2; ++i)
    {
        freeze.set (settings);
        freeze.tick ({});
    }
    freeze.clear();
    auto biggestJump = 0.0f, last = 0.0f, after = 0.0f;
    for (int i = 0; i < second; ++i)   // Freeze still held: it stays cleared
    {
        freeze.set (settings);
        const auto out = freeze.tick ({});
        biggestJump = std::max (biggestJump, std::abs (out.left - last));
        last = out.left;
        if (i > second / 4)   // the fade is 15 ms a step down: gone by 0.14 s
            after = std::max (after, std::abs (out.left));
    }
    CHECK (biggestJump < 0.05f);
    CHECK (after < 1e-9f);
    CHECK_FALSE (freeze.isOn());
    CHECK_FALSE (freeze.isClearing());
    std::array<float, rumination::Freeze::columns> peaks {};
    freeze.wave (peaks, false);
    CHECK (*std::max_element (peaks.begin(), peaks.end()) < 1e-9f);

    settings.on = false;   // let go, then a new freeze of a new sound
    for (int i = 0; i < second; ++i)
    {
        freeze.set (settings);
        freeze.tick (chord (i));
    }
    settings.on = true;
    auto heard = 0.0f;
    for (int i = 0; i < 2 * second; ++i)   // the loop is what was recorded since the clear: silence, then the chord
    {
        freeze.set (settings);
        heard = std::max (heard, std::abs (freeze.tick ({}).left));
    }
    CHECK (freeze.isOn());
    CHECK (heard > 0.1f);
}

TEST_CASE ("Library: freeze Size of the room is never dead, and peaks show every hit in a close-up", "[library]")
{
    rumination::Freeze freeze;
    freeze.prepare (rate, 30.0, 2);
    rumination::Freeze::Settings settings { .on = false, .position = 0.0, .length = 1.0, .sizeOfRoom = true };
    for (int i = 0; i < 30 * second; ++i)   // a 10 ms hit every half second
    {
        freeze.set (settings);
        const auto v = i % (second / 2) < second / 100 ? 0.8f : 0.0f;
        freeze.tick ({ v, v });
    }
    settings.on = true;
    freeze.set (settings);
    CHECK (std::abs (freeze.shownLength() * 30.0 - 30.0) < 0.001);
    const auto settle = [&] { freeze.set (settings); for (int i = 0; i < second; ++i) freeze.tick ({}); };
    settings.position = 0.9;
    settle();
    CHECK (std::abs (freeze.shownBegin() * 30.0 - 27.0) < 0.01);
    CHECK (std::abs (freeze.shownLength() * 30.0 - 3.0) < 0.01);   // Size full: to the newest sound
    settings.length = 0.5;
    settle();
    CHECK (std::abs (freeze.shownLength() * 30.0 - 1.52) < 0.01);   // half of the 3 s left, past the shortest
    settings.length = 0.0;
    settle();
    CHECK (std::abs (freeze.shownLength() - rumination::Freeze::shortest / 30.0) < 1e-4);

    std::array<float, 800> close {};
    freeze.peaks (close, 0.5, 0.5 + 1.0 / 30.0, true);   // one second, from 15 s: hits at 15 and 15.5 s
    CHECK (close[0] > 0.7f);
    CHECK (close[400] > 0.7f);
    CHECK (close[200] < 1e-6f);
    CHECK (close[600] < 1e-6f);
}

namespace
{
// A buffer of `seconds`, `recorded` seconds of the chord in it, frozen; then what a window gives, `listen` seconds of it.
struct Played
{
    Tone left220 { 220.0 }, left440 { 440.0 }, right330 { 330.0 };
    float biggestJump = 0.0f;
    bool sensible = true;
};
Played playWindow (rumination::Window::Settings settings, double listen, double seconds = 4.0, double recorded = 2.0)
{
    auto buffer = std::make_unique<rumination::Buffer>();
    buffer->prepare (rate, seconds, 2);
    rumination::Window window;
    window.prepare (rate);
    int i = 0;
    for (; i < static_cast<int> (recorded * rate); ++i)
    {
        buffer->set (false);
        buffer->record (chord (i));
    }
    Played heard;
    auto last = 0.0f;
    for (int k = 0; k < static_cast<int> (listen * rate); ++k, ++i)
    {
        buffer->set (true);
        window.set (settings, *buffer);
        buffer->record ({});   // silence in: only the window can be heard
        const auto out = window.tick (*buffer);
        heard.sensible = heard.sensible && std::isfinite (out.left) && std::abs (out.left) < 1.0f;
        if (k > second / 5)
        {
            heard.biggestJump = std::max (heard.biggestJump, std::abs (out.left - last));
            heard.left220.add (out.left, i);
            heard.left440.add (out.left, i);
            heard.right330.add (out.right, i);
        }
        last = out.left;
    }
    return heard;
}
}

TEST_CASE ("Library: a window plays the frozen buffer as recorded, each side its own, without clicks going round", "[library]")
{
    const auto heard = playWindow ({ .position = 0.0, .size = 1.0, .semitones = 0.0, .speed = 1.0, .grain = 0.1 }, 3.0);
    CHECK (heard.sensible);
    CHECK (heard.left220.amount() > 0.3);
    CHECK (heard.left440.amount() < 0.05);
    CHECK (heard.right330.amount() > 0.3);
    CHECK (heard.biggestJump < 0.05f);
}

TEST_CASE ("Library: a window is a loop of exactly its length: nothing past its end is heard, and the join doesn't click", "[library]")
{
    // Half-second notes, 220, 330, 440 and 550 Hz over and over; the window is the first two, cut mid-cycle.
    const auto note = [] (int i) {
        const auto hz = std::array { 220.0, 330.0, 440.0, 550.0 }[static_cast<std::size_t> (i / (second / 2)) % 4];
        const auto v = static_cast<float> (0.5 * std::sin (6.283185307179586 * hz * static_cast<double> (i) / rate));
        return rumination::Frame { v, v };
    };
    auto buffer = std::make_unique<rumination::Buffer>();
    buffer->prepare (rate, 4.0, 2);
    rumination::Window window;
    window.prepare (rate);
    for (int i = 0; i < 4 * second; ++i)
    {
        buffer->set (false);
        buffer->record (note (i));
    }
    buffer->set (true);
    const auto least = rumination::Window::shortest * rate;   // Size 0; the window is one second, the first two notes
    const rumination::Window::Settings settings { .position = 0.0, .size = (rate - least) / (4.0 * rate - least), .speed = 1.0, .grain = 0.1 };
    window.set (settings, *buffer);
    Tone tone440 { 440.0 }, tone220 { 220.0 };
    auto biggestJump = 0.0f, last = 0.0f;
    for (int i = 0; i < 4 * second; ++i)
    {
        buffer->record ({});
        const auto out = window.tick (*buffer);
        if (i > second)
        {
            biggestJump = std::max (biggestJump, std::abs (out.left - last));
            tone440.add (out.left, i);
            tone220.add (out.left, i);
        }
        last = out.left;
    }
    CHECK (std::abs (window.shownLength (*buffer) * 4.0 - 1.0) < 0.002);
    CHECK (tone220.amount() > 0.2);
    CHECK (tone440.amount() < 0.02);   // the third note, just past the end, is never heard
    CHECK (biggestJump < 0.08f);
}

TEST_CASE ("Library: a window's transport: stopped it fades out and holds still, played it starts again from its start", "[library]")
{
    auto buffer = std::make_unique<rumination::Buffer>();
    buffer->prepare (rate, 4.0, 2);
    rumination::Window window;
    window.prepare (rate);
    for (int i = 0; i < 4 * second; ++i)
    {
        buffer->set (false);
        buffer->record (chord (i));
    }
    buffer->set (true);
    rumination::Window::Settings settings { .position = 0.25, .size = 0.5 };
    const auto run = [&] (double seconds) {
        auto loudest = 0.0f, last = 0.0f, jump = 0.0f;
        for (int i = 0; i < static_cast<int> (seconds * rate); ++i)
        {
            window.set (settings, *buffer);
            buffer->record ({});
            const auto out = window.tick (*buffer);
            if (i > second * 3 / 10)   // the fade is 15 ms a step: gone by 0.3 s
                loudest = std::max (loudest, std::abs (out.left));
            jump = std::max (jump, std::abs (out.left - last));
            last = out.left;
        }
        return std::pair { loudest, jump };
    };
    run (1.3);
    settings.playing = false;
    const auto [stopped, stopJump] = run (0.5);
    CHECK (stopped < 1e-6f);
    CHECK (stopJump < 0.05f);
    const auto heldAt = window.shownHead (*buffer);
    run (0.5);
    CHECK (std::abs (window.shownHead (*buffer) - heldAt) < 1e-12);   // stopped, it doesn't move on
    settings.playing = true;
    window.set (settings, *buffer);
    buffer->record ({});
    window.tick (*buffer);
    CHECK (std::abs (window.shownHead (*buffer) - window.shownBegin (*buffer)) < 2.0 / (4.0 * rate));   // from its start
    const auto [playing, playJump] = run (0.5);
    CHECK (playing > 0.2f);
    CHECK (playJump < 0.05f);
}

TEST_CASE ("Library: a frozen buffer saved with a project comes back frozen, at another rate, playing as it was", "[library]")
{
    auto buffer = std::make_unique<rumination::Buffer>();
    buffer->prepare (rate, 4.0, 2);
    rumination::Buffer::Saved saved;
    for (int i = 0; i < 2 * second; ++i)
    {
        buffer->set (false);
        buffer->record (chord (i));
    }
    buffer->set (true);
    REQUIRE (buffer->saved (saved));   // at once: what isn't copied aside yet is read where it was recorded
    for (int i = 0; i < second; ++i)
        buffer->record ({});
    rumination::Buffer::Saved later;
    REQUIRE (buffer->saved (later));
    CHECK (later.samples == saved.samples);   // and the same once it is
    CHECK (saved.channels == 2);
    CHECK (saved.samples.size() == static_cast<std::size_t> (2 * second * 2));

    // Opened again at 44.1 kHz: frozen, two seconds of it, and the window plays the chord at its pitch.
    const auto other = 44100.0;
    auto again = std::make_unique<rumination::Buffer>();
    again->prepare (other, 4.0, 2);
    again->restore (saved);
    CHECK (again->isOn());
    CHECK (std::abs (again->recordedSeconds() - 2.0) < 0.001);
    rumination::Window window;
    window.prepare (other);
    Tone left220 { 220.0 * rate / other }, right330 { 330.0 * rate / other }, left440 { 440.0 * rate / other };
    for (int i = 0; i < 2 * static_cast<int> (other); ++i)
    {
        window.set ({ .position = 0.0, .size = 1.0 }, *again);
        again->record ({});
        const auto out = window.tick (*again);
        if (i > static_cast<int> (other) / 5)
        {
            left220.add (out.left, i);
            right330.add (out.right, i);
            left440.add (out.left, i);
        }
    }
    CHECK (left220.amount() > 0.3);
    CHECK (right330.amount() > 0.3);
    CHECK (left440.amount() < 0.05);

    // Not frozen, there is nothing to save.
    again->set (false);
    CHECK_FALSE (again->saved (saved));
}

TEST_CASE ("Library: the Clean engine stretches a held chord without beating, at any speed, forwards and backwards", "[library]")
{
    // Purity: how much of what comes out is the 220 Hz note, 1 being all of it. Grains sprayed at random give about
    // 0.4; lined up they should give the note itself.
    for (const auto speed : { 0.5, 0.25, 0.0, 1.5, 2.0, -0.5 })
    {
        auto buffer = std::make_unique<rumination::Buffer>();
        buffer->prepare (rate, 4.0, 2);
        for (int i = 0; i < 4 * second; ++i)
        {
            buffer->set (false);
            buffer->record (chord (i));
        }
        buffer->set (true);
        rumination::Window window;
        window.prepare (rate);
        Tone note { 220.0 };
        auto energy = 0.0;
        for (int i = 0; i < 3 * second; ++i)
        {
            window.set ({ .position = 0.0, .size = 1.0, .speed = speed }, *buffer);
            buffer->record ({});
            const auto out = window.tick (*buffer);
            if (i > second / 5)
            {
                note.add (out.left, i);
                energy += static_cast<double> (out.left) * out.left;
            }
        }
        const auto rms = std::sqrt (energy / (2.8 * second)), amplitude = note.amount() * 0.5;
        INFO ("speed " << speed);
        CHECK (amplitude * amplitude / 2.0 / (rms * rms) > 0.95);
    }
}

TEST_CASE ("Library: the Clean engine plays each hit once and on time, slower or faster", "[library]")
{
    // A drum every half second; at Speed s each should come every 0.5 / s seconds, within 2 ms, and only once.
    const auto drum = [] (int i) {
        const auto t = static_cast<double> (i % (second / 2)) / rate;
        const auto v = static_cast<float> (0.8 * std::min (1.0, t / 0.0005) * std::exp (-t * 12.0) * std::sin (6.283185307179586 * 70.0 * t));
        return rumination::Frame { v, v };
    };
    for (const auto speed : { 0.5, 0.25, 0.75, 1.5 })
    {
        auto buffer = std::make_unique<rumination::Buffer>();
        buffer->prepare (rate, 5.0, 2);
        for (int i = 0; i < 4 * second; ++i)
        {
            buffer->set (false);
            buffer->record (drum (i));
        }
        buffer->set (true);
        rumination::Window window;
        window.prepare (rate);
        std::vector<float> out;
        for (int i = 0; i < 6 * second; ++i)
        {
            window.set ({ .position = 0.0, .size = 1.0, .speed = speed }, *buffer);
            buffer->record ({});
            out.push_back (window.tick (*buffer).left);
        }
        // A hit: sound after 20 ms of quiet, reaching 0.3 within 5 ms.
        std::vector<double> hits;
        auto quiet = 0;
        for (std::size_t i = 0; i < out.size(); ++i)
        {
            if (std::abs (out[i]) < 0.05f)
            {
                ++quiet;
                continue;
            }
            if (quiet > second / 50 && *std::max_element (out.begin() + static_cast<std::ptrdiff_t> (i), out.begin() + static_cast<std::ptrdiff_t> (std::min (out.size(), i + 240)), [] (float a, float b) { return std::abs (a) < std::abs (b); }) > 0.3f)
                hits.push_back (static_cast<double> (i) / rate);
            quiet = 0;
        }
        INFO ("speed " << speed);
        REQUIRE (hits.size() == static_cast<std::size_t> (std::floor (6.0 * speed / 0.5 - 1e-9)));
        for (std::size_t k = 0; k < hits.size(); ++k)
            CHECK (std::abs (hits[k] - static_cast<double> (k + 1) * 0.5 / speed) < 0.002);
    }
}

TEST_CASE ("Library: a window's speed is apart from its pitch: slower, held and backwards keep the pitch", "[library]")
{
    for (const auto speed : { 0.5, 0.0, -1.0, 2.0 })
    {
        const auto heard = playWindow ({ .position = 0.0, .size = 1.0, .semitones = 0.0, .speed = speed, .grain = 0.1 }, 2.0);
        INFO ("speed " << speed);
        CHECK (heard.sensible);
        CHECK (heard.left220.amount() > 0.2);
        CHECK (heard.left440.amount() < 0.05);
    }
    const auto up = playWindow ({ .position = 0.0, .size = 1.0, .semitones = 12.0, .speed = 0.5, .grain = 0.1 }, 2.0);
    CHECK (up.left440.amount() > 0.2);   // an octave up at half speed
    CHECK (up.left220.amount() < 0.05);
}

namespace
{
// How much of a window's left side is the 220 Hz note, 1 being all of it, over `seconds` after the first fifth; and how
// loud it is (RMS), and its right side's.
struct Pure
{
    double purity = 0.0, loudness = 0.0, right = 0.0;
};
Pure purityOf (rumination::Window::Settings settings, double seconds = 3.0, double hz = 220.0)
{
    auto buffer = std::make_unique<rumination::Buffer>();
    buffer->prepare (rate, 4.0, 2);
    for (int i = 0; i < 4 * second; ++i)
    {
        buffer->set (false);
        buffer->record (chord (i));
    }
    buffer->set (true);
    rumination::Window window;
    window.prepare (rate);
    Tone note { hz };
    auto energy = 0.0, rightEnergy = 0.0;
    const auto counted = static_cast<int> ((seconds - 0.2) * rate);
    for (int i = 0; i < static_cast<int> (seconds * rate); ++i)
    {
        window.set (settings, *buffer);
        buffer->record ({});
        const auto out = window.tick (*buffer);
        if (i >= static_cast<int> (seconds * rate) - counted)
        {
            note.add (out.left, i);
            energy += static_cast<double> (out.left) * out.left;
            rightEnergy += static_cast<double> (out.right) * out.right;
        }
    }
    const auto rms = std::sqrt (energy / counted), amplitude = note.amount() * 0.5;
    return { amplitude * amplitude / 2.0 / std::max (1e-12, rms * rms), rms, std::sqrt (rightEnergy / counted) };
}
}

TEST_CASE ("Library: Grains on, at Cloud, Shimmer and Width 0, a window is as clean as with Grains off, at any grain size", "[library]")
{
    for (const auto grain : { 0.01, 0.03, 0.1, 0.5 })
        for (const auto speed : { 1.0, 0.5, -0.5, 0.0, 2.0 })
        {
            const auto heard = purityOf ({ .speed = speed, .grain = grain, .grains = true });
            INFO ("grain " << grain << " speed " << speed);
            CHECK (heard.purity > 0.95);
            CHECK (std::abs (heard.loudness - 0.354) < 0.06);   // the note's own level, 0.5 peak
        }
}

TEST_CASE ("Library: pitched up, a window doesn't alias", "[library]")
{
    // A 10 kHz note two octaves up is 40 kHz, above what can be played: read through the filter, little of its
    // fold-back at 8 kHz is heard.
    auto buffer = std::make_unique<rumination::Buffer>();
    buffer->prepare (rate, 4.0, 2);
    for (int i = 0; i < 4 * second; ++i)
    {
        buffer->set (false);
        const auto v = static_cast<float> (0.5 * std::sin (6.283185307179586 * 10000.0 * i / rate) + 0.5 * std::sin (6.283185307179586 * 220.0 * i / rate));
        buffer->record ({ v, v });
    }
    buffer->set (true);
    rumination::Window window;
    window.prepare (rate);
    Tone folded { 8000.0 }, wanted { 880.0 };
    for (int i = 0; i < 2 * second; ++i)
    {
        window.set ({ .semitones = 24.0, .speed = 0.5 }, *buffer);
        buffer->record ({});
        const auto out = window.tick (*buffer);
        if (i > second / 5)
        {
            folded.add (out.left, i);
            wanted.add (out.left, i);
        }
    }
    CHECK (wanted.amount() > 0.2);
    CHECK (folded.amount() < 0.03 * wanted.amount());   // 30 dB down
}

TEST_CASE ("Library: Cloud, Shimmer and Width keep a window about as loud, and Width moves it across", "[library]")
{
    const auto clean = purityOf ({ .grains = true });
    for (const auto cloud : { 0.2, 0.5, 1.0 })
    {
        const auto heard = purityOf ({ .grains = true, .cloud = cloud });
        INFO ("cloud " << cloud);
        CHECK (heard.loudness > 0.6 * clean.loudness);
        CHECK (heard.loudness < 1.5 * clean.loudness);
    }
    const auto shimmer = purityOf ({ .grains = true, .shimmer = 1.0 });
    CHECK (shimmer.loudness > 0.6 * clean.loudness);
    CHECK (shimmer.purity < 0.9);   // it is heard
    const auto wide = purityOf ({ .grains = true, .width = 1.0 });
    CHECK (wide.loudness > 0.6 * clean.loudness);
    CHECK (wide.loudness < 1.5 * clean.loudness);
    CHECK (std::abs (wide.loudness / wide.right - clean.loudness / clean.right) > 0.0);   // left and right no longer move as one
    const auto ignored = purityOf ({ .grains = false, .cloud = 1.0, .shimmer = 1.0, .width = 1.0 });
    CHECK (ignored.purity > 0.95);   // Grains off: none of them
}

TEST_CASE ("Library: an off slice is never heard, its neighbours are, and the cuts don't click", "[library]")
{
    // Quarter-second notes, 220, 330, 440 and 550 Hz; the window is one second of them, in four slices, the second off.
    const auto note = [] (int i) {
        const auto hz = std::array { 220.0, 330.0, 440.0, 550.0 }[static_cast<std::size_t> (i / (second / 4)) % 4];
        const auto v = static_cast<float> (0.5 * std::sin (6.283185307179586 * hz * static_cast<double> (i) / rate));
        return rumination::Frame { v, v };
    };
    for (const auto speed : { 1.0, 0.5, -1.0 })
        for (const auto grains : { false, true })
        {
            auto buffer = std::make_unique<rumination::Buffer>();
            buffer->prepare (rate, 4.0, 2);
            for (int i = 0; i < second; ++i)
            {
                buffer->set (false);
                buffer->record (note (i));
            }
            buffer->set (true);
            rumination::Window window;
            window.prepare (rate);
            Tone t220 { 220.0 }, t330 { 330.0 }, t440 { 440.0 }, t550 { 550.0 };
            auto jump = 0.0f, last = 0.0f;
            for (int i = 0; i < 4 * second; ++i)
            {
                window.set ({ .speed = speed, .grains = grains, .slices = 4, .off = 0b0010 }, *buffer);
                buffer->record ({});
                const auto out = window.tick (*buffer);
                if (i > second / 2)
                {
                    for (auto* t : { &t220, &t330, &t440, &t550 })
                        t->add (out.left, i);
                    jump = std::max (jump, std::abs (out.left - last));
                }
                last = out.left;
            }
            INFO ("speed " << speed << " grains " << grains);
            CHECK (t330.amount() < 0.02);
            CHECK (t220.amount() > 0.05);
            CHECK (t440.amount() > 0.05);
            CHECK (t550.amount() > 0.05);
            CHECK (jump < 0.08f);
        }
}

TEST_CASE ("Library: RTZ sends a window back to its start, forwards or backwards, without a click", "[library]")
{
    for (const auto speed : { 1.0, 0.5, -1.0 })
    {
        auto buffer = std::make_unique<rumination::Buffer>();
        buffer->prepare (rate, 4.0, 2);
        for (int i = 0; i < 4 * second; ++i)
        {
            buffer->set (false);
            buffer->record (chord (i));
        }
        buffer->set (true);
        rumination::Window window;
        window.prepare (rate);
        rumination::Window::Settings settings { .size = 1.0, .speed = speed };
        auto jump = 0.0f, last = 0.0f;
        for (int i = 0; i < 2 * second; ++i)
        {
            if (i == second)
                settings.restarts = 1;
            window.set (settings, *buffer);
            buffer->record ({});
            const auto out = window.tick (*buffer);
            if (i > second / 5)
                jump = std::max (jump, std::abs (out.left - last));
            last = out.left;
            if (i == second)
            {
                const auto from = speed < 0.0 ? window.shownBegin (*buffer) + window.shownLength (*buffer) : window.shownBegin (*buffer);
                INFO ("speed " << speed);
                CHECK (std::abs (window.shownHead (*buffer) - from) < 4.0 / (4.0 * rate));   // a sample or two on
            }
        }
        INFO ("speed " << speed);
        CHECK (jump < 0.08f);
    }
}

namespace
{
// Eight notes of an eighth of a second, a second in all, frozen; a window of all of it, in four slices of two notes.
// Then what comes out, `seconds` of it, with the settings of slice 0 to 3 given.
std::vector<float> slicedNotes (const std::array<rumination::Window::Slice, 4>& slices, double seconds, double speed = 1.0,
                                std::vector<float>* sent = nullptr)
{
    auto buffer = std::make_unique<rumination::Buffer>();
    buffer->prepare (rate, 4.0, 2);
    for (int i = 0; i < second; ++i)
    {
        const auto hz = std::array { 220.0, 247.0, 277.0, 294.0, 330.0, 370.0, 415.0, 440.0 }[static_cast<std::size_t> (i / (second / 8))];
        const auto v = static_cast<float> (0.5 * std::sin (6.283185307179586 * hz * static_cast<double> (i) / rate));
        buffer->set (false);
        buffer->record ({ v, v });
    }
    buffer->set (true);
    rumination::Window window;
    window.prepare (rate);
    for (int k = 0; k < 4; ++k)
        window.slice (k, slices[static_cast<std::size_t> (k)]);
    std::vector<float> out;
    for (int i = 0; i < static_cast<int> (seconds * rate); ++i)
    {
        window.set ({ .speed = speed, .slices = 4 }, *buffer);
        buffer->record ({});
        out.push_back (window.tick (*buffer).left);
        if (sent != nullptr)
            sent->push_back (window.sent().left);
    }
    return out;
}

// How much of a note is in sound[from, to) seconds, as Tone measures it.
double noteIn (const std::vector<float>& sound, double hz, double from, double to)
{
    Tone tone { hz };
    const auto first = static_cast<int> (std::lround (from * rate)), count = static_cast<int> (std::lround ((to - from) * rate));
    for (auto i = first; i < first + count; ++i)
        tone.add (sound[static_cast<std::size_t> (i)], i);
    return tone.amount();
}
}

TEST_CASE ("Library: a slice's own Pitch, Level, Reverse and Retrig, and nothing else changes", "[library]")
{
    std::array<rumination::Window::Slice, 4> slices {};
    slices[0].retrig = 2;          // 220 then 220: 247 never heard
    slices[1].reverse = true;      // 294 then 277
    slices[2].semitones = 12.0;    // 330 and 370 an octave up
    slices[3].level = 0.5;         // 415 and 440 at half
    const auto out = slicedNotes (slices, 3.0);
    for (const auto pass : { 1.0, 2.0 })
    {
        INFO ("pass at " << pass);
        CHECK (noteIn (out, 220.0, pass + 0.135, pass + 0.235) > 0.6);   // the first note again where the second was
        CHECK (noteIn (out, 247.0, pass + 0.135, pass + 0.235) < 0.15);   // 220 alone measures about 0.1 here
        CHECK (noteIn (out, 294.0, pass + 0.26, pass + 0.36) > 0.6);     // reversed: the second note first
        CHECK (noteIn (out, 277.0, pass + 0.385, pass + 0.485) > 0.6);
        CHECK (noteIn (out, 660.0, pass + 0.51, pass + 0.61) > 0.6);     // an octave up
        CHECK (noteIn (out, 330.0, pass + 0.51, pass + 0.61) < 0.1);
        const auto half = noteIn (out, 415.0, pass + 0.76, pass + 0.86);
        CHECK (half > 0.4);
        CHECK (half < 0.6);
    }
}

TEST_CASE ("Library: Nudge moves where a slot starts: late, the one before plays on; early, it cuts in", "[library]")
{
    std::array<rumination::Window::Slice, 4> late {}, early {};
    late[1].nudge = 0.5;      // slot 1 (277, 294) starts at 0.375: 277 heard where 294 was
    early[2].nudge = -0.5;    // slot 2 (330, 370) starts at 0.375: 330 heard where 294 was
    const auto outLate = slicedNotes (late, 3.0), outEarly = slicedNotes (early, 3.0);
    for (const auto pass : { 1.0, 2.0 })
    {
        INFO ("pass at " << pass);
        CHECK (noteIn (outLate, 277.0, pass + 0.385, pass + 0.485) > 0.6);
        CHECK (noteIn (outLate, 277.0, pass + 0.26, pass + 0.36) > 0.6);   // slot 0 playing on, into what follows
        CHECK (noteIn (outEarly, 330.0, pass + 0.385, pass + 0.485) > 0.6);
        CHECK (noteIn (outEarly, 294.0, pass + 0.385, pass + 0.485) < 0.15);
        CHECK (noteIn (outEarly, 370.0, pass + 0.51, pass + 0.61) > 0.6);     // its second note an eighth on
    }
}

TEST_CASE ("Library: following, a window plays where it is told, catches up when it is a little out, and cuts when it is far", "[library][clock]")
{
    auto buffer = std::make_unique<rumination::Buffer>();
    buffer->prepare (rate, 4.0, 2);
    for (int i = 0; i < second; ++i)
    {
        buffer->set (false);
        buffer->record (chord (i));
    }
    buffer->set (true);
    rumination::Window window;
    window.prepare (rate);
    rumination::Window::Settings s;
    s.follow = true;
    s.start = 3.0 * rate + 1000.0;
    s.length = 40000.0;
    // Told every 32 samples, `out` samples from where it is going: where it is after half a second, from where it should be.
    const auto offAfter = [&] (double out) {
        const auto from = window.shownHead (*buffer) * 4.0 * rate - s.start + out;
        for (int i = 0; i < second / 2; ++i)
        {
            if (i % 32 == 0)
            {
                s.place = std::fmod (from + i + s.length, s.length);
                window.set (s, *buffer);
            }
            buffer->record ({});
            window.tick (*buffer);
        }
        const auto head = window.shownHead (*buffer) * 4.0 * rate - s.start;
        return std::abs (std::remainder (head - (from + second / 2.0), s.length));
    };
    window.set (s, *buffer);
    buffer->record ({});
    window.tick (*buffer);
    CHECK (std::abs (window.shownBegin (*buffer) * 4.0 * rate - s.start) < 0.01);
    CHECK (std::abs (window.shownLength (*buffer) * 4.0 * rate - s.length) < 0.01);
    CHECK (offAfter (0.0) < 1.0);
    CHECK (offAfter (300.0) < 2.0);      // 6 ms out: it catches up
    CHECK (offAfter (12000.0) < 1.0);    // a quarter of a second: it goes there
}

TEST_CASE ("Library: Vary moves a slice by a new roll each time round, within its amount, and leaves the others alone", "[library]")
{
    std::array<rumination::Window::Slice, 4> slices {};
    slices[1].reverseVary = 0.5;   // 277 then 294, or the other way
    slices[3].levelVary = 0.5;     // 415 and 440 at 50 to 100%
    const auto out = slicedNotes (slices, 21.0);
    const auto plain = slicedNotes ({}, 21.0);
    int backwards = 0;
    double least = 1.0, most = 0.0;
    for (int pass = 1; pass <= 20; ++pass)
    {
        const auto at = static_cast<double> (pass);
        INFO ("pass " << pass);
        CHECK (std::abs (noteIn (out, 220.0, at + 0.02, at + 0.12) - noteIn (plain, 220.0, at + 0.02, at + 0.12)) < 0.02);
        CHECK (std::abs (noteIn (out, 330.0, at + 0.52, at + 0.62) - noteIn (plain, 330.0, at + 0.52, at + 0.62)) < 0.02);
        const auto forwards = noteIn (out, 277.0, at + 0.26, at + 0.36), reversed = noteIn (out, 294.0, at + 0.26, at + 0.36);
        CHECK (std::max (forwards, reversed) > 0.6);
        backwards += reversed > forwards ? 1 : 0;
        const auto level = noteIn (out, 440.0, at + 0.885, at + 0.985);
        least = std::min (least, level);
        most = std::max (most, level);
    }
    CHECK (backwards >= 4);
    CHECK (backwards <= 16);
    CHECK (least > 0.45);
    CHECK (most < 1.02);
    CHECK (most - least > 0.1);   // it moves
}

TEST_CASE ("Library: Pitch Vary is whole semitones from 1 up, and a detune below", "[library]")
{
    for (const auto vary : { 0.3, 2.0 })
    {
        std::array<rumination::Window::Slice, 4> slices {};
        slices[2].pitchVary = vary;   // 330 and 370
        const auto out = slicedNotes (slices, 21.0);
        INFO ("vary " << vary);
        int moved = 0;
        for (int pass = 1; pass <= 20; ++pass)
        {
            const auto at = static_cast<double> (pass) + 0.51;
            auto best = 0.0, bestCents = 0.0;
            for (double cents = -250.0; cents <= 250.0; cents += 5.0)
            {
                const auto hz = 330.0 * std::exp2 (cents / 1200.0), heard = noteIn (out, hz, at, at + 0.1);
                if (heard > best)
                {
                    best = heard;
                    bestCents = cents;
                }
            }
            CHECK (std::abs (bestCents) <= vary * 100.0 + 5.0);
            if (vary >= 1.0)
                CHECK (std::min (std::fmod (std::abs (bestCents), 100.0), 100.0 - std::fmod (std::abs (bestCents), 100.0)) <= 20.0);   // a whole semitone, as near as 0.1 s measures
            moved += std::abs (bestCents) > 2.0 ? 1 : 0;
        }
        CHECK (moved >= 5);
    }
}

TEST_CASE ("Library: Grains on at 0.0427 s, with nothing else, is Grains off sample for sample", "[library]")
{
    auto buffer = std::make_unique<rumination::Buffer>();
    buffer->prepare (rate, 4.0, 2);
    for (int i = 0; i < second; ++i)
    {
        const auto at = static_cast<double> (i) / rate;
        const auto v = static_cast<float> (0.3 * std::sin (6.283185307179586 * 220.0 * at) + (std::fmod (at, 0.25) < 0.004 ? 0.4 : 0.0));
        buffer->set (false);
        buffer->record ({ v, v });
    }
    buffer->set (true);
    rumination::Window off, on;
    off.prepare (rate);
    on.prepare (rate);
    auto most = 0.0f;
    for (int i = 0; i < 2 * second; ++i)
    {
        off.set ({ .semitones = 7.0, .speed = 0.5 }, *buffer);
        on.set ({ .semitones = 7.0, .speed = 0.5, .grain = 0.0427, .grains = true }, *buffer);
        buffer->record ({});
        most = std::max (most, std::abs (off.tick (*buffer).left - on.tick (*buffer).left));
    }
    CHECK (most == 0.0f);
}

TEST_CASE ("Library: a slice's Send sends only it, as loud as it is heard, and nothing else changes", "[library]")
{
    std::array<rumination::Window::Slice, 4> slices {};
    slices[1].send = 1.0;   // 277 and 294
    slices[3].send = 0.5;   // 415 and 440
    std::vector<float> sent;
    const auto out = slicedNotes (slices, 3.0, 1.0, &sent);
    const auto plain = slicedNotes ({}, 3.0);
    auto most = 0.0f;
    for (std::size_t i = 0; i < out.size(); ++i)
        most = std::max (most, std::abs (out[i] - plain[i]));
    CHECK (most < 1e-6f);   // what is heard is as it was
    for (const auto pass : { 1.0, 2.0 })
    {
        INFO ("pass at " << pass);
        CHECK (noteIn (sent, 277.0, pass + 0.26, pass + 0.36) > 0.6);
        CHECK (noteIn (sent, 220.0, pass + 0.01, pass + 0.11) < 0.02);
        CHECK (noteIn (sent, 330.0, pass + 0.51, pass + 0.61) < 0.02);
        const auto half = noteIn (sent, 440.0, pass + 0.885, pass + 0.985);
        CHECK (half > 0.45);   // a whole note measures 1
        CHECK (half < 0.55);
    }
}

TEST_CASE ("Library: a slice's Chance is rolled each time round: never at 0, always at 1, sometimes at a half", "[library]")
{
    std::array<rumination::Window::Slice, 4> slices {};
    slices[1].chance = 0.0;
    slices[2].chance = 0.5;
    const auto out = slicedNotes (slices, 41.0);
    auto heard = 0;
    for (int pass = 1; pass < 41; ++pass)
    {
        CHECK (noteIn (out, 277.0, pass + 0.26, pass + 0.36) < 0.05);
        CHECK (noteIn (out, 220.0, pass + 0.01, pass + 0.11) > 0.6);
        heard += noteIn (out, 330.0, pass + 0.51, pass + 0.61) > 0.5 ? 1 : 0;
    }
    CHECK (heard > 8);
    CHECK (heard < 32);
}

TEST_CASE ("Library: a buffer holds 10 minutes of stereo, its window is Position then a part of the rest, and clear forgets", "[library]")
{
    auto buffer = std::make_unique<rumination::Buffer>();
    buffer->prepare (rate, 600.0, 2);
    CHECK (buffer->length() == static_cast<std::size_t> (600.0 * rate));
    for (int i = 0; i < 10 * second; ++i)
    {
        buffer->set (false);
        buffer->record (chord (i));
    }
    CHECK (std::abs (buffer->recordedSeconds() - 10.0) < 0.001);
    buffer->set (true);
    rumination::Window window;
    window.prepare (rate);
    window.set ({ .position = 0.5, .size = 0.5 }, *buffer);
    for (int i = 0; i < second; ++i)
    {
        buffer->record ({});
        window.tick (*buffer);
    }
    // Ten seconds were frozen, at the end of the ten minutes: Position halfway is 595 s, and half of the 5 s left.
    CHECK (std::abs (window.shownBegin (*buffer) * 600.0 - 595.0) < 0.01);
    CHECK (std::abs (window.shownLength (*buffer) * 600.0 - 2.52) < 0.01);

    buffer->clear();
    buffer->set (true);   // Freeze still held: it stays cleared until it is let go
    CHECK_FALSE (buffer->isOn());
    CHECK (buffer->recordedSeconds() == 0.0);
    std::array<float, 800> peaks {};
    buffer->peaks (peaks, 0.0, 1.0);
    CHECK (*std::max_element (peaks.begin(), peaks.end()) < 1e-9f);
    buffer->set (false);
    buffer->set (true);
    CHECK (buffer->isOn());
}

TEST_CASE ("Library: freeze with nothing recorded is safe, and preparing again the same way keeps the loop", "[library]")
{
    rumination::Freeze freeze;
    freeze.prepare (rate);
    Heard empty;
    for (int i = 0; i < second; ++i)
    {
        freeze.set ({ .on = true, .position = 1.0, .length = 0.04 }, { .position = 0.5, .octaves = -2.0, .semitones = 30.0 });
        empty.add (freeze.tick ({}));
    }
    CHECK (empty.sensible);
    CHECK (empty.peak < 1e-9f);

    freeze.prepare (rate);
    for (int i = 0; i < second; ++i)
    {
        freeze.set ({ .on = false, .position = 0.5, .length = 1.0 });
        freeze.tick (chord (i));
    }
    for (int i = 0; i < second / 10; ++i)
    {
        freeze.set ({ .on = true, .position = 0.5, .length = 1.0 });
        freeze.tick ({});
    }
    freeze.prepare (rate);   // the host changed its buffer size
    Heard kept;
    for (int i = 0; i < second / 2; ++i)
    {
        freeze.set ({ .on = true, .position = 0.5, .length = 1.0 });
        kept.add (freeze.tick ({}));
    }
    CHECK (kept.peak > 0.3f);
    CHECK (freeze.isOn());
    CHECK (std::abs (freeze.where().length - 1.0) < 1e-9);

    freeze.prepare (rate, 8.0);
    CHECK_FALSE (freeze.isOn());
    CHECK (std::abs (freeze.bufferSeconds() - 8.0) < 1e-9);
}

TEST_CASE ("Library: modulation pushed past an end turns back", "[library]")
{
    CHECK (std::abs (rumination::turnBack (1.2, 0.0, 1.0) - 0.8) < 1e-9);
    CHECK (std::abs (rumination::turnBack (-0.25, 0.0, 1.0) - 0.25) < 1e-9);
    CHECK (std::abs (rumination::turnBackTime (8.0, 0.04, 4.0) - 2.0) < 1e-9);
    CHECK (rumination::isSane (1.0));
    CHECK_FALSE (rumination::isSane (std::bit_cast<double> (std::uint64_t { 0x7ff0000000000000 })));   // infinity, made from its bits: fast maths has none
}

TEST_CASE ("Library: the sloths wander, stay in bounds, and two seeds go their own ways", "[library]")
{
    rumination::Sloths one, two;
    one.start (1);
    two.start (2);
    std::array<double, 3> lowest { 1.0, 1.0, 1.0 }, highest { -1.0, -1.0, -1.0 };
    auto apart = 0.0;
    for (int i = 0; i < 6000; ++i)
    {
        one.advance (0.01, 1.5);
        two.advance (0.01, 1.5);
        for (std::size_t k = 0; k < 3; ++k)
        {
            const auto x = one.signals().x[k];
            lowest[k] = std::min (lowest[k], x);
            highest[k] = std::max (highest[k], x);
            CHECK (std::abs (one.signals().y[k]) <= 1.0);
            CHECK (std::abs (one.signals().z[k]) <= 1.0);
            apart = std::max (apart, std::abs (x - two.signals().x[k]));
        }
    }
    for (std::size_t k = 0; k < 3; ++k)
        CHECK (highest[k] - lowest[k] > 0.5);
    CHECK (apart > 0.5);

    const auto before = one.signals().x[0];
    one.kick();
    CHECK (std::abs (one.signals().x[0] + before) < 1e-12);
}

TEST_CASE ("Library: the break-up leaves a delay alone up to its line, and breaks it past it", "[library]")
{
    const auto played = [] (double ms) {
        rumination::Breakup breakup;
        breakup.prepare (rate, 7);
        breakup.set (ms);
        breakup.jump();
        auto changed = 0.0f;
        for (int i = 0; i < second / 2; ++i)
        {
            const auto in = chord (i).left;
            changed = std::max (changed, std::abs (static_cast<float> (breakup.tick (in)) - in));
        }
        return changed;
    };
    CHECK (played (rumination::Breakup::lineMs * 0.9) < 0.001f);
    CHECK (played (rumination::Breakup::lineMs * 2.0) > 0.05f);
}

namespace
{
inline constexpr params::FloatParameter timeKnob { "time", "Time", 20.0f, 1500.0f, 375.0f, 0.3f, "ms", 1 };
inline constexpr params::FloatParameter levelKnob { "level", "Level", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr params::FloatParameter timeMod { "time_mod", "Time Mod", -100.0f, 100.0f, 0.0f, 1.0f, "%", 1 };
inline constexpr params::FloatParameter levelMod { "level_mod", "Level Mod", -100.0f, 100.0f, 0.0f, 1.0f, "%", 1 };
}

TEST_CASE ("Library: the Rossler loops smoothly through its whole range, at about the turns a second it is given", "[library]")
{
    rumination::Rossler rossler;
    auto lowestX = 1.0, highestX = -1.0, lowestY = 1.0, highestY = -1.0, biggestStep = 0.0;
    auto lastX = rossler.outX(), lastY = rossler.outY();
    auto crossings = 0;
    for (int i = 0; i < 20000; ++i)   // 20 s in 1 ms steps, at 0.5 turns a second
    {
        rossler.advance (0.001, 0.5);
        const auto x = rossler.outX(), y = rossler.outY();
        lowestX = std::min (lowestX, x);
        highestX = std::max (highestX, x);
        lowestY = std::min (lowestY, y);
        highestY = std::max (highestY, y);
        biggestStep = std::max ({ biggestStep, std::abs (x - lastX), std::abs (y - lastY) });
        crossings += lastX < 0.0 && x >= 0.0 ? 1 : 0;
        lastX = x;
        lastY = y;
    }
    CHECK (lowestX >= -1.0);
    CHECK (highestX <= 1.0);
    CHECK (highestX - lowestX > 1.0);
    CHECK (highestY - lowestY > 1.0);
    CHECK (biggestStep < 0.01);   // no jumps
    CHECK (crossings >= 7);   // about 10 turns in 20 s
    CHECK (crossings <= 13);
    const auto plane = rumination::planeOf (rossler);
    CHECK (std::abs (plane.a - rossler.outX()) < 1e-12);
    CHECK (std::abs (plane.b - rossler.outY()) < 1e-12);
}

TEST_CASE ("Library: four modulated controls are in quadrature, and more spread evenly round", "[library]")
{
    const rumination::Plane p { 0.6, -0.3 };
    CHECK (std::abs (rumination::phaseOf (p, 0, 4) - 0.6) < 1e-9);
    CHECK (std::abs (rumination::phaseOf (p, 1, 4) + 0.3) < 1e-9);
    CHECK (std::abs (rumination::phaseOf (p, 2, 4) + 0.6) < 1e-9);
    CHECK (std::abs (rumination::phaseOf (p, 3, 4) - 0.3) < 1e-9);
    auto sum = 0.0;
    for (std::size_t k = 0; k < 7; ++k)
        sum += rumination::phaseOf (p, k, 7);
    CHECK (std::abs (sum) < 1e-9);   // evenly round: they cancel
}

TEST_CASE ("Library: an attenuverter moves its control along its travel, both ways, turning back at the ends", "[library]")
{
    CHECK (std::abs (rumination::fromTravel (timeKnob, rumination::toTravel (timeKnob, 640.0)) - 640.0) < 1e-6);

    rumination::Targets<2> targets { { rumination::Target { &timeKnob, &timeMod }, rumination::Target { &levelKnob, &levelMod } } };
    float time = 375.0f, level = 50.0f, timeAmount = 0.0f, levelAmount = 0.0f;
    const auto get = [&] (const params::FloatParameter& p) { return &p == &timeKnob ? time : &p == &levelKnob ? level : &p == &timeMod ? timeAmount : levelAmount; };

    targets.read (get);
    targets.move ({ 1.0, 1.0 });
    CHECK (std::abs (targets.value (0) - 375.0) < 1e-3);   // amounts at 0: nothing moves
    CHECK (std::abs (targets.value (1) - 50.0) < 1e-3);

    levelAmount = 50.0f;   // half, the right way
    targets.read (get);
    targets.move ({ 0.0, 1.0 });   // control 1 of 2 takes the opposite of a: -0
    CHECK (std::abs (targets.value (1) - 50.0) < 1e-3);
    targets.move ({ 1.0, 0.0 });   // a = 1: control 1 is half a turn round, so -1; half of the whole travel down
    CHECK (std::abs (targets.value (1) - 0.0) < 1e-3);
    levelAmount = -50.0f;
    targets.read (get);
    targets.move ({ 1.0, 0.0 });   // the attenuverter the other way: half of the whole travel up
    CHECK (std::abs (targets.value (1) - 100.0) < 1e-3);

    level = 90.0f;
    levelAmount = -100.0f;
    targets.read (get);
    targets.move ({ 1.0, 0.0 });   // 0.9 + 1 = 1.9 turns back to 0.1
    CHECK (std::abs (targets.value (1) - 10.0) < 1e-3);
    targets.move ({ 1.0, 0.0 }, false);
    CHECK (std::abs (targets.value (1) - 90.0) < 1e-3);
}

TEST_CASE ("Library: the input stage sets the level, mutes, and lets nothing strange in", "[library]")
{
    rumination::Input input;
    input.prepare (rate, -6.0, false);
    auto out = input.tick ({ 0.5f, -0.5f });
    CHECK (std::abs (out.left - 0.5f * 0.501187f) < 1e-4f);
    CHECK (std::abs (out.right + 0.5f * 0.501187f) < 1e-4f);
    input.publish();
    const auto peaks = input.takePeaks();
    CHECK (std::abs (peaks[0] - 0.2506f) < 1e-3f);

    out = input.tick ({ std::bit_cast<float> (std::uint32_t { 0x7fc00000 }), 1000.0f });   // a NaN, and far too loud
    CHECK (std::abs (out.left) < 1e-9f);
    CHECK (out.right <= 100.0f);

    input.set (0.0, true);   // it fades out over 15 ms: after half a second it is silent
    for (int i = 0; i < second / 2; ++i)
        out = input.tick ({ 0.5f, 0.5f });
    CHECK (std::abs (out.left) < 1e-4f);
}

namespace
{
// A space's impulse response, mono, at 48 kHz.
std::vector<double> impulseOf (int type, double seconds, rumination::Spaces::Settings settings = {})
{
    const auto space = std::make_unique<rumination::Spaces>();
    space->prepare (rate);
    settings.type = type;
    space->set (settings);
    std::vector<double> out (static_cast<std::size_t> (seconds * rate));
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        const auto x = i == 0 ? 1.0f : 0.0f;
        const auto o = space->tick ({ x, x });
        out[i] = 0.5 * (o.left + o.right);
    }
    return out;
}

// When a band arrives: the first moment, in the first window seconds, it reaches a quarter of its peak there.
double arrivalAt (const std::vector<double>& response, double hz, double window)
{
    const double w = 6.283185307179586 * hz / rate, alpha = std::sin (w) / (2.0 * 2.0), a0 = 1.0 + alpha;
    const double b0 = alpha / a0, b2 = -alpha / a0, a1 = -2.0 * std::cos (w) / a0, a2 = (1.0 - alpha) / a0;
    std::vector<double> band (response.begin(), response.begin() + static_cast<std::ptrdiff_t> (window * rate));
    for (int pass = 0; pass < 2; ++pass)
    {
        double z1 = 0.0, z2 = 0.0;
        for (auto& v : band)
        {
            const auto y = b0 * v + z1;
            z1 = -a1 * y + z2;
            z2 = b2 * v - a2 * y;
            v = y;
        }
    }
    double peak = 0.0;
    for (auto v : band)
        peak = std::max (peak, std::abs (v));
    for (std::size_t i = 0; i < band.size(); ++i)
        if (std::abs (band[i]) > 0.25 * peak)
            return static_cast<double> (i) / rate;
    return window;
}

// RT60 in an octave round hz: four band-passes, then Schroeder's backward integration from -5 to -35 dB.
double decayAt (const std::vector<double>& response, double hz)
{
    const double w = 6.283185307179586 * hz / rate, alpha = std::sin (w) / (2.0 * 1.41), a0 = 1.0 + alpha;
    const double b0 = alpha / a0, b2 = -alpha / a0, a1 = -2.0 * std::cos (w) / a0, a2 = (1.0 - alpha) / a0;
    std::vector<double> band = response;
    for (int pass = 0; pass < 4; ++pass)
    {
        double z1 = 0.0, z2 = 0.0;
        for (auto& v : band)
        {
            const auto y = b0 * v + z1;
            z1 = -a1 * y + z2;
            z2 = b2 * v - a2 * y;
            v = y;
        }
    }
    std::vector<double> energy (band.size());
    double sum = 0.0;
    for (std::size_t i = band.size(); i-- > 0;)
        energy[i] = sum += band[i] * band[i];
    const auto when = [&] (double db) {
        for (std::size_t i = 0; i < energy.size(); ++i)
            if (10.0 * std::log10 (energy[i] / energy[0] + 1e-30) <= db)
                return static_cast<double> (i) / rate;
        return static_cast<double> (energy.size()) / rate;
    };
    return 2.0 * (when (-35.0) - when (-5.0));
}
}

TEST_CASE ("Library: each reverb space rings for as long as its space does, in the lows, mids and highs", "[library]")
{
    struct Target
    {
        int type;
        double low, mid, high;   // RT60 at 125 Hz, 500 Hz and 8 kHz
    };
    for (const auto& t : { Target { 1, 0.6, 0.5, 0.4 }, Target { 2, 1.1, 1.6, 0.9 }, Target { 3, 2.6, 2.1, 1.05 },
                           Target { 4, 2.0, 2.4, 1.8 } })
    {
        const auto response = impulseOf (t.type, 9.0);
        CAPTURE (t.type);
        CHECK (std::abs (decayAt (response, 125.0) / t.low - 1.0) < 0.1);
        CHECK (std::abs (decayAt (response, 500.0) / t.mid - 1.0) < 0.1);
        CHECK (std::abs (decayAt (response, 8000.0) / t.high - 1.0) < 0.1);
    }
    // A hall's lows outlast its mids; a chamber is lean in the lows; a plate's lows are leaner than its mids and
    // its highs ring on.
    const auto hall = impulseOf (3, 9.0), chamber = impulseOf (2, 9.0), plate = impulseOf (4, 9.0);
    CHECK (decayAt (hall, 125.0) > 1.15 * decayAt (hall, 500.0));
    CHECK (decayAt (chamber, 125.0) < 0.8 * decayAt (chamber, 500.0));
    CHECK (decayAt (plate, 125.0) < 0.9 * decayAt (plate, 500.0));
    CHECK (decayAt (plate, 8000.0) > 0.65 * decayAt (plate, 500.0));
}

TEST_CASE ("Library: a plate starts at once, a room within a few milliseconds, a hall and a spring after their gaps", "[library]")
{
    const auto firstOf = [] (int type) {
        const auto r = impulseOf (type, 0.2);
        double peak = 0.0;
        for (auto v : r)
            peak = std::max (peak, std::abs (v));
        for (std::size_t i = 0; i < r.size(); ++i)
            if (std::abs (r[i]) > 0.05 * peak)
                return static_cast<double> (i) / rate;
        return 1.0;
    };
    CHECK (firstOf (4) < 0.001);
    CHECK (firstOf (1) > 0.0015);
    CHECK (firstOf (1) < 0.004);
    CHECK (firstOf (3) > 0.019);
    CHECK (firstOf (3) < 0.025);
    CHECK (firstOf (5) > 0.015);   // a spring sounds once the wave has run along it
}

TEST_CASE ("Library: the spring drips: on each trip its highs come back after its lows", "[library]")
{
    const auto r = impulseOf (5, 0.15);
    // When a narrow band round hz is loudest in the first trip.
    const auto peakOf = [&] (double hz) {
        const double w = 6.283185307179586 * hz / rate, alpha = std::sin (w) / (2.0 * 4.0), a0 = 1.0 + alpha;
        const double b0 = alpha / a0, b2 = -alpha / a0, a1 = -2.0 * std::cos (w) / a0, a2 = (1.0 - alpha) / a0;
        std::vector<double> band = r;
        for (int pass = 0; pass < 2; ++pass)   // two in a row: one alone lets in the loud mids of the first arrival
        {
            double z1 = 0.0, z2 = 0.0;
            for (auto& v : band)
            {
                const auto y = b0 * v + z1;
                z1 = -a1 * y + z2;
                z2 = b2 * v - a2 * y;
                v = y;
            }
        }
        double best = 0.0;
        std::size_t at = 0;
        for (std::size_t i = 0; i < band.size(); ++i)
            if (std::abs (band[i]) > best)
            {
                best = std::abs (band[i]);
                at = i;
            }
        return static_cast<double> (at) / rate;
    };
    CHECK (peakOf (4000.0) > peakOf (1000.0) + 0.02);
}

TEST_CASE ("Library: a reverb space holds when frozen, and stays in bounds at its extremes", "[library]")
{
    rumination::Spaces::Settings wild;
    wild.size = 2.0f;
    wild.decay = 4.0f;
    wild.highCut = 1.0f;
    for (int type = 1; type <= 7; ++type)
    {
        const auto space = std::make_unique<rumination::Spaces>();
        space->prepare (rate);
        wild.type = type;
        wild.freeze = false;
        space->set (wild);
        Heard heard;
        for (int i = 0; i < 4 * second; ++i)
            heard.add (space->tick ({ burstAt (i % second), burstAt (i % second) }));
        CAPTURE (type);
        CHECK (heard.sensible);
        CHECK (heard.peak < 4.0f);

        wild.freeze = true;
        space->set (wild);
        Heard held;
        for (int i = 0; i < 3 * second; ++i)
        {
            const auto out = space->tick ({ 0.5f, 0.5f });   // frozen: nothing more goes in
            if (i > 2 * second)
                held.add (out);
        }
        CHECK (held.sensible);
        CHECK (held.peak > 0.001f);
    }
}

namespace
{
// Energy in a band round hz, in decibels, over a tenth of a second from at seconds.
double bandEnergy (const std::vector<double>& response, double hz, double at)
{
    const double w = 6.283185307179586 * hz / rate, alpha = std::sin (w) / 6.0, a0 = 1.0 + alpha;
    const double b0 = alpha / a0, b2 = -alpha / a0, a1 = -2.0 * std::cos (w) / a0, a2 = (1.0 - alpha) / a0;
    double z[2][2] {}, energy = 0.0;
    const auto from = static_cast<std::size_t> (at * rate), to = from + static_cast<std::size_t> (0.1 * rate);
    for (std::size_t i = 0; i < to && i < response.size(); ++i)
    {
        auto v = response[i];
        for (auto& stage : z)
        {
            const auto y = b0 * v + stage[0];
            stage[0] = -a1 * y + stage[1];
            stage[1] = b2 * v - a2 * y;
            v = y;
        }
        if (i >= from)
            energy += v * v;
    }
    return 10.0 * std::log10 (energy + 1e-24);
}

// A space's answer to a fifth of a second of A440.
std::vector<double> noteThrough (int type, rumination::Spaces::Settings settings, double seconds)
{
    const auto space = std::make_unique<rumination::Spaces>();
    space->prepare (rate);
    settings.type = type;
    space->set (settings);
    std::vector<double> out (static_cast<std::size_t> (seconds * rate));
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        const auto x = i < static_cast<std::size_t> (0.2 * rate) ? 0.3f * static_cast<float> (std::sin (6.283185307179586 * 440.0 * static_cast<double> (i) / rate)) : 0.0f;
        const auto o = space->tick ({ x, x });
        out[i] = 0.5 * (o.left + o.right);
    }
    return out;
}
}

TEST_CASE ("Library: Shimmer climbs: its octaves overtake the note", "[library]")
{
    rumination::Spaces::Settings full;
    full.shimmer = 1.0f;
    const auto heard = noteThrough (6, full, 2.2);
    CHECK (bandEnergy (heard, 880.0, 1.5) > bandEnergy (heard, 440.0, 1.5) + 3.0);
    CHECK (bandEnergy (heard, 1760.0, 2.0) > bandEnergy (heard, 440.0, 2.0) + 6.0);

    rumination::Spaces::Settings none;
    none.shimmer = 0.0f;
    const auto plain = noteThrough (6, none, 1.2);
    CHECK (bandEnergy (plain, 880.0, 1.0) < bandEnergy (plain, 440.0, 1.0) - 3.0);   // at 0 it still climbs a little: it is still Shimmer
}

TEST_CASE ("Library: Bright takes every space from dark to fully open", "[library]")
{
    for (int type = 1; type <= 7; ++type)
    {
        rumination::Spaces::Settings dark, open;
        dark.highCut = 0.0f;
        open.highCut = 1.0f;
        dark.shimmer = open.shimmer = 0.0f;
        const auto a = impulseOf (type, 1.0, dark), b = impulseOf (type, 1.0, open);
        const auto tilt = [] (const std::vector<double>& r) { return bandEnergy (r, 8000.0, 0.0) - bandEnergy (r, 1000.0, 0.0); };
        CAPTURE (type);
        CHECK (tilt (b) > tilt (a) + 8.0);
    }
}

TEST_CASE ("Library: moving Size, Decay and Pre-delay, or changing type, makes no crackle", "[library]")
{
    // A held 220 Hz tone; at 1 s a control jumps. What lies above 6 kHz stays far below the tone.
    for (int type = 1; type <= 7; ++type)
        for (int change = 0; change < 4; ++change)
        {
            const auto space = std::make_unique<rumination::Spaces>();
            space->prepare (rate);
            rumination::Spaces::Settings settings;
            settings.type = type;
            settings.shimmer = 0.0f;
            space->set (settings);
            const double step = 1.0 - std::exp (-6.283185307179586 * 6000.0 / rate);
            double z[4] {}, worst = 0.0;
            for (int i = 0; i < 2 * second; ++i)
            {
                if (i == second)
                {
                    auto moved = settings;
                    if (change == 0) moved.size = 1.8f;
                    if (change == 1) moved.decay = 2.5f;
                    if (change == 2) moved.preDelayMs = 120.0f;
                    if (change == 3) moved.type = type == 3 ? 4 : 3;
                    space->set (moved);
                }
                const auto x = 0.3f * static_cast<float> (std::sin (6.283185307179586 * 220.0 * static_cast<double> (i) / rate));
                auto v = static_cast<double> (space->tick ({ x, x }).left);
                for (auto& stage : z)
                {
                    stage += step * (v - stage);
                    v -= stage;
                }
                if (i > second / 2)
                    worst = std::max (worst, std::abs (v));
            }
            CAPTURE (type, change);
            CHECK (20.0 * std::log10 (worst + 1e-12) < -50.0);
        }
}

TEST_CASE ("Library: Space swells in over a second, hangs for about 18 seconds, wider than the speakers", "[library]")
{
    const auto r = impulseOf (7, 14.0);
    const auto windowEnergy = [&] (double from, double to) {
        double e = 0.0;
        for (auto i = static_cast<std::size_t> (from * rate); i < static_cast<std::size_t> (to * rate); ++i)
            e += r[i] * r[i];
        return 10.0 * std::log10 (e + 1e-24);
    };
    CHECK (windowEnergy (0.9, 1.0) > windowEnergy (0.0, 0.1) + 15.0);   // it swells
    CHECK (windowEnergy (0.9, 1.0) > windowEnergy (0.4, 0.5) + 2.0);    // still growing after half a second
    CHECK (decayAt (r, 500.0) > 15.0);
    CHECK (decayAt (r, 500.0) < 21.0);
    CHECK (decayAt (r, 125.0) < 0.8 * decayAt (r, 500.0));   // not woolly: the lows go first

    const auto space = std::make_unique<rumination::Spaces>();
    space->prepare (rate);
    rumination::Spaces::Settings settings;
    settings.type = 7;
    space->set (settings);
    double lr = 0.0, ll = 0.0, rr = 0.0;
    for (int i = 0; i < 3 * second; ++i)
    {
        const auto x = i == 0 ? 1.0f : 0.0f;
        const auto o = space->tick ({ x, x });
        lr += static_cast<double> (o.left) * o.right;
        ll += static_cast<double> (o.left) * o.left;
        rr += static_cast<double> (o.right) * o.right;
    }
    CHECK (lr / std::sqrt (ll * rr) < -0.15);   // wider than the speakers
}

TEST_CASE ("Library: a plate's sheet carries highs ahead of lows, so every hit arrives as a falling whoosh", "[library]")
{
    const auto plate = impulseOf (4, 1.0), chamber = impulseOf (2, 1.0);
    CHECK (arrivalAt (plate, 200.0, 0.01) > arrivalAt (plate, 6000.0, 0.01) + 0.003);
    CHECK (std::abs (arrivalAt (chamber, 200.0, 0.01) - arrivalAt (chamber, 6000.0, 0.01)) < 0.001);
}

TEST_CASE ("Library: a room's first reflections are strong and spread through its first 15 ms", "[library]")
{
    const auto room = impulseOf (1, 1.0);
    const auto energyIn = [&] (double from, double to) {
        double e = 0.0;
        for (auto i = static_cast<std::size_t> (from * rate); i < static_cast<std::size_t> (to * rate); ++i)
            e += room[i] * room[i];
        return e;
    };
    const auto first = energyIn (0.002, 0.004);
    CHECK (10.0 * std::log10 (energyIn (0.005, 0.010) / first) > -6.0);   // no gap after the first bounce
    CHECK (10.0 * std::log10 (energyIn (0.010, 0.015) / first) > -6.0);
    CHECK (10.0 * std::log10 (energyIn (0.0, 0.08) / energyIn (0.08, 1.0)) > 9.0);   // more early than late
}

TEST_CASE ("Library: every reverb space is stereo in: a sound from one side is answered first from that side", "[library]")
{
    for (int type = 1; type <= 7; ++type)
    {
        CAPTURE (type);
        for (const auto fromLeft : { true, false })
        {
            const auto space = std::make_unique<rumination::Spaces>();
            space->prepare (rate);
            rumination::Spaces::Settings settings;
            settings.type = type;
            space->set (settings);
            Heard heard;
            double left = 0.0, right = 0.0;
            std::uint32_t noise = 7u;
            int from = -1;   // its first 50 ms, from when it is first heard (Space swells in)
            for (int i = 0; i < 3 * second; ++i)
            {
                noise = noise * 1664525u + 1013904223u;
                const auto x = i < second / 100 ? static_cast<float> (noise >> 8) / 16777216.0f - 0.5f : 0.0f;
                const auto out = space->tick (fromLeft ? rumination::Frame { x, 0.0f } : rumination::Frame { 0.0f, x });
                heard.add (out);
                if (from < 0 && std::max (std::abs (out.left), std::abs (out.right)) > 1e-3f)
                    from = i;
                if (from >= 0 && i < from + second / 20)
                {
                    left += static_cast<double> (out.left) * out.left;
                    right += static_cast<double> (out.right) * out.right;
                }
            }
            const auto lean = 10.0 * std::log10 (left / right);
            CHECK (heard.sensible);
            CHECK ((fromLeft ? lean : -lean) > 2.0);
        }
    }
}

namespace
{
// A deck with four seconds of a chord in it, frozen.
struct DeckRig
{
    rumination::Deck deck;
    rumination::Deck::Settings s;
    std::vector<float> inL = std::vector<float> (128), inR = std::vector<float> (128), outL = std::vector<float> (128), outR = std::vector<float> (128);
    float peak = 0.0f;

    DeckRig()
    {
        deck.prepare (48000.0, 128, 10.0);
        run (4.0, true);
        s.record = false;
    }

    void run (double seconds, bool sound = false, float loud = 0.3f)
    {
        static int at = 0;
        for (int b = 0; b < static_cast<int> (seconds * 48000.0 / 128.0); ++b)
        {
            for (int i = 0; i < 128; ++i, ++at)
            {
                const auto t = static_cast<float> (at) / 48000.0f;
                inL[static_cast<std::size_t> (i)] = sound ? loud * std::sin (6.2831853f * 220.0f * t) : 0.0f;
                inR[static_cast<std::size_t> (i)] = sound ? loud * std::sin (6.2831853f * 330.0f * t) : 0.0f;
            }
            deck.set (s);
            deck.process (inL.data(), inR.data(), outL.data(), outR.data(), 128);
            for (int i = 0; i < 128; ++i)
                peak = std::max ({ peak, std::abs (outL[static_cast<std::size_t> (i)]), std::abs (outR[static_cast<std::size_t> (i)]) });
        }
    }

    double lengthInSamples() const { return deck.read().size * static_cast<double> (deck.tape().length()); }
};
}

TEST_CASE ("Library: Deck, free, Size is any length", "[library]")
{
    DeckRig rig;
    rig.s.play = true;
    rig.s.position = 0.0;
    rig.s.size = 0.33;
    rig.run (1.0);
    const auto free = rig.lengthInSamples();
    CHECK (std::abs (std::fmod (free, 24000.0)) > 100.0);
    CHECK (std::abs (std::fmod (free, 24000.0) - 24000.0) > 100.0);
    CHECK_FALSE (rig.deck.read().beat);

}

TEST_CASE ("Library: Deck, Eject empties the buffer once per press", "[library]")
{
    DeckRig rig;
    CHECK (rig.deck.read().recorded > 3.9);
    rig.s.eject = true;
    rig.run (0.1);
    CHECK (rig.deck.read().ejects == 1);
    rig.s.eject = false;
    rig.s.record = true;
    rig.run (0.1);
    CHECK (rig.deck.read().ejects == 1);
    CHECK (rig.deck.read().recorded < 0.2);
}

TEST_CASE ("Library: Deck, stopped is silent from the window, and the ceiling never reaches 1", "[library]")
{
    DeckRig rig;
    rig.s.balance = 1.0;   // only the window
    rig.peak = 0.0f;
    rig.run (0.5);
    CHECK (rig.peak < 1e-4f);

    rig.s.balance = 0.5;
    rig.s.record = true;
    rig.peak = 0.0f;
    rig.run (0.5, true, 3.0f);
    CHECK (rig.peak > 0.9f);
    CHECK (rig.peak < 1.0f);
}

TEST_CASE ("Library: Deck, a broken value coming in never comes out, and is recorded as silence", "[library][broken]")
{
    // Not a number, made from its bits: a release build's fast maths has no other way to say it.
    const auto broken = std::bit_cast<float> (std::uint32_t { 0x7fc00000 });
    DeckRig rig;
    rig.s.record = true;
    auto sane = true;
    for (int b = 0; b < 100; ++b)
    {
        std::ranges::fill (rig.inL, broken);
        std::ranges::fill (rig.inR, broken);
        rig.deck.set (rig.s);
        rig.deck.process (rig.inL.data(), rig.inR.data(), rig.outL.data(), rig.outR.data(), 128);
        for (std::size_t i = 0; i < 128; ++i)
            sane = sane && rumination::isSane (static_cast<double> (rig.outL[i])) && rumination::isSane (static_cast<double> (rig.outR[i]));
    }
    CHECK (sane);

    rumination::Buffer buffer;
    buffer.prepare (rate, 1.0, 2);
    for (int i = 0; i < second; ++i)
        buffer.record ({ broken, broken });
    std::array<float, 480> last {};
    buffer.peaks (last, 0.99, 1.0);   // a column a sample, so from the sound itself
    CHECK (*std::ranges::max_element (last) < 0.0001f);
}

TEST_CASE ("Library: each seed has its own rolls and its own place on the Rossler, and the same seed the same", "[library]")
{
    // Two seconds of a tone in four slices, whose levels are rolled anew each time round.
    const auto rolled = [] (std::uint32_t seed) {
        const auto deck = std::make_unique<rumination::Deck>();
        deck->prepare (rate, 128, 10.0, seed);
        rumination::Deck::Settings s;
        s.slices = 4;
        for (std::size_t k = 0; k < 4; ++k)
            s.locks[k].levelVary = 1.0;
        s.balance = 1.0;
        std::vector<float> in (128), left (128), right (128), heard;
        for (int b = 0; b < 3 * second / 128; ++b)
        {
            for (std::size_t i = 0; i < in.size(); ++i)
                in[i] = 0.3f * std::sin (6.2831853f * 220.0f * static_cast<float> ((static_cast<std::size_t> (b) * 128 + i) % 2400) / 48000.0f);
            s.record = b < second / 128;
            s.play = ! s.record;
            deck->set (s);
            deck->process (in.data(), in.data(), left.data(), right.data(), 128);
            heard.insert (heard.end(), left.begin(), left.end());
        }
        return heard;
    };
    const auto furthest = [] (const std::vector<float>& a, const std::vector<float>& b) {
        auto most = 0.0f;
        for (std::size_t i = 0; i < a.size(); ++i)
            most = std::max (most, std::abs (a[i] - b[i]));
        return most;
    };
    const auto first = rolled (1);
    CHECK (furthest (first, rolled (1)) < 1.0e-6f);
    CHECK (furthest (first, rolled (2)) > 0.01f);

    rumination::Rossler a, b, again;
    a.start (100);
    b.start (400);
    again.start (100);
    CHECK (std::abs (a.outX() - again.outX()) < 1.0e-12);
    CHECK (std::hypot (a.outX() - b.outX(), a.outY() - b.outY()) > 0.05);
    CHECK (rumination::freshSeed() != rumination::freshSeed());
}

namespace
{
// Runs one of the older parts with its chances up where they are heard. Each gives what came out.
std::vector<float> chancesOf (std::size_t which, const rumination::Random* random)
{
    using namespace rumination;
    std::vector<float> out;
    const auto run = [&] (auto& part, auto play, double seconds) {
        if (random != nullptr)
            part.start (*random);
        for (int i = 0; i < static_cast<int> (seconds * second); ++i)
            out.push_back (play (i));
    };
    const auto tone = [] (int i) { return 0.4f * std::sin (6.2831853f * 220.0f * static_cast<float> (i) / 48000.0f); };
    const auto through = [&] (auto& part, auto settings, double seconds, bool quiet = false) {
        part.set (settings);
        part.prepare (rate);
        run (part, [&] (int i) { const auto x = quiet ? 0.0f : tone (i); return part.tick ({ x, x }).left; }, seconds);
    };
    if (which == 0)
    {
        const auto part = std::make_unique<TapeEcho>();
        TapeEcho::Settings s;
        s.wow = s.flutter = s.wear = 1.0f;
        through (*part, s, 2.0);
    }
    else if (which == 1)
    {
        Crush part;
        Crush::Settings s;
        s.hiss = 0.8f;
        through (part, s, 0.5);
    }
    else if (which == 2)
    {
        const auto part = std::make_unique<Flanger>();
        Flanger::Settings s;
        s.shape = Flanger::random;
        s.hz = 5.0f;
        through (*part, s, 2.0);
    }
    else if (which == 3)
    {
        const auto part = std::make_unique<Filter>();
        Filter::Settings s;
        s.resonance = 1.0f;
        through (*part, s, 2.0, true);
    }
    else if (which == 4)
    {
        const auto part = std::make_unique<DualFilter>();
        DualFilter::Settings s;
        s.resonance1 = s.resonance2 = 1.0f;
        through (*part, s, 2.0, true);
    }
    else if (which == 7)
    {
        const auto part = std::make_unique<Reverb>();
        Reverb::Settings s;
        s.type = 5;   // Spring
        through (*part, s, 2.0);
    }
    else if (which == 5)
    {
        const auto part = std::make_unique<Capacitors>();
        Lorenz lorenz;
        Capacitors::Settings s;
        part->prepare (rate);
        run (*part, [&] (int i) {
            s.fire[0] = i % 1000 < 500;
            part->advance (32.0 / rate, s, lorenz);
            return part->thrown (0).position + part->thrown (0).pan; }, 0.2);
    }
    else
    {
        SpectralFreeze part;
        SpectralFreeze::Settings s;
        s.motion = SpectralFreeze::Motion::jitter;
        s.blend = 1.0f;
        part.prepare (1024, rate);
        std::vector<std::complex<float>> left (513, { 1.0f, 0.0f }), right = left;
        run (part, [&] (int i) {
            s.freeze = i > 3;
            part.set (s);
            std::fill (left.begin(), left.end(), std::complex<float> { 1.0f, 0.0f });
            std::fill (right.begin(), right.end(), std::complex<float> { 1.0f, 0.0f });
            part.apply (left, right);
            return left[40].real(); }, 0.002);
    }
    return out;
}
}

TEST_CASE ("Library: two of the same effect move apart once each has its own random numbers", "[library][random]")
{
    const rumination::Random random { 5u };
    const auto one = random.stream ("one"), two = random.stream ("two");
    for (std::size_t which = 0; which < 8; ++which)
    {
        CAPTURE (which);
        const auto plain = chancesOf (which, nullptr), first = chancesOf (which, &one);
        auto most = 0.0f, apart = 0.0f;
        const auto other = chancesOf (which, &two);
        for (std::size_t i = 0; i < first.size(); ++i)
        {
            most = std::max (most, std::abs (first[i]));
            apart = std::max (apart, std::abs (first[i] - other[i]));
        }
        CHECK (plain == chancesOf (which, nullptr));   // as they always were
        CHECK (first == chancesOf (which, &one));
        CHECK (most > 0.01f);
        CHECK (apart > 0.05f * most);
    }
}

TEST_CASE ("Library: a spring reverb keeps its own wobble when it is prepared after", "[library][random]")
{
    using rumination::Reverb;
    const rumination::Random random { 5u };
    std::array<std::unique_ptr<Reverb>, 2> springs { std::make_unique<Reverb>(), std::make_unique<Reverb>() };
    Reverb::Settings settings;
    settings.type = 5;
    springs[0]->start (random);
    for (auto& spring : springs)
    {
        spring->prepare (rate);
        spring->set (settings);
    }
    springs[1]->start (random);
    auto apart = 0.0f, most = 0.0f;
    for (int i = 0; i < second; ++i)
    {
        const auto x = burstAt (i), a = springs[0]->tick ({ x, x }).left, b = springs[1]->tick ({ x, x }).left;
        apart = std::max (apart, std::abs (a - b));
        most = std::max (most, std::abs (a));
    }
    CHECK (most > 0.01f);
    CHECK (apart < 1.0e-7f);
}
