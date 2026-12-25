#pragma once

#include "Glide.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <vector>

namespace rumination
{
// A straight tube, open at the far end: the wave comes back from there upside down, a little weaker and duller. It has one
// vent, which lets the lowest wave out and leaves the next one up, a twelfth higher: a slipping lip, or a clarinet's upper
// notes. How it is driven is at the top of Reed.h. From Wind.
// Each block of controls: to() and run(). At the end of the block: settle().
class Tube
{
public:
    struct Settings
    {
        double keeps = 0.95;                  // how much comes back
        double dullHz = 2000.0;               // and how dull
        double ventHz = 420.0, vent = 0.6;    // below here the vent lets this much out
        double lowestHz = 50.0;               // the lowest note it has room for
    };

    // Makes room, so not from the audio thread.
    void prepare (double sampleRate, const Settings& chosen)
    {
        fast = sampleRate * fastSteps;
        set = chosen;
        // Never under 2048, though a low note needs less: a leap to a longer tube reads one step past the newest, which is the
        // oldest there is, so how much is kept is part of the sound (Wind's sketch has 2048).
        const auto needs = std::max (std::size_t { 2048 }, static_cast<std::size_t> (fast / (2.0 * set.lowestHz)) + 16);
        line.assign (std::bit_ceil (needs), 0.0);
        spare.assign (line.size(), 0.0);
        size = static_cast<int> (line.size());
        at = 0;
        length = lengthTo = wants = heardNow = dulled = home = low = vented = ventTo = 0.0;
        ring = rings = 0.0;
        glide = glideOver (0.011, fast);
        ventMoves = glideOver (0.0025, fast);
    }

    // How long it is to be, in seconds a wave: one over the note's hertz, times the instrument's own tuning. leaps: it changes
    // at once, for the bottom of a dip (Movement::jumps). Otherwise it slides, twice eased: a finger takes about 50 ms.
    void to (double secondsAWave, bool leaps) noexcept
    {
        wants = secondsAWave;
        if (length <= 0.0)
            length = lengthTo = wants;
        if (leaps)
        {
            refit (0.5 * fast * length, 0.5 * fast * wants);
            length = lengthTo = wants;
        }
    }

    // noteSize: how high the note is against the one it was measured on, and scaled the same as the reed has it.
    void run (double noteSize, double scaled, bool ventOpen) noexcept
    {
        dull = filterAt (set.dullHz * scaled, fast);
        lows = filterAt (set.ventHz * noteSize, fast);
        ventTo = ventOpen ? 1.0 : 0.0;
    }

    // What comes back to the near end. soaks: what the exciter takes of it (Reed::touch). leaks: what the fingers let out.
    double arriving (double soaks, double leaks) noexcept
    {
        lengthTo += (wants - lengthTo) * glide;
        length += (lengthTo - length) * glide;
        heardNow = between (line, static_cast<double> (at) - 0.5 * fast * length + static_cast<double> (size));
        dulled += (heardNow - dulled) * dull;
        home = -(set.keeps - soaks - leaks) * dulled;
        low += (home - low) * lows;
        vented += (ventTo - vented) * ventMoves;
        home -= vented * set.vent * low;
        return home;
    }
    void put (double added) noexcept
    {
        line[index (at)] = home + added;
        at = (at + 1) & (size - 1);
    }

    void count() noexcept { ring += std::abs (dulled); }   // once a sample
    void settle (int samples) noexcept
    {
        const auto mean = ring / samples;
        rings += (mean - rings) * (mean > rings ? 0.3 : 0.12);
        ring = 0.0;
    }

    double heard() const noexcept { return heardNow; }    // the wave at the open end
    double ringing() const noexcept { return rings; }     // how much is going round

private:
    std::size_t index (int place) const noexcept { return static_cast<std::size_t> (place & (size - 1)); }

    // The wave between its steps: a curve through the four nearest.
    double between (const std::vector<double>& wave, double back) const noexcept
    {
        const auto whole = std::floor (back), f = back - whole;
        const auto k = static_cast<int> (whole);
        const auto a = wave[index (k - 1)], b = wave[index (k)], d = wave[index (k + 1)], e = wave[index (k + 2)];
        return b + 0.5 * f * (d - a + f * (2.0 * a - 5.0 * b + 4.0 * d - e + f * (3.0 * (b - d) + e - a)));
    }

    // A leap. The wave in the tube is handed over to the new length, stretched or squeezed to fit it, so the note goes on
    // without sliding through the ones between and without starting again. Two tubes at once, one fading into the other,
    // was tried: they cancel, and blown hard the reed shuts.
    void refit (double from, double toSteps) noexcept
    {
        std::copy (line.begin(), line.end(), spare.begin());
        const auto far = static_cast<int> (std::ceil (toSteps)) + 6;
        for (int j = 0; j <= far; ++j)
            line[index (at - 1 - j)] = between (spare, static_cast<double> (at - 1) - j * from / toSteps + static_cast<double> (size));
    }

    Settings set;
    std::vector<double> line = std::vector<double> (2048), spare = std::vector<double> (2048);
    int size = 2048, at = 0;
    double fast = 96000.0, length = 0.0, lengthTo = 0.0, wants = 0.0, glide = 0.0;
    double heardNow = 0.0, dulled = 0.0, dull = 0.0, home = 0.0;
    double low = 0.0, lows = 0.0, vented = 0.0, ventTo = 0.0, ventMoves = 0.0;
    double ring = 0.0, rings = 0.0;
};
}
