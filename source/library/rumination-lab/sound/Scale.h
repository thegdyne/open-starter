#pragma once

#include "Glide.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// Scales, and the quantiser that pulls any pitch onto one. Pitches are MIDI notes, 69 being A at 440 Hz; one between two notes
// is a fraction. A key is 0 to 11, from C.
namespace rumination
{
struct Scale
{
    const char* name;
    std::array<int, 7> steps;   // semitones from the root

    // Bright to dark, from MelodyMKR. Add to the end only: a saved project holds the number.
    static const Scale& of (int which) noexcept;

    // A place on the scale, counted from the root: 7 is the octave over it, -1 the note under it. In semitones.
    [[nodiscard]] int semitones (int place) const noexcept
    {
        const auto octave = place >= 0 ? place / 7 : (place - 6) / 7;
        return 12 * octave + steps[static_cast<std::size_t> (place - 7 * octave)];
    }
    // The note of the scale in this key that is nearest. Of two as near, the lower.
    [[nodiscard]] int nearest (double midi, int key) const noexcept
    {
        const auto root = key + 12 * static_cast<int> (std::floor ((midi - key) / 12.0));
        auto best = root;
        for (int place = 1; place <= 7; ++place)
            if (const auto note = root + semitones (place); std::abs (note - midi) < std::abs (best - midi))
                best = note;
        return best;
    }
};

inline constexpr std::array<Scale, 4> scales { {
    { "Mixolydian", { 0, 2, 4, 5, 7, 9, 10 } },
    { "Dorian", { 0, 2, 3, 5, 7, 9, 10 } },
    { "Minor", { 0, 2, 3, 5, 7, 8, 10 } },
    { "Phrygian", { 0, 1, 3, 5, 7, 8, 10 } },
} };
inline const Scale& Scale::of (int which) noexcept { return scales[static_cast<std::size_t> (std::clamp (which, 0, static_cast<int> (scales.size()) - 1))]; }

inline double hzOf (double midi) noexcept { return 440.0 * std::exp2 ((midi - 69.0) / 12.0); }
inline double midiOf (double hz) noexcept { return 69.0 + 12.0 * std::log2 (hz / 440.0); }

// Give it any moving pitch, an LFO's or a drift's, and it gives notes. It keeps the one it is on until another is clearly nearer, so
// a pitch resting between two doesn't chatter.
class Quantiser
{
public:
    static constexpr double margin = 0.15;   // semitones

    void set (int newKey, int newScale) noexcept
    {
        key = std::clamp (newKey, 0, 11);
        scale = newScale;
    }
    // The note, in MIDI. moved() says whether it is another than last time: a trigger, if one is wanted.
    int run (double midi) noexcept
    {
        hasMoved = false;
        if (! isSane (midi))
            return note;
        const auto& s = Scale::of (scale);
        const auto to = s.nearest (midi, key);
        const auto stillIn = started && s.nearest (note, key) == note;   // not after a change of key or scale
        if (to != note || ! started)
            if (! stillIn || std::abs (note - midi) > std::abs (to - midi) + margin)
            {
                note = to;
                hasMoved = started = true;
            }
        return note;
    }
    [[nodiscard]] bool moved() const noexcept { return hasMoved; }

private:
    int key = 0, scale = 2, note = 60;
    bool started = false, hasMoved = false;
};
}
