#pragma once

#include "Params.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// The patchable grid's controls in a capsule (sound/PatchGrid.h in Rumination Lab's library): reads them, and does its
// buttons, so they work from a controller with the window closed. From Sine of Our Times.
//
//   - Reset puts every knob in the grid, what its columns and rows are patched to, and Coupling back where they start.
//   - Example does the same, then sets the knobs to a pattern to start from. It leaves Coupling, unless it is nearly at 0.
//   - A column's button steps it to the next source. In a matrix mixer (sound/MatrixMixer.h), a knob that then passes sound where
//     it moved a control, or the other way round, goes back to 0. Give its soundCount as .sounds.
// A row's button needs the window open: it waits for the control the row should move, which is the page's to see.
//
// In the capsule, with 4 columns and 5 rows:
//
//   inline constexpr params::Patch<4, 5> patch {
//       .knobs = { { { &param::col1Row1, ... }, ... } },      .sources = { &param::col1Source, ... },
//       .targets = { &param::row1Target, ... },               .nextSource = { &param::col1Patch, ... },
//       .patchRow = { &param::row1Patch, ... },               .reset = &param::webReset,
//       .example = &param::webExample,                        .pattern = { { { 0.5f, ... }, ... } },   // 0 to 1
//       .coupling = &param::coupling };                       // example and coupling can be left out
//
// Where the grid's own knobs have small knobs (PatchGrid::Settings::sendDirect), give those too: .amounts, -1 to 1, and .movedBy, whose
// first place is Nothing and the next the source at .firstMover. Reset lets go of them, and so does a knob whose job changes.
//
//   static constexpr auto notSaved = params::withPatch (std::array { param::fine.id }, patch);
//   params::PatchButtons<4, 5> patchButtons { patch };
//   read:      patch.read (get, settings.grid);                 // a PatchGrid::Settings: all but its set
//              settings.patch = params::PatchButtons<4, 5>::read (patch, get);
//   prepare:   patchButtons.start (settings.patch);             // held down now isn't a press
//   process:   patchButtons.take (settings.patch);              // once a block
//   takeMoves: patchButtons.moves (out);
namespace params
{
template <std::size_t columns, std::size_t rows>
struct Patch
{
    std::array<std::array<const FloatParameter*, rows>, columns> knobs {};
    std::array<const SteppedParameter*, columns> sources {};
    std::array<const SteppedParameter*, rows> targets {};
    std::array<const BoolParameter*, columns> nextSource {};
    std::array<const BoolParameter*, rows> patchRow {};
    const BoolParameter* reset = nullptr;
    const BoolParameter* example = nullptr;
    std::array<std::array<float, rows>, columns> pattern {};
    const FloatParameter* coupling = nullptr;
    std::array<std::array<const FloatParameter*, rows>, columns> amounts {};
    std::array<std::array<const SteppedParameter*, rows>, columns> movedBy {};
    int firstMover = 0;
    int sounds = 0;   // how many of the first sources and targets carry sound

    template <typename Get>
    static int indexOf (Get&& get, const SteppedParameter& choice) noexcept
    {
        return std::clamp (static_cast<int> (std::lround (get (choice))), 0, choice.count - 1);
    }

    static float between (const FloatParameter& knob, float part) noexcept { return knob.minimum + part * (knob.maximum - knob.minimum); }

    // The knobs as 0 to 1, and what each column and row is patched to.
    template <typename Get, typename Grid>
    void read (Get&& get, Grid& grid) const noexcept
    {
        for (std::size_t column = 0; column < columns; ++column)
        {
            for (std::size_t row = 0; row < rows; ++row)
            {
                const auto& knob = *knobs[column][row];
                grid.sends[column][row] = static_cast<double> ((get (knob) - knob.minimum) / (knob.maximum - knob.minimum));
                if (amounts[column][row] == nullptr || movedBy[column][row] == nullptr)
                    continue;
                const auto by = indexOf (get, *movedBy[column][row]);
                grid.sendDirect[column][row] = { by > 0 ? static_cast<double> (get (*amounts[column][row])) : 0.0, static_cast<std::size_t> (std::max (0, firstMover + by - 1)) };
            }
            grid.sources[column] = static_cast<std::size_t> (indexOf (get, *sources[column]));
        }
        for (std::size_t row = 0; row < rows; ++row)
            grid.targets[row] = static_cast<std::size_t> (indexOf (get, *targets[row]));
    }
};

template <std::size_t columns, std::size_t rows>
class PatchButtons
{
public:
    // Which buttons are down, and what Example and the columns' buttons go by.
    struct Pressed
    {
        std::array<bool, columns> next {};
        std::array<int, columns> sources {};
        std::array<int, rows> targets {};
        bool reset = false, example = false, couplingLow = false;
    };

    constexpr explicit PatchButtons (const Patch<columns, rows>& patch) noexcept : list (patch) {}

    template <typename Get>
    static Pressed read (const Patch<columns, rows>& list, Get&& get) noexcept
    {
        Pressed down;
        for (std::size_t column = 0; column < columns; ++column)
        {
            down.next[column] = get (*list.nextSource[column]) >= 0.5f;
            down.sources[column] = Patch<columns, rows>::indexOf (get, *list.sources[column]);
        }
        for (std::size_t row = 0; row < rows; ++row)
            down.targets[row] = Patch<columns, rows>::indexOf (get, *list.targets[row]);
        down.reset = list.reset != nullptr && get (*list.reset) >= 0.5f;
        down.example = list.example != nullptr && get (*list.example) >= 0.5f;
        down.couplingLow = list.coupling != nullptr && get (*list.coupling) < Patch<columns, rows>::between (*list.coupling, 0.05f);
        return down;
    }

    void start (const Pressed& down) noexcept
    {
        held = down;
        resetNext = exampleNext = false;
        stepNext = {};
    }

    void take (const Pressed& down) noexcept
    {
        resetNext = resetNext || (down.reset && ! held.reset);
        exampleNext = exampleNext || (down.example && ! held.example);
        for (std::size_t column = 0; column < columns; ++column)
            if (down.next[column] && ! held.next[column])
            {
                stepNext[column] = true;
                stepTo[column] = (down.sources[column] + 1) % list.sources[column]->count;
            }
        held = down;
    }

    // What to move since the last call, as out (parameter, value) in its own units.
    template <typename Out>
    void moves (Out&& out) noexcept
    {
        if (resetNext || exampleNext)
        {
            for (const auto* choice : list.sources)
                out (*choice, static_cast<float> (choice->defaultIndex));
            for (const auto* choice : list.targets)
                out (*choice, static_cast<float> (choice->defaultIndex));
            for (std::size_t column = 0; column < columns; ++column)
                for (std::size_t row = 0; row < rows; ++row)
                {
                    const auto& knob = *list.knobs[column][row];
                    out (knob, exampleNext ? Patch<columns, rows>::between (knob, list.pattern[column][row]) : knob.defaultValue);
                    letGo (column, row, out);
                }
            if (list.coupling != nullptr && (resetNext || held.couplingLow))
                out (*list.coupling, list.coupling->defaultValue);
        }
        resetNext = exampleNext = false;
        for (std::size_t column = 0; column < columns; ++column)
            if (stepNext[column])
            {
                stepNext[column] = false;
                out (*list.sources[column], static_cast<float> (stepTo[column]));
                if ((stepTo[column] < list.sounds) != (held.sources[column] < list.sounds))
                    for (std::size_t row = 0; row < rows; ++row)
                        if (held.targets[row] < list.sounds)
                        {
                            out (*list.knobs[column][row], list.knobs[column][row]->minimum);
                            letGo (column, row, out);
                        }
            }
    }

private:
    template <typename Out>
    void letGo (std::size_t column, std::size_t row, Out&& out) const noexcept
    {
        if (list.amounts[column][row] != nullptr)
            out (*list.amounts[column][row], 0.0f);
        if (list.movedBy[column][row] != nullptr)
            out (*list.movedBy[column][row], 0.0f);
    }

    Patch<columns, rows> list;
    Pressed held;
    bool resetNext = false, exampleNext = false;
    std::array<bool, columns> stepNext {};
    std::array<int, columns> stepTo {};
};

// A capsule's notSaved: its other ids, then each of the grid's buttons. For a grid with both Reset and Example.
template <std::size_t others, std::size_t columns, std::size_t rows>
constexpr std::array<const char*, others + columns + rows + 2> withPatch (const std::array<const char*, others>& ids, const Patch<columns, rows>& patch) noexcept
{
    std::array<const char*, others + columns + rows + 2> all {};
    std::size_t at = 0;
    for (const auto* id : ids)
        all[at++] = id;
    for (const auto* button : patch.nextSource)
        all[at++] = button->id;
    for (const auto* button : patch.patchRow)
        all[at++] = button->id;
    all[at++] = patch.reset->id;
    all[at++] = patch.example->id;
    return all;
}
}
