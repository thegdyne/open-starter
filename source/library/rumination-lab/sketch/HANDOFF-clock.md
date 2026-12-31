# One clock for the drums and Rack

For Claude Code on Gareth's Mac. Written 31 Dec 2026. Delete this file when it is done.

## Goal
He says "play beat 9", and Rack's Melody, Echo and LFO land on the beat, with Melody's bar 1 on the drums' bar 1. Together for 20 minutes. Rack follows a change of tempo, nothing jumps at a change of beat, and when the drums stop Rack goes back to its own Tempo. He sets nothing up by hand.

## Where it stands, 31 Dec 2026
February runs in Bitwig on the M920, so this only has to be good enough to play with on the Mac.
- Step 1 done: `drumlogue`, branch `player-clock`.
- Step 2: `LATE` is 8.4, measured through the M6. Two minutes: offset -0.01 ms, spread sd 1.17. All notes, on bar 1.
- Not done, by choice: the 20-minute run, behind another window, another tab.
- Seen: in one start of ten Rack left out the first note of bar 1.
- Tools to measure again: `drumlogue`, `docs/CLOCK.md`.

## Done: Rack's side, this branch (`library-rack-clock`, from `library-rack`)
- `Lab.midiClock` in `lab-sketch.js` follows MIDI clock. `lab.clock().run (bpm, song)` and `clock_follow` in `sound.cc` give Rack the place as a DAW would. `sound.js` is rebuilt (Zig 0.17.1; the old source gives the old file exactly, so nothing else in it moved).
- `node check-clock.js` plays it made-up clocks. All pass. In Chrome with a made-up MIDI port: follows, shows it, lets go. **Not tried with a real port, the drumlogue or the M6.**

## 1. The player sends the clock (`thegdyne/drumlogue`, a new branch from `player`)
Its own virtual MIDI port, made when it starts, sent from the same loop as the notes:

| When | Send |
|---|---|
| Before bar 1 | 24 ticks (F8) at the tempo. It costs one beat of waiting |
| Straight after the last of those | Start (FA). Rack then knows bar 1 a tick ahead, and the first note isn't late |
| Bar 1's first beat, and on | A tick every 1/24 of a quarter note. The first is on the beat, with the notes |
| Just before the tick on each later bar line | Song Position (F2, low 7 bits, high 7 bits): sixteenths since Start, modulo 16384. This is how Rack finds bar 1 if it is opened late |
| A change of beat | Nothing special: the ticks and the count go on |
| A change of tempo | The ticks just change speed |
| Stop, Ctrl-C, or an error | Stop (FC) |

Bars that aren't 4/4: Song Position still counts sixteenths. Rack takes bars as 4/4.

Prove it by recording the ticks: steady, the right count, none lost at a change of beat. The drums' own spread was 0.39 ms before, and must not get worse.

## 2. Both, through the M6
- MOTU's INPUT and PLAYBACK mix knob in the middle. One session drives the drumlogue at a time.
- Open `rack.html` in Chrome from this branch and press Sound. The Output box says "Following the drums".
- Record a drum against a Melody note for 20 minutes.
- Set the offset: `LATE` in `rack.html`, 7 ms now, from the drumlogue's 6 to 7.5. `?late=12` in the address tries another. More puts Rack later. The browser's own delay is already allowed for, as far as Chrome tells it; the measurement catches the rest. Voice's attack is about 1.5 ms.
- Measure again with Rack's page behind another window, and in another tab.

## 3. He plays it
Once, after it measures right. No A/B tests. Tell him what he will hear first.
