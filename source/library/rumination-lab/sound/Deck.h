#pragma once

#include "Buffer.h"
#include "Clock.h"
#include "Frame.h"
#include "Glide.h"
#include "Onset.h"
#include "Phase.h"
#include "Reverb.h"
#include "Timeline.h"
#include "Window.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace rumination
{
// The slice deck: Hold Music's sound, whole, for any instrument built the same way. One Buffer, always recording up
// to ten minutes, worked like a tape deck; one Window into it, played in grains and cut into slices; the window's
// Level, Pan and FX Send; the slices' sends; a Space (the library Reverb) they feed; Balance with the input; and a
// ceiling. The behaviour is written out in the library README (The slice deck); this is it in code.
//
// Transport: Rec, Play and Rev are one at a time, as the page keeps them. Rec on: recording (the window is silent).
// Rec off: the buffer holds what it has (frozen) and the window can play. Play forwards from the window's start, Rev
// backwards from its end; neither: stopped, the window fades out in 15 ms. RTZ and Eject are presses: RTZ sends the
// window back to its start; Eject empties the buffer (the page turns Rec back on with it).
//
// Time. The host's song is written down beside the tape as it records (Clock.h, Timeline.h), SYNC on or off. SYNC off:
// free, Size in seconds and Speed smooth, whatever the host does. SYNC on:
//   - A window whose sound was recorded with the host playing is on its beats: its start on the nearest unit, its length
//     1, 2, 4, 8, 16... bars, or units under a bar. Phase.h says where it plays; its rules are in the library README (Time).
//   - Rec let go of marks the nearest of those lengths from a bar line. Early, it records on to the last bar line, then freezes and plays.
//   - A window mostly of sound from while the host wasn't playing has no beats: it is free, and Reading::beat is false.
//   - The host stops: the loop plays on, on its beats, at the tempo there was.
// Moving Position slides the window over the sound: what is playing goes on, each beat still on its own.
//
// Each host block: setHostTime(). Then, 32 samples or fewer at a time: set() with the settings (already modulated), then process(). read() says what the screen shows.
class Deck
{
public:
    static constexpr int slots = 16;

    struct Settings
    {
        bool record = true, play = false, reverse = false;
        bool rtz = false, eject = false;   // held while pressed: the deck acts on the press
        bool sync = false;   // keep time with the host
        // The window
        // Size is the window's length as a part of all that is recorded: Position slides it.
        double position = 0.0, size = 1.0, pitch = 0.0, speed = 1.0, grain = 0.0427;
        double boost = 1.0;                // the window made louder before Level, from 1: saturating softly, never past full level
        double pan = 0.0, level = 1.0, send = 0.0;
        int slices = 0;                    // 0, 2, 4, 8 or 16
        std::uint32_t off = 0;             // slice k off where bit k is set
        std::array<Window::Slice, slots> locks {};
        // The Space
        int spaceType = 3;                 // 1 Room .. 7 Space (the Reverb's types)
        double spaceSize = 1.15, spaceDecay = 1.6, spaceTone = 0.5, spaceReturn = 1.0;
        // The window's end, held: a part of all that is recorded, 0 to 1 (below 0: not held). On its beats, Position then moves
        // the start in whole lengths (1, 2, 4... bars) and the end stays. Free, move Size with Position instead.
        double holdEnd = -1.0;

        // Mix
        double balance = 0.5;              // 0 only the input, 1 only the window, both at full in the middle
        bool inputUntilPlaying = false;    // on: Balance turns the input down only while the window plays. Until then it is heard in full
        // Rec marks the loop: on, the first hit after Rec is pressed (or Eject) is its start; Rec let go of is its end.
        bool marks = true;
        double sensitivity = 0.5;          // to hits, 0 to 1 (Onset.h)
    };

    struct Reading
    {
        double begin = 0.0, size = 1.0, head = 0.0;   // parts of the buffer, for the screen
        bool heard = false;                           // playing, with Level up
        bool frozen = false;
        double recorded = 0.0;                        // seconds
        bool beat = false;                            // the window is on its beats (not free)
        bool following = false;                       // SYNC is on and the host is playing
        double beats = 0.0, barBeats = 4.0;           // on its beats: how many it is, and a bar
        double beatInBar = 0.0;                       // where in its bar it starts
        double songBeat = 0.0, barStart = 0.0;        // where the song is, and its bar began, while the host plays
        std::uint32_t starts = 0, stops = 0, jumps = 0, cuts = 0;   // counted: the host's, and the loop's own jumps
        bool waitingForBar = false;                   // Rec let go of: recording on to the loop's last bar line
        double waitingBeats = 0.0;                    // and how long the loop will be
        bool restarting = false, joining = false;     // playing, and waiting for the next bar: RTZ, or Speed back at 1
        bool stretching = false;                      // its grains are at work (else Grain changes nothing)
        double bpm = 120.0;                           // the tempo that counts
        double speed = 1.0;                           // as played: stepped with a beat, and backwards with Rev
        std::uint32_t ejects = 0;
        // The last loop Rec marked, as Position and Size (0 to 1) would give it; marked counts them, so a new one shows.
        double markedPosition = 0.0, markedSize = 1.0;
        std::uint32_t marked = 0;
        // While Rec is on: whether a start is marked, whether it still waits for the first hit, and how long ago the
        // start is (seconds; the press while waiting).
        bool armed = false, waiting = false;
        double startAgo = 0.0;
    };

    // seed: a plugin gives each copy its own (Seed.h), so two copies' Vary and chances don't roll the same.
    void prepare (double newRate, int maxBlock, double seconds = 600.0, std::uint32_t seed = 1)
    {
        rate = newRate;
        buffer.prepare (rate, seconds, 2);
        onset.prepare (rate);
        window.prepare (rate, seed);
        clock.prepare (rate);
        tapeBeats.prepare (rate);
        heldBeats.prepare (rate);
        space.prepare (rate);
        glide = 1.0 - std::exp (-1.0 / (0.02 * rate));
        const auto n = static_cast<std::size_t> (std::max (1, maxBlock));
        for (auto* v : { &wetL, &wetR, &sentL, &sentR, &spaceL, &spaceR })
            v->assign (n, 0.0f);
        reset();
    }

    void reset() noexcept
    {
        live = loop = 1.0;
        handing = 0;
        gain = pan = send = 0.0;
        boost = 1.0;
        wasRunning = rtzWas = ejectWas = waitingForEnd = loopMarked = wasOnBeats = restoredNow = false;
        restarts = beatRestarts = 0;
        tapeBeats.clear();
        heldBeats.clear();
        phase.reset();
        marked = {};
        frozenAt = 0;
        freezes = buffer.freezeCount();
        passedWas = lockBeat = 0.0;
        reading = {};
        counted = 0;
        startAt = lastHit = 0;
        startSet = waitingForHit = recordWas = false;
        lastHitSeen = false;
        holdMark = 0;
    }

    void set (const Settings& s) noexcept { settings = s; }

    // What the host says about time, before each of its blocks.
    void setHostTime (const engine::HostTime& time) noexcept { clock.block (time, true); }

    // What is frozen, with its beats, to keep with a project; false if nothing is. As Buffer's: saved() from the message
    // thread, restore() after prepare() with the audio thread held off.
    struct Saved
    {
        Buffer::Saved tape;
        std::vector<Timeline::Saved> beats;
    };
    bool saved (Saved& out) const
    {
        const auto before = buffer.freezeCount();
        if (! buffer.saved (out.tape))
            return false;
        const auto frames = static_cast<double> (out.tape.samples.size() / static_cast<std::size_t> (out.tape.channels));
        out.beats = heldBeats.saved (static_cast<double> (frozenAt) - frames);
        return buffer.freezeCount() == before;
    }
    void restore (const Saved& in)
    {
        const auto before = buffer.freezeCount();
        buffer.restore (in.tape);
        if (buffer.freezeCount() == before)
            return;
        // As Buffer puts it back: at this rate, the newest kept.
        const auto frames = static_cast<double> (in.tape.samples.size() / static_cast<std::size_t> (std::clamp (in.tape.channels, 1, 2)));
        const auto held = static_cast<double> (buffer.length() - buffer.firstHeld()), scale = rate / in.tape.rate;
        heldBeats.restore (in.beats, scale, (frames - 1.0) * scale - held);
        frozenAt = static_cast<std::uint64_t> (buffer.length() - buffer.firstHeld());
        freezes = buffer.freezeCount();
        restoredNow = true;
        loopMarked = false;
        // Put back over a recording: that recording is gone. Rec off after this isn't Rec let go of.
        recordWas = startSet = waitingForHit = waitingForEnd = false;
        holdMark = 0;
    }

    Buffer& tape() noexcept { return buffer; }
    const Buffer& tape() const noexcept { return buffer; }
    const Reading& read() const noexcept { return reading; }

    void process (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept
    {
        const auto& s = settings;
        const auto count = static_cast<std::size_t> (std::clamp (n, 0, static_cast<int> (wetL.size())));

        const bool eject = s.eject && ! ejectWas;
        ejectWas = s.eject;
        const bool rtz = s.rtz && ! rtzWas;
        rtzWas = s.rtz;
        if (eject)
            ++reading.ejects;

        // The buffer records this block, always; Rec off holds a frozen copy of what it had for the window.
        if (eject)
            buffer.clear();
        const bool pressed = (s.record && ! recordWas) || eject, letGo = ! s.record && recordWas;
        recordWas = s.record;
        const auto now = clock.tick (static_cast<int> (count));
        const bool following = s.sync && now.following;
        tapeBeats.note (counted, now);
        const bool fresh = holdOrRecord (pressed, letGo, now, following);
        const auto early = static_cast<std::uint64_t> (Onset::reactsWithin * rate);
        for (std::size_t i = 0; i < count; ++i)
        {
            buffer.record ({ inL[i], inR[i] });
            ++counted;
            if (onset.tick (std::max (std::abs (static_cast<double> (inL[i])), std::abs (static_cast<double> (inR[i]))), s.sensitivity))
            {
                lastHit = counted > early ? counted - early : 0;
                lastHitSeen = true;
                if (waitingForHit && lastHit + early >= startAt)
                {
                    startAt = std::max (lastHit, startAt > snapSamples() ? startAt - snapSamples() : 0);
                    waitingForHit = false;
                }
            }
        }

        const bool running = (s.play || s.reverse) && ! waitingForEnd;   // waiting for the bar line: not yet
        reading.restarting = reading.joining = false;
        const bool takesOver = s.inputUntilPlaying && running && ! wasRunning;

        // The window.
        Window::Settings w;
        w.position = s.position;
        w.size = s.size;
        // A loop Rec has just marked plays at once, until Position and Size arrive there (or a quarter of a second).
        if (holdMark > 0)
        {
            if (std::abs (s.position - reading.markedPosition) < 1e-4 && std::abs (s.size - reading.markedSize) < 1e-4)
                holdMark = 0;
            else
            {
                holdMark = holdMark > count ? holdMark - count : 0;
                w.position = reading.markedPosition;
                w.size = reading.markedSize;
            }
        }
        w.keepLength = true;   // Position slides the window; Size is its length
        w.semitones = std::round (s.pitch);
        w.speed = s.speed * (s.reverse ? -1.0 : 1.0);
        w.grain = s.grain;
        w.playing = running;
        w.grains = true;
        w.slices = s.slices;
        w.off = s.off;
        reading.speed = w.speed;
        const auto on = s.sync && buffer.isOn() ? onBeats (w.position, w.size, wasOnBeats && ! fresh ? tapeWas : -1.0, holdMark > 0 ? -1.0 : s.holdEnd) : OnBeats {};
        if (on.beats > 0.0)
        {
            if (fresh)
            {
                // Just recorded: it goes on from where the song is in it.
                phase.unlock();
                if (following && loopMarked)
                    phase.lock (lockBeat);
            }
            else if (wasOnBeats)
                phase.shift (on.passed - passedWas);
            else if (following)
                phase.lock (on.beat);   // SYNC turned on: where it was recorded in the song
            else
                phase.unlock (running ? (window.shownHead (buffer) * static_cast<double> (buffer.length()) - on.start) / on.samplesPerBeat : 0.0);
            // RTZ; and Play with the host stopped starts from the start. With it playing, Play joins the song.
            if (rtz || (running && ! wasRunning && ! following))
                ++beatRestarts;
            auto time = now;
            time.following = following;
            const auto at = phase.tick (time, { on.beats, on.beatInBar, on.samplesPerBeat, s.speed, s.reverse, beatRestarts }, static_cast<int> (count));
            w.follow = true;
            w.start = on.start;
            w.length = on.length;
            w.place = at.place * on.samplesPerBeat;
            w.speed = at.rate;
            w.cut = at.jumped;
            reading.restarting = running && at.restarting;
            reading.joining = running && at.joining;
            passedWas = on.passed;
            tapeWas = on.tape;
            reading.speed = (following ? Phase::stepped (s.speed) : s.speed) * (s.reverse ? -1.0 : 1.0);
            reading.barBeats = on.barBeats;
            reading.beatInBar = on.beatInBar;
        }
        else if (rtz)
            ++restarts;
        wasOnBeats = on.beats > 0.0;
        wasRunning = running;
        w.restarts = restarts;
        w.send = 0.0;
        for (int k = 0; k < slots; ++k)
            window.slice (k, s.locks[static_cast<std::size_t> (k)]);
        window.set (w, buffer);
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto out = window.tick (buffer);
            wetL[i] = out.left;
            wetR[i] = out.right;
            const auto sent = window.sent();
            sentL[i] = sent.left;
            sentR[i] = sent.right;
            boost += (s.boost - boost) * glide;
            if (std::abs (s.boost - boost) < 1e-6)
                boost = s.boost;
            if (boost > 1.0)   // at 1 it isn't touched at all
            {
                // What the slices send on goes up as much as the sound it is part of.
                const auto byL = boostOf (wetL[i], boost), byR = boostOf (wetR[i], boost);
                wetL[i] = static_cast<float> (wetL[i] * byL);
                wetR[i] = static_cast<float> (wetR[i] * byR);
                sentL[i] = static_cast<float> (sentL[i] * byL);
                sentR[i] = static_cast<float> (sentR[i] * byR);
            }
        }

        const double gainTo = s.level, panTo = std::clamp (s.pan, -1.0, 1.0), sendTo = std::clamp (s.send, 0.0, 1.0);

        // The Space: the window's FX Send and each slice's on top, after Level and Pan (as they stood at the start
        // of the block), into the reverb; it comes back with the window.
        {
            const double angle = (pan + 1.0) * quarterPi;
            const double toL = std::min (1.0, root2 * std::cos (angle)), toR = std::min (1.0, root2 * std::sin (angle));
            for (std::size_t i = 0; i < count; ++i)
            {
                send += (sendTo - send) * glide;
                spaceL[i] = static_cast<float> ((sentL[i] + send * wetL[i]) * gain * toL);
                spaceR[i] = static_cast<float> ((sentR[i] + send * wetR[i]) * gain * toR);
            }
        }
        Reverb::Settings r;
        r.size = static_cast<float> (s.spaceSize);
        r.decay = static_cast<float> (s.spaceDecay);
        r.highCut = static_cast<float> (s.spaceTone);
        r.type = s.spaceType;
        space.set (r);
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto out = space.tick ({ spaceL[i], spaceR[i] });
            spaceL[i] = out.left;
            spaceR[i] = out.right;
        }

        // Balance: in the middle both at full; down, the window goes; up, the input goes. Then a ceiling that leaves
        // anything under 0.9 alone and never reaches 1.
        const double liveTo = s.inputUntilPlaying && ! running ? 1.0 : std::min (1.0, 2.0 * (1.0 - s.balance)), loopTo = std::min (1.0, 2.0 * s.balance);
        // The window taking over from the input: the input goes in 3 ms, as the window's first grain rises, or a hit there is
        // heard from both.
        if (takesOver)
        {
            handing = static_cast<int> (0.003 * rate);
            handStep = (liveTo - live) / std::max (1, handing);
        }
        else if (! running)
            handing = 0;
        for (std::size_t i = 0; i < count; ++i)
        {
            if (handing > 0)
            {
                --handing;
                live += handStep;
            }
            else
                live += (liveTo - live) * glide;
            loop += (loopTo - loop) * glide;
            gain += (gainTo - gain) * glide;
            pan += (panTo - pan) * glide;
            const double angle = (pan + 1.0) * quarterPi;
            const double toL = std::min (1.0, root2 * std::cos (angle)), toR = std::min (1.0, root2 * std::sin (angle));
            const double left = wetL[i] * gain * toL + spaceL[i] * s.spaceReturn;
            const double right = wetR[i] * gain * toR + spaceR[i] * s.spaceReturn;
            outL[i] = ceiling (inL[i] * live + left * loop);
            outR[i] = ceiling (inR[i] * live + right * loop);
        }

        reading.armed = startSet;
        reading.waiting = startSet && waitingForHit;
        reading.startAgo = startSet ? static_cast<double> (counted - startAt) / rate
                         : waitingForEnd ? (static_cast<double> (counted) - marked.start) / rate : 0.0;
        reading.begin = window.shownBegin (buffer);
        reading.size = window.shownLength (buffer);
        reading.head = window.shownHead (buffer);
        reading.heard = running && s.level > 0.001;
        reading.frozen = buffer.isOn();
        reading.recorded = buffer.recordedSeconds();
        reading.beat = wasOnBeats;
        reading.stretching = running && window.stretching();
        reading.beats = on.beats;
        reading.following = following;
        reading.bpm = now.bpm;
        reading.waitingForBar = waitingForEnd;
        reading.waitingBeats = waitingForEnd ? marked.beats : 0.0;
        if (waitingForEnd)
            reading.barBeats = now.barBeats;
        reading.songBeat = now.following ? now.beat + static_cast<double> (count) / now.samplesPerBeat : 0.0;
        reading.barStart = now.following ? now.barStart : 0.0;
        reading.starts += now.started ? 1u : 0u;
        reading.stops += now.stopped ? 1u : 0u;
        reading.jumps += now.jumped ? 1u : 0u;
        reading.cuts += w.follow && w.cut ? 1u : 0u;
    }

private:
    static constexpr double quarterPi = 0.78539816339744830962, root2 = 1.41421356237309504880;

    // Rec's marks, at the start of a block, before it is recorded. Pressed: the loop starts at a hit up to 30 ms before
    // the press, else at the first hit after it (the press itself if none comes). Let go of, with a start: it ends at
    // a hit up to 30 ms before (else now), and Position and Size are worked out for that stretch of the frozen buffer.
    std::uint64_t snapSamples() const noexcept { return static_cast<std::uint64_t> (0.03 * rate); }

    void markLoop (bool pressed, bool letGo) noexcept
    {
        if (pressed)
        {
            startSet = true;
            startAt = counted;
            waitingForHit = true;
            if (lastHitSeen && lastHit + snapSamples() >= counted)
            {
                startAt = lastHit;
                waitingForHit = false;
            }
        }
        if (! letGo || ! startSet)
            return;
        startSet = waitingForHit = false;
        const auto endAt = lastHitSeen && lastHit > startAt && lastHit + snapSamples() >= counted ? lastHit : counted;
        setMarked (static_cast<double> (counted - startAt), static_cast<double> (counted - endAt));
    }

    // Recording or frozen, at the start of a block, before it is recorded; true if what is frozen is new. Rec let go
    // of on the grid before the loop's last bar line: it goes on recording until then, counted in beats that pass, so a
    // cycle or a jump doesn't keep it waiting. The beat lost while it waits: it ends now.
    bool holdOrRecord (bool pressed, bool letGo, const Clock::Now& now, bool following) noexcept
    {
        const auto at = static_cast<double> (counted);
        const auto restored = buffer.freezeCount() != freezes;   // put back into tape() by itself: it has no beats
        if (pressed)
            waitingForEnd = false;
        auto onGrid = false;
        if (letGo && startSet && settings.marks && following)
            if (const auto found = tapeBeats.loop (static_cast<double> (startAt), at))
            {
                marked = *found;
                onGrid = waitingForEnd = true;
                startSet = waitingForHit = false;
            }
        auto ends = false, there = false;
        if (waitingForEnd)
        {
            const auto here = tapeBeats.place (at);
            there = here && here->passed >= marked.passed + marked.beats - 1e-6;
            ends = there || ! following;
            waitingForEnd = ! ends;
            if (here)
                lockBeat = now.beat - (here->passed - marked.passed);
        }

        buffer.set (! settings.record && ! waitingForEnd);
        const auto froze = buffer.isOn() && buffer.freezeCount() != freezes && ! restored;
        freezes = buffer.freezeCount();
        if (restored)
            heldBeats.clear();
        if (froze)
        {
            frozenAt = counted;
            heldBeats = tapeBeats;
            loopMarked = ends;
        }
        if (ends)
            setMarked (at - marked.start, there ? std::max (0.0, at - tapeBeats.sampleAt (marked.passed + marked.beats).value_or (marked.end)) : 0.0);
        else if (settings.marks && ! onGrid)
            markLoop (pressed || (startSet && following && now.started), letGo);   // the host starting while Rec is on: from there
        const auto back = restoredNow;
        restoredNow = false;
        return froze || restored || back;
    }

    // The window Position and Size give, put on the beats it was recorded with; no beats if most of it has none.
    struct OnBeats
    {
        double start = 0.0, length = 0.0;   // samples, from the oldest place in the buffer
        double beats = 0.0, beatInBar = 0.0, barBeats = 4.0, passed = 0.0, samplesPerBeat = 24000.0;
        double beat = 0.0;                  // the song's, at its start
        double tape = 0.0;                  // its start, counted
    };
    // `was`: where it started last time, counted, if it was on its beats (below 0: it wasn't). Position never shortens it
    // or takes it off its beats: it stops where they do.
    // `held`: the end to keep, as Settings::holdEnd.
    OnBeats onBeats (double position, double size, double was, double held) const noexcept
    {
        const auto whole = static_cast<double> (buffer.length()), first = static_cast<double> (buffer.firstHeld());
        const auto least = std::round (Window::shortest * rate), span = whole - first;
        if (span <= least)
            return {};
        const auto last = static_cast<double> (frozenAt), toTape = last - whole;   // from the buffer's places to counted
        const auto holds = held >= 0.0;
        const auto oldest = first + toTape;
        const auto end = holds ? std::max (oldest + least, oldest + std::min (held, 1.0) * span) : 0.0;
        auto from = oldest + std::clamp (position, 0.0, 1.0) * span;
        if (holds)
            from = std::min (from, end - least);
        const auto length = holds ? end - from : least + std::clamp (size, 0.0, 1.0) * (span - least);
        if (! holds)
            from = std::min (from, last - length);

        // The stretch with beats that most of it lies in; failing that, the one it was in.
        auto low = 0.0, high = 0.0, most = 0.5 * length;
        const auto consider = [&] (double at, bool always) {
            if (const auto run = heldBeats.run (at))
            {
                const auto a = std::max (run->from, first + toTape), b = std::min (run->to, last);
                const auto shared = std::min (b, from + length) - std::max (a, from);
                if (shared >= most || (always && high <= low))
                {
                    low = a;
                    high = b;
                    most = std::max (most, shared);
                }
            }
        };
        consider (from + 1.0, false);
        consider (from + 0.5 * length, false);
        consider (from + length - 1.0, false);
        if (was >= 0.0)
            consider (was + 1.0, true);
        if (high - low < least)
            return {};
        from = std::clamp (from, low, std::max (low, high - (holds ? least : length)));
        const auto p = heldBeats.place (from + 1.0);
        const auto heard = heldBeats.beatsBetween (from + 1.0, std::min (holds ? std::max (end, from + least) : from + length, high) - 1.0);
        if (! p || ! heard)
            return {};

        // The length: 1, 2, 4, 8... bars, or units under a bar. The start: the nearest unit there is.
        const auto unit = p->unit, bar = p->barBeats, into = p->beat - p->barStart;
        const auto sample = [&] (double beatsIn) { return heldBeats.sampleAt (p->passed - into + beatsIn); };
        const auto begins = [&] (double beatsIn) {
            const auto at = sample (beatsIn);
            return at && *at >= low - 2.0;   // a sample or two either way is rounding
        };
        auto snapped = std::round (into / unit) * unit;
        if (! begins (snapped))
            snapped += unit;
        const auto fits = [&] (double beatsIn, double n) {
            const auto stop = sample (beatsIn + n);
            return begins (beatsIn) && stop && *stop <= high + 2.0;
        };
        auto beats = *heard >= bar - 0.5 * unit ? Timeline::doubled (*heard, bar) : std::min (bar, Timeline::doubled (*heard, unit));
        if (holds)
        {
            // From the end: the longest of these that there is sound for before it.
            const auto stops = std::round ((into + *heard) / unit) * unit;
            while (beats > unit + 1e-9 && ! fits (stops - beats, beats))
            {
                const auto wasBar = std::abs (beats - bar) < 1e-9;
                beats = wasBar ? unit : 0.5 * beats;
                while (wasBar && beats * 2.0 < bar - 1e-9)
                    beats *= 2.0;
            }
            snapped = stops - beats;
        }
        if (! fits (snapped, beats) && fits (snapped - unit, beats))
            snapped -= unit;   // it all fits from one earlier
        while (beats > bar + 1e-9 && ! fits (snapped, beats))
            beats *= 0.5;
        if (beats > bar - 1e-9 && ! fits (snapped, beats))
            for (beats = unit; beats * 2.0 < bar - 1e-9;)   // not even a bar left: units
                beats *= 2.0;
        while (beats > unit + 1e-9 && ! fits (snapped, beats))
            beats *= 0.5;
        if (! fits (snapped, beats))
            return {};

        const auto start = *sample (snapped), stop = std::min (*sample (snapped + beats), last);
        OnBeats out;
        out.beats = beats;
        out.passed = p->passed - into + snapped;
        out.beatInBar = std::fmod (std::fmod (snapped, bar) + bar, bar);
        out.beat = p->barStart + snapped;
        out.barBeats = bar;
        out.tape = start;
        out.start = start - toTape;
        out.length = stop - start;
        out.samplesPerBeat = out.length / beats;
        return out;
    }

    // Position and Size for a loop that began and ended this many samples ago.
    void setMarked (double fromStart, double fromEnd) noexcept
    {
        const auto whole = static_cast<double> (buffer.length()), first = static_cast<double> (buffer.firstHeld());
        const auto least = std::round (Window::shortest * rate), span = whole - first;
        if (span <= least)
            return;
        const auto begin = std::max (first, whole - fromStart);
        reading.markedPosition = std::clamp ((begin - first) / span, 0.0, 1.0);
        reading.markedSize = std::clamp ((std::max (0.0, (whole - fromEnd) - begin) - least) / std::max (1.0, span - least), 0.0, 1.0);
        ++reading.marked;
        holdMark = static_cast<std::uint64_t> (0.25 * rate);
    }

    // How much louder a boost of `by` makes this sample. Below the knee, all of it; above, less and less, so it never passes 1. The knee
    // comes down from 1 to a half over the first 6 dB, so there is no step as it is turned up from nothing.
    static double boostOf (double sample, double by) noexcept
    {
        const auto a = std::abs (sample) * by;
        const auto knee = 1.0 - 0.5 * std::min (1.0, by - 1.0), room = std::max (1e-6, 1.0 - knee);
        return a <= knee || ! isSane (a) ? by : (knee + room * std::tanh ((a - knee) / room)) / a * by;
    }

    static float ceiling (double sum) noexcept
    {
        if (! isSane (sum))
            return 0.0f;
        const double a = std::abs (sum);
        return static_cast<float> (a <= 0.9 ? sum : std::copysign (0.9 + 0.099 * std::tanh ((a - 0.9) / 0.099), sum));
    }

    double rate = 48000.0, glide = 0.001, boost = 1.0;
    double handStep = 0.0;   // the input's way down while the window takes over, a sample
    int handing = 0;         // samples left of it
    Buffer buffer;
    Window window;
    Onset onset;
    std::uint64_t counted = 0, startAt = 0, lastHit = 0, holdMark = 0;   // samples since prepared
    bool startSet = false, waitingForHit = false, recordWas = false, lastHitSeen = false;
    Reverb space;
    Settings settings;
    Reading reading;
    std::vector<float> wetL, wetR, sentL, sentR, spaceL, spaceR;
    double live = 1.0, loop = 1.0, gain = 0.0, pan = 0.0, send = 0.0;
    // Time.
    Clock clock;
    Timeline tapeBeats, heldBeats;   // the beats of what is recorded, and of what is frozen
    Phase phase;
    Timeline::Loop marked;           // the loop Rec marked on the grid
    double lockBeat = 0.0;           // the song's beat its start is on
    std::uint64_t frozenAt = 0;      // counted, when what is frozen was
    double passedWas = 0.0;          // where the window started last time, in passed beats
    double tapeWas = 0.0;            // and counted
    std::uint32_t restarts = 0, beatRestarts = 0, freezes = 0;
    bool wasRunning = false, rtzWas = false, ejectWas = false, waitingForEnd = false, loopMarked = false, wasOnBeats = false;
    bool restoredNow = false;
};
}
