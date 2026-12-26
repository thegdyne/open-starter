#pragma once

#include "Frame.h"
#include "Glide.h"
#include "PatchGrid.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// A matrix mixer whose ins and outs can be changed, for sound and movement at once: PatchGrid.h, with sound able to go
// through it. What a knob does follows from what its column and row are patched to:
//
//   - A sound into a sound's way in: how much of it goes in. Any effect can feed any other, or itself.
//   - A sound into any other control: how far it moves it, by how loud it is.
//   - A movement into a sound's way in: it moves that way in's own level.
//   - A movement into any other control: it moves it.
//
// An effect hears the others' last sample, so a loop has no block of delay in it. What comes back from each is kept centred
// and never passes 1, so a loop can sing but not run away. Keep it to 4 columns and 4 rows: more is too much to follow, and
// 16 knobs are two banks of a controller's eight.
//
//   // The first soundCount of each carry sound. A target that does is the level of a way in, 0 to 1; the first is the output.
//   enum Source : std::size_t { input, echo, filter, soundCount, drift = soundCount, sourceCount };
//   enum Target : std::size_t { output, echoIn, filterIn, cutoff, targetCount };
//   using Mixer = rumination::MatrixMixer<sourceCount, targetCount, soundCount>;
//   Mixer mixer { travels };                          // as PatchGrid's
//
//   mixer.prepare (rate);
//   every tickSamples:  mixer.control (settings, signals);        // signals: the movements'; the sounds' it works out
//                       filter.set ({ mixer.value (cutoff) });
//   every sample:       mixer.arrives (input, in);
//                       const auto& into = mixer.mix();
//                       mixer.returns (echo, tape.tick (into[echoIn]));
//                       mixer.returns (filter, low.tick (into[filterIn]));
//                       out = Mixer::ceiling (into[output]);
//
// It allocates only in prepare. Its panel is vintage/patch-grid.js, with carries: "sound" on the same sources and targets.
namespace rumination
{
template <std::size_t sourceCount, std::size_t targetCount, std::size_t soundCount, std::size_t columnCount = 4, std::size_t rowCount = 4>
class MatrixMixer
{
    static_assert (soundCount <= sourceCount && soundCount <= targetCount);

public:
    using Grid = PatchGrid<sourceCount, targetCount, columnCount, rowCount>;
    using Settings = typename Grid::Settings;

    constexpr explicit MatrixMixer (const std::array<Travel, targetCount>& travels) noexcept : grid (travels) {}

    void prepare (double rate)
    {
        grid.prepare (rate / tickSamples);
        step = glideOver (0.01, rate);
        centre = glideOver (0.03, rate);
        fall = glideOver (0.15, rate);
        back = into = {};
        routes = sent = {};
        opened = loud = {};
        leans = {};
    }

    // looped is PatchGrid::follow's: this column's reading of a movement that is a pattern.
    void control (const Settings& settings, std::array<Signal, sourceCount> signals, std::array<double, columnCount> looped = {}) noexcept
    {
        for (std::size_t k = 0; k < soundCount; ++k)
            signals[k] = { loudness (k), 0.0, Signal::Shape::loop };

        // The knobs that pass sound are taken out of the movement.
        auto moves = settings;
        routes = {};
        for (std::size_t c = 0; c < columnCount; ++c)
        {
            const auto from = std::min (settings.sources[c], sourceCount - 1);
            if (from >= soundCount)
                continue;
            looped[c] = signals[from].now;   // two columns on one sound read it alike
            for (std::size_t r = 0; r < rowCount; ++r)
                if (const auto to = std::min (settings.targets[r], targetCount - 1); to < soundCount)
                {
                    routes[from][to] = std::min (1.0, routes[from][to] + moves.sends[c][r]);
                    moves.sends[c][r] = 0.0;
                }
        }
        grid.follow (moves, signals, looped);
        grid.move (moves);
    }

    // How far round a column is among those on the same source: where in a loop to read for it.
    static double partOf (const Settings& settings, std::size_t column) noexcept { return Grid::partOf (settings, column); }

    // A sound from outside, as it is.
    void arrives (std::size_t source, Frame x) noexcept { hear (source, { isSane (x.left) ? x.left : 0.0f, isSane (x.right) ? x.right : 0.0f }); }

    // What each sound target gets this sample, from what every sound was last.
    const std::array<Frame, soundCount>& mix() noexcept
    {
        into = {};
        for (std::size_t to = 0; to < soundCount; ++to)
        {
            opened[to] += (grid.value (to) - opened[to]) * step;
            for (std::size_t from = 0; from < soundCount; ++from)
            {
                auto& send = sent[from][to];
                send += (routes[from][to] - send) * step;
                const auto amount = static_cast<float> (send * opened[to]);
                into[to].left += back[from].left * amount;
                into[to].right += back[from].right * amount;
            }
        }
        return into;
    }

    // An effect's sound, centred and under the ceiling: it can go round again.
    void returns (std::size_t source, Frame x) noexcept
    {
        auto& lean = leans[source];
        const auto held = [this] (float v, double& middle) {
            const auto y = static_cast<double> (ceiling (v));
            middle += (y - middle) * centre;
            return static_cast<float> (y - middle);
        };
        hear (source, { held (x.left, lean[0]), held (x.right, lean[1]) });
    }

    // A sound as it last was, for whatever listens to it.
    const Frame& last (std::size_t source) const noexcept { return back[source]; }

    // Untouched up to 0.7, and never over 1.
    static float ceiling (float x) noexcept
    {
        const auto size = std::abs (x);
        return ! isSane (x) ? 0.0f : size <= 0.7f ? x : std::copysign (0.7f + 0.3f * std::tanh ((size - 0.7f) / 0.3f), x);
    }
    static Frame ceiling (Frame x) noexcept { return { ceiling (x.left), ceiling (x.right) }; }

    // Where a target is, for the sound and for the page, and what each column is sending: as PatchGrid's.
    double value (std::size_t target) const noexcept { return grid.value (target); }
    double place (std::size_t target) const noexcept { return grid.place (target); }
    const std::array<double, columnCount>& sending() const noexcept { return grid.sending(); }
    // How loud a sound is, 0 (-48 dB) to 1 (-6 dB).
    double loudness (std::size_t source) const noexcept { return std::clamp ((20.0 * std::log10 (loud[source] + 1.0e-6) + 48.0) / 42.0, 0.0, 1.0); }

private:
    void hear (std::size_t source, Frame x) noexcept
    {
        back[source] = x;
        const auto level = static_cast<double> (std::max (std::abs (x.left), std::abs (x.right)));
        loud[source] = std::max (level, loud[source] - loud[source] * fall);
    }

    Grid grid;
    std::array<Frame, soundCount> back {}, into {};
    std::array<std::array<double, soundCount>, soundCount> routes {}, sent {};
    std::array<double, soundCount> opened {}, loud {};
    std::array<std::array<double, 2>, soundCount> leans {};
    double step = 1.0, centre = 0.0, fall = 0.0;
};
}
