#pragma once

#include "Glide.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

// The patchable modulation grid, from Sine of Our Times. A few columns are what moves and a few rows are what gets moved,
// with a knob from 0 to 1 where they cross. Any column can follow any of the instrument's sources, and any row can move any
// of its targets. It carries movement, never sound. Its panel is vintage/patch-grid.js.
//
//   - Columns on the same source are spread evenly round the circle, so they never move alike: two are at 0 and 180
//     degrees, three at 0, 120 and 240, four at 0, 90, 180 and 270.
//   - Rows on the same target add up.
//   - Coupling, if the instrument has it, is how much of the grid is at work. It can be a target too, but only moves as far
//     as its own setting lets it, so at 0 everything stays exactly where it is set.
//   - A target can also be moved without the grid: Settings::direct is the small knob beside its dial, with one source and
//     how far, -1 to 1. It adds to what the grid does. Its page is vintage/small-knobs.js.
//   - Each of the grid's own knobs can have a small knob too, Settings::sendDirect: a source then turns that knob up or down
//     from where it is set, so one can open and close several sends with no column used up. send() is where a knob is now.
//
// In the instrument:
//
//   enum Source : std::size_t { fromDrift, fromInput, sourceCount };
//   enum Target : std::size_t { toPitch, toFold, toCoupling, targetCount };
//   inline constexpr std::array<rumination::Travel, targetCount> travels { { ... } };   // in Target's order
//   using Grid = rumination::PatchGrid<sourceCount, targetCount, 4, 5>;
//   Grid grid { travels, toCoupling };                // or without the second for no Coupling
//
//   grid.prepare (blocks a second);
//   each block:  grid.follow (settings, signals);     // signals: a Signal for each source
//                grid.move (settings);
//   then grid.value (toPitch) is where Pitch is now, in its own units.
//
// It makes no sound and allocates only in prepare.
namespace rumination
{
// A target's range and its dial's curve, and how far it goes when pushed fully: in octaves (up and down by the same ratio),
// or, with octaves at 0, as a share of its range. low and high are how far the sound lets it go, which can be past the dial.
struct Travel
{
    double min = 0.0, max = 1.0, skew = 1.0, octaves = 0.0, share = 0.5, low = 0.0, high = 1.0;
};

// What a source is doing now, -1 to 1, and how it is seen from further round the circle.
struct Signal
{
    enum class Shape
    {
        plain,    // it has no cycle: 180 degrees is it upside down, and 90 is it 0.3 s behind
        circle,   // it goes round: aside is it a quarter turn on (a sine's cosine; for a chaos, planeOf in Modulation.h gives both)
        loop      // it is a pattern: the instrument reads it from partOf's place for each column, and gives those to follow
    };
    double now = 0.0, aside = 0.0;
    Shape shape = Shape::plain;
    // Then how much of it is sent, -1 to 1, below 0 upside down, and what is added: the whole swing moved up or down.
    double amount = 1.0, offset = 0.0;
};

template <std::size_t sourceCount, std::size_t targetCount, std::size_t columnCount, std::size_t rowCount>
class PatchGrid
{
public:
    static constexpr std::size_t none = targetCount;

    // The small knob beside a target's dial: how far, -1 to 1 (below 0 upside down), and what moves it. At 0 it isn't there.
    struct Direct
    {
        double amount = 0.0;
        std::size_t source = 0;
    };

    // The controls as set. An instrument's defaults for sources and targets are its own to give.
    struct Settings
    {
        std::array<double, targetCount> set {};                              // each target's own control, in its own units
        std::array<std::array<double, rowCount>, columnCount> sends {};      // the knobs, 0 to 1
        std::array<std::size_t, columnCount> sources {};                     // what each column follows
        std::array<std::size_t, rowCount> targets {};                        // what each row moves
        std::array<Direct, targetCount> direct {};                           // the small knobs, one to a target
        std::array<std::array<Direct, rowCount>, columnCount> sendDirect {}; // and one to each of the grid's knobs
    };

    constexpr explicit PatchGrid (const std::array<Travel, targetCount>& targetTravels, std::size_t couplingTarget = none) noexcept
        : travels (targetTravels), coupling (couplingTarget)
    {
    }

    // blocksPerSecond: how often follow and move are called.
    void prepare (double blocksPerSecond)
    {
        const auto length = static_cast<std::size_t> (std::max (1L, std::lround (0.3 * blocksPerSecond)));
        for (auto& past : behind)
            past.assign (length, 0.0);
        behindAt = 0;
        columns.fill (0.0);
        levels.fill (0.0);
        pushes.fill (0.0);
        weights.fill (0.0);
    }

    // How far round the circle a column is, 0 to 1. For a loop: where in it to read for this column.
    static double partOf (const Settings& s, std::size_t column) noexcept
    {
        auto same = 0, before = 0;
        for (std::size_t k = 0; k < columnCount; ++k)
            if (s.sources[k] == s.sources[column])
            {
                ++same;
                before += k < column ? 1 : 0;
            }
        return static_cast<double> (before) / static_cast<double> (same);
    }

    // What each column is sending. looped: for each column, its reading of a loop source, used only while it follows one.
    void follow (const Settings& s, const std::array<Signal, sourceCount>& signals, const std::array<double, columnCount>& looped = {}) noexcept
    {
        const auto remembers = ! behind[0].empty();
        if (remembers)
            behindAt = (behindAt + 1) % behind[0].size();
        for (std::size_t column = 0; column < columnCount; ++column)
        {
            const auto source = std::min (s.sources[column], sourceCount - 1);
            const auto& signal = signals[source];
            const auto part = partOf (s, column);
            auto sent = signal.now;
            if (part > 0.0)
            {
                if (signal.shape == Signal::Shape::loop)
                    sent = looped[column];
                else
                {
                    const auto aside = signal.shape == Signal::Shape::circle ? signal.aside : remembers ? behind[source][behindAt] : 0.0;
                    sent = signal.now * std::cos (turn * part) + aside * std::sin (turn * part);
                }
            }
            sent = sent * signal.amount + signal.offset;
            columns[column] = isSane (sent) ? std::clamp (sent, -1.0, 1.0) : 0.0;
        }
        for (std::size_t k = 0; k < sourceCount; ++k)
        {
            const auto sent = signals[k].now * signals[k].amount + signals[k].offset;
            levels[k] = isSane (sent) ? std::clamp (sent, -1.0, 1.0) : 0.0;
        }
        if (remembers)
            for (std::size_t k = 0; k < sourceCount; ++k)
                behind[k][behindAt] = isSane (signals[k].now) ? signals[k].now : 0.0;
    }

    // Where one of the grid's knobs is, with what its small knob does to it, 0 to 1. After follow. Untouched, it is exactly as set.
    double send (const Settings& s, std::size_t column, std::size_t row) const noexcept
    {
        const auto& small = s.sendDirect[column][row];
        if (small.amount == 0.0)
            return s.sends[column][row];
        const auto most = coupling < targetCount ? s.set[coupling] : 1.0;
        return std::clamp (s.sends[column][row] + small.amount * levels[std::min (small.source, sourceCount - 1)] * most, 0.0, 1.0);
    }

    // Where that takes every target.
    void move (const Settings& s) noexcept
    {
        pushes.fill (0.0);
        weights.fill (0.0);
        for (std::size_t row = 0; row < rowCount; ++row)
        {
            const auto target = std::min (s.targets[row], targetCount - 1);
            for (std::size_t column = 0; column < columnCount; ++column)
            {
                const auto knob = send (s, column, row);
                pushes[target] += knob * columns[column];
                weights[target] += knob;
            }
        }
        const auto nudge = [&] (std::size_t target, double most) {
            const auto& small = s.direct[target];
            if (small.amount == 0.0)
                return;
            pushes[target] += small.amount * levels[std::min (small.source, sourceCount - 1)] * most;
            weights[target] += std::abs (small.amount) * most;
        };
        if (coupling < targetCount)
        {
            nudge (coupling, 1.0);
            const auto set = s.set[coupling], amount = std::clamp (set + travels[coupling].share * set * pushes[coupling], 0.0, 1.0);
            for (std::size_t i = 0; i < targetCount; ++i)
            {
                pushes[i] *= i == coupling ? set : amount;
                weights[i] *= i == coupling ? set : amount;
            }
        }
        // The small knobs go as far as Coupling is set, not as far as it has been moved, so each keeps its own reach.
        for (std::size_t i = 0; i < targetCount; ++i)
            if (i != coupling)
                nudge (i, coupling < targetCount ? s.set[coupling] : 1.0);
        for (std::size_t i = 0; i < targetCount; ++i)
        {
            const auto& t = travels[i];
            const auto moved = t.octaves > 0.0 ? s.set[i] * std::exp2 (pushes[i] * t.octaves) : s.set[i] + pushes[i] * t.share * (t.max - t.min);
            values[i] = std::clamp (moved, t.low, t.high);
        }
    }

    // A target now, in its own units, and in its dial's own travel, 0 to 1, for the page.
    double value (std::size_t target) const noexcept { return values[target]; }
    double place (std::size_t target) const noexcept
    {
        const auto& t = travels[target];
        return std::pow (std::clamp ((values[target] - t.min) / (t.max - t.min), 0.0, 1.0), t.skew);
    }
    // How hard a target is pushed, and how far its knobs are turned up: for one that isn't a dial (Rises, Steps).
    double push (std::size_t target) const noexcept { return pushes[target]; }
    double weight (std::size_t target) const noexcept { return weights[target]; }
    // What each column is sending, -1 to 1, for the page.
    const std::array<double, columnCount>& sending() const noexcept { return columns; }

    // Whether anything is turned up into a target, so what is costly or late can be left out while nothing is.
    bool reaches (const Settings& s, std::size_t target) const noexcept
    {
        if (coupling < targetCount && s.set[coupling] <= 0.0)
            return false;
        if (s.direct[target].amount != 0.0)
            return true;
        for (std::size_t row = 0; row < rowCount; ++row)
            if (s.targets[row] == target)
                for (std::size_t column = 0; column < columnCount; ++column)
                    if (s.sends[column][row] > 0.0 || s.sendDirect[column][row].amount != 0.0)
                        return true;
        return false;
    }

private:
    static constexpr double turn = 6.283185307179586;

    std::array<Travel, targetCount> travels;
    std::size_t coupling;
    std::array<std::vector<double>, sourceCount> behind;   // the last 0.3 s of each source
    std::size_t behindAt = 0;
    std::array<double, columnCount> columns {};
    std::array<double, sourceCount> levels {};   // each source as it is sent, for the small knobs
    std::array<double, targetCount> pushes {}, weights {}, values {};
};

// A target that is hit, not turned (Strike): a hit each time the push on it rises, then not again until it has fallen back.
// It goes by the last peak and dip, not a fixed level, so words close together all count. The knobs set how hard, not how often.
class Rises
{
public:
    // Give it the grid's push and weight each block. How hard it is hit, 0.3 to 1, or 0 for no hit.
    double tick (double push, double weight) noexcept
    {
        if (weight <= 0.01)
            return 0.0;
        const auto drives = push / weight;
        turnedAt = ready ? std::min (turnedAt, drives) : std::max (turnedAt, drives);
        if (! ready && drives < turnedAt - 0.2)
        {
            ready = true;
            turnedAt = drives;
        }
        else if (ready && drives > turnedAt + 0.25)
        {
            ready = false;
            turnedAt = drives;
            return std::min (1.0, 0.3 + 0.7 * weight);
        }
        return 0.0;
    }

private:
    double turnedAt = 0.0;
    bool ready = true;
};

// A target that is a switch (a reverb's type): it goes to another position once it is well past halfway there, so it
// doesn't flicker between two. With nothing pushing it, it is where it is set.
class Steps
{
public:
    int tick (double set, double value, double push) noexcept
    {
        if (at < 0 || std::abs (push) < 1.0e-9)
            at = static_cast<int> (std::lround (set));
        else if (std::abs (value - static_cast<double> (at)) > 0.6)
            at = static_cast<int> (std::lround (value));
        return at;
    }

private:
    int at = -1;
};
}
