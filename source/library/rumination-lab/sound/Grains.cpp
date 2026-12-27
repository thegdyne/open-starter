#include "Grains.h"
#include "Glide.h"
#include <algorithm>
#include <cassert>
#include <cinttypes>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <numbers>
#include <vector>

// Emilie Gillet's engine, whole, seen by this file alone: so nothing in it can clash with another part that uses her library.
#if defined(__clang__)
 #pragma clang diagnostic push
 #pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wall"
 #pragma GCC diagnostic ignored "-Wextra"
 #pragma GCC diagnostic ignored "-Wpedantic"
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wfloat-conversion"
 #pragma GCC diagnostic ignored "-Wsign-conversion"
 #pragma GCC diagnostic ignored "-Wsign-compare"
 #pragma GCC diagnostic ignored "-Wshadow"
 #pragma GCC diagnostic ignored "-Wold-style-cast"
 #pragma GCC diagnostic ignored "-Wfloat-equal"
 #pragma GCC diagnostic ignored "-Wswitch-enum"
 #pragma GCC diagnostic ignored "-Wunused"
 #pragma GCC diagnostic ignored "-Wdeprecated-enum-float-conversion"
 #pragma GCC diagnostic ignored "-Wunused-function"
 #pragma GCC diagnostic ignored "-Wunused-parameter"
#elif defined(_MSC_VER)
 #pragma warning(push, 0)
 #define __attribute__(x)
#endif
#ifndef M_PI
 #define M_PI 3.14159265358979323846
#endif
// Her own switch for building it off the module, and a way to see what it holds, for look().
#define TEST
#define private public
#define protected public
namespace
{
constexpr int kMostFrames = 12;
#include "grains/stmlib/utils/random.cc"
#include "grains/stmlib/dsp/units.cc"
#include "grains/beads/resources.cc"
#include "grains/beads/dsp/mu_law.cc"
#include "grains/beads/dsp/delay_clock.cc"
#include "grains/beads/dsp/delay_controller.cc"
#include "grains/beads/dsp/trigger_generator.cc"
#include "grains/beads/dsp/processor.cc"
}
#undef protected
#undef private
#undef TEST
#if defined(__clang__)
 #pragma clang diagnostic pop
#elif defined(__GNUC__)
 #pragma GCC diagnostic pop
#elif defined(_MSC_VER)
 #undef __attribute__
 #pragma warning(pop)
#endif

namespace rumination
{
namespace
{
constexpr int bufferFrames = 192000, columnFrames = bufferFrames / static_cast<int> (Grains::View::columns), engineRate = 48000;
enum Knob : std::size_t { density, timeBack, size, shape, pitch, timeRandom, sizeRandom, shapeRandom, pitchRandom, feedback, mix, reverb, knobs };

// Her Pitch knob rests on a few intervals (cv_reader.h, LAW_DETUNE).
float semitonesFor (float knob) noexcept
{
    constexpr std::array<float, 8> steps { 0, 1, 3, 4, 7, 12, 24, 24 };
    const auto turn = 2.0f * knob - 1.0f, at = std::min (std::abs (turn) * 6.0f, 6.0f);
    const auto i = static_cast<std::size_t> (at);
    const auto part = stmlib::SmoothStep (std::max ((at - static_cast<float> (i) - 0.33333333f) * 1.5f, 0.0f));
    return std::copysign (stmlib::Crossfade (steps[i], steps[i + 1], part), turn);
}

// Her small knobs have a middle that is easy to find (cv_reader.h, LAW_ATTENUVERTER).
float randomFor (float knob) noexcept
{
    const auto x = 0.5f * knob;
    return (2.0f / 0.47f) * x * std::max (std::abs (x) - 0.03f, 0.0f);
}

// Sound at one rate, given at another. A sinc, 64 samples long, flat to 20 kHz at 44.1 kHz and more.
class Converter
{
public:
    void prepare (std::int64_t from, std::int64_t to)
    {
        in = from;
        out = to;
        const auto narrow = std::min (1.0, static_cast<double> (to) / static_cast<double> (from));
        half = static_cast<int> (std::ceil (32.0 / narrow));
        const auto edge = 0.955 * narrow;
        table.assign (static_cast<std::size_t> (phases + 1) * static_cast<std::size_t> (2 * half), 0.0f);
        for (int p = 0; p <= phases; ++p)
        {
            const auto row = table.begin() + static_cast<std::ptrdiff_t> (p) * 2 * half;
            auto sum = 0.0;
            for (int t = 0; t < 2 * half; ++t)
            {
                const auto x = t - half + 1 - static_cast<double> (p) / phases, w = x / half;
                const auto curve = std::abs (w) >= 1.0 ? 0.0 : bessel (9.0 * std::sqrt (1.0 - w * w)) / bessel (9.0);
                const auto angle = std::numbers::pi * edge * x;
                const auto value = curve * (std::abs (angle) < 1.0e-9 ? 1.0 : std::sin (angle) / angle);
                row[t] = static_cast<float> (value);
                sum += value;
            }
            for (int t = 0; t < 2 * half; ++t)
                row[t] = static_cast<float> (row[t] / sum);
        }
        length = 1;
        while (length < 2 * half + 64)
            length *= 2;
        kept.assign (static_cast<std::size_t> (length), {});
        written = 0;
        whole = 0;
        part = 0;
    }

    int halfLength() const noexcept { return half; }
    // Read this many samples behind the first one written.
    void holdBack (int samples) noexcept { whole = -samples; }

    void put (Frame x) noexcept { kept[static_cast<std::size_t> (written++ & (length - 1))] = x; }
    bool ready() const noexcept { return whole + half < written; }

    Frame take() noexcept
    {
        const auto place = static_cast<float> (static_cast<double> (part) / static_cast<double> (out) * phases);
        const auto p = std::min (static_cast<int> (place), phases - 1);
        const auto between = place - static_cast<float> (p);
        const auto a = table.begin() + static_cast<std::ptrdiff_t> (p) * 2 * half, b = a + 2 * half;
        Frame sum;
        for (int t = 0; t < 2 * half; ++t)
        {
            const auto n = whole - half + 1 + t;
            if (n < 0)
                continue;
            const auto gain = a[t] + (b[t] - a[t]) * between;
            const auto& x = kept[static_cast<std::size_t> (n & (length - 1))];
            sum.left += x.left * gain;
            sum.right += x.right * gain;
        }
        part += in;
        whole += part / out;
        part %= out;
        return sum;
    }

private:
    static constexpr int phases = 512;

    static double bessel (double x) noexcept
    {
        auto sum = 1.0, term = 1.0;
        for (int k = 1; k < 40; ++k)
        {
            term *= (0.5 * x / k) * (0.5 * x / k);
            sum += term;
        }
        return sum;
    }

    std::vector<float> table;
    std::vector<Frame> kept;
    std::int64_t in = 1, out = 1, written = 0, whole = 0, part = 0, length = 1;
    int half = 32;
};
}

struct Grains::Inside
{
    std::vector<std::uint8_t> memory;
    std::vector<std::uint16_t> room;
    beads::Processor engine;
    std::array<float, knobs> smooth {};
    std::array<beads::FloatFrame, kMostFrames> in {}, out {};
    int filled = 0, latency = kMostFrames, seen = 0;
    std::uint32_t dice = 1;
    bool converts = false;
    Converter down, up;
    View view;

    static std::array<float, knobs> aims (const Settings& s) noexcept
    {
        const auto knob = [] (double x) { return isSane (x) ? static_cast<float> (std::clamp (x, 0.0, 1.0)) : 0.0f; };
        const auto small = [] (double x) { return randomFor (isSane (x) ? static_cast<float> (std::clamp (x, -1.0, 1.0)) : 0.0f); };
        // Her last three knobs reach their top just before the end (beads.cc). Past 0.985 Size would turn into a delay, which isn't here.
        const auto last = [&] (double x) { return std::min (knob (x) * 1.005f, 1.0f); };
        return { knob (s.density), knob (s.time), std::min (knob (s.size), 0.985f), knob (s.shape), semitonesFor (knob (s.pitch)),
            small (s.timeRandom), small (s.sizeRandom), small (s.shapeRandom), small (s.pitchRandom), last (s.feedback), last (s.mix), last (s.reverb) };
    }

    // One of her blocks: 12 samples, 4000 times a second.
    void run (const Settings& s) noexcept
    {
        const auto aim = aims (s);
        for (std::size_t k = 0; k < knobs; ++k)
            smooth[k] += 0.05f * (aim[k] - smooth[k]);
        beads::Parameters p;
        p.time = { smooth[timeBack], smooth[timeRandom], 0.0f, false };
        p.size = { smooth[size], smooth[sizeRandom], 0.0f, false };
        p.shape = { smooth[shape], smooth[shapeRandom], 0.0f, false };
        p.pitch = { smooth[pitch], smooth[pitchRandom], 0.0f, false };
        p.monophonic_mode = false;
        const beads::ModulatedParameter d { smooth[density], 0.0f };
        const beads::Processor::MixParameters m { smooth[feedback], smooth[mix], smooth[reverb], false };
        std::array<bool, kMostFrames> freeze;
        freeze.fill (s.frozen);
        stmlib::Random::Seed (dice);
        engine.Process (beads::SEED_BUTTON_STATE_LOCKED, nullptr, freeze.data(), d, p, m, in.data(), out.data(), kMostFrames);
        dice = stmlib::Random::state();
        filled = 0;
    }

    // A sample at 48 kHz in, and the one from a block ago out.
    Frame step (Frame x, const Settings& s) noexcept
    {
        const auto n = static_cast<std::size_t> (filled);
        const Frame result { std::clamp (out[n].l, -1.0f, 0.999999f), std::clamp (out[n].r, -1.0f, 0.999999f) };   // as her converter clips
        in[n].l = x.left;
        in[n].r = x.right;
        if (++filled == kMostFrames)
            run (s);
        return result;
    }

    static float loudnessOf (const beads::DelayGrain& g) noexcept
    {
        using Shape = beads::GrainEnvelope;
        const auto& e = g.envelope_;
        if (g.done())
            return 0.0f;
        auto v = 1.0f;
        if (e.stage_ != Shape::STAGE_SUSTAIN)
        {
            const auto rises = e.stage_ == Shape::STAGE_ATTACK;
            const auto t = rises ? e.phase_ : 1.0f - e.phase_, base = rises ? t : t * t * t * t;
            v = base + (stmlib::SmoothStep (t) - base) * e.smoothness_;
        }
        return std::max (0.0f, v * std::max (0.0f, g.voice_stealing_envelope_.value_));
    }
};

Grains::Grains() = default;
Grains::~Grains() = default;
Grains::Grains (Grains&&) noexcept = default;
Grains& Grains::operator= (Grains&&) noexcept = default;

void Grains::prepare (double rate, Random random)
{
    inside = std::make_unique<Inside>();
    auto& i = *inside;
    i.memory.assign (768 * 1024 + 16, 0);
    i.room.assign (32768, 0);
    // Her three banks of 256 KB, from an address any of her samples can sit at.
    auto* first = i.memory.data() + (16 - reinterpret_cast<std::uintptr_t> (i.memory.data()) % 16) % 16;
    std::array<std::uint8_t*, 3> banks { first, first + 256 * 1024, first + 512 * 1024 };
    i.dice = random.bits();
    stmlib::Random::Seed (i.dice);
    i.engine.Init (banks.data(), i.room.data());
    i.engine.Configure (beads::Processor::MEDIA_DIGITAL, false);
    i.smooth = Inside::aims (settings);
    for (auto& x : i.out)
        x = 0.0f;

    const auto outside = static_cast<std::int64_t> (std::max (8000.0, std::round (isSane (rate) ? rate : 48000.0)));
    i.converts = outside != engineRate;
    if (i.converts)
    {
        i.down.prepare (outside, engineRate);
        i.up.prepare (engineRate, outside);
        // The way back waits for the way in, and for as much as one sample outside brings in.
        const auto ratio = static_cast<double> (engineRate) / static_cast<double> (outside);
        const auto late = static_cast<int> (std::ceil (i.down.halfLength() * ratio)) + i.up.halfLength() + static_cast<int> (std::ceil (ratio)) + 2;
        i.up.holdBack (late);
        i.latency = static_cast<int> (std::lround ((late + kMostFrames) / ratio));
    }
}

void Grains::set (const Settings& s) noexcept { settings = s; }

Frame Grains::tick (Frame in) noexcept
{
    if (inside == nullptr)
        return {};
    auto& i = *inside;
    if (! isSane (in.left) || ! isSane (in.right))
        in = {};
    if (! i.converts)
        return i.step (in, settings);
    i.down.put (in);
    while (i.down.ready())
        i.up.put (i.step (i.down.take(), settings));
    return i.up.take();
}

int Grains::latencySamples() const noexcept { return inside == nullptr ? 0 : inside->latency; }

const Grains::View& Grains::look() noexcept
{
    static const View nothing;
    if (inside == nullptr)
        return nothing;
    auto& i = *inside;
    const auto& tape = i.engine.processor_digital_.stereo_delay_line_;
    // Recording runs down through the memory, so only what it has passed since last time has changed.
    const auto now = tape.write_ptr_, passed = (i.seen - now + bufferFrames) % bufferFrames;
    for (int c = 0; c <= passed / columnFrames + 1; ++c)
    {
        const auto column = (now / columnFrames + c) % static_cast<int> (View::columns);
        auto most = 0.0f;
        for (int n = column * columnFrames; n < (column + 1) * columnFrames; n += 2)
        {
            const auto x = tape.Load (n);
            most = std::max ({ most, std::abs (x.l), std::abs (x.r) });
        }
        i.view.loudest[static_cast<std::size_t> (column)] = most;
    }
    i.seen = now;
    i.view.head = static_cast<float> (now) / bufferFrames;
    for (std::size_t g = 0; g < i.view.grains.size(); ++g)
    {
        const auto& grain = i.engine.processor_digital_.granular_player_.grain_[g];
        i.view.grains[g] = { static_cast<float> (grain.delay_) / 1024.0f / bufferFrames, Inside::loudnessOf (grain), static_cast<float> (grain.speed_) / 1024.0f };
    }
    return i.view;
}
}
