#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>

// The melody maker: a question, its answer, and both at twice the speed, from one number. The same number always gives the same
// melody, so that number is all a project has to save.
//
// MelodyMKR's own, moved here choice for choice: a number is the same song in both, so nothing here may change. Its dice are its own
// for that reason. Melody.h plays it, and anything new goes there.
//
// A sequencer riff, sparse and hypnotic: 4 to 7 notes in two bars, on eighths and sixteenths with room between, from chord notes,
// the fourth and octaves, and never a walk up or down the scale. It began as MelodyMKR's sketch.
//
// Places on the scale: 0 is the root, 2 the third, 3 the fourth, 4 the fifth, 5 the sixth, 6 the seventh, 7 the octave, and 9 and
// 11 the third and fifth over it. Time is in eighths: 16 are two bars.
namespace rumination::hooks
{
inline constexpr std::size_t mostNotes = 16;

// A short list that never allocates, for the audio thread.
template <typename T, std::size_t most>
struct List
{
    std::array<T, most> at {};
    std::size_t count = 0;

    constexpr List() = default;
    constexpr List (std::initializer_list<T> values)
    {
        for (const auto& v : values)
            add (v);
    }

    constexpr void add (T value)
    {
        if (count < most)
            at[count++] = value;
    }
    constexpr void keep (std::size_t many) { count = std::min (count, many); }
    [[nodiscard]] constexpr bool empty() const { return count == 0; }
    [[nodiscard]] constexpr T& operator[] (std::size_t i) { return at[i]; }
    [[nodiscard]] constexpr const T& operator[] (std::size_t i) const { return at[i]; }
    [[nodiscard]] constexpr const T* begin() const { return at.data(); }
    [[nodiscard]] constexpr const T* end() const { return at.data() + count; }
    [[nodiscard]] constexpr T* begin() { return at.data(); }
    [[nodiscard]] constexpr T* end() { return at.data() + count; }
    [[nodiscard]] constexpr const T& last() const { return at[count - 1]; }
    [[nodiscard]] constexpr bool has (const T& value) const { return std::find (begin(), end(), value) != end(); }
    [[nodiscard]] constexpr bool operator== (const List& other) const { return count == other.count && std::equal (begin(), end(), other.begin()); }
};

using Places = List<int, mostNotes>;
using Times = List<double, mostNotes>;

// Mulberry32: small, and good enough for dice.
class Dice
{
public:
    explicit Dice (std::uint32_t seed) : state (seed) {}

    double next() noexcept
    {
        state += 0x6d2b79f5u;
        auto t = state;
        t = (t ^ (t >> 15)) * (t | 1u);
        t ^= t + (t ^ (t >> 7)) * (t | 61u);
        return static_cast<double> (t ^ (t >> 14)) / 4294967296.0;
    }
    std::size_t below (std::size_t count) noexcept { return std::min (count - 1, static_cast<std::size_t> (next() * static_cast<double> (count))); }

    template <typename T, std::size_t most>
    T any (const List<T, most>& list) noexcept { return list[below (list.count)]; }
    int any (std::initializer_list<int> list) noexcept { return *(list.begin() + below (list.size())); }

private:
    std::uint32_t state;
};

enum class Kind { bounce, drive, chord, answered, penta, octaves, arp, pedal, threes, dub };
inline constexpr std::size_t kindCount = 10;
inline constexpr std::array<const char*, kindCount> kindNames { "Bounce", "Drive", "Chord", "Answered", "Penta", "Octaves", "Arp", "Pedal", "Threes", "Dub" };

struct Note
{
    double beat = 0.0;       // in eighths
    int place = 0;
    double force = 0.0;
};

using Tune = List<Note, mostNotes>;

struct Song
{
    Kind kind = Kind::bounce;
    std::array<Tune, 3> tunes {};   // question, answer, both
    Times rhythm {};
    Places goes {};                  // the question's notes
};

namespace detail
{
// One bar's rhythm. Now and then it is one that starts off the beat.
inline constexpr std::array cells {
    Times { 0, 3, 6 },     Times { 0, 3, 7 },     Times { 0, 5, 6.5 },   Times { 0, 2.5, 6 },   Times { 0, 4.5, 7 },   Times { 0, 3.5, 5 },
    Times { 0, 1.5, 6 },   Times { 0, 2, 5.5 },   Times { 0, 1.5, 5 },   Times { 0, 4, 7 },     Times { 0, 6, 7.5 },   Times { 0, 3, 5.5 },
    Times { 0, 2.5, 7 },   Times { 0.5, 4.5, 6 }, Times { 1, 4, 6 },     Times { 0.5, 3, 6 },   Times { 1.5, 4, 7 },
    Times { 0, 1.5, 3, 6 },     Times { 0, 3, 4.5, 7 },     Times { 0, 1.5, 5, 6.5 },   Times { 0, 2, 5, 7 },       Times { 0, 3, 5, 6 },
    Times { 0, 2.5, 4, 6.5 },   Times { 0, 1.5, 4.5, 6 },   Times { 0, 3, 6, 7.5 },     Times { 0.5, 2, 4.5, 6 },   Times { 1, 2.5, 5, 6.5 },
    Times { 1.5, 3, 5.5, 7 },
    Times { 0, 1.5, 3, 4.5, 6 }, Times { 0, 1, 3, 5, 6.5 },   Times { 0, 1.5, 3, 5.5, 7 }, Times { 0, 2, 3, 5, 6 },
    Times { 0, 3, 4, 6, 7 },     Times { 0, 0.5, 3, 4.5, 6 }, Times { 0, 1.5, 4, 5.5, 7.5 }, Times { 0.5, 1.5, 3, 5, 6 }
};
// Two bars of a dub stab.
inline constexpr std::array sparse {
    Times { 0, 3, 8, 13 }, Times { 0, 5.5, 11, 14 }, Times { 1, 6, 9, 14 }, Times { 0.5, 3, 8.5, 13 },
    Times { 0, 6, 9.5, 14 }, Times { 1.5, 4.5, 11, 14 }, Times { 0, 7, 8, 13.5 }, Times { 0, 2.5, 10.5, 13 }
};
inline constexpr Places fives { 0, 2, 3, 4, 6, 7, 9, 10, 11 };   // minor pentatonic

inline Places without (const Places& list, std::initializer_list<int> those)
{
    Places out;
    for (const auto v : list)
        if (std::find (those.begin(), those.end(), v) == those.end())
            out.add (v);
    return out;
}

// Gives the note for the first, second, third place in the rhythm: steps, round and round.
struct Riff
{
    Places steps {};
    std::size_t from = 0;
    bool runs = false;     // it goes on through bar two, where the others say bar one again
    bool isSparse = false;
    [[nodiscard]] int note (std::size_t i) const { return steps[(i + from) % steps.count]; }
};

inline Riff riffOf (Kind kind, Dice& dice)
{
    Riff r;
    switch (kind)
    {
        case Kind::bounce:   // between a note and its octave
        {
            const auto low = dice.any ({ 0, 0, 2, 4 }), other = dice.any ({ 2, 3, 4, 6, 9 });
            const auto turn = static_cast<std::size_t> (dice.any ({ 2, 3 }));
            for (std::size_t i = 0; i < mostNotes; ++i)
                r.steps.add (i == turn ? other : i % 2 != 0 ? low + 7 : low);
            break;
        }
        case Kind::drive:   // the same note again and again, then another
        {
            const auto a = dice.any ({ 0, 2, 4, 6, 7, 7, 9 }), b = dice.any (without (fives, { a }));
            const auto many = static_cast<std::size_t> (dice.any ({ 2, 2, 3 }));
            for (std::size_t i = 0; i < mostNotes; ++i)
                r.steps.add (i < many ? a : b);
            break;
        }
        case Kind::chord:   // round a chord
        {
            static constexpr std::array chords {
                Places { 0, 2, 4 }, Places { 0, 4, 7 }, Places { 2, 4, 7 }, Places { 7, 4, 2 }, Places { 7, 6, 4 }, Places { 4, 7, 9 }, Places { 9, 7, 4 },
                Places { 0, 7, 6 }, Places { 7, 9, 6 }, Places { 0, 5, 4 }, Places { 7, 5, 4 }, Places { 0, 3, 6 }, Places { 7, 6, 3 }
            };
            r.steps = chords[dice.below (chords.size())];
            break;
        }
        case Kind::answered:   // always back to one note
        {
            const auto a = dice.any ({ 0, 4, 7 }), b = dice.any (without ({ 2, 4, 6, 9, 11 }, { a })), c = dice.any (without ({ 2, 3, 5, 6 }, { b }));
            r.steps = { a, b, a, c, a };
            break;
        }
        case Kind::penta:   // a hook that jumps about on five notes
        {
            auto at = dice.any ({ 1, 2, 3, 4, 5, 6 });
            r.steps.add (fives[static_cast<std::size_t> (at)]);
            while (r.steps.count < 5)
            {
                at = std::clamp (at + dice.any ({ 0, 1, -1, 2, -2, -2, 3, -3 }), 0, 8);
                r.steps.add (fives[static_cast<std::size_t> (at)]);
            }
            break;
        }
        case Kind::octaves:   // stabs, wide apart, going round against the bar
        {
            const auto l = dice.any ({ 0, 0, 4 }), h = l + 7;
            const std::array orders { Places { l, l, h }, Places { l, h, h }, Places { h, l, l }, Places { l, h, l, l }, Places { h, h, l } };
            r.steps = orders[dice.below (orders.size())];
            r.runs = true;
            break;
        }
        case Kind::arp:   // up or down over the two bars
        {
            static constexpr std::array runs {
                Places { 0, 2, 4, 7, 9, 11 }, Places { 0, 4, 7, 9, 7, 4 }, Places { 11, 9, 7, 4, 2, 0 }, Places { 0, 3, 6, 7, 10, 7 },
                Places { 11, 7, 9, 4, 7, 2 }, Places { 0, 4, 2, 7, 4, 9 }, Places { 7, 4, 9, 7, 11, 9 }, Places { 9, 6, 7, 4, 6, 2 }
            };
            r.steps = runs[dice.below (runs.size())];
            r.from = static_cast<std::size_t> (dice.any ({ 0, 0, 1 }));
            r.runs = true;
            break;
        }
        case Kind::pedal:   // one note held to, and another that moves over it
        {
            const auto low = dice.any ({ 0, 0, 7 });
            const auto over = without ({ 2, 4, 6, 7, 9, 11 }, { low });
            const auto one = dice.any (over), two = dice.any (over), three = dice.any (over);
            const auto first = static_cast<std::size_t> (dice.any ({ 0, 1 }));
            const std::array tops { one, two, three };
            for (std::size_t i = 0; i < mostNotes; ++i)
                r.steps.add ((i + first) % 2 != 0 ? tops[(i / 2) % 3] : low);
            r.runs = true;
            break;
        }
        case Kind::threes:   // three notes going round, so they fall somewhere new each time
        {
            const auto a = dice.any ({ 0, 4, 7 }), b = dice.any (without (fives, { a })), c = dice.any (without (fives, { a, b }));
            r.steps = { a, b, c };
            r.runs = true;
            break;
        }
        case Kind::dub:   // four notes in two bars, and a lot of air
        {
            const auto a = dice.any ({ 0, 2, 4, 7 }), b = dice.any (without ({ 2, 4, 6, 7, 9, 11 }, { a }));
            const std::array ways { Places { a, a, b, a }, Places { a, b, a, b }, Places { a, b, b, a }, Places { a, a, a, b } };
            r.steps = ways[dice.below (ways.size())];
            r.runs = r.isSparse = true;
            break;
        }
    }
    return r;
}

// Bar two's rhythm: bar one's, or with a note fewer, one more, or one that has moved. It ends in time for its last note to be
// heard before the silence.
inline Times second (const Times& cell, Dice& dice)
{
    Times c;
    for (const auto x : cell)
        if (x <= 6.5)
            c.add (x);
    enum { same, fewer, moved, more };
    const auto how = dice.any ({ same, same, fewer, fewer, moved, moved, more });
    Times open;
    for (int i = 0; i < 14; ++i)
        if (std::all_of (c.begin(), c.end(), [x = i / 2.0] (double y) { return std::abs (x - y) >= 1.0; }))
            open.add (i / 2.0);
    const auto inner = 1 + dice.below (std::max<std::size_t> (1, c.count - 1));
    if ((how == fewer || how == moved) && c.count > 2)
    {
        Times fewerNotes;
        for (std::size_t i = 0; i < c.count; ++i)
            if (i != inner)
                fewerNotes.add (c[i]);
        c = fewerNotes;
    }
    if ((how == more || how == moved) && ! open.empty())
    {
        c.add (dice.any (open));
        std::sort (c.begin(), c.end());
    }
    return c;
}

inline int inOctave (int place) { return ((place % 7) + 7) % 7; }

// Ways home: the last one, two or three notes of the answer, to the root or the octave.
inline constexpr std::array homeward {
    Places { 0 }, Places { 7 }, Places { 6, 7 }, Places { 4, 7 }, Places { 2, 0 }, Places { 9, 7 }, Places { 4, 0 }, Places { 11, 7 }, Places { 3, 2, 0 }, Places { 10, 9, 7 }
};
inline bool leadsHome (const Places& p, const Places& tail)
{
    if (p.count < tail.count + 2)
        return false;
    const auto kept = p.count - tail.count;
    const auto before = p[kept - 1];
    if (before == tail[0] || std::abs (before - tail[0]) > 5)   // in the riff's own register
        return false;
    if (tail.count > 1)
        return tail[0] != p[kept] || tail.count == 2;
    const auto from = inOctave (before);
    return from == 2 || from == 4 || from == 6;   // straight home only from the third, fifth or seventh
}

inline bool walks (const Places& p)
{
    for (std::size_t i = 2; i < p.count; ++i)
        if (std::abs (p[i] - p[i - 1]) == 1 && p[i] - p[i - 1] == p[i - 1] - p[i - 2])
            return true;
    return false;
}

inline std::size_t different (const Places& p)
{
    Places seen;
    for (const auto v : p)
        if (! seen.has (v))
            seen.add (v);
    return seen.count;
}

inline Tune notesOf (const Times& at, const Places& p)
{
    Tune out;
    for (std::size_t i = 0; i < at.count; ++i)
    {
        const auto x = at[i], next = i + 1 < at.count ? at[i + 1] : 16.0;
        const auto accent = std::fmod (x, 8.0) == 0.0 ? 0.8 : std::fmod (x, 4.0) == 0.0 ? 0.7 : std::fmod (x, 1.0) != 0.0 ? 0.62 : 0.6;
        out.add ({ x, p[i], std::min (0.9, accent + (next - x >= 4.0 ? 0.08 : 0.0)) });
    }
    return out;
}

// At double speed, sixteenths would be a blur: of two so close the first is kept, but the last of all always is.
inline Tune twice (const Tune& notes, double from)
{
    Tune out;
    for (std::size_t i = 0; i < notes.count; ++i)
    {
        auto n = notes[i];
        n.beat = from + n.beat / 2.0;
        if (! out.empty() && n.beat - out.last().beat < 0.5)
        {
            if (i + 1 < notes.count)
                continue;
            if (out.count > 1)
                out.keep (out.count - 1);
        }
        out.add (n);
    }
    return out;
}
}

// The song of a number.
inline Song songOf (std::uint32_t number)
{
    using namespace detail;
    Dice dice (number);
    const auto kind = static_cast<Kind> (dice.below (kindCount));
    for (;;)   // rhythm and riff are thrown together, as some don't fit each other
    {
        const auto riff = riffOf (kind, dice);
        const auto late = dice.next() < 0.15;
        const auto size = static_cast<std::size_t> (dice.any ({ 3, 3, 3, 3, 4, 4, 5 }));
        List<std::size_t, cells.size()> fit;
        for (std::size_t i = 0; i < cells.size(); ++i)
            if ((cells[i][0] > 0.0) == late && cells[i].count == size)
                fit.add (i);
        const auto& cell = cells[dice.any (fit)];
        Times at;
        if (riff.isSparse)
        {
            List<std::size_t, sparse.size()> these;
            for (std::size_t i = 0; i < sparse.size(); ++i)
                if ((sparse[i][0] > 0.0) == late)
                    these.add (i);
            at = sparse[dice.any (these)];
        }
        else
        {
            at = cell;
            for (const auto x : second (cell, dice))
                at.add (x + 8.0);
        }
        const auto one = static_cast<std::size_t> (std::count_if (at.begin(), at.end(), [] (double x) { return x < 8.0; }));
        if (at.count < 4 || at.count > 7 || at.count - one < 1)
            continue;

        Places q;
        for (std::size_t i = 0; i < at.count; ++i)
        {
            auto from = i;
            if (! riff.runs && i >= one)
            {
                const auto* same = std::find (at.begin(), at.end(), at[i] - 8.0);
                from = same == at.end() ? i - one : static_cast<std::size_t> (same - at.begin());
            }
            q.add (riff.note (from));
        }
        const auto n = q.count;
        const auto before = q[n - 2];
        // It hangs, on the fourth, fifth, sixth or seventh.
        q[n - 1] = dice.any (without (before > 8 ? Places { 6, 10, 11 } : Places { 3, 4, 4, 5, 6, 6 }, { before }));

        List<std::size_t, homeward.size()> ways;
        List<std::size_t, 3> lengths;
        for (std::size_t i = 0; i < homeward.size(); ++i)
            if (leadsHome (q, homeward[i]))
            {
                ways.add (i);
                if (! lengths.has (homeward[i].count))
                    lengths.add (homeward[i].count);
            }
        if (ways.empty())
            continue;
        const auto length = dice.any (lengths);
        List<std::size_t, homeward.size()> ofLength;
        for (const auto i : ways)
            if (homeward[i].count == length)
                ofLength.add (i);
        const auto& tail = homeward[dice.any (ofLength)];
        auto a = q;
        a.keep (n - tail.count);
        for (const auto v : tail)
            a.add (v);

        // Few pitches, said again, is what makes it hypnotic. Only the arpeggio may have more than four.
        const auto pitches = different (q);
        if (walks (q) || walks (a) || pitches < 2 || pitches > (kind == Kind::arp ? 6u : 4u))
            continue;

        // How the answer starts. Three in five, one step lower than the question, two semitones as a rule, so it is heard as a reply from
        // its first note. One in five, well below, as a lower voice. One in five, on the question's own note.
        // From the seventh a step goes to the fifth: the sixth isn't lower in Phrygian (Melody.h).
        const auto start = dice.next();
        if (start < 0.6)
            a[0] -= a[0] == 6 ? 2 : 1;
        else if (start < 0.8)
            a[0] -= a[0] % 7 == 4 ? 2 : 3;

        Song song;
        song.kind = kind;
        song.rhythm = at;
        song.goes = q;
        song.tunes[0] = notesOf (at, q);
        song.tunes[1] = notesOf (at, a);
        song.tunes[2] = twice (song.tunes[0], 0.0);   // Both: each in one bar
        for (const auto& note : twice (song.tunes[1], 8.0))
            song.tunes[2].add (note);
        return song;
    }
}

// Throws until it is something new: not a kind of the last three, a rhythm of the last eight or a riff of the last twenty.
class Thrower
{
public:
    static constexpr std::uint32_t numbers = 1u << 20;   // so that a parameter holds one exactly

    explicit Thrower (std::uint32_t seed) : dice (seed) {}

    std::uint32_t next() noexcept
    {
        auto number = 0u;
        Song song;
        for (int i = 0; i < 200; ++i)
        {
            number = static_cast<std::uint32_t> (dice.below (numbers));
            song = songOf (number);
            if (isNew (song))
                break;
        }
        remember (song);
        return number;
    }
    // Another key: close to this one while a melody is going (a fourth up or down, or a minor third), or any. Not one of the last three.
    int nextKey (int now, bool close) noexcept
    {
        Places from;
        if (close)
        {
            for (const auto up : { 5, 7, 3, 9 })
                if (! wasLately ((now + up) % 12))
                    from.add ((now + up) % 12);
        }
        else
            for (int k = 0; k < 12; ++k)
                if (! wasLately (k))
                    from.add (k);
        const auto key = dice.any (from);
        rememberKey (key);
        return key;
    }
    void remember (const Song& song) noexcept
    {
        kinds[kindAt++ % kinds.size()] = static_cast<int> (song.kind);
        rhythms[songAt % rhythms.size()] = song.rhythm;
        riffs[songAt++ % riffs.size()] = song.goes;
    }
    void rememberKey (int key) noexcept { keys[keyAt++ % keys.size()] = key; }

private:
    [[nodiscard]] bool isNew (const Song& song) const noexcept
    {
        return std::find (kinds.begin(), kinds.end(), static_cast<int> (song.kind)) == kinds.end()
               && std::find (rhythms.begin(), rhythms.end(), song.rhythm) == rhythms.end()
               && std::find (riffs.begin(), riffs.end(), song.goes) == riffs.end();
    }
    [[nodiscard]] bool wasLately (int key) const noexcept { return std::find (keys.begin(), keys.end(), key) != keys.end(); }

    Dice dice;
    std::array<int, 3> kinds { -1, -1, -1 }, keys { -1, -1, -1 };
    std::array<Times, 8> rhythms {};
    std::array<Places, 20> riffs {};
    std::size_t kindAt = 0, songAt = 0, keyAt = 0;
};
}
