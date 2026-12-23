#pragma once

#include "Buffer.h"
#include "Frame.h"
#include "Glide.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// A window into a frozen Buffer, played in grains, so its speed and its pitch are apart: Speed walks through the
// window (1 as recorded, 0.5 half as fast at the same pitch, 0 holding one spot, below 0 backwards), Pitch is how fast
// each grain plays. From Hold Music.
//
// Every grain is placed where its waveform best continues the one before (WSOLA: searched up to 11 ms either way), so
// held notes don't beat or cancel, and a stretch sounds like the sound itself, only slower or faster. A hit is played
// once, sharp: the grain before it stops where the hit begins, and the hit starts its own grain, just before it, so the
// grain is fully up when the hit comes.
// That holds wherever the hit falls: at the loop's join, where the playhead cuts to, or as the speed changes.
// At Speed 1 and Pitch 0 every grain continues the last exactly: the sound itself. Pitched up, each grain is read
// through a filter as wide as its step, so it doesn't alias. Speed glides, so turning it never jumps.
//
// Grains off: 43 ms grains overlapping by half. Grains on: grains of Grain's length, and three amounts, all clean at 0.
// Cloud overlaps more grains (2 to 8 deep) and sprays where they start, from a smear to a wash; Shimmer moves each
// grain's pitch a little, then sends some up an octave; Width pans each grain somewhere across the stereo field.
//
// Slices cut the window into equal parts, each a slot the playhead passes through, as an Octatrack's trigs. A slot can
// be turned off (never heard), and has its own settings, its parameter locks (slice()): Chance, rolled each time the
// playhead comes into it; Pitch, on top of the window's; Level; Reverse, played backwards within itself; Retrig, its
// first part repeated 2 to 8 times; and Nudge, its start earlier or later by up to half a slice (micro-timing), the
// slot before it ending there. Where a slot plays on from the one before (plain, not nudged), the sound carries on as
// it was; where it doesn't, it starts sharp on its own first sound, and what was playing goes in 3 ms. Muting and
// Level fade in 3 ms. A reversed or retrigged slot is heard only from its own part of the sound.
//
// Vary: each slot's Pitch, Level, Retrig, Nudge, Send and Reverse can move by a random amount, rolled anew each time
// round as the playhead leaves the slot, so it holds while the slot plays. Rolls lean small (triangular): Pitch by up to
// Vary semitones either way (whole semitones from 1 up, cents below 1), Level down by up to Vary, Nudge by up to Vary
// of a slice either way, Send up by up to Vary; Retrig and Reverse by chance: Vary is how likely a slot repeats more
// than set, or plays the other way. At 0 nothing is rolled, and nothing moves.
//
// Send: each slot's own amount of it (unsliced, the window's), in sent() beside what tick() gives, for an effect such as
// a reverb. As Level, it is the amount of the slot the playhead is in, gliding to the next in 3 ms.
//
// Follow: told where the loop is, how long, where in it the playhead should be and how fast to go, it plays there, for a
// loop kept in time by Phase.h. It cuts only when told the loop jumped, or when it is over 20 ms out; less than that it
// catches up by walking a little faster or slower. It does no beat maths of its own.
//
// Position is where the window starts, across what was frozen, oldest on the left. Size is the part of what lies from
// there to the newest sound, so the knob is never dead. The window is a loop: a grain that reaches its end carries on
// from its start, so nothing past the end is heard, and the last 10 ms crossfade (equal power) into what leads into the
// start, so the join doesn't click wherever it falls. The loop is exactly the window's length.
namespace rumination
{
class Window
{
public:
    static constexpr double shortest = 0.04;   // seconds of window
    static constexpr int most = 12;            // grains at once

    // One slice's own settings.
    struct Slice
    {
        double chance = 1.0;      // 0 to 1
        double semitones = 0.0;   // -24 to 24, on top of the window's
        double level = 1.0;       // 0 to 1
        bool reverse = false;
        int retrig = 1;           // 1 to 8: its first 1/retrig repeated that many times
        double nudge = 0.0;       // -0.5 to 0.5 of a slice: its start earlier or later
        double send = 0.0;        // 0 to 1: how much of it goes to sent()
        // Vary, each 0 for none: pitch in semitones (0 to 12), level (0 to 1, down), retrig and reverse (chances, 0 to
        // 1), nudge (0 to 0.25 of a slice), send (0 to 1, up).
        double pitchVary = 0.0, levelVary = 0.0, retrigVary = 0.0, nudgeVary = 0.0, sendVary = 0.0, reverseVary = 0.0;
    };

    struct Settings
    {
        double position = 0.0;    // 0 to 1
        double size = 1.0;        // 0 to 1, of what lies from Position to the newest sound
        double semitones = 0.0;
        double speed = 1.0;       // -2 to 2
        double grain = 0.1;       // seconds, 0.01 to 0.5, with Grains on
        bool playing = true;      // its transport: stopped, it fades out; played again, it starts from its start
        bool grains = false;
        double cloud = 0.0, shimmer = 0.0, width = 0.0;   // 0 to 1, with Grains on
        int slices = 0;           // 0 (none), or how many equal parts, up to 32
        std::uint32_t off = 0;    // slice k is off where bit k is set
        std::uint32_t restarts = 0;   // each time it goes up, back to the start (RTZ), the grains playing cut in 2 ms
        // Follow: these, in samples, in place of Position and Size; speed is then exact, up to 8, and doesn't glide.
        bool follow = false;
        double start = 0.0, length = 1.0;   // the loop, from the oldest place in the buffer
        double place = 0.0;                 // how far into it the playhead should be now
        bool cut = false;                   // it has jumped there
        double send = 0.0;        // 0 to 1: unsliced, how much goes to sent()
        // Size as a part of all that is recorded, so moving Position slides the window and keeps its length (up to the
        // newest sound, where it is cut short). Off: a part of what lies from Position to the newest sound.
        bool keepLength = false;
    };

    void prepare (double newRate, std::uint32_t seed = 1)
    {
        rate = newRate;
        random = seed * 2654435761u + 1u;
        cleanSpan = std::round (0.0427 * rate);   // 2048 at 48 kHz
        widest = std::round (0.0107 * rate);  // how far either way a grain may move to line up
        lastStart = -1.0;
        playedHit = -1e18;
        fade = glideOver (0.015, rate);
        gate = 1.0 / (0.003 * rate);
        slide = glideOver (0.03, rate);
        gain = {};
        grains = {};
        seen = 0;
        toBegin = begin = 0.0;
        toLength = length = 1.0;
        scan = 0.0;
        speed = 1.0;
        untilNext = 0.0;
    }

    // A slice's own settings, kept until changed; clearSlices() puts them all back.
    void slice (int k, const Slice& s) noexcept
    {
        if (k < 0 || k >= 32)
            return;
        pattern[static_cast<std::size_t> (k)] = { std::clamp (s.chance, 0.0, 1.0), std::clamp (s.semitones, -24.0, 24.0),
                                                  std::clamp (s.level, 0.0, 1.0), s.reverse, std::clamp (s.retrig, 1, 8),
                                                  std::clamp (s.nudge, -0.5, 0.5), std::clamp (s.send, 0.0, 1.0),
                                                  std::clamp (s.pitchVary, 0.0, 12.0), std::clamp (s.levelVary, 0.0, 1.0),
                                                  std::clamp (s.retrigVary, 0.0, 1.0), std::clamp (s.nudgeVary, 0.0, 0.25),
                                                  std::clamp (s.sendVary, 0.0, 1.0), std::clamp (s.reverseVary, 0.0, 1.0) };
    }
    void clearSlices() noexcept
    {
        pattern = {};
        rolls = {};
    }

    // Every few samples, or as often as the controls change.
    void set (const Settings& s, const Buffer& buffer) noexcept
    {
        settings = s;
        const auto fastest = s.follow ? 8.0 : 2.0;
        settings.speed = std::clamp (s.speed, -fastest, fastest);
        settings.grain = std::clamp (s.grain, 0.01, 0.5);
        settings.cloud = std::clamp (s.cloud, 0.0, 1.0);
        settings.shimmer = std::clamp (s.shimmer, 0.0, 1.0);
        settings.width = std::clamp (s.width, 0.0, 1.0);
        settings.slices = std::clamp (s.slices, 0, 32);
        const auto whole = static_cast<double> (buffer.length()), first = static_cast<double> (buffer.firstHeld());
        const auto least = std::round (shortest * rate);
        toBegin = std::min (std::round (first + std::clamp (s.position, 0.0, 1.0) * (whole - first)), whole - least);
        if (s.keepLength)
            toLength = std::min (std::round (least + std::clamp (s.size, 0.0, 1.0) * std::max (0.0, whole - first - least)), whole - toBegin);
        else
            toLength = std::round (least + std::clamp (s.size, 0.0, 1.0) * std::max (0.0, whole - toBegin - least));
        if (s.follow)
        {
            toBegin = s.start;
            toLength = std::max (1.0, s.length);
        }
        step = std::exp2 (std::clamp (s.semitones, -24.0, 24.0) / 12.0);
        followFresh = s.follow;
        if (! s.follow)
            trim = 0.0;
    }

    // One frame of the window, after the buffer has recorded it. Nothing while the buffer isn't frozen.
    Frame tick (const Buffer& buffer) noexcept
    {
        const auto play = buffer.isOn() && settings.playing;
        gain.to = play ? 1.0 : 0.0;
        const auto again = play && ! wasPlaying && gain.now < 1e-5;   // played after it had faded out
        wasPlaying = play;
        if ((buffer.freezeCount() != seen && buffer.isOn()) || again)
        {
            // A new freeze, or Play: start at the window's beginning (its end, backwards), with nothing left over.
            seen = buffer.freezeCount();
            begin = toBegin;
            length = toLength;
            speed = settings.speed;
            scan = speed < 0.0 ? begin + length - 1.0 : begin;
            grains = {};
            untilNext = 0.0;
            lastStart = -1.0;
            playedHit = -1e18;
            restarted = settings.restarts;
            heard.fill (true);
            if (settings.follow)
                gain.jump();   // on the beat at once: a 15 ms rise would take the front off it. Its grain rises in 3 ms
            freshStart();
        }
        if (settings.restarts != restarted)
        {
            // Back to the start: what is playing goes in 2 ms, and the scan starts again at the window's start.
            restarted = settings.restarts;
            for (auto& g : grains)
                if (g.remaining > 0.0 && g.cut < 0.0)
                    g.cut = 0.002 * rate;
            scan = speed < 0.0 ? begin + length - 1.0 : begin;
            untilNext = 0.0;
            lastStart = -1.0;
            playedHit = -1e18;
            freshStart();
        }
        const auto level = gain.tick (fade);
        sentOut = {};
        if (level < 1e-5 && ! play)
        {
            // Silent and stopped: the window is where it is set, at once, so the screen follows Position and Size
            // while stopped. Nothing is heard, so nothing jumps.
            begin = toBegin;
            length = toLength;
            return {};
        }

        begin += (toBegin - begin) * slide;
        length += (toLength - length) * slide;
        speed += (settings.speed - speed) * slide;
        if (std::abs (settings.speed - speed) < 1e-6)
            speed = settings.speed;

        if (followFresh)
        {
            followFresh = false;
            followOn();
        }

        // Which slot the playhead is in, and where in the sound that is. Coming into a slot, its Chance is rolled; where
        // it doesn't carry on from the one before, it starts sharp, on its own.
        here = locate (scan);
        if (here.k != owner || here.part != part)
        {
            const auto joined = here.k != owner ? wasPlain && here.plain : false;
            if (here.k != owner && here.k >= 0)
            {
                const auto chance = pattern[static_cast<std::size_t> (here.k)].chance;
                heard[static_cast<std::size_t> (here.k)] = chance >= 1.0 || noise() < chance;
            }
            if (here.k != owner && owner >= 0)
                roll (owner);   // for next time round
            if (! joined && owner != -2)
                cutHere();
            owner = here.k;
            part = here.part;
            wasPlain = here.plain;
        }

        untilNext -= 1.0;
        if (untilNext <= 0.0)
            startNext (buffer);

        Frame out;
        for (auto& g : grains)
        {
            if (g.remaining <= 0.0)
                continue;
            auto shape = 0.5 - 0.5 * std::cos (6.283185307179586 * g.age / g.span);
            if (g.sharp && g.age < g.span / 2.0)
                shape = std::min (1.0, g.age / (g.rise * rate));   // a cut: up in 3 ms, as what it cuts goes down; a hit: 1 ms
            if (g.cut >= 0.0)
            {
                shape *= g.cut / (0.002 * rate);   // stopped where a hit begins: down in 2 ms
                g.cut -= 1.0;
                if (g.cut <= 0.0)
                    g.remaining = 0.0;
            }
            if (settings.slices > 1)
            {
                // Towards how loud its slot is (0 if off, or if the grain is from before a cut, or reads 1.5 ms from now
                // outside the slot's part of the sound), so it is half faded at the edge.
                const auto to = gainOf (g, g.at + 0.0015 * rate * g.step);
                g.open = to > g.open ? std::min (to, g.open + gate) : std::max (to, g.open - gate);
                shape *= g.open;
            }
            if (shape > 0.0)
            {
                const auto sound = read (buffer, g);
                const auto l = static_cast<float> (shape * g.weight * g.left) * sound.left;
                const auto r = static_cast<float> (shape * g.weight * g.right) * sound.right;
                out.left += l;
                out.right += r;
                sentOut.left += l;
                sentOut.right += r;
            }
            g.at += g.step;
            g.age += 1.0;
            g.remaining -= 1.0;
        }

        // The scan walks through the window and goes round.
        scan += speed + trim;
        walked += std::abs (speed + trim);
        if (scan >= begin + length)
            scan = begin + std::fmod (scan - begin, std::max (1.0, length));
        else if (scan < begin)
            scan = begin + length - std::fmod (begin - scan, std::max (1.0, length));

        const auto amount = sendOf (here.k);
        sending = amount > sending ? std::min (amount, sending + gate) : std::max (amount, sending - gate);
        out.left *= static_cast<float> (level);   // each grain's weight already makes its overlap add to 1
        out.right *= static_cast<float> (level);
        sentOut.left *= static_cast<float> (level * sending);
        sentOut.right *= static_cast<float> (level * sending);
        return out;
    }

    // What the last tick() sent, each grain by its slot's Send.
    Frame sent() const noexcept { return sentOut; }

    // As parts of the whole buffer, for the picture.
    // Its grains are at work: it has stretched, pitched or reversed sound in the last half second. Otherwise it plays what was
    // recorded as it was, whatever Grain is.
    bool stretching() const noexcept { return stretchHeld > 0.0; }
    double shownBegin (const Buffer& buffer) const noexcept { return (buffer.isOn() ? begin : toBegin) / static_cast<double> (buffer.length()); }
    double shownLength (const Buffer& buffer) const noexcept { return (buffer.isOn() ? length : toLength) / static_cast<double> (buffer.length()); }
    double shownHead (const Buffer& buffer) const noexcept { return scan / static_cast<double> (buffer.length()); }

private:
    struct Grain
    {
        double at = 0.0, step = 1.0, age = 0.0, span = 1.0, remaining = 0.0, weight = 0.5, cut = -1.0;
        bool sharp = false;
        double left = 1.0, right = 1.0, open = 1.0;   // its pan, and its slice gate
        std::uint32_t run = 0;                        // since which cut
        double lo = -1e18, hi = 1e18;                 // the part of the sound its slot may be heard from
        bool filtered = false;                        // pitched up: read through its filter
        double fed = 0.0;
        double rise = 0.003;                          // seconds, for a sharp one
        std::array<std::array<double, 5>, 4> filter {};
        std::array<std::array<double, 2>, 8> state {};
        std::array<Frame, 4> history {};
    };

    // Where the playhead is: its slot, the place in the sound it plays (target), which way and at what pitch, the
    // part of the sound it may be heard from, which retrig part, and whether it simply carries on (plain).
    struct Where
    {
        int k = -1, part = 0;
        double target = 0.0, moving = 1.0, pitch = 1.0, lo = -1e18, hi = 1e18;
        bool plain = true;
    };
    Where locate (double at) const noexcept
    {
        Where w { -1, 0, at, speed, step, -1e18, 1e18, true };
        const auto n = settings.slices;
        if (n < 2)
            return w;
        const auto span = std::max (1.0, length), wide = span / n;
        const auto into = std::fmod (std::fmod (at - begin, span) + span, span);
        const auto edge = [&] (int k) { return (k + played (k).nudge) * wide; };
        // Its slot: the last whose (nudged) start it has passed, going round.
        auto k = n - 1;
        auto offset = 0.0;
        if (edge (0) < 0.0 && into >= span + edge (0))
        {
            k = 0;
            offset = into - (span + edge (0));
        }
        else
        {
            while (k > 0 && edge (k) > into)
                --k;
            offset = edge (k) <= into ? into - edge (k) : into + span - edge (n - 1);
            if (edge (k) > into)
                k = n - 1;
        }
        const auto own = played (k);
        const auto from = begin + k * wide, partLength = wide / own.retrig;
        w.k = k;
        w.plain = ! own.reverse && own.retrig == 1 && own.nudge == 0.0;
        auto o = offset;
        if (own.retrig > 1)
        {
            w.part = std::min (own.retrig - 1, static_cast<int> (offset / partLength));
            o = std::fmod (offset, partLength);
        }
        if (own.reverse)
        {
            o = partLength - 1.0 - o;
            w.moving = -speed;
        }
        w.target = from + o;
        w.pitch = step * std::exp2 (own.semitones / 12.0);
        if (! w.plain)
            w.lo = from;
        if (own.reverse || own.retrig > 1)
            w.hi = from + partLength;
        return w;
    }

    // How loud a grain is in the slot the playhead is in: 0 if the slot is off or lost its Chance, if the grain is from
    // before a cut, or if it reads outside the slot's part of the sound; else the slot's Level.
    double gainOf (const Grain& g, double reading) const noexcept
    {
        if (here.k < 0)
            return 1.0;
        if (g.run != run || reading < g.lo || reading >= g.hi || ((settings.off >> here.k) & 1u) != 0u || ! heard[static_cast<std::size_t> (here.k)])
            return 0.0;
        return played (here.k).level;
    }

    // Following: the window as it is told, and the playhead to where it should be.
    void followOn() noexcept
    {
        begin = toBegin;
        length = toLength;
        speed = settings.speed;
        const auto due = begin + std::clamp (settings.place, 0.0, length);
        const auto off = std::remainder (due - scan, length);
        if (std::abs (off) > (settings.cut ? 1.0 : 0.02 * rate))
        {
            for (auto& g : grains)
                if (g.remaining > 0.0 && g.cut < 0.0)
                    g.cut = 0.002 * rate;
            scan = due;
            trim = 0.0;
            playedHit = -1e18;
            freshStart();
            return;
        }
        trim = std::clamp (off / (0.05 * rate), -0.05, 0.05) * std::abs (speed);
        if (scan < begin || scan >= begin + length)   // the window moved: the same sound, round the loop
            scan = begin + std::fmod (std::fmod (scan - begin, length) + length, length);
    }

    // A cut: what is playing goes in 3 ms, and the next grain starts now, sharp, where the playhead is.
    void cutHere() noexcept
    {
        ++run;
        lastStart = -1.0;
        untilNext = 0.0;
        sharpNext = true;
    }
    void freshStart() noexcept
    {
        for (int k = 0; k < std::min (settings.slices, 32); ++k)
            roll (k);
        owner = -2;
        part = 0;
        wasPlain = true;
        cutHere();
    }

    // The next grain: how long, how often, where (lined up, then sprayed by Cloud), its pitch and its pan.
    void startNext (const Buffer& buffer) noexcept
    {
        // Where the playhead is, through its slot's settings (locate()).
        const auto target = here.target, moving = here.moving, pitch = here.pitch;
        const auto backwards = moving < 0.0;
        const auto on = settings.grains;
        const auto span = on ? std::round (std::max (0.01 * rate, settings.grain * rate)) : cleanSpan;   // 0.0427 s: as off
        const auto deep = on ? 2 + static_cast<int> (settings.cloud * 6.999) : 2;   // Hann adds up flat at any whole depth
        const auto hop = std::max (0.002 * rate, span / deep);
        untilNext += hop;

        // Lined up, the grains add as one (2 / deep each); sprayed, as many (power, Hann's 3/8 each). Between, between.
        const auto cloud = on ? settings.cloud : 0.0;
        const auto weight = (1.0 - cloud) * 2.0 / deep + cloud / std::sqrt (0.375 * deep);
        const auto baseStep = backwards ? -pitch : pitch;
        auto grainStep = baseStep;
        auto left = 1.0, right = 1.0;
        if (on && settings.shimmer > 0.0)
        {
            grainStep *= std::exp2 ((noise() * 2.0 - 1.0) * std::min (settings.shimmer, 0.5) * 0.4 / 12.0);
            if (noise() < (settings.shimmer - 0.5) * 0.8)
                grainStep *= 2.0;
        }
        if (on && settings.width > 0.0)
        {
            const auto pan = (noise() * 2.0 - 1.0) * settings.width;
            left = std::sqrt (1.0 - pan);
            right = std::sqrt (1.0 + pan);
        }
        const auto spray = cloud * std::max (0.5 * span, 0.02 * rate);
        if (sharpNext)
        {
            // After a cut: straight where the playhead is, rising in 2 ms.
            sharpNext = false;
            start (target, span, grainStep, weight, true, left, right);
            lastStart = target;
            soundedTo = backwards ? -1e18 : target + hop * baseStep;
            return;
        }
        if (cloud > 0.25)
        {
            // Sprayed this far, lining up is lost in it: placed by the scan alone.
            start (target + spray * (noise() * 2.0 - 1.0), span, grainStep, weight, false, left, right);
            lastStart = -1.0;
            soundedTo = -1e18;
            return;
        }
        place (buffer, target, moving, baseStep, span, hop, grainStep, weight, left, right, spray);
    }

    // One mono sample of the window as a loop, for lining grains up.
    float mono (const Buffer& buffer, double place) const noexcept
    {
        const auto f = looped (buffer, place);
        return f.left + f.right;
    }

    // The next grain, where the scan is, moved up to `reach` either way to where its waveform best continues the grain
    // before, then sprayed by up to `spray`. Playing forwards, a hit is played once: grains before it stop short of it,
    // and once the scan has reached it, it starts a grain of its own.
    // `target` is where the grain should be, moving at `moving` (Speed, turned round in a reversed slice).
    void place (const Buffer& buffer, double target, double moving, double baseStep, double span, double hop, double grainStep, double weight,
                double left, double right, double spray) noexcept
    {
        const auto reach = std::min (widest, std::max (16.0, span / 2.0));
        const auto sprayed = [&] (double at) { return spray > 0.0 ? at + spray * (noise() * 2.0 - 1.0) : at; };
        const auto plain = std::abs (moving - 1.0) < 1e-9 && std::abs (baseStep - 1.0) < 1e-9;
        stretchHeld = plain ? std::max (0.0, stretchHeld - hop) : 0.5 * rate;
        auto natural = lastStart + hop * baseStep;
        if (! plain && lastStart > -0.5)
            natural = target + std::remainder (natural - target, std::max (1.0, length));   // going round the loop isn't a jump
        // How far the last grain's continuation is from the scan, past what Speed and Pitch apart account for.
        const auto jumped = lastStart < -0.5 || std::abs (natural - target) - hop * std::abs (moving - baseStep) > 4.0 * reach;
        if (jumped || plain)
        {
            // The first grain, one after a jump (the window moved, or went round), or Speed 1 at Pitch 0: no searching.
            // Following, a stretch can have left the last grain off the playhead: over 1 ms, this one goes back to it.
            const auto astray = settings.follow && std::abs (natural - target) > 0.001 * rate;
            const auto at = jumped || astray ? target : natural;
            start (sprayed (at), span, grainStep, weight, false, left, right);
            // Carrying on from the last grain, within 1 ms, round the loop or not: all it reads is heard as it is.
            const auto carries = lastStart > -0.5 && std::abs (std::remainder (at - natural, std::max (1.0, length))) <= 0.001 * rate;
            soundedTo = carries && baseStep > 0.0 ? at + hop * baseStep : -1e18;
            lastStart = at;
            return;
        }

        const auto sounded = soundedTo > -1e17 ? target + std::remainder (soundedTo - target, std::max (1.0, length)) : -1e18;
        soundedTo = -1e18;

        // Where to look, kept inside the window when it has room, so a grain near its start isn't taken from its end.
        auto lowest = target - reach, highest = target + reach;
        if (length > 4.0 * reach + span * std::abs (baseStep))
        {
            const auto shift = std::max (0.0, begin - lowest) - std::max (0.0, highest + span * std::abs (baseStep) - (begin + length));
            lowest += shift;
            highest += shift;
        }
        if (baseStep > 0.0)
        {
            const auto hit = hitNear (buffer, target - hop * std::abs (moving), target + span * baseStep, span, sounded);
            // The hit's grain starts 1.5 ms of sound before it, when the playhead is at `cue`, so it is up when the hit comes and
            // the hit is on time at any speed. With less time than that left, it starts nearer the hit.
            const auto lead = 0.0015 * rate, travel = std::max (1e-6, moving), cue = hit - lead * moving / baseStep;
            if (hit > -1e17 && cue <= target + 1.0)
            {
                const auto from = hit - std::clamp ((hit - target) / travel * baseStep, 0.0, lead);
                for (auto& g : grains)
                    if (g.remaining > 0.0 && g.cut < 0.0)
                        g.cut = 0.002 * rate;
                start (from, span, grainStep, weight, true, left, right, 0.001);
                lastStart = from;
                playedHit = hit;
                playedAt = walked;
                soundedTo = from + hop * baseStep;
                return;
            }
            if (hit > -1e17)
            {
                // A hit ahead: this grain ends where it begins, even if that means going back over what came before,
                // and if the scan reaches it before the next grain is due, the next grain comes when it does, so the
                // hit is on time to the sample.
                highest = std::min (highest, hit - lead - span * baseStep);
                lowest = std::min (lowest, highest);
                const auto due = (cue - target) / travel;
                if (due < untilNext)
                    untilNext = std::max (1.0, std::ceil (due));
            }
        }

        // Line up: where the last grain would have gone on to, against each place from lowest to highest, every 4th
        // sample of half a grain, every 2nd place; then the best of those, to the sample.
        const auto compared = std::clamp (static_cast<int> (span / 8.0), 16, 256);   // half a grain, every 4th sample
        std::array<float, 256> want {};
        for (int k = 0; k < compared; ++k)
            want[static_cast<std::size_t> (k)] = mono (buffer, natural + 4.0 * k * baseStep);
        const auto travel = 4.0 * compared * baseStep;
        const auto low = lowest + std::min (0.0, travel), high = highest + std::max (0.0, travel);
        const auto across = static_cast<int> (std::min<double> (static_cast<double> (region.size()), (high - low) / 2.0 + 2.0));
        for (int m = 0; m < across; ++m)
            region[static_cast<std::size_t> (m)] = mono (buffer, low + 2.0 * m);
        const auto places = static_cast<int> ((highest - lowest) / 2.0);
        auto best = 0;
        auto bestScore = -1e30f;
        for (int d = 0; d <= places; ++d)
        {
            auto score = 0.0f;
            for (int k = 0; k < compared; ++k)
            {
                const auto at = static_cast<int> (std::lround ((lowest - low) / 2.0 + d + 2.0 * k * baseStep));
                if (at >= 0 && at < across)
                    score += want[static_cast<std::size_t> (k)] * region[static_cast<std::size_t> (at)];
            }
            if (score > bestScore)
            {
                bestScore = score;
                best = d;
            }
        }
        auto chosen = lowest + 2.0 * best;
        auto bestFine = -1e30f;
        for (int fine = -1; fine <= 1; ++fine)
        {
            const auto at = lowest + 2.0 * best + fine;
            if (at > highest)
                continue;
            auto score = 0.0f;
            for (int k = 0; k < compared; ++k)
                score += want[static_cast<std::size_t> (k)] * mono (buffer, at + 4.0 * k * baseStep);
            if (score > bestFine)
            {
                bestFine = score;
                chosen = at;
            }
        }
        start (sprayed (chosen), span, grainStep, weight, false, left, right);
        lastStart = chosen;
    }

    // Where a hit begins between from and to, if one does and it hasn't been played: the sound over 2 ms jumping to 8
    // times what it was over the 20 ms before, and loud enough to hear. The first one found. One is played if it is within
    // a grain of the hit last played, the short way round the loop, until the playhead has gone half way round; or if it
    // lies before `sounded`, up to where the grain before has let everything be heard.
    double hitNear (const Buffer& buffer, double from, double to, double span, double sounded) noexcept
    {
        // The 2 ms blocks are always the same ones, so a hit is found at one place, however near the playhead is to it.
        const auto small = 0.002 * rate;
        from = std::floor (from / small) * small;
        const auto comesRound = length > 2.0 * (to - from);   // else a loop so short that a hit never leaves what is looked at
        const auto wasPlayed = [&] (double at) {
            if (playedHit < -1e17)
                return false;
            return comesRound ? walked - playedAt < 0.5 * length && std::abs (std::remainder (at - playedHit, length)) < span
                              : std::abs (at - playedHit) < span;
        };
        // The sound's energy in 2 ms blocks, every 4th sample, from 20 ms before `from`: each block against the ten
        // before it.
        constexpr int before = 10;
        const auto blocks = std::min (static_cast<int> (hitBlocks.size()), before + static_cast<int> (std::ceil ((to - from) / small)));
        for (int b = 0; b < blocks; ++b)
        {
            const auto at = from + (b - before) * small;
            auto sum = 0.0;
            for (double i = 0.0; i < small; i += 4.0)
            {
                const auto v = static_cast<double> (mono (buffer, at + i));
                sum += v * v;
            }
            hitBlocks[static_cast<std::size_t> (b)] = sum / std::max (1.0, small / 4.0);
        }
        auto earlier = 0.0;
        for (int b = 0; b < before && b < blocks; ++b)
            earlier += hitBlocks[static_cast<std::size_t> (b)];
        for (int b = before; b < blocks; ++b)
        {
            const auto at = from + (b - before) * small, now = hitBlocks[static_cast<std::size_t> (b)];
            if (now > 1e-4 && now > 8.0 * earlier / before && ! wasPlayed (at))
            {
                if (at + small > sounded)
                    return at;
                playedHit = at;
                playedAt = walked;
            }
            earlier += now - hitBlocks[static_cast<std::size_t> (b - before)];
        }
        return -1e18;
    }

    // The window as a loop: a place wrapped into it, and near its end crossfaded into what comes just before its start,
    // so the end runs into the start as if they were joined.
    Frame looped (const Buffer& buffer, double place) const noexcept
    {
        const auto span = std::max (1.0, length);
        place = begin + std::fmod (std::fmod (place - begin, span) + span, span);
        const auto join = std::min (0.01 * rate, 0.5 * span), left = begin + span - place;
        const Frame at { buffer.frozenAt (place, 0), buffer.frozenAt (place, 1) };
        if (left >= join)
            return at;
        const Frame before { buffer.frozenAt (place - span, 0), buffer.frozenAt (place - span, 1) };
        const auto x = left / join;   // 1 where the join starts, 0 at the end
        const auto keep = static_cast<float> (std::sin (1.5707963267948966 * x)), take = static_cast<float> (std::cos (1.5707963267948966 * x));
        return { at.left * keep + before.left * take, at.right * keep + before.right * take };
    }

    // One sample of a grain. Pitched up, what it reads is filtered first, at the buffer's own rate, below what can be
    // played back at its step (8th-order Butterworth, at 0.42 of the rate over the step), so it doesn't alias.
    Frame read (const Buffer& buffer, Grain& g) const noexcept
    {
        if (! g.filtered)
            return looped (buffer, g.at);
        // The grain reads a stream of the buffer's samples, backwards for a grain that plays backwards; u is where it is.
        const auto u = g.step > 0.0 ? g.at : -g.at;
        const auto whole = std::floor (u);
        while (g.fed < whole + 2.0)
        {
            g.fed += 1.0;
            const auto in = looped (buffer, g.step > 0.0 ? g.fed : -g.fed);
            double l = in.left, r = in.right;
            for (std::size_t k = 0; k < 4; ++k)
            {
                const auto& q = g.filter[k];
                auto& zl = g.state[k * 2];
                auto& zr = g.state[k * 2 + 1];
                const auto ol = q[0] * l + zl[0], orr = q[0] * r + zr[0];
                zl[0] = q[1] * l - q[3] * ol + zl[1];
                zl[1] = q[2] * l - q[4] * ol;
                zr[0] = q[1] * r - q[3] * orr + zr[1];
                zr[1] = q[2] * r - q[4] * orr;
                l = ol;
                r = orr;
            }
            g.history = { g.history[1], g.history[2], g.history[3], Frame { static_cast<float> (l), static_cast<float> (r) } };
        }
        const auto x = static_cast<float> (u - whole);
        const auto cubic = [x] (float a, float b, float c, float d) {
            return b + 0.5f * x * (c - a + x * (2.0f * a - 5.0f * b + 4.0f * c - d + x * (3.0f * (b - c) + d - a)));
        };
        const auto& h = g.history;
        return { cubic (h[0].left, h[1].left, h[2].left, h[3].left), cubic (h[0].right, h[1].right, h[2].right, h[3].right) };
    }

    void start (double at, double span, double grainStep, double weight, bool sharp, double left, double right, double rise = 0.003) noexcept
    {
        auto* free = &grains[0];
        for (auto& g : grains)
            if (g.remaining <= free->remaining)
                free = &g;   // a free one, or else the one nearest its end
        *free = { at, grainStep, 0.0, span, span, weight, -1.0, sharp, left, right, 1.0 };
        auto& g = *free;
        g.rise = rise;
        g.filtered = std::abs (grainStep) > 1.05;
        if (g.filtered)
        {
            const auto w = 6.283185307179586 * 0.42 / std::abs (grainStep);
            const auto c = std::cos (w), s = std::sin (w);
            constexpr std::array qs { 0.5097955791041592, 0.6013448869350453, 0.8999762231364156, 2.5629154477415055 };
            for (std::size_t k = 0; k < 4; ++k)
            {
                const auto alpha = s / (2.0 * qs[k]), a0 = 1.0 + alpha;
                g.filter[k] = { (1.0 - c) / 2.0 / a0, (1.0 - c) / a0, (1.0 - c) / 2.0 / a0, -2.0 * c / a0, (1.0 - alpha) / a0 };
            }
            g.state = {};
            g.history = {};
            // Run in over what comes before it, so the filter has settled when the grain begins.
            g.fed = std::floor (grainStep > 0.0 ? at : -at) - 1.0 - std::ceil (24.0 * std::abs (grainStep));
        }
        g.run = run;
        g.lo = here.lo;
        g.hi = here.hi;
        if (settings.slices > 1)
            g.open = gainOf (g, at + 0.0015 * rate * grainStep);
    }

    double noise() noexcept
    {
        random = random * 1664525u + 1013904223u;
        return static_cast<double> (random >> 8) / 16777216.0;
    }

    double rate = 48000.0, fade = 0.001, slide = 0.001, step = 1.0, speed = 1.0, gate = 0.01;
    Settings settings;
    Glide gain;
    std::array<Grain, most> grains {};
    Frame sentOut;
    double sending = 0.0;
    // A slot's Vary, rolled: what it adds to its own settings until the next roll.
    struct Roll
    {
        double semitones = 0.0, levelCut = 0.0, nudge = 0.0, send = 0.0;
        int retrig = 0;   // 0: as set
        bool flip = false;
    };
    std::array<Roll, 32> rolls {};
    void roll (int k) noexcept
    {
        const auto& s = pattern[static_cast<std::size_t> (k)];
        auto& r = rolls[static_cast<std::size_t> (k)];
        r = {};
        const auto both = [&] { return noise() + noise() - 1.0; };   // -1 to 1, mostly near 0
        if (s.pitchVary > 0.0)
        {
            const auto by = both() * s.pitchVary;
            r.semitones = s.pitchVary < 1.0 ? by : std::round (by);
        }
        if (s.levelVary > 0.0)
            r.levelCut = s.levelVary * std::abs (both());
        if (s.nudgeVary > 0.0)
            r.nudge = s.nudgeVary * both();
        if (s.sendVary > 0.0)
            r.send = s.sendVary * std::abs (both());
        if (s.retrigVary > 0.0 && noise() < s.retrigVary)
        {
            constexpr std::array more { 2, 3, 4, 8 };
            int count = 0;
            for (auto m : more)
                count += m > s.retrig ? 1 : 0;
            if (count > 0)
            {
                auto pick = std::min (count - 1, static_cast<int> (noise() * count));
                for (auto m : more)
                    if (m > s.retrig && pick-- == 0)
                        r.retrig = m;
            }
        }
        if (s.reverseVary > 0.0)
            r.flip = noise() < s.reverseVary;
    }
    Slice played (int k) const noexcept
    {
        auto s = pattern[static_cast<std::size_t> (k)];
        const auto& r = rolls[static_cast<std::size_t> (k)];
        s.semitones = std::clamp (s.semitones + r.semitones, -24.0, 24.0);
        s.level = std::max (0.0, s.level * (1.0 - r.levelCut));
        s.nudge = std::clamp (s.nudge + r.nudge, -0.5, 0.5);
        s.send = std::min (1.0, s.send + r.send);
        if (r.retrig > 0)
            s.retrig = r.retrig;
        s.reverse = s.reverse != r.flip;
        return s;
    }

    double sendOf (int k) const noexcept
    {
        return settings.slices > 1 && k >= 0 && k < 32 ? played (k).send : std::clamp (settings.send, 0.0, 1.0);
    }
    std::uint32_t seen = 0, random = 1, restarted = 0;
    std::array<Slice, 32> pattern {};
    std::array<bool, 32> heard = [] { std::array<bool, 32> all {}; all.fill (true); return all; }();   // won its Chance this time round
    Where here;
    int owner = -2, part = 0;
    bool wasPlain = true, sharpNext = false, followFresh = false;
    std::uint32_t run = 0;
    bool wasPlaying = false;
    double cleanSpan = 2048.0, widest = 512.0, lastStart = -1.0, playedHit = -1e18;
    double stretchHeld = 0.0;                // samples until stretching() is over
    double walked = 0.0, playedAt = 0.0;   // how far the playhead has gone, and had when that hit was played
    double soundedTo = -1e18;              // the last grain, and those before it, let all up to here be heard as it is
    std::array<float, 4096> region {};
    std::array<double, 1024> hitBlocks {};
    double toBegin = 0.0, begin = 0.0, toLength = 1.0, length = 1.0, scan = 0.0, untilNext = 0.0;
    double trim = 0.0;   // following: what the scan walks on top of Speed, to catch up
};
}
