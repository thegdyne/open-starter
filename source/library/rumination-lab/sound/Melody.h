#pragma once

#include "Clock.h"
#include "Glide.h"
#include "Hooks.h"
#include "Random.h"
#include "Scale.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>

// The melody player: riffs from a number, in a key and a scale, in time with the song.
//
//   In    the clock: time(), as every part that keeps time takes it. It has no tempo and no clock of its own
//   Out   notes: on and off, which one, and how hard. It makes no sound, so anything with a pitch and an envelope can be played by it
//
//   melody.prepare (random.stream ("melody"));
//   melody.set ({ .seed = 1234, .key = 9, .scale = 2, .busy = 0.5 });
//   melody.play (true);
//   melody.time (now);                                          // what Clock::tick (n) gave, every tickSamples or fewer
//   for (const auto& e : melody.tick (n))
//       e.isOn ? tone.strike (e.hz, e.force) : tone.release();  // e.at samples into these n
//
// One note at a time: one is always let go before the next. Two bars long, and the seed is all a project has to save. Dice is
// hooks::Thrower, which gives the next seed.
//
//   Style   Riffs are Hooks.h's, MelodyMKR's own: hooks with room between. Rolling is a run of eighths round a chord, and in bar two
//           the same shape on another chord. The sketches' test riff is one of them. A seed gives one of each.
//
//   Busy    0 is the riff as it was made. Up, more notes come in between, softer, from the riff's own notes, their octaves and the
//           root. In Rolling, from the rest of the shape. At 1 every eighth is taken. More only ever adds, so turned down again it is the same riff, thinned out.
//   Change  0 is exact. Up, notes wander from their own along the scale and stay where they went, as in a Turing machine.
//           Back at 0 the riff returns. From Fence Wire.
//   Repeat  Off, it plays once and stops.
//   Bars    How many it plays before it rests, 1 or 2, and Rest how many it is silent for, 0 to 7. It carries on from where it left off:
//           with 1 on, the first bar of the riff, a rest, then the second. A change of either is taken up in the bar it is in.
//
// A change of any setting is heard from the next note that is due. It never strikes one. A new seed forgets where Change had got to.
//
// With a song it keeps to the song's bars: started in the middle of one, it joins in there. With a clock of its own it starts at once
// from the first note. When there is no beat it is silent.
//
// It never allocates, locks or throws.
namespace rumination
{
class Melody
{
public:
    enum Style { riffs, rolling };
    enum Part { question, answer, both };   // both: the two at twice the speed, a bar each

    struct Settings
    {
        std::uint32_t seed = 1;
        int style = riffs;
        int part = question;
        int key = 0, scale = 2, octave = 0;   // C, Minor. Octave 0 has the root from C at 131 Hz up
        double busy = 0.0, change = 0.0;
        bool repeat = true;
        int bars = 2, rest = 0;
    };

    struct Event
    {
        bool isOn = false;
        int at = 0;            // samples into the tick
        int midi = 0;
        double hz = 0.0;
        double force = 0.0;    // 0 to 1
    };
    using Events = hooks::List<Event, 16>;

    // A note of the line as it stands, for a page to draw.
    struct Step
    {
        double beat = 0.0;     // in quarter notes from the start
        int place = 0;         // on the scale, before Change
        double force = 0.0;
        bool isOwn = true;     // the riff's own, not one of Busy's
    };
    using Line = hooks::List<Step, 40>;

    static constexpr double length = 8.0;   // quarter notes: two bars of 4/4
    static constexpr int mostRest = 7;

    void prepare (Random stream) noexcept
    {
        random = stream;
        random.restart();
        wander = {};
        now = {};
        on = isPlaying = false;
        made = false;
        remake();
    }

    void set (Settings next) noexcept
    {
        next.style = std::clamp (next.style, 0, 1);
        next.part = std::clamp (next.part, 0, 2);
        next.key = std::clamp (next.key, 0, 11);
        next.octave = std::clamp (next.octave, -4, 5);
        next.busy = isSane (next.busy) ? std::clamp (next.busy, 0.0, 1.0) : settings.busy;
        next.change = isSane (next.change) ? std::clamp (next.change, 0.0, 1.0) : settings.change;
        next.bars = std::clamp (next.bars, 1, 2);
        next.rest = std::clamp (next.rest, 0, mostRest);
        if (isPlaying && ! begins && (next.bars != settings.bars || next.rest != settings.rest))
            carryOn (next.bars, next.rest);
        const auto isNew = next.seed != settings.seed;
        made = made && ! isNew && next.style == settings.style && next.part == settings.part && next.scale == settings.scale && std::abs (next.busy - settings.busy) <= 0.0;
        if (isNew || next.change <= 0.0)
            wander = {};
        settings = next;
        remake();
    }

    // Start and stop. Pressed again while it plays it carries on.
    void play (bool shouldPlay) noexcept
    {
        if (shouldPlay && ! isPlaying)
            begins = true;
        isPlaying = shouldPlay;
    }
    [[nodiscard]] bool playing() const noexcept { return isPlaying; }

    // What Clock::tick gave, before each tick.
    void time (const Clock::Now& next) noexcept { now = next; }

    // What happens in the next n samples, in order. Without a new time it is silent.
    const Events& tick (int n) noexcept
    {
        advance (n);
        now = {};
        return events;
    }

    [[nodiscard]] const Line& line() const noexcept { return notes; }
    [[nodiscard]] hooks::Kind kind() const noexcept { return song.kind; }
    // How far through the two bars it is, in quarter notes.
    [[nodiscard]] double place() const noexcept
    {
        const auto in = isPlaying && ! begins ? riffAt (reached) : 0.0;
        return in - length * std::floor (in / length);
    }
    // How many bars until it plays again, counting the one it is in. 0 while it plays.
    [[nodiscard]] int restsFor() const noexcept
    {
        if (! isPlaying || begins || settings.rest == 0)
            return 0;
        const auto in = inTurn (reached);
        return in < onFor() - 1e-9 ? 0 : static_cast<int> (std::ceil ((turnFor() - in) / bar - 1e-9));
    }
    // The note a step sounds now, with Change, the key and the scale.
    [[nodiscard]] int midi (const Step& step) const noexcept
    {
        auto at = step.place;
        // Phrygian is Minor but for its second, so there the sixth goes up to the second over the octave. From MelodyMKR.
        if (settings.style == riffs && settings.scale == phrygian && hooks::detail::inOctave (at) == 5)
            at += 3;
        at += wander[slotOf (step)];
        return std::clamp (48 + settings.key + 12 * settings.octave + Scale::of (settings.scale).semitones (at), 0, 127);
    }
    [[nodiscard]] bool hasWandered (const Step& step) const noexcept { return wander[slotOf (step)] != 0; }

private:
    static constexpr int phrygian = 3;
    static constexpr double bar = 4.0, longest = 0.75, lastLongest = 2.0;

    static std::size_t slotOf (const Step& step) noexcept { return static_cast<std::size_t> (std::lround (step.beat * 8.0)) % slots; }

    void advance (int n) noexcept
    {
        events = {};
        const auto perSample = 1.0 / now.samplesPerBeat;
        if (! isPlaying || ! now.following)
        {
            release (0);
            begins = begins || isPlaying;   // from the top when there is a beat again
            return;
        }
        if (begins || now.started)
        {
            begins = false;
            release (0);
            start = now.own ? now.beat : now.barStart;
            reached = now.beat;
        }
        // The song went elsewhere. A note right where it landed is still played, but not twice.
        else if (now.jumped || std::abs (now.beat - reached) > Clock::jumpSeconds * 2.0 * now.bpm / 60.0)
        {
            const auto back = now.beat - tickSamples * perSample;
            auto landed = nextFrom (back);
            if (landed.step >= notes.count)
                landed = nextFrom (landed.due);   // the end of one pass is the start of the next
            if (on && sinceStrike <= 2 * tickSamples && landed.step < notes.count && landed.due < now.beat + 1e-9 && midi (notes[landed.step]) == sounding)
            {
                offAt = landed.due + held (landed.step);
                reached = landed.due + 2e-9;
            }
            else
            {
                release (0);
                reached = back;
            }
        }
        sinceStrike = std::min (sinceStrike + n, 1 << 20);
        const auto until = now.beat + n * perSample;
        const auto sampleOf = [&] (double beat) { return std::clamp (static_cast<int> (std::ceil ((beat - now.beat) * now.samplesPerBeat - 1e-6)), 0, n - 1); };
        while (reached < until)
        {
            // The next note at or after where it has got to.
            if (! settings.repeat && riffAt (reached) >= length - 1e-9)
            {
                release (sampleOf (reached));
                isPlaying = false;
                break;
            }
            const auto [next, due] = nextFrom (reached);
            if (due >= until - 1e-9)
                break;
            if (on && offAt <= due)
                release (sampleOf (offAt));
            reached = due;
            if (next < notes.count)
            {
                strike (next, due, sampleOf (due));
                reached += 2e-9;   // past it
            }
        }
        reached = std::max (reached, until);
        if (on && offAt < until)
            release (sampleOf (offAt));
    }

    // The first step at or after a beat of the song, and when it is due. When there are no more in that pass: notes.count, and its end.
    struct Next
    {
        std::size_t step = 0;
        double due = 0.0;
    };
    [[nodiscard]] Next nextFrom (double beat) const noexcept
    {
        const auto riff = riffAt (beat), from = length * std::floor (riff / length + 1e-9);
        std::size_t next = 0;
        while (next < notes.count && from + notes[next].beat < riff - 1e-9)
            ++next;
        if (next < notes.count)
            return { next, songAt (from + notes[next].beat) };
        return { next, songAt (from + length - bar) + bar };   // as its last bar ends, not after the rest
    }

    // A turn is the bars it plays and the bars it rests. riffAt: how much of the riff has gone by at a beat of the song, all the times
    // round, and in a rest what comes after it. songAt is the way back.
    [[nodiscard]] double onFor() const noexcept { return bar * settings.bars; }
    [[nodiscard]] double turnFor() const noexcept { return bar * (settings.bars + settings.rest); }
    [[nodiscard]] double inTurn (double beat) const noexcept { return (beat - start) - turnFor() * std::floor ((beat - start) / turnFor() + 1e-10); }
    [[nodiscard]] double riffAt (double beat) const noexcept
    {
        if (settings.rest == 0)
            return beat - start;
        return onFor() * std::floor ((beat - start) / turnFor() + 1e-10) + std::min (inTurn (beat), onFor());
    }
    [[nodiscard]] double songAt (double riff) const noexcept
    {
        return start + riff + (settings.rest == 0 ? 0.0 : bar * settings.rest * std::floor (riff / onFor() + 1e-9));
    }
    // Bars or Rest is about to change: the bar it is in stays what it is, the same bar of the riff or as far into its rest, if the new
    // rest is that long. If it isn't, it comes in.
    void carryOn (int bars, int rest) noexcept
    {
        const auto here = start + bar * std::floor ((reached - start) / bar + 1e-9);
        const auto in = inTurn (here + 1e-6);
        const auto rested = settings.rest > 0 && in >= onFor() ? static_cast<int> ((in - onFor()) / bar) : -1;
        const auto riff = riffAt (here + 1e-6);
        const auto second = static_cast<int> (std::floor (riff / bar + 1e-6)) % 2 != 0 ? 1 : 0;   // the bar of the riff it is on, or that comes next
        const auto turn = bar * (bars + rest);
        if (rested >= 0 && rested < rest)
            start = here - bar * (bars + rested) - (bars == 1 && second == 0 ? turn : 0.0);
        else
            start = here - (bars == 1 ? turn : bar) * second;
    }
    // How long a step sounds, in quarter notes. The last one is left to hang longer.
    [[nodiscard]] double held (std::size_t i) const noexcept
    {
        const auto isLast = i + 1 >= notes.count;
        const auto gap = (isLast ? length + notes[0].beat : notes[i + 1].beat) - notes[i].beat;
        return std::min (gap * 0.98, isLast ? lastLongest : longest);
    }

    void release (int at) noexcept
    {
        if (! on)
            return;
        on = false;
        events.add ({ false, at, sounding, hzOf (sounding), 0.0 });
    }

    void strike (std::size_t i, double due, int at) noexcept
    {
        const auto& step = notes[i];
        wanderOn (wander[slotOf (step)]);
        const auto note = midi (step);
        release (at);
        offAt = due + held (i);
        sinceStrike = 0;
        sounding = note;
        on = true;
        events.add ({ true, at, note, hzOf (note), step.force });
    }

    // Fence Wire's: more often and further, the more Change there is, and never far from its own.
    void wanderOn (int& off) noexcept
    {
        const auto change = settings.change;
        if (change <= 0.0 || ! random.chance (0.08 + 0.8 * change))
            return;
        const auto by = 1 + static_cast<int> (random.next() * (1.0 + 2.0 * change)), far = 1 + static_cast<int> (std::lround (4.0 * change));
        off = std::clamp (off + (random.chance (0.5) ? -by : by), -far, far);
    }

    // ---- Busy

    enum class Fill { echo, octave, pedal, round };

    static Fill fillFor (hooks::Kind kind, Random& dice) noexcept
    {
        using enum hooks::Kind;
        const auto one = dice.chance (0.5);
        switch (kind)
        {
            case bounce: return Fill::octave;
            case octaves:
            case dub: return one ? Fill::octave : Fill::pedal;
            case drive: return one ? Fill::echo : Fill::octave;
            case chord:
            case threes: return one ? Fill::round : Fill::pedal;
            case arp: return Fill::round;
            case answered:
            case penta: return one ? Fill::pedal : Fill::echo;
            case pedal: break;
        }
        return Fill::pedal;
    }

    // Whether the i'th step is the third of a walk up or down the scale.
    static bool walksAt (const Line& line, std::size_t i) noexcept
    {
        const auto one = line[i - 1].place - line[i - 2].place;
        return std::abs (one) == 1 && line[i].place - line[i - 1].place == one;
    }
    // A walk that isn't the riff's own. An answer has one now and then, as its first note is moved.
    static bool walksAnew (const Line& line, const Line& riff) noexcept
    {
        for (std::size_t i = 2; i < line.count; ++i)
            if (walksAt (line, i))
            {
                auto isOwn = false;
                for (std::size_t k = 2; k < riff.count; ++k)
                    isOwn = isOwn || (walksAt (riff, k) && riff[k - 2].place == line[i - 2].place && riff[k].place == line[i].place);
                if (! isOwn)
                    return true;
            }
        return false;
    }

    // The riff and the first so many of what is between.
    static Line together (const Line& riff, const Line& between, std::size_t many) noexcept
    {
        auto out = riff;
        for (std::size_t i = 0; i < many; ++i)
        {
            auto k = out.count;
            out.add (between[i]);
            for (; k > 0 && out[k - 1].beat > out[k].beat; --k)
                std::swap (out[k - 1], out[k]);
        }
        return out;
    }

    // Every eighth the riff leaves empty, in the order Busy brings them in. The two bars get the same ones, one after the other, as it
    // is saying things again that makes a riff. An eighth right beside one of the riff's own sixteenths comes last.
    void placeBetween (const Line& riff) noexcept
    {
        Random dice { settings.seed };
        dice = dice.stream ("busy");   // from the seed alone, so a project gets the same ones back
        std::array<double, 8> order {};
        for (auto& o : order)
            o = dice.next();
        const auto fill = fillFor (song.kind, dice);

        struct Empty
        {
            double beat = 0.0, turn = 0.0;
        };
        hooks::List<Empty, 16> empty;
        for (int eighth = 0; eighth < 16; ++eighth)
        {
            const auto beat = eighth * 0.5;
            auto near = 1.0;
            for (const auto& s : riff)
                near = std::min (near, std::abs (s.beat - beat));
            if (near >= 0.25 - 1e-9)   // nearer than a sixteenth it would be a blur
                empty.add ({ beat, order[static_cast<std::size_t> (eighth % 8)] + (near < 0.5 - 1e-9 ? 1.0 : 0.0) + (eighth < 8 ? 0.0 : 1e-6) });
        }
        for (std::size_t i = 1; i < empty.count; ++i)
            for (auto k = i; k > 0 && empty[k].turn < empty[k - 1].turn; --k)
                std::swap (empty[k], empty[k - 1]);

        hooks::List<int, 16> pitches;   // the riff's own, low to high
        for (const auto& s : riff)
            if (! pitches.has (s.place))
                pitches.add (s.place);
        for (std::size_t i = 1; i < pitches.count; ++i)
            for (auto k = i; k > 0 && pitches[k] < pitches[k - 1]; --k)
                std::swap (pitches[k], pitches[k - 1]);

        // Thrown again if it walks up or down the scale at any setting of Busy, as the riffs never do. A note said again can't.
        for (int go = 0; go < 9; ++go)
        {
            between = {};
            for (const auto& e : empty)
            {
                const Step* before = nullptr;
                for (const auto& s : riff)
                    if (s.beat < e.beat)
                        before = &s;
                const auto isAfter = before != nullptr && before == &riff.last();
                const auto near = before != nullptr ? before->place : riff[0].place;
                const auto turned = near >= 7 ? near - 7 : near + 7;
                auto place = near;
                if (go < 8)
                {
                    if (isAfter)   // it has come to rest: nothing but its last note, and the octave
                        place = dice.chance (0.35) ? turned : near;
                    else if (fill == Fill::octave)
                        place = dice.chance (0.75) ? turned : near;
                    else if (fill == Fill::pedal)
                        place = dice.chance (0.8) ? 0 : 7;
                    else if (fill == Fill::round)
                        place = pitches[(static_cast<std::size_t> (std::lround (e.beat * 2.0)) + static_cast<std::size_t> (go)) % pitches.count];
                    else if (dice.chance (0.2))
                        place = turned;
                }
                between.add ({ e.beat, place, e.beat == std::floor (e.beat) ? 0.5 : 0.42, false });
            }
            auto isClean = true;
            for (std::size_t many = 1; many <= between.count && isClean; ++many)
                isClean = ! walksAnew (together (riff, between, many), riff);
            if (isClean)
                return;
        }
    }

    // ---- Rolling

    // Eight eighths round a chord, as places over its root: its notes and its seventh. All start on the root.
    static std::array<int, 8> shapeFrom (Random& dice) noexcept
    {
        const auto any = [&] (std::initializer_list<int> of) { return *(of.begin() + dice.pick (of.size())); };
        const auto other = [&] (std::initializer_list<int> of, int than) {
            auto one = any (of);
            while (one == than)
                one = any (of);
            return one;
        };
        std::array<int, 8> s {};
        const auto way = dice.next();
        if (way < 0.6)   // up to a peak, not straight, then down
        {
            const auto peakAt = static_cast<std::size_t> (any ({ 3, 4, 4, 5 }));
            const auto peak = any ({ 9, 11, 11, 13 });
            s[1] = any ({ 7, 7, 4 });
            for (std::size_t i = 2; i < peakAt; ++i)
                s[i] = peak == 9 ? other ({ 2, 4, 7 }, s[i - 1]) : other ({ 2, 4, 7, 9 }, s[i - 1]);
            s[peakAt] = peak;
            hooks::List<int, 5> down { 7, 6, 4, 2 };
            if (peak > 9)
                down = { 9, 7, 6, 4, 2 };
            for (auto left = 7 - peakAt, i = peakAt + 1; const auto place : down)
            {
                // Each is taken with the chance that ends with just as many as there is room for.
                const auto still = down.count - static_cast<std::size_t> (std::find (down.begin(), down.end(), place) - down.begin());
                if (left > 0 && dice.pick (still) < left)
                {
                    s[i++] = place;
                    --left;
                }
            }
        }
        else if (way < 0.8)   // three, three and two
        {
            const auto low = any ({ 4, 4, 2 }), one = any ({ 7, 9 });
            s = { 0, low, one, 0, low, other ({ 7, 9, 11 }, one), 0, any ({ 4, 7 }) };
        }
        else   // the root, and a line that moves over it
        {
            const auto one = any ({ 7, 4, 9 }), two = other ({ 7, 9, 11 }, one), three = other ({ 7, 9, 11, 6 }, two);
            s = { 0, one, 0, two, 0, three, 0, other ({ 4, 6, 7 }, three) };
        }
        return s;
    }

    // The question goes from home to another chord. The answer starts on another again and comes home. Both is the two at twice the
    // speed. At Busy 0 there are three notes of each time round: its root, its highest, and one more.
    void roll() noexcept
    {
        Random dice { settings.seed };
        dice = dice.stream ("rolling");
        const auto shape = shapeFrom (dice);
        // The chords MelodyMKR's deep note goes to in each scale, so none is a diminished one. The likeliest first.
        static constexpr std::array<std::array<int, 3>, 4> chords { { { -2, -4, -1 }, { -1, -4, 2 }, { -2, -1, 2 }, { -2, -1, 2 } } };
        const auto& to = chords[static_cast<std::size_t> (std::clamp (settings.scale, 0, 3))];
        const auto pick = dice.next();
        const auto first = pick < 0.5 ? std::size_t { 0 } : pick < 0.75 ? std::size_t { 1 } : std::size_t { 2 };
        const auto second = (first + 1 + dice.pick (2)) % 3;
        const auto homeAt = dice.chance (0.5) ? 0 : 7;

        const auto top = static_cast<std::size_t> (std::max_element (shape.begin(), shape.end()) - shape.begin());
        auto more = 1 + dice.pick (7);
        while (more == top)
            more = 1 + dice.pick (7);
        std::array<std::size_t, 5> rest {};
        for (std::size_t i = 1, k = 0; i < 8; ++i)
            if (i != top && i != more)
                rest[k++] = i;
        for (std::size_t i = rest.size() - 1; i > 0; --i)
            std::swap (rest[i], rest[dice.pick (i + 1)]);

        // Each time round: which chord, and whether it ends at home.
        struct Round
        {
            int chord = 0;
            bool isLast = false;
        };
        hooks::List<Round, 4> rounds;
        if (settings.part != answer)
        {
            rounds.add ({ 0, false });
            rounds.add ({ to[first], false });
        }
        if (settings.part != question)
        {
            rounds.add ({ to[second], false });
            rounds.add ({ 0, true });
        }
        const auto each = length / static_cast<double> (rounds.count);
        const auto step = [&] (std::size_t round, std::size_t i, bool isOwn) {
            const auto place = rounds[round].isLast && i == 7 ? homeAt : shape[i] + rounds[round].chord;
            const auto force = i == 0 ? 0.8 : i == top ? 0.75 : i % 2 == 0 ? 0.62 : 0.56;
            return Step { (static_cast<double> (round) + static_cast<double> (i) / 8.0) * each, place, force, isOwn };
        };
        own = between = {};
        for (std::size_t round = 0; round < rounds.count; ++round)
            for (std::size_t i = 0; i < 8; ++i)
                if (i == 0 || i == top || i == more)
                    own.add (step (round, i, true));
        for (const auto i : rest)
            for (std::size_t round = 0; round < rounds.count; ++round)
                between.add (step (round, i, false));
    }

    void remake() noexcept
    {
        if (made)
            return;
        made = true;
        if (settings.style == rolling)
        {
            roll();
            hasSong = false;
        }
        else if (! hasSong || songSeed != settings.seed || songPart != settings.part)
        {
            if (! hasSong || songSeed != settings.seed)
                song = hooks::songOf (settings.seed);
            hasSong = true;
            songSeed = settings.seed;
            songPart = settings.part;
            own = {};
            for (const auto& note : song.tunes[static_cast<std::size_t> (settings.part)])
                own.add ({ note.beat / 2.0, note.place, note.force, true });
            placeBetween (own);
        }
        notes = together (own, between, static_cast<std::size_t> (std::lround (settings.busy * static_cast<double> (between.count))));
    }

    static constexpr std::size_t slots = 64;   // thirty-seconds in two bars

    Settings settings;
    Random random { 1 };
    hooks::Song song;
    Line own, between, notes;
    std::array<int, slots> wander {};
    std::uint32_t songSeed = 0;
    int songPart = 0;
    bool hasSong = false, made = false;

    Clock::Now now;
    Events events;
    double start = 0.0, reached = 0.0, offAt = 0.0;
    int sounding = 0, sinceStrike = 1 << 20;
    bool on = false, isPlaying = false, begins = false;
};
}
