#pragma once

#include "Buffer.h"
#include "Frame.h"
#include "Onset.h"
#include "Reverb.h"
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
// Rec's marks on the host's grid: following the host (sync on, the host playing), Rec let go of ends the loop a whole
// number of bars after its start (or beats, under a bar), the start put on the nearest beat. Let go of early, the
// buffer goes on recording and the loop starts, frozen, on that bar line; late, it ends on the bar line just passed.
// The loop then plays in step with the host from where it began.
//
// The clock (who keeps time, and whether there is a beat at all). Free is the start, and all Hold Music v1 uses:
//   - free: no beat. Size is in seconds and Speed is smooth, whatever else is set.
//   - otherwise a beat: Size is whole beats, Speed steps (x-2, -1, -0.5, -0.25, 0, 0.25, 0.5, 1, 2), and the playhead
//     follows a count of beats.
//   - sync on and the host playing: the host's tempo and position count (following()).
//   - else Tempo's, counted from Play. When the host stops while followed, its last tempo is kept, and the count goes
//     on from where it was, so the loop doesn't jump, until Tempo is changed or Sync pressed.
//
// Each block: set() with the settings (already modulated), then process(). read() says what the screen shows.
class Deck
{
public:
    static constexpr int slots = 16;

    struct Clock
    {
        bool free = true;         // no beat at all (the start)
        double tempo = 120.0;     // bpm, the deck's own
        bool sync = true;         // follow the host while it plays
        bool hostPlaying = false;
        double hostBpm = 120.0;
        double hostBeats = 0.0;   // where the host is, in beats, at the start of this block
        double beatsPerBar = 4.0; // a bar, in beats (the host's time signature)
    };

    struct Settings
    {
        bool record = true, play = false, reverse = false;
        bool rtz = false, eject = false;   // held while pressed: the deck acts on the press
        Clock clock;
        // The window
        // Size is the window's length as a part of all that is recorded: Position slides it.
        double position = 0.0, size = 1.0, pitch = 0.0, speed = 1.0, grain = 0.0427;
        double pan = 0.0, level = 1.0, send = 0.0;
        int slices = 0;                    // 0, 2, 4, 8 or 16
        std::uint32_t off = 0;             // slice k off where bit k is set
        std::array<Window::Slice, slots> locks {};
        // The Space
        int spaceType = 3;                 // 1 Room .. 7 Space (the Reverb's types)
        double spaceSize = 1.15, spaceDecay = 1.6, spaceTone = 0.5, spaceReturn = 1.0;
        // Mix
        double balance = 0.5;              // 0 only the input, 1 only the window, both at full in the middle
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
        bool beat = false;                            // a beat counts (not free)
        bool following = false;                       // the host's clock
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
        bool waitingForBar = false;   // Rec let go of, following the host: recording on to the loop's last bar line
    };

    static double stepped (double speed) noexcept
    {
        constexpr double steps[] { -2.0, -1.0, -0.5, -0.25, 0.0, 0.25, 0.5, 1.0, 2.0 };
        double best = steps[0];
        for (const auto s : steps)
            if (std::abs (s - speed) < std::abs (best - speed))
                best = s;
        return best;
    }

    void prepare (double newRate, int maxBlock, double seconds = 600.0)
    {
        rate = newRate;
        buffer.prepare (rate, seconds, 2);
        onset.prepare (rate);
        window.prepare (rate, 1);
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
        gain = pan = send = 0.0;
        beats = 0.0;
        wasRunning = rtzWas = ejectWas = wasFollowing = holding = false;
        restarts = 0;
        reading = {};
        counted = 0;
        startAt = lastHit = 0;
        startSet = waitingForHit = recordWas = false;
        lastHitSeen = false;
        holdMark = 0;
        freezeAtBeat = -1.0;
        gridStart = clockOrigin = 0.0;
    }

    void set (const Settings& s) noexcept { settings = s; }

    Buffer& tape() noexcept { return buffer; }
    const Buffer& tape() const noexcept { return buffer; }
    const Reading& read() const noexcept { return reading; }

    void process (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept
    {
        const auto& s = settings;
        const auto count = static_cast<std::size_t> (std::clamp (n, 0, static_cast<int> (wetL.size())));

        const bool eject = s.eject && ! ejectWas;
        ejectWas = s.eject;
        if (s.rtz && ! rtzWas)
            ++restarts;
        rtzWas = s.rtz;
        if (eject)
            ++reading.ejects;

        // The buffer records this block, always; Rec off holds a frozen copy of what it had for the window.
        if (eject)
            buffer.clear();
        const bool pressed = (s.record && ! recordWas) || eject, letGo = ! s.record && recordWas;
        recordWas = s.record;
        const auto& hostClock = s.clock;
        const bool onGrid = s.marks && ! hostClock.free && hostClock.sync && hostClock.hostPlaying && hostClock.hostBpm > 1.0;
        if (pressed)
            freezeAtBeat = -1.0;
        buffer.set (! s.record && freezeAtBeat < 0.0 && ! (letGo && startSet && onGrid));
        if (letGo && startSet && onGrid)
            markOnGrid (hostClock);
        else if (s.marks)
            markLoop (pressed, letGo);
        if (freezeAtBeat >= 0.0 && (s.record || ! onGrid || hostClock.hostBeats >= freezeAtBeat - 1e-9))
            freezeOnBar (hostClock, onGrid && ! s.record);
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

        // The clock.
        const bool running = (s.play || s.reverse) && freezeAtBeat < 0.0;   // waiting for the bar: not yet
        const auto& c = s.clock;
        const bool following = ! c.free && c.sync && c.hostPlaying;
        if (wasFollowing && ! following && c.sync && ! c.hostPlaying)
        {
            holding = true;                       // the host stopped: keep its tempo and the count
            heldBpm = lastHostBpm;
            tempoWhenHeld = c.tempo;
        }
        if (following || ! c.sync || std::abs (c.tempo - tempoWhenHeld) > 1e-6)
            holding = false;
        wasFollowing = following;
        if (following)
        {
            lastHostBpm = c.hostBpm;
            beats = c.hostBeats;
        }
        const double bpm = following ? c.hostBpm : holding ? heldBpm : c.tempo;
        const bool grid = ! c.free && bpm > 1.0;
        const double beat = grid ? 60.0 / bpm * rate : 0.0;
        if (running && ! wasRunning && ! following)
            beats = 0.0;
        wasRunning = running;

        // The window.
        const double speed = (grid ? stepped (s.speed) : s.speed) * (s.reverse ? -1.0 : 1.0);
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
        w.speed = speed;
        w.grain = s.grain;
        w.playing = running;
        w.grains = true;
        w.slices = s.slices;
        w.off = s.off;
        w.restarts = restarts;
        w.beat = beat;
        w.clock = grid && running ? beats - clockOrigin : -1.0;   // the loop's start where it was recorded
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
        }
        if (running && grid && ! following)
            beats += static_cast<double> (count) / beat;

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
        const double liveTo = std::min (1.0, 2.0 * (1.0 - s.balance)), loopTo = std::min (1.0, 2.0 * s.balance);
        for (std::size_t i = 0; i < count; ++i)
        {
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

        reading.waitingForBar = freezeAtBeat >= 0.0;
        reading.armed = startSet;
        reading.waiting = startSet && waitingForHit;
        reading.startAgo = startSet ? static_cast<double> (counted - startAt) / rate
                         : freezeAtBeat >= 0.0 && s.clock.hostBpm > 1.0 ? (s.clock.hostBeats - gridStart) * 60.0 / s.clock.hostBpm : 0.0;
        reading.begin = window.shownBegin (buffer);
        reading.size = window.shownLength (buffer);
        reading.head = window.shownHead (buffer);
        reading.heard = running && s.level > 0.001;
        reading.frozen = buffer.isOn();
        reading.recorded = buffer.recordedSeconds();
        reading.beat = grid;
        reading.following = following;
        reading.bpm = bpm;
        reading.speed = speed;
    }

private:
    static constexpr double quarterPi = 0.78539816339744830962, root2 = 1.41421356237309504880;

    // Rec's marks, at the start of a block, before it is recorded. Pressed: the loop starts at a hit up to 30 ms before
    // the press, else at the first hit after it (the press itself if none comes). Let go of, with a start: it ends at
    // a hit up to 30 ms before (else now), and Position and Size are worked out for that stretch of the frozen buffer.
    std::uint64_t snapSamples() const noexcept { return static_cast<std::uint64_t> (0.03 * rate); }

    // Rec let go of while following the host: the start on the nearest beat, the length whole bars (whole beats under
    // three quarters of a bar), the end where that falls: passed, it freezes now; to come, it records on until then.
    void markOnGrid (const Clock& c) noexcept
    {
        const auto beat = 60.0 / c.hostBpm * rate, bar = std::max (1.0, c.beatsPerBar);
        const auto beatOf = [&] (std::uint64_t at) { return c.hostBeats - static_cast<double> (counted - at) / beat; };
        const auto start = std::round (beatOf (startAt)), heard = beatOf (counted) - start;
        const auto length = heard >= 0.75 * bar ? std::max (1.0, std::round (heard / bar)) * bar : std::max (1.0, std::round (heard));
        gridStart = start;
        freezeAtBeat = start + length;
        startSet = waitingForHit = false;
    }

    // The loop's end reached (or the host stopped, or Rec pressed again): frozen now and marked from its start beat to
    // its end beat; with the host stopped it ends now. Rec pressed again: nothing is marked.
    void freezeOnBar (const Clock& c, bool onTime) noexcept
    {
        const auto end = freezeAtBeat;
        freezeAtBeat = -1.0;
        if (c.hostBpm <= 1.0)
            return;
        const auto beat = 60.0 / c.hostBpm * rate;
        const auto ago = [&] (double at) { return std::max (0.0, (c.hostBeats - at) * beat); };
        buffer.set (true);
        setMarked (ago (gridStart), onTime ? ago (end) : 0.0);
        clockOrigin = gridStart;
    }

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
        clockOrigin = 0.0;
    }

    static float ceiling (double sum) noexcept
    {
        if (! std::isfinite (sum))
            return 0.0f;
        const double a = std::abs (sum);
        return static_cast<float> (a <= 0.9 ? sum : std::copysign (0.9 + 0.099 * std::tanh ((a - 0.9) / 0.099), sum));
    }

    double rate = 48000.0, glide = 0.001;
    Buffer buffer;
    Window window;
    Onset onset;
    std::uint64_t counted = 0, startAt = 0, lastHit = 0, holdMark = 0;   // samples since prepared
    double freezeAtBeat = -1.0, gridStart = 0.0, clockOrigin = 0.0;      // in the host's beats
    bool startSet = false, waitingForHit = false, recordWas = false, lastHitSeen = false;
    Reverb space;
    Settings settings;
    Reading reading;
    std::vector<float> wetL, wetR, sentL, sentR, spaceL, spaceR;
    double live = 1.0, loop = 1.0, gain = 0.0, pan = 0.0, send = 0.0;
    double beats = 0.0, heldBpm = 120.0, lastHostBpm = 120.0, tempoWhenHeld = 120.0;
    std::uint32_t restarts = 0;
    bool wasRunning = false, rtzWas = false, ejectWas = false, wasFollowing = false, holding = false;
};
}
