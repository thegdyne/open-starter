#pragma once

#include "Frame.h"
#include "Glide.h"
#include "PatchGrid.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

// A matrix mixer whose ins and outs can be changed, for sound and movement at once: PatchGrid.h, with sound able to go
// through it. What a knob does follows from what its column and row are patched to:
//
//   - A sound into a sound's way in: how much of it goes in. Any effect can feed any other, or itself.
//   - A sound into any other control: how far it moves it, by how loud it is.
//   - A movement into a sound's way in: it moves that way in's own level.
//   - A movement into any other control: it moves it.
//   - The small knob beside a dial (Settings::direct): one source moves that dial, with no column or row used up.
//   - The small knob beside one of the grid's knobs (Settings::sendDirect): one source opens and closes that send. It keeps up
//     with a fast LFO, and still counts as patched while it is shut, so what is held back to meet it doesn't shift.
//
// An effect hears the others' last sample, so a loop has no block of delay in it. What comes back from each is kept centred
// and never passes 1, so a loop can sing but not run away. Keep it to 4 columns and 4 rows: more is too much to follow, and
// 16 knobs are two banks of a controller's eight.
//
// Many effects are a little late (their latencySamples), and two copies of a sound a millisecond apart cancel: mixed with a
// filter as late as that, the dry sound lost 30 dB at 500 Hz. So give it each effect's lateness, and wherever paths meet it
// holds back the early ones, whichever order the effects are patched in. An echo or a frozen loop is in a time of its own
// (ownTime). A loop can't be lined up with itself, and is left as it is. All that comes out is latencySamples() late, always.
//
//   // The first soundCount of each carry sound. A target that does is the level of a way in, 0 to 1. The first
//   // source is the sound from outside and the first target the output; after that an effect has the same place in both.
//   enum Source : std::size_t { input, echo, filter, soundCount, drift = soundCount, sourceCount };
//   enum Target : std::size_t { output, echoIn, filterIn, cutoff, targetCount };
//   using Mixer = rumination::MatrixMixer<sourceCount, targetCount, soundCount>;
//   Mixer mixer { travels, { 0, Mixer::ownTime, Filter::latencySamples } };      // PatchGrid's, and how late each sound is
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

    static constexpr int ownTime = -1;

    // lateness: each sound's own, in samples, in Source's order.
    constexpr explicit MatrixMixer (const std::array<Travel, targetCount>& travels, const std::array<int, soundCount>& lateness = {}) noexcept
        : grid (travels), late (lateness)
    {
    }

    // How late the output is, whatever is patched. An effect is heard one sample after it is given its sound.
    constexpr int latencySamples() const noexcept
    {
        auto all = 0;
        for (std::size_t k = 1; k < soundCount; ++k)
            all += late[k] == ownTime ? 0 : late[k] + 1;
        return all;
    }

    void prepare (double rate)
    {
        grid.prepare (rate / tickSamples);
        step = glideOver (0.01, rate);
        quick = glideOver (0.002, rate);
        centre = glideOver (0.03, rate);
        fall = glideOver (0.15, rate);
        back = into = {};
        past.assign (static_cast<std::size_t> (latencySamples() + 1), {});
        pastAt = 0;
        taps = {};
        blend = 1.0 / std::max (1.0, 0.01 * rate);
        routes = sent = {};
        isPatched = isMoved = {};
        opened = loud = {};
        leans = {};
    }

    // looped is PatchGrid::follow's: this column's reading of a movement that is a pattern.
    void control (const Settings& settings, std::array<Signal, sourceCount> signals, std::array<double, columnCount> looped = {}) noexcept
    {
        for (std::size_t k = 0; k < soundCount; ++k)
            signals[k] = { loudness (k), 0.0, Signal::Shape::loop };

        for (std::size_t c = 0; c < columnCount; ++c)
            if (const auto from = std::min (settings.sources[c], sourceCount - 1); from < soundCount)
                looped[c] = signals[from].now;   // two columns on one sound read it alike
        grid.follow (settings, signals, looped);

        // The knobs that pass sound are taken out of the movement.
        auto moves = settings;
        routes = {};
        isPatched = isMoved = {};
        for (std::size_t c = 0; c < columnCount; ++c)
            for (std::size_t r = 0; r < rowCount; ++r)
            {
                const auto from = std::min (settings.sources[c], sourceCount - 1), to = std::min (settings.targets[r], targetCount - 1);
                knobs[c][r] = grid.send (settings, c, r);
                if (from >= soundCount || to >= soundCount)
                    continue;
                const auto hasMover = settings.sendDirect[c][r].amount != 0.0;
                routes[from][to] = std::min (1.0, routes[from][to] + knobs[c][r]);
                isPatched[from][to] = isPatched[from][to] || hasMover || knobs[c][r] > 0.0;
                isMoved[from][to] = isMoved[from][to] || hasMover;
                moves.sends[c][r] = 0.0;
                moves.sendDirect[c][r] = {};
            }
        grid.move (moves);
        lineUp();
    }

    // How far round a column is among those on the same source: where in a loop to read for it.
    static double partOf (const Settings& settings, std::size_t column) noexcept { return Grid::partOf (settings, column); }

    // A sound from outside, as it is.
    void arrives (std::size_t source, Frame x) noexcept { hear (source, { isSane (x.left) ? x.left : 0.0f, isSane (x.right) ? x.right : 0.0f }); }

    // What each sound target gets this sample, from what every sound was last. After arrives, once a sample.
    const std::array<Frame, soundCount>& mix() noexcept
    {
        into = {};
        pastAt = (pastAt + 1) % past.size();
        past[pastAt] = back;
        for (std::size_t to = 0; to < soundCount; ++to)
        {
            opened[to] += (grid.value (to) - opened[to]) * step;
            for (std::size_t from = 0; from < soundCount; ++from)
            {
                auto& send = sent[from][to];
                send += (routes[from][to] - send) * (isMoved[from][to] ? quick : step);
                const auto amount = static_cast<float> (send * opened[to]);
                const auto x = read (from, taps[from][to]);
                into[to].left += x.left * amount;
                into[to].right += x.right * amount;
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
    // Where each of the grid's knobs is, with what its small knob does to it: [column][row].
    const std::array<std::array<double, rowCount>, columnCount>& sends() const noexcept { return knobs; }
    // How loud a sound is, 0 (-48 dB) to 1 (-6 dB).
    double loudness (std::size_t source) const noexcept { return std::clamp ((20.0 * std::log10 (loud[source] + 1.0e-6) + 48.0) / 42.0, 0.0, 1.0); }

private:
    // How far behind a route reads. Patched anew, it blends from the old place to the new one.
    struct Tap
    {
        std::size_t now = 0, was = 0;
        double blended = 1.0;
    };
    Frame read (std::size_t from, Tap& tap) noexcept
    {
        const auto behind = [&] (std::size_t by) -> const Frame& { return past[(pastAt + past.size() - by) % past.size()][from]; };
        const auto& x = behind (tap.now);
        if (tap.blended >= 1.0)
            return x;
        tap.blended = std::min (1.0, tap.blended + blend);
        const auto& old = behind (tap.was);
        const auto part = static_cast<float> (tap.blended);
        return { old.left + (x.left - old.left) * part, old.right + (x.right - old.right) * part };
    }

    // How late a sound is as it leaves its effect, and as everything meets at a way in, along the longest way there. visiting is
    // the effects already on the way, so a loop is gone round once.
    int leaves (std::size_t source, unsigned visiting) const noexcept
    {
        return source == 0 || late[source] == ownTime ? 0 : meets (source, visiting) + late[source] + 1;
    }
    int meets (std::size_t target, unsigned visiting) const noexcept
    {
        if (target == 0)
            return latencySamples();
        auto latest = 0;
        visiting |= 1u << target;
        for (std::size_t from = 0; from < soundCount; ++from)
            if (isPatched[from][target] && (visiting & (1u << from)) == 0)
                latest = std::max (latest, leaves (from, visiting));
        return latest;
    }
    void lineUp() noexcept
    {
        for (std::size_t from = 0; from < soundCount; ++from)
            for (std::size_t to = 0; to < soundCount; ++to)
            {
                if (! isPatched[from][to])
                    continue;
                auto& tap = taps[from][to];
                const auto wanted = static_cast<std::size_t> (std::clamp (meets (to, 0) - leaves (from, 0), 0, latencySamples()));
                if (wanted == tap.now || tap.blended < 1.0)
                    continue;
                tap.was = tap.now;
                tap.now = wanted;
                tap.blended = sent[from][to] < 1.0e-4 ? 1.0 : 0.0;
            }
    }

    void hear (std::size_t source, Frame x) noexcept
    {
        back[source] = x;
        const auto level = static_cast<double> (std::max (std::abs (x.left), std::abs (x.right)));
        loud[source] = std::max (level, loud[source] - loud[source] * fall);
    }

    Grid grid;
    std::array<int, soundCount> late {};
    std::vector<std::array<Frame, soundCount>> past { 1 };   // every sound, for as long as anything is held back
    std::array<std::array<Tap, soundCount>, soundCount> taps {};
    std::size_t pastAt = 0;
    double blend = 1.0;
    std::array<Frame, soundCount> back {}, into {};
    std::array<std::array<double, soundCount>, soundCount> routes {}, sent {};
    std::array<std::array<bool, soundCount>, soundCount> isPatched {}, isMoved {};   // a send that a mover has is patched even while it is shut
    std::array<std::array<double, rowCount>, columnCount> knobs {};
    std::array<double, soundCount> opened {}, loud {};
    std::array<std::array<double, 2>, soundCount> leans {};
    double step = 1.0, quick = 1.0, centre = 0.0, fall = 0.0;
};
}
