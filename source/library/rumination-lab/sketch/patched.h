#pragma once

#include "../sound/Filter.h"
#include "../sound/Freeze.h"
#include "../sound/Lorenz.h"
#include "../sound/PatchGrid.h"
#include "../sound/TapeEcho.h"

// The sketch patched.html: one patchable grid for sound and movement. Where a sound column crosses a sound input, the knob
// is how much of that sound goes in. Everywhere else it moves the row's control, as in PatchGrid.h: a sound moves it by how
// loud it is. An effect hears the others' last sample, so a loop has no block of delay in it.
namespace rumination
{
class Patched
{
public:
    enum Source : std::size_t { input, echo, filter, freeze, drift, sourceCount };
    enum Target : std::size_t { output, echoIn, filterIn, freezeIn, echoTime, echoRepeats, echoSpring, cutoff, resonance, drive, size, pitch, speed, targetCount };
    static constexpr std::size_t sounds = 4;   // the first four of each carry sound
    static constexpr std::size_t columns = 4, rows = 4;
    using Grid = PatchGrid<sourceCount, targetCount, columns, rows>;

    struct Settings
    {
        Grid::Settings grid;
        int filterType = 0;
        bool frozen = false;
    };

    void prepare (double newRate)
    {
        rate = newRate;
        tape.prepare (rate);
        low.prepare (rate);
        loop.prepare (rate, 4.0, 2);
        grid.prepare (rate / tickSamples);
        step = glideOver (0.01, rate);
        centre = glideOver (0.03, rate);
        fall = glideOver (0.15, rate);
        for (int i = 0; i < 60000; ++i)   // swinging already: near its start it hardly moves
            chaos.advance (0.001, 1.0);
    }
    void set (const Settings& s) noexcept { settings = s; }

    Frame tick (Frame in) noexcept
    {
        if (left-- <= 0)
        {
            left = tickSamples - 1;
            control();
        }
        std::array<Frame, sounds> into {};
        back[input] = in;
        for (std::size_t to = 0; to < sounds; ++to)
        {
            opened[to] += (static_cast<double> (grid.value (to)) - opened[to]) * step;
            for (std::size_t from = 0; from < sounds; ++from)
            {
                auto& send = now[from][to];
                send += (routes[from][to] - send) * step;
                const auto amount = static_cast<float> (send * opened[to]);
                into[to].left += back[from].left * amount;
                into[to].right += back[from].right * amount;
            }
        }
        back[echo] = held (0, tape.tick (into[echoIn]));
        back[filter] = held (1, low.tick (into[filterIn]));
        back[freeze] = held (2, loop.tick (into[freezeIn]));
        for (std::size_t k = 0; k < sounds; ++k)
        {
            const auto level = static_cast<double> (std::max (std::abs (back[k].left), std::abs (back[k].right)));
            loud[k] = std::max (level, loud[k] - loud[k] * fall);
        }
        return { ceiling (into[output].left), ceiling (into[output].right) };
    }

    const Grid& where() const noexcept { return grid; }
    double loudness (std::size_t k) const noexcept { return std::clamp ((20.0 * std::log10 (loud[k] + 1e-6) + 48.0) / 42.0, 0.0, 1.0); }
    double wander() const noexcept { return static_cast<double> (chaos.sources()[0]); }
    double sending (std::size_t column) const noexcept { return grid.sending()[column]; }

private:
    static bool carriesSound (std::size_t k) noexcept { return k < sounds; }

    // Untouched up to 0.7, and never over 1: a loop can sing but not run away.
    static float ceiling (float x) noexcept
    {
        const auto a = std::abs (x);
        return ! isSane (x) ? 0.0f : a <= 0.7f ? x : std::copysign (0.7f + 0.3f * std::tanh ((a - 0.7f) / 0.3f), x);
    }
    Frame held (std::size_t k, Frame x) noexcept
    {
        auto& c = centres[k];
        const auto one = [&] (float v, double& lean)
        {
            const auto y = static_cast<double> (ceiling (v));
            lean += (y - lean) * centre;
            return static_cast<float> (y - lean);
        };
        return { one (x.left, c[0]), one (x.right, c[1]) };
    }

    void control() noexcept
    {
        chaos.advance (tickSamples / rate, grid.value (speed) > 0.0 ? grid.value (speed) : settings.grid.set[speed]);
        const auto turned = chaos.sources();
        std::array<Signal, sourceCount> signals {};
        for (std::size_t k = 0; k < sounds; ++k)
            signals[k] = { loudness (k), 0.0, Signal::Shape::loop };   // two columns on one sound read it alike
        signals[drift] = { static_cast<double> (turned[0]), static_cast<double> (turned[1]), Signal::Shape::circle };

        // The sound's own crossings are taken out of the movement.
        auto moves = settings.grid;
        routes = {};
        for (std::size_t c = 0; c < columns; ++c)
            for (std::size_t r = 0; r < rows; ++r)
                if (carriesSound (moves.sources[c]) && carriesSound (moves.targets[r]))
                {
                    auto& route = routes[moves.sources[c]][moves.targets[r]];
                    route = std::min (1.0, route + moves.sends[c][r]);
                    moves.sends[c][r] = 0.0;
                }
        std::array<double, columns> looped {};
        for (std::size_t c = 0; c < columns; ++c)
            looped[c] = signals[moves.sources[c]].now;
        grid.follow (moves, signals, looped);
        grid.move (moves);

        const auto at = [this] (std::size_t k) { return static_cast<float> (grid.value (k)); };
        TapeEcho::Settings t;
        t.seconds = at (echoTime) / 1000.0f;
        t.feedback = at (echoRepeats);
        t.spring = at (echoSpring);
        tape.set (t);
        Filter::Settings f;
        f.type = settings.filterType;
        f.hz = at (cutoff);
        f.resonance = at (resonance);
        f.drive = at (drive);
        low.set (f);
        Freeze::Settings z;
        z.on = settings.frozen;
        z.length = grid.value (size);
        z.semitones = grid.value (pitch);
        z.fromNewest = true;
        loop.set (z, {});
    }

    // min, max, the dial's curve, octaves, share, low and high: in Target's order, as the page's controls.
    static constexpr std::array<Travel, targetCount> travels { {
        { 0, 1, 1, 0, 1, 0, 1 }, { 0, 1, 1, 0, 1, 0, 1 }, { 0, 1, 1, 0, 1, 0, 1 }, { 0, 1, 1, 0, 1, 0, 1 },
        { 10, 3000, 0.4, 2, 0, 10, 3000 }, { 0, 1.1, 1, 0, 0.5, 0, 1.1 }, { 0, 1, 1, 0, 0.7, 0, 1 },
        { 20, 20000, 0.3, 3, 0, 20, 20000 }, { 0, 1, 1, 0, 0.6, 0, 1 }, { 0, 1, 1, 0, 0.7, 0, 1 },
        { 0.04, 4, 0.4, 3, 0, 0.04, 4 }, { -24, 24, 1, 0, 0.25, -24, 24 }, { 0.05, 5, 0.4, 3, 0, 0.02, 8 } } };

    Settings settings;
    Grid grid { travels };
    TapeEcho tape;
    Filter low;
    Freeze loop;
    Lorenz chaos;
    std::array<Frame, sounds> back {};
    std::array<std::array<double, sounds>, sounds> routes {}, now {};
    std::array<double, sounds> opened {}, loud {};
    std::array<std::array<double, 2>, 3> centres {};
    double rate = 48000.0, step = 1.0, centre = 0.0, fall = 0.0;
    int left = 0;
};
}
