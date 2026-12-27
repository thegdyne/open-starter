#pragma once

#include "Random.h"
#include "Spectrum.h"
#include <cstdint>

// Things to do to a Spectrum's bins. Each is on its own: use any of them, in any order, in the function
// given to Spectrum::tick. prepare (size, rate) takes the Spectrum's size; apply is once per hop. A new
// one has the same two, and `bypass` in its Settings.
namespace rumination
{
// How many hops of 128 samples at 48 kHz one hop lasts. The settings below were chosen at that hop.
inline float hopLength (int size, double rate) noexcept
{
    return static_cast<float> (static_cast<double> (size) / 4.0 / 128.0 * 48000.0 / rate);
}

// Tips the spectrum about a pivot, by up to 24 dB either way.
class SpectralTilt
{
public:
    struct Settings
    {
        float slope = 0.0f, pivotHz = 1000.0f;   // dB per octave
        bool bypass = false;
    };

    void prepare (int size, double rate)
    {
        binHz = static_cast<float> (rate / size);
        gains.assign (static_cast<std::size_t> (size / 2 + 1), 1.0f);
        set ({ 0.0f, 1000.0f, false });
        fill();
    }

    void set (const Settings& s) noexcept
    {
        const auto moved = std::abs (s.slope - settings.slope) > 0.0f || std::abs (s.pivotHz - settings.pivotHz) > 0.0f;
        settings = s;
        stale = stale || moved;
    }

    void apply (Bins left, Bins right) noexcept
    {
        if (stale)
            fill();
        if (settings.bypass)
            return;
        for (std::size_t k = 0; k < gains.size(); ++k)
        {
            left[k] *= gains[k];
            right[k] *= gains[k];
        }
    }

private:
    void fill() noexcept
    {
        for (std::size_t k = 0; k < gains.size(); ++k)
        {
            const auto hz = std::max (20.0f, static_cast<float> (k) * binHz);
            const auto db = std::clamp (settings.slope * std::log2 (hz / settings.pivotHz), -24.0f, 24.0f);
            gains[k] = std::pow (10.0f, db / 20.0f);
        }
        stale = false;
    }

    Settings settings;
    float binHz = 93.75f;
    std::vector<float> gains;
    bool stale = true;
};

// Lets through the bins above the threshold, or with `inverse` the ones below. Opens over 6 dB, centred on
// the threshold, so bins near it don't flicker. `smooth` is how slowly a bin opens and shuts.
class SpectralGate
{
public:
    struct Settings
    {
        float thresholdDb = -96.0f, smooth = 0.35f;
        bool inverse = false, bypass = false;
    };

    void prepare (int size, double rate)
    {
        hops = hopLength (size, rate);
        for (auto& side : open)
            side.assign (static_cast<std::size_t> (size / 2 + 1), 0.0f);
        set (settings);
    }

    void set (const Settings& s) noexcept
    {
        settings = s;
        speed = 1.0f - std::pow (0.05f + 0.92f * s.smooth, hops);
    }

    void apply (Bins left, Bins right) noexcept
    {
        gate (left, open[0]);
        gate (right, open[1]);
    }

    // How far open each bin is, 0 to 1. Side 0 is left.
    std::span<const float> gains (std::size_t side) const noexcept { return open[side]; }

private:
    void gate (Bins bins, std::vector<float>& gain) const noexcept
    {
        if (settings.bypass)
        {
            std::fill (gain.begin(), gain.end(), 1.0f);
            return;
        }
        for (std::size_t k = 0; k < gain.size(); ++k)
        {
            const auto db = 10.0f * std::log10 (std::norm (bins[k]) + 1.0e-18f);
            const auto x = std::clamp ((db - settings.thresholdDb) / 6.0f + 0.5f, 0.0f, 1.0f);
            const auto pass = x * x * (3.0f - 2.0f * x);
            gain[k] += ((settings.inverse ? 1.0f - pass : pass) - gain[k]) * speed;
            bins[k] *= gain[k];
        }
    }

    Settings settings;
    float hops = 1.0f, speed = 0.6f;
    std::array<std::vector<float>, 2> open;
};

// Holds the spectrum from the moment `freeze` goes on, and crossfades to it by `blend`. Its loudness is
// always the held one; `motion` is what keeps it sounding:
//   Live     the phase of what is coming in, so it follows the playing and mostly dies away with it
//   Locked   the pitches that were frozen, carrying on by themselves, with about 2 cents of slow wander
//   Jitter   the same pitches, rougher and wider
// The pitches: each bin's turn per hop is measured over the last few hops before the freeze, and every bin
// turns with its nearest peak, so the bins of one partial stay together.
// Don't save the freeze button with a project (notSaved): loaded already on, it would hold silence.
class SpectralFreeze
{
public:
    enum class Motion { live, locked, jitter };

    struct Settings
    {
        bool freeze = false;
        float blend = 0.65f;
        Motion motion = Motion::locked;
        bool bypass = false;
    };

    // Its own random numbers (Random.h), so two of these never move alike. Call it whenever they should begin again.
    // Never called, it is as it always was: every one the same.
    void start (Random from) noexcept { seed = from.bits() | 1u; }

    // Prepared again the same way while it holds something, by a host's buffer change or restart: it goes on holding it.
    void prepare (int size, double rate)
    {
        const auto count = static_cast<std::size_t> (size / 2 + 1);
        if (wasFrozen && turning.size() == count && std::abs (rate - preparedRate) < 0.5)
            return;
        preparedRate = rate;
        hops = hopLength (size, rate);
        for (auto& side : sides)
        {
            side.last.assign (count, {});
            side.held.assign (count, 0.0f);
            side.phase.assign (count, 0.0f);
        }
        turning.assign (count, {});
        energy.assign (count, 0.0f);
        turn.assign (count, 0.0f);
        wander.assign (count, 0.0f);
        step.assign (count, 0.0f);
        peak.assign (count, 0);
        wasFrozen = false;
    }

    void set (const Settings& s) noexcept { settings = s; }

    void apply (Bins left, Bins right) noexcept
    {
        track (left, right);
        const auto starting = settings.freeze && ! wasFrozen;
        wasFrozen = settings.freeze;
        if (! settings.freeze)
            return;
        if (starting)
        {
            findPeaks();
            capture (sides[0], left);
            capture (sides[1], right);
        }
        else
            advance();
        if (settings.bypass)
            return;
        mix (sides[0], left, ! starting);
        mix (sides[1], right, ! starting);
    }

    // The held loudness of each bin. Side 0 is left.
    std::span<const float> held (std::size_t side) const noexcept { return sides[side].held; }
    // Where each held bin's phase has got to, in radians, for showing how Locked and Jitter move. Side 0 is left.
    std::span<const float> phases (std::size_t side) const noexcept { return sides[side].phase; }

private:
    using Complex = std::complex<float>;

    struct Side
    {
        std::vector<Complex> last;
        std::vector<float> held, phase;
    };

    // This hop times the conjugate of the last turns by the true pitch, and louder hops count for more. Both
    // sides share it, so the stereo image holds still.
    void track (Bins left, Bins right) noexcept
    {
        for (std::size_t k = 0; k < turning.size(); ++k)
        {
            turning[k] = turning[k] * 0.75f + since (left[k], sides[0].last[k]) + since (right[k], sides[1].last[k]);
            sides[0].last[k] = left[k];
            sides[1].last[k] = right[k];
        }
    }

    static Complex since (Complex now, Complex before) noexcept
    {
        return { now.real() * before.real() + now.imag() * before.imag(),
                 now.imag() * before.real() - now.real() * before.imag() };
    }

    // Every bin belongs to a peak, split at the quietest bin between two.
    void findPeaks() noexcept
    {
        const auto count = energy.size();
        for (std::size_t k = 0; k < count; ++k)
        {
            energy[k] = std::abs (turning[k]);
            // A bin with nothing in it turns a quarter of a circle per hop for each bin up, its centre pitch.
            turn[k] = energy[k] > 0.0f ? std::arg (turning[k]) : 0.5f * std::numbers::pi_v<float> * static_cast<float> (k % 4);
            peak[k] = k;
            wander[k] = 0.0f;
        }
        auto found = false;
        std::size_t last = 0;
        for (std::size_t k = 1; k + 1 < count; ++k)
        {
            const auto e = energy[k];
            const auto isPeak = e > energy[k - 1] && e >= energy[k + 1]
                                && (k < 2 || e > energy[k - 2]) && (k + 2 >= count || e >= energy[k + 2]);
            if (! isPeak)
                continue;
            std::size_t from = 0;
            if (found)
            {
                from = last + 1;
                for (auto j = last + 1; j < k; ++j)
                    if (energy[j] < energy[from])
                        from = j;
                for (auto j = last + 1; j < from; ++j)
                    peak[j] = last;
            }
            for (auto j = from; j < k; ++j)
                peak[j] = k;
            last = k;
            found = true;
        }
        if (found)
            for (auto j = last + 1; j < count; ++j)
                peak[j] = last;
    }

    static void capture (Side& side, Bins bins) noexcept
    {
        for (std::size_t k = 0; k < side.held.size(); ++k)
        {
            side.held[k] = std::abs (bins[k]);
            side.phase[k] = std::arg (bins[k]);
        }
    }

    void advance() noexcept
    {
        // One cent, as a turn per hop, for each bin up.
        constexpr auto cent = 0.5f * std::numbers::pi_v<float> * std::numbers::ln2_v<float> / 1200.0f;
        const auto kick = 0.3f * std::sqrt (hops), settle = 0.004f * hops;
        for (std::size_t k = 0; k < step.size(); ++k)
            if (peak[k] == k)
                wander[k] += random() * kick - wander[k] * settle;
        for (std::size_t k = 0; k < step.size(); ++k)
            step[k] = turn[peak[k]] + wander[peak[k]] * static_cast<float> (peak[k]) * cent;
    }

    void mix (Side& side, Bins bins, bool moving) noexcept
    {
        const auto blend = settings.blend, jitter = 0.9f * std::sqrt (hops);
        auto shaken = peak.size();   // no peak yet
        auto shake = 0.0f;
        for (std::size_t k = 0; k < bins.size(); ++k)
        {
            const auto level = std::abs (bins[k]);
            auto direction = level > 0.0f ? bins[k] / level : Complex { 1.0f, 0.0f };
            if (settings.motion != Motion::live)
            {
                if (moving)
                {
                    if (settings.motion == Motion::jitter && peak[k] != shaken)
                    {
                        shaken = peak[k];
                        shake = random() * jitter;
                    }
                    const auto turned = side.phase[k] + step[k] + shake;
                    constexpr auto circle = 2.0f * std::numbers::pi_v<float>;
                    side.phase[k] = turned - circle * std::round (turned / circle);
                }
                // Blended as directions, so a phase wrapping round can't flip the result.
                const Complex heldDirection { std::cos (side.phase[k]), std::sin (side.phase[k]) };
                const auto between = direction * (1.0f - blend) + heldDirection * blend;
                const auto length = std::abs (between);
                direction = length > 1.0e-6f ? between / length : heldDirection;
            }
            bins[k] = direction * (level * (1.0f - blend) + side.held[k] * blend);
        }
    }

    // -1 to 1.
    float random() noexcept
    {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return static_cast<float> (static_cast<double> (seed) / 2147483648.0 - 1.0);
    }

    Settings settings;
    float hops = 1.0f;
    bool wasFrozen = false;
    double preparedRate = 0.0;
    std::uint32_t seed = 123456789;
    std::array<Side, 2> sides;
    std::vector<Complex> turning;
    std::vector<float> energy, turn, wander, step;
    std::vector<std::size_t> peak;
};
}
