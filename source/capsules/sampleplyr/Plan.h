#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

// Where samples go over a whole beat. The page's own code (sketch/index.html, the script "brain"), line for line, and held to it by
// tests/PlanTests.cpp: the same number, samples and changes give the same plan in both. Bars are counted from 0. Not for the audio
// thread: it asks for memory.
//
//  - Samples start where music starts something: most of all where the beat's own drums come in or drop out, then 64, 32, 16 and 8
//    bars on from there. The count begins again at each change. Lines 4 bars on are only for a sample that fits no other.
//  - Nothing in the first 16 bars. One at a time, at least a bar between them, nothing cut off by the end.
//  - They keep away from each other, and everything in the pool is used before any comes back.
//  - They are in the order they come in as Amount goes up, so more adds and never moves any.
namespace capsule::plan
{
inline constexpr int wait = 16;
inline constexpr double change = 12.0;

struct Item
{
    int id = 0;
    double length = 0.0;   // in bars
};
struct Play
{
    int id = 0, bar = 0;
    double length = 0.0;
    bool operator== (const Play& o) const noexcept { return id == o.id && bar == o.bar; }
};
struct Line
{
    int bar = 0;
    double worth = 0.0;
};

// The library's Chance (Seed.h), as the page has it.
class Chance
{
public:
    explicit Chance (std::uint32_t seed) noexcept : state (seed * 2654435761u) {}
    int operator() (int n) noexcept
    {
        state = state * 1664525u + 1013904223u;
        return static_cast<int> (std::floor (static_cast<double> (state) / 4294967296.0 * n));
    }

private:
    std::uint32_t state;
};

inline std::vector<Line> linesOf (int bars, const std::vector<int>& changes)
{
    static constexpr std::array<std::pair<int, double>, 5> worths { { { 64, 10.0 }, { 32, 8.0 }, { 16, 5.0 }, { 8, 2.5 }, { 4, 0.3 } } };
    std::vector<Line> lines;
    for (int bar = wait; bar < bars; ++bar)
    {
        int from = changes.empty() ? 0 : changes.front();
        for (const auto c : changes)
            if (c <= bar)
                from = c;
        const auto on = std::abs (bar - from);
        if (on == 0)
            lines.push_back ({ bar, change });
        else if (const auto* w = std::find_if (worths.begin(), worths.end(), [&] (const auto& p) { return on % p.first == 0; }); w != worths.end())
            lines.push_back ({ bar, w->second });
    }
    return lines;
}

// Bars between a sample there and one already in.
inline double between (int bar, double length, const Play& p) noexcept { return p.bar > bar ? p.bar - bar - length : bar - p.bar - p.length; }

inline std::vector<Play> deal (const std::vector<Item>& pool, std::uint32_t seed, int bars, const std::vector<int>& changes)
{
    Chance any (seed);
    const auto lines = linesOf (bars, changes);
    std::vector<Play> full;
    const auto places = [&] (const Item& c) {
        std::vector<Line> free;
        for (const auto& l : lines)
            if (l.bar + c.length <= bars && std::all_of (full.begin(), full.end(), [&] (const Play& p) { return between (l.bar, c.length, p) >= 1.0; }))
                free.push_back (l);
        return free;
    };
    const auto half = pool.size() / 2;
    auto left = pool;
    for (;;)
    {
        if (left.empty())
            left = pool;
        std::vector<Item> can, other;
        for (const auto& c : left)
            if (! places (c).empty())
                can.push_back (c);
        if (can.empty())
            break;
        const std::span recent (full.end() - static_cast<std::ptrdiff_t> (std::min (half, full.size())), full.end());
        for (const auto& c : can)
            if (std::none_of (recent.begin(), recent.end(), [&] (const Play& p) { return p.id == c.id; }))
                other.push_back (c);
        const auto& from = other.empty() ? can : other;
        const auto c = from[static_cast<std::size_t> (any (static_cast<int> (from.size())))];
        left.erase (std::find_if (left.begin(), left.end(), [&] (const Item& x) { return x.id == c.id; }));

        auto free = places (c);
        if (std::any_of (free.begin(), free.end(), [] (const Line& l) { return l.worth >= 1.0; }))
            std::erase_if (free, [] (const Line& l) { return l.worth < 1.0; });
        const auto wide = static_cast<double> (bars) / static_cast<double> (full.size() + 2);   // about how far apart they'd be if even
        std::vector<int> weights;
        int all = 0;
        for (const auto& l : free)
        {
            double near = wide, own = 48.0;
            for (const auto& p : full)
            {
                near = std::min (near, between (l.bar, c.length, p));
                if (p.id == c.id)
                    own = std::min (own, between (l.bar, c.length, p));
            }
            const auto a = near / wide, b = own / 48.0;
            weights.push_back (1 + static_cast<int> (std::floor (1000.0 * l.worth * (a * a) * (b * b))));
            all += weights.back();
        }
        auto at = any (all);
        std::size_t i = 0;
        while (at >= weights[i])
            at -= weights[i++];
        full.push_back ({ c.id, free[i].bar, c.length });
    }
    return full;
}

// How many of a deal, from the first, are played at this amount, 0 to 1.
inline int played (std::span<const Play> deal, double amount) noexcept
{
    double whole = 0.0, length = 0.0;
    for (const auto& p : deal)
        whole += p.length;
    int count = 0;
    for (const auto& p : deal)
    {
        if (amount <= 0.0 || (count > 0 && length + p.length / 2.0 > amount * whole))
            break;
        length += p.length;
        ++count;
    }
    return count;
}

// Where a beat's drums come in or drop out, from which bars each plays in: kick, snare, second snare, hats. What lasts under three bars
// is a fill or a slip. Changes within four bars of each other are one: at the kick's if it is among them, or else the snare's, and of two
// of the same drum the one a whole number of eights on from the last change. One less than eight bars after another isn't a new section.
inline std::vector<int> changesOf (const std::array<std::vector<bool>, 4>& drums)
{
    std::vector<std::pair<int, int>> events;   // bar, drum
    for (std::size_t d = 0; d < drums.size(); ++d)
    {
        const auto& on = drums[d];
        const auto total = static_cast<int> (on.size());
        const auto at = [&] (int b) { return static_cast<bool> (on[static_cast<std::size_t> (b)]); };
        if (d == 0 && total > 0 && at (0))
            events.emplace_back (0, 0);
        std::vector<int> starts;
        for (int b = 0; b < total; ++b)
            if (b == 0 || at (b) != at (b - 1))
                starts.push_back (b);
        starts.push_back (total);
        for (std::size_t i = 1; i + 1 < starts.size(); ++i)
        {
            if (starts[i] - starts[i - 1] >= 3 && starts[i + 1] - starts[i] >= 3)
                events.emplace_back (starts[i], static_cast<int> (d));
        }
    }
    std::sort (events.begin(), events.end());
    std::vector<int> changes;
    for (std::size_t i = 0; i < events.size();)
    {
        auto j = i;
        while (j + 1 < events.size() && events[j + 1].first - events[i].first <= 4)
            ++j;
        int drum = 9, bar = -1;
        for (auto k = i; k <= j; ++k)
            drum = std::min (drum, events[k].second);
        for (auto k = i; k <= j; ++k)
            if (events[k].second == drum)
            {
                const bool onEight = ! changes.empty() && (events[k].first - changes.back()) % 8 == 0;
                if (bar < 0 || onEight)
                    bar = events[k].first;
                if (onEight)
                    break;
            }
        if (changes.empty() || bar - changes.back() >= 8)
            changes.push_back (bar);
        i = j + 1;
    }
    return changes;
}
}
