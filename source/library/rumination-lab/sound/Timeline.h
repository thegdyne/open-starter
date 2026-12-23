#pragma once

#include "Clock.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// Which beat each recorded sample fell on: the clock, written down beside a tape. It holds no sound, and knows nothing
// of windows or slices.
//
// note() is called each tick with how many samples have been recorded and the clock. A new entry is made only where the
// last one stops being true: the host starts, stops or jumps, the meter changes, or the tempo has moved the beat by half
// a millisecond. A steady song is one entry, however long.
//
// Two counts: `beat` is the song's place, which jumps when the song does; `passed` is how many beats have gone by, which
// never goes back. Lengths are in passed, so a loop recorded across Logic's cycle is as long as it sounded.
namespace rumination
{
class Timeline
{
public:
    struct Place
    {
        double beat = 0.0, passed = 0.0, barStart = 0.0, barBeats = 4.0, unit = 1.0, samplesPerBeat = 24000.0;
    };

    // A loop on the grid. start and end are samples (end may still be to come); beat is the song's at its start.
    struct Loop
    {
        double start = 0.0, end = 0.0, beats = 0.0, beat = 0.0;
        double passed = 0.0;      // the count of passed beats at its start
        double beatInBar = 0.0;   // where in its bar it starts: 0 for a loop of whole bars
        bool bars = false;        // whole bars, else whole units
    };

    void prepare (double newRate, std::size_t most = 4096)
    {
        slack = 0.0005 * newRate;
        jump = Clock::jumpSeconds * newRate;
        settle = Clock::settleSeconds * newRate;
        entries.assign (std::max<std::size_t> (2, most), {});
        clear();
    }
    void clear() noexcept { first = count = 0; }
    std::size_t size() const noexcept { return count; }

    // To keep with a project: each entry's sample (from `from`), beat, passed, bar start, bar, unit, samples in a beat,
    // and whether the host was followed.
    using Saved = std::array<double, 8>;
    std::vector<Saved> saved (double from) const
    {
        std::vector<Saved> out;
        out.reserve (count);
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto& e = entry (i);
            out.push_back ({ static_cast<double> (e.at) - from, e.beat, e.passed, e.barStart, e.barBeats, e.unit, e.samplesPerBeat, e.following ? 1.0 : 0.0 });
        }
        return out;
    }

    // Back, `scale` samples now for each one then, and then moved `earlier`: what falls before 0 is dropped. Anything
    // that isn't a beat map leaves it empty.
    void restore (std::span<const Saved> in, double scale, double earlier) noexcept
    {
        clear();
        for (const auto& s : in)
            if (! std::all_of (s.begin(), s.end(), [] (double v) { return isSane (v); }) || s[4] <= 0.0 || s[5] <= 0.0 || s[6] < 1.0)
                return;
        const auto place = [&] (std::size_t i) { return in[i][0] * scale - earlier; };
        for (std::size_t i = 0; i < in.size(); ++i)
        {
            if (i + 1 < in.size() && place (i + 1) <= 0.0)
                continue;
            const auto& s = in[i];
            Clock::Now now;
            now.following = s[7] >= 0.5;
            now.samplesPerBeat = s[6] * scale;
            now.barStart = s[3];
            now.barBeats = s[4];
            now.unit = s[5];
            const auto cut = now.following ? std::max (0.0, -place (i)) / now.samplesPerBeat : 0.0;
            now.beat = s[1] + cut;
            push (static_cast<std::uint64_t> (std::llround (std::max (0.0, place (i)))), now, s[2] + cut);
        }
    }

    // `at`: samples recorded so far, never less than last time.
    void note (std::uint64_t at, const Clock::Now& now) noexcept
    {
        if (count == 0)
            return push (at, now, 0.0);
        const auto& last = entry (count - 1);
        if (! now.following || ! last.following)
        {
            if (now.following != last.following)
                push (at, now, passedAt (last, static_cast<double> (at)));
            return;
        }
        if (now.started)
        {
            // The host started again at once: what it said first was its old place (Clock.h), so that wasn't the song.
            const auto passed = last.passed;
            entries[(first + count - 1) % entries.size()].following = false;
            return push (at, now, passed);
        }
        const auto gone = (static_cast<double> (at) - static_cast<double> (last.at)) / last.samplesPerBeat;
        const auto off = std::abs (now.beat - (last.beat + gone)) * now.samplesPerBeat;
        if (now.jumped || off > jump)
            return push (at, now, last.passed + gone);
        const auto meter = std::abs (now.barBeats - last.barBeats) > 1e-6 || std::abs (now.unit - last.unit) > 1e-6
                           || std::abs (std::remainder (now.barStart - last.barStart, now.barBeats)) > 1e-3;
        if (off > slack || meter)
            push (at, now, last.passed + now.beat - last.beat);
    }

    // The beat at a sample; nothing where the host wasn't followed.
    std::optional<Place> place (double at) const noexcept
    {
        const auto i = lastAt (at, false);
        if (i == none || ! entry (i).following)
            return {};
        const auto& e = entry (i);
        Place p { e.beat + (at - static_cast<double> (e.at)) / e.samplesPerBeat, passedAt (e, at), e.barStart, e.barBeats, e.unit, e.samplesPerBeat };
        p.barStart += std::floor ((p.beat - p.barStart) / p.barBeats + 1e-9) * p.barBeats;
        return p;
    }

    // The stretch around a sample all through which the host was followed; nothing if it wasn't here. A stretch still
    // going has no end.
    struct Run
    {
        double from = 0.0, to = 0.0;
    };
    std::optional<Run> run (double at) const noexcept
    {
        const auto i = lastAt (at, false);
        if (i == none || ! entry (i).following)
            return {};
        auto a = i, b = i + 1;
        while (a > 0 && entry (a - 1).following)
            --a;
        while (b < count && entry (b).following)
            ++b;
        return Run { static_cast<double> (entry (a).at), b < count ? static_cast<double> (entry (b).at) : 1e18 };
    }

    // The beats that passed between two samples; nothing if the beat was lost anywhere between them.
    std::optional<double> beatsBetween (double from, double to) const noexcept
    {
        const auto i = lastAt (from, false), j = lastAt (to, true);
        if (to <= from || i == none || j == none)
            return {};
        for (auto k = i; k <= j; ++k)
            if (! entry (k).following)
                return {};
        return passedAt (entry (j), to) - passedAt (entry (i), from);
    }

    // The sample a count of passed beats fell on, or will at the tempo there is now.
    std::optional<double> sampleAt (double passed) const noexcept
    {
        constexpr auto hair = 1e-9;
        if (count == 0 || passed < entry (0).passed - hair)
            return {};
        std::size_t low = 0, high = count;   // the last entry begun by then
        while (high - low > 1)
        {
            const auto mid = (low + high) / 2;
            (entry (mid).passed <= passed + hair ? low : high) = mid;
        }
        const auto& e = entry (low);
        if (! e.following)
            return passed - e.passed <= hair ? std::optional<double> { static_cast<double> (e.at) } : std::nullopt;
        const auto at = static_cast<double> (e.at) + (passed - e.passed) * e.samplesPerBeat;
        return low + 1 < count ? std::min (at, static_cast<double> (entry (low + 1).at)) : at;
    }

    // The length nearest to this many beats out of 1, 2, 4, 8, 16 and so on of a step (a bar, or a unit). Half way
    // between two, the longer.
    static double doubled (double beats, double step) noexcept
    {
        const auto n = std::max (1.0, beats / step), below = std::exp2 (std::floor (std::log2 (n) + 1e-9));
        return (n < 1.5 * below - 1e-9 ? below : 2.0 * below) * step;
    }

    // The loop from a first hit to Rec let go of, on the grid. Three quarters of a bar or more: 1, 2, 4, 8... bars, from the
    // bar the hit is in, or from the next if it is in that bar's last beat (or the beat wasn't held from that bar's line).
    // Shorter: 1, 2, 4... units, from the unit nearest the hit. Nothing if the beat was lost in between. A hit just before the
    // host started is its first beat: a hit is put a few milliseconds before it is heard (Onset.h).
    std::optional<Loop> loop (double hit, double letGo) const noexcept
    {
        hit = started (hit);
        const auto heard = beatsBetween (hit, letGo);
        const auto p = place (hit);
        if (! heard || ! p)
            return {};
        const auto bar = p->barBeats, into = p->beat - p->barStart, line = p->passed - into;
        const auto letGoAt = p->passed + *heard;

        Loop out;
        out.bars = *heard >= 0.75 * bar;
        const auto step = out.bars ? bar : p->unit;
        if (out.bars)
        {
            const auto lastBeat = std::min (1.0, bar / 3.0);
            out.beatInBar = into >= bar - lastBeat - 1e-9 || ! held (line, p->barStart, hit) ? bar : 0.0;
        }
        else
        {
            out.beatInBar = std::round (into / step) * step;
            if (out.beatInBar < into && ! held (line + out.beatInBar, p->barStart + out.beatInBar, hit))
                out.beatInBar += step;
        }
        const auto from = line + out.beatInBar;
        out.beats = out.bars ? doubled (letGoAt - from, step) : std::min (bar, doubled (letGoAt - from, step));
        out.beat = p->barStart + out.beatInBar;
        if (out.beatInBar >= bar - 1e-9)
            out.beatInBar -= bar;
        out.passed = from;
        const auto start = sampleAt (from), end = sampleAt (from + out.beats);
        if (! start || ! end)
            return {};
        out.start = *start;
        out.end = *end;
        return out;
    }

private:
    struct Entry
    {
        std::uint64_t at = 0;
        double beat = 0.0, passed = 0.0, barStart = 0.0, barBeats = 4.0, unit = 1.0, samplesPerBeat = 24000.0;
        bool following = false;
    };
    static constexpr auto none = static_cast<std::size_t> (-1);

    const Entry& entry (std::size_t i) const noexcept { return entries[(first + i) % entries.size()]; }

    static double passedAt (const Entry& e, double at) noexcept
    {
        return e.following ? e.passed + (at - static_cast<double> (e.at)) / e.samplesPerBeat : e.passed;
    }

    // This sample, or where the host started if it wasn't playing here but was within a tenth of a second.
    double started (double at) const noexcept
    {
        const auto i = lastAt (at, false);
        if (i != none && entry (i).following)
            return at;
        for (auto k = i == none ? std::size_t { 0 } : i + 1; k < count; ++k)
        {
            const auto when = static_cast<double> (entry (k).at);
            if (when - at > settle)
                break;
            if (entry (k).following)
                return when;
        }
        return at;
    }

    // Whether the tape has the beat all the way from this count to the hit, with the song at `beat` there.
    bool held (double passed, double beat, double hit) const noexcept
    {
        const auto at = sampleAt (passed);
        if (! at)
            return false;
        const auto from = *at + 0.5;
        const auto there = place (from);
        return there && std::abs (there->beat - beat) < 0.01 && (hit <= from || beatsBetween (from, hit));
    }

    // The last entry begun by a sample (or, `before`, begun before it).
    std::size_t lastAt (double at, bool before) const noexcept
    {
        const auto begun = [&] (std::size_t i) {
            const auto when = static_cast<double> (entry (i).at);
            return before ? when < at : when <= at;
        };
        if (count == 0 || ! begun (0))
            return none;
        std::size_t low = 0, high = count;
        while (high - low > 1)
        {
            const auto mid = (low + high) / 2;
            (begun (mid) ? low : high) = mid;
        }
        return low;
    }

    // Full: the oldest goes.
    void push (std::uint64_t at, const Clock::Now& now, double passed) noexcept
    {
        if (entries.empty())
            return;
        if (count == entries.size())
            first = (first + 1) % entries.size();
        else
            ++count;
        entries[(first + count - 1) % entries.size()] = { at, now.beat, passed, now.barStart, now.barBeats, now.unit, now.samplesPerBeat, now.following };
    }

    std::vector<Entry> entries;
    std::size_t first = 0, count = 0;
    double slack = 24.0, jump = 480.0, settle = 4800.0;
};
}
