# Changelog

The starter's releases: each heading is a tag, `starter-<version>`, on the merged `main`.
`VERSION` is not the starter's version; it belongs to the plugin built from it.

## Unreleased

- A capsule can play MIDI with `sendMidi`, SysEx of any length included, and hear notes and SysEx with `noteIn` and `sysexIn`
  (`engine/MidiPorts.h`). The CLAP wrapper dropped SysEx, so a CLAP now hands over its own events. The MIDI out and the notes are from
  Drum Player. A capsule with none of these is as it was.
- Library: Drift in three or more columns of the matrix mixer moves each in its own time. Two a quarter turn apart were 0.88 alike, and are now about 0.
- Library: the name plate carries its own font, Gelasio, for a computer with no Georgia. A bare Linux drew it in Greek letters. With Georgia, nothing changed.
- `scripts/weight.sh` fails an app, or a panel, that stops while it is weighed. It passed Sloth No More at 7% on 1 January 2027.
- Library: on Linux a panel's screen can move faster than the rest of it: `<html data-turn="14" data-screen-turns="3">`. A screen that moves alone has every
  turn, and a canvas in `.screen` counts as one (only `.display` did). `Lab.onlyNew` draws a mark only when it has moved. `?check` fails a screen drawn
  outside `Lab.inTurn` and `Lab.eachFrame`. From Sloth No More and Spectral Five, which took 96% and 66% of a core.
- Library: a control on a patchable grid shows movement only while something moves it. The grid says `moved (null)` when nothing does (it sent an old
  place before, and that was drawn), and `Vintage.dial`, `Lab.knob` and `Lab.fader` draw no mark for it. A ring of your own must take null too.
  `grid.send` does the same for the grid's own knobs. `?check` proves it on any panel with a grid. No sound changed.
- Library: a small knob on each of a patchable grid's own knobs, so a mover opens and closes a send (`Settings::sendDirect` in `PatchGrid.h` and
  `MatrixMixer.h`). With them at 0 both sound exactly as they did. `sketch/matrix-mixer.html` has all 16, and its LFOs go to 100 Hz, or 1/128 in time
  (`Lab.LFO_LENGTHS`).
- `scripts/weight.sh` weighs a plugin while it plays, with its knobs turning, and in silence. Idle was too easy: Rack passed at 34% and took far more in use.
- A capsule with `pageOpen (bool)` is told when its window opens and closes, so it can leave out pictures nobody sees.
- Library: `Drive.h` rests at 0 dB and below, where it changes nothing. Turned up it sounds as it did.
- A plugin with many controls spends much less time finding their values (`engine/ControlValues.h`).
- Linux: a message to the panel is always sent whole. One cut short by a signal could kill the panel (from Rack, 31 December 2026).
- Library: a sketch can have one clock for the whole page, `lab.clock()`: any part whose `bpm` is 0 follows it, so they are all on the same beat.
- Library: a sketch can be played by the melody player: `lab.melody()`. `Melody.h` and `Hooks.h` are untouched.
- Library: a small knob can be put anywhere on a dial's face, for a panel that spaces its own. Where it isn't told, nothing changed.
- Library: a sketch can use the spring tank, `lab.spring()`, with `kick()` to knock it, and the complex oscillator, `lab.complex()`.
- Library: a sketch can use Wash: `lab.wash()`, with every setting it has.
- Library: `SynthVoice.h`, a synth voice with 24 models, all played from the same four dials: an instrument offers the ones it wants. Its engine is
  Emilie Gillet's own code, whole (MIT licence, `sound/synth-voice/`), and identical to it at every setting, but that it can't read past its tables.
  `sketch/voice.html` is it to play.
- Library: `ComplexOscillator.h`, two oscillators that push, stack or burst, with Morph, Fold, Mod and Damp, built from measurements of a
  hardware one. `sketch/complex.html` is it to play, laid out as the module is, with the module's own recordings beside it.
- Library: `SpringTank.h`, a real spring tank built from measurements of one: two springs, the drip, the jangle and the ring, with
  Drive, Feedback up to a howl, and a knock. `sketch/spring.html` plays it beside the recording it was built from. `Spaces.h` is unchanged.
- Library: `Wash.h`, a reverb to play like an instrument, built from measurements of a hardware module: Size, Dense (the same echoes moved
  apart), Regen (fades, stays, or grows into a ceiling), Tone, Index and Speed (the delays move), limit, distort or shimmer, blend, glide or
  jump when Size moves, and Hold. `sketch/wash.html` is it to play, with the module's own recordings beside it.
- Library: a small knob beside every dial, from Times of Our Sines, is the standard for a panel with more than one mover. Press a mover's
  Out, then turn it. `PatchGrid.h` and `MatrixMixer.h` have it as `Settings::direct`; with it at 0 they sound exactly as they did. The page's part
  is `vintage/small-knobs.js`. `sketch/matrix-mixer.html` has one on every dial, so its big knobs are smaller (76, from 104).
- Library: `Lab.signals` gives each side's lamp and word, so an Out can be pressed. The vintage set has the black pointer knob.
- Library: `Whalesong.h`, a filter whose resonance sings like a whale, modelled from the circuit of Gareth's favourite in his rack. It is
  the one to use from now on. What already uses `Filter.h` keeps it and sounds the same.
  `sketch/whalesong.html` plays it.
- `sketch/matrix-mixer.html`: its filter is Whalesong, with Notch as well. Near the top of Resonance it sings with nothing going in. Drive makes
  it louder now, as the real one does.
- `sketch/matrix-mixer.html`: a row waiting for its target lights every knob it could move, as it was meant to. The panel check now fails
  if one doesn't light.
- Library: the vintage set finds its pictures beside itself, so a sketch that loads it from the web has its knobs. They were blank.
- Library: one look for anything that can keep time with the song, `Lab.timed`: a knob, what it is set to in words, and a Free / In time switch.
  Its README says for every part whether it is free or in time, in time only, free only, or has no time in it. Nothing older changed.
  `sketch/in-time.html` is all of them side by side.
  The Chorus and Flanger, Dual Filter, delay and matrix mixer pages have it.
- Library: `Lab.signals`, a box's name with a lamp for what goes in and one for what comes out, amber for sound and blue for movement.
  `sketch/in-time.html` and `sketch/matrix-mixer.html` have them on every box.
- Library: `Echo.h` and `TapeEcho.h` can keep time with the song. `every` makes Time a note length, 8 bars to 1/128, by the clock given
  to `time (now)`, and `bend` pulls it off the beat, in octaves. Free, as both start, they sound exactly as they did.
  `sketch/delay-in-time.html` is them to play with drums.
- `scripts/auto-test.sh`: a plugin played as installed keeps the exceptions its own play tests name (not saved, loudest), read from
  the commit that was tested, so it no longer fails there for what it is meant to do. Started from open-starter, the script now takes over from itself too. The library's random number test passes over folders, which failed it on Linux.
- Library: `Resonator.h`, a thing that rings when a sound or a note hits it: bars and bells, sympathetic strings, one string, FM, strings in
  chords and a string in a room, with 1 to 4 notes. Written from Emilie Gillet's published engine (MIT licence) and held to it sample for sample.
  `OneRate.h` runs it, or anything else made for 48 kHz, at any rate. `sketch/resonator.html` is it to play.
- Library: `Grains.h`, a grain cloud: always recording the last 4 seconds, Freeze, and up to 32 grains over the live sound, with
  Feedback and a reverb. Its engine is Emilie Gillet's own code, whole and unchanged in its sound (MIT licence, `sound/grains/`).
  `sketch/grains.html` is it to play. It is the library's first part with a `.cpp`, which every plugin's build picks up by itself.
- Library: `DelayNoMore3.h`, Sloth No More's three delays as a part of their own, wired as Nonlinearcircuits' Delay No More 3: each has its
  own way in and out, and feeds itself, the one before and the next. `sketch/delay-no-more-3.html` is it to play. Its Chip brings in
  `Pt2399.h`, a model of the delay chip itself, with its noise, a clock that drifts and faults. At 0 it is Sloth No More's sound.
- Library: `OwnSong.h`, a clock for an instrument that runs with no DAW (Play, tempo and Tap), and `LinkedSong.h`, the same in time
  with other apps by Ableton Link. Link is fetched only with `PLUGIN_LINK` on; it is off. No plugin uses either yet.
- Library: a melody player any tone can be played by: `Melody.h`, with MelodyMKR's riffs (`Hooks.h`, every seed the same song), a second
  style that rolls round two chords, Busy, Change from Fence Wire, and bars of rest. `Scale.h` has the scales and a quantiser for any moving pitch.
  `sketch/melody.html` is it to play.
- Library: what goes into and comes out of every part is listed (its README, Sockets), with one rule for new ones. Nothing older changed.
- Library: `TapeEcho.h`, `Crush.h`, `Flanger.h`, `Filter.h`, `DualFilter.h`, `Capacitors.h`, `SpectralFreeze` and `Reverb.h`'s Spring can be given their own random
  numbers with `start`, so two of one no longer move alike. Without it they are exactly as they were.
- Library: one place for everything random, `Random.h`: one seed for a plugin and a stream by name for each part. On it, noise
  sources any instrument or effect can load as sound or movement: `Hiss.h`, `Velvet.h`, `Crackle.h`, `Hum.h` and `Chip.h`, with `Wander.h`
  for drift. Nothing already in the library changed. `sketch/noise-sources.html` is all of them to play.
- Library: every effect in Noise Engine, made again as parts of their own: `Heat.h`, `Fold.h`, `TapeEcho.h`, `Crush.h`, `Filter.h`,
  `DualFilter.h`, `Isolator.h`, `Compressor.h`, `Limiter.h` and `Chorus.h`, with a new `Flanger.h`. Its reverb and plain echo were left:
  the library's are better. Each is tested in `tests/Library.cpp`, which also prints what each takes of a processor core.
- Library: the patchable modulation grid from Sine of Our Times, for any instrument: `PatchGrid.h`, `source/params/PatchButtons.h` and
  `vintage/patch-grid.js`.
- Library: a matrix mixer whose ins and outs can be changed, for sound and movement at once: `MatrixMixer.h`, on the grid above, with
  the same panel. Any effect can feed any other or itself, one sample apart, and paths that meet are kept in step. `sketch/matrix-mixer.html` is it to play.
- Library: plain modulation: `Lfo.h` (every wave can be skewed, and a pair step each other). In a grid or a matrix mixer, every
  source has an amount, which can turn it upside down, and an offset.
- Library: `RiseFall.h`, an envelope with a Rise, a Fall and a Curve that takes a trigger or cycles, and `LevelFollower.h`, which follows a
  sound against its own recent loudest and gives a gate. `Trigger` makes a trigger from any movement as it comes up through 0. Both are
  in `sketch/matrix-mixer.html`, with two LFOs you can see and an Adjust: amount and offset for any source.
- Panels: grey now means only that something can't be used. A control that changes nothing just now stays bright and says why, and
  nothing a grid can pick is blocked while it is being patched. A plugin gets this when it next takes the library.
- Library: `Clock.h` can keep a tempo of its own when the song stops (`alone`). `Division.h` is its tap for note lengths, and `Wheel.h`
  turns a sweep by it. `FourTimes.h`, `Biquad.h` and `FineLine.h` are shared by the effects.
- Sketches load the library from two small branches, `sketch-parts` and `sketch-vintage` (`sketch/publish.sh`): the site that serves
  them had begun to refuse files from the whole repo, which is over its 50 MB.
- A MIDI channel for the default CCs: right-click the panel, MIDI Channel. All, as before, or one of the 16, saved with the project.
- Library: the first instrument parts, `Breath.h`, `Reed.h`, `Tube.h`, `Movement.h` and `Noise.h`, from Wind's sketch 8, held to a
  take of it in `tests/InstrumentParts.cpp`. Not in the sketches' sound (`sketch/sound.js`) yet.
- A new plugin needs nothing added to any script: `scripts/auto-test.sh`, `roll-out.sh` and `publish.sh` find every plugin in `~/src`.
- `scripts/build-linux.sh`: builds and weighs plugins on the workstation. `publish.sh` takes only files it passed, of the tested commit.
- `Lab.fit` measures the panel again when its font arrives. The sketch loads the light library.
- Light on Linux: the web view there has no graphics card behind it and repainted whole panels. `Lab.inTurn` draws one section a
  frame, pictures are drawn at the size they are seen, and the widest shadows are off. Sine of Our Times: 8 frames a second to 60.
- `scripts/roll-out.sh`: takes one change from the starter into every plugin, as a new patch version.
- The panel check (`?check`) fails a filter over a big part of the panel: it is worked out again for every change on it.
- `Lab.eachFrame` and `Lab.write`, for pages that draw or change numbers all the time. ForeHead Looper on Linux: 100% of a core to 20%.
- `scripts/weight.sh`: how much of a processor core the built Standalone's panel and sound take, with a limit on each.
- `scripts/auto-test.sh` runs on Linux too: one plugin, built and tested in the container, weighed, and packaged on `[package]`.
- A plugin's page can use the vintage set, and name the pictures it uses so only those are embedded (`source/ui/PageFiles.cmake`).
- A stepped control can have up to 24 positions. It was 11.
- Library: a vintage set, apart from the shared parts (`blender/vintage.py`, shown in `vintage/gallery.html`): brass screw,
  burgundy knob and dial, five black knobs, a numbered dial, square buttons, rocker, slide and toggle
  switches, a send matrix, and panes of enamel and brushed aluminium.
- Spectral freeze: what is frozen is kept when the host changes its buffer size or restarts its audio. It was lost.
- Slice deck: a broken value (not a number) coming in is silence, in release builds too. The checks used `std::isfinite`,
  which fast maths takes out; they use `isSane` now.
- Sound: `Seed.h`, and `Rossler::start (seed)` and a seed for `Deck::prepare`, so two copies of a plugin don't move and roll
  alike.
- Looper: ForeHead Looper 1.2.0's, back in the library. A head's window starts where Position puts it and Size grows it to
  the right; it used to grow at both ends, and at full Size Position did nothing. Joins are 20 ms (they were 8), equal power
  on a smaller window and straight on the whole loop, and a head fades in over 15 ms (it was 1).
- Phase: a host that starts within 50 ms before a bar line starts the loop on that bar. Logic can begin a few samples early,
  and a loop came in a bar out.
- Window: following the host, it is on the beat at once when it plays again, without the 15 ms rise.
- Window: a stretched or pitched hit is heard once, as sharp and as loud as it was recorded. It could be soft or heard
  twice, 21 ms apart, where the loop comes round, where the playhead cuts to, on a change of tempo and as a loop's only
  hit; and every hit lost its first 3 ms, or more at some tempos. Back at the recorded tempo, a loop is on the beat at
  once; it was 11 ms late until it next came round.
- Play tests: `scripts/test-plugin.sh` builds a plugin, runs its tests and auval, and plays it in a test host as a DAW
  would, with standard tests for every plugin and its own from text files (`docs/PLAYTESTS.md`). It tests any installed
  plugin, whatever repo it is from.
- Debug sessions: `scripts/build-local.sh --debug` builds any plugin with a log of its play tests, and
  `scripts/debug-session.sh` records one with pictures and zips it. A capsule can add columns (`debug (out)`). Off by
  default and compiled out; releases and CI refuse it.
- Framework: a capsule can take all the host says about time (`setHostTime`, `engine/HostTime.h`), each part marked
  given or not.
- Sound: `Clock.h` (the host's time made safe: starts, stops, jumps, cycles turning round inside a block, odd meters),
  `Timeline.h` (the beat each recorded sample fell on, and Rec's loop on the grid) and `Phase.h` (where a loop is, from
  the clock).
- Slice deck: keeps time with the host through them (`Deck::setHostTime`, `Settings::sync`). `Settings::clock`, the
  deck's own tempo and its count are gone. `Window` is told where to play (`follow`) and does no beat maths.
  `Deck::saved` and `restore` keep what is frozen with its beats.
- Slice deck page: SYNC is the first transport key, left of Rec (`{ sync: true }`), on at the start; lit, blinking or dark.
  Turned on while the host plays, it puts the loop where it was recorded in the song. Tempo and `{ clock: true }` are gone.
- Slice deck: with SYNC, loops are 1, 2, 4, 8, 16... bars, from Rec and from Size. Position stops where the recorded
  beats do; it used to halve the loop at one end and set it free at the other.
- Clock: a jump within a tenth of a second of the host starting is the start (Logic gives its old place first).
- Slice deck: Rec on when the host starts, the loop is marked from there. A first hit put a few milliseconds before the
  host's start is its first beat; it used to leave the loop free.
- Tests: the slice deck in free time is held, sample for sample, to a copy of itself from before the clock
  (`tests/before-clock/`, to delete once the clock is in).
- MIDI: a capsule can make FINE finer than 12 times for a control (`midiFineBy (id)`), never coarser.
- Slice deck page: Reset becomes Reset Slice; Reset All becomes Clear, named for the count (Clear 8). `Lab.resets` also
  returns its buttons (`parts`).
- Slice deck: Rec marks the loop, from the first hit after Rec is pressed to Rec let go of, snapped to hits within
  30 ms; the buffer never stops recording. `Deck::Settings::marks`, `Reading::markedPosition` and `markedSize`.
- Slice deck: Size is the window's length as a part of all that is recorded, so Position slides the window and keeps
  its length (cut short at the newest sound). `Window::Settings::keepLength`; other windows are unchanged.
- Window: stopped and silent, it takes Position and Size at once, so a screen showing where it is follows them while
  stopped (it used to keep showing where it last played). Nothing heard changes.
- Page: a control can be finer than 12 times with Shift: `state.finer(travel)` says how many times (Hold Music's
  Position and Size use it for a millisecond a pixel).
- MIDI map checks fit a capsule with a few hundred parameters under Clang's limit on compile-time steps (plain
  character comparisons; ids listed twice are already stopped at configure).
- Slice deck page: `{ sound: true }` for a plugin, where the capsule keeps Rec, Play and Rev one at a time, turns Rec on
  after Eject and cuts the window on a count key; the page only shows them. Each slice's settings follow their hidden
  controls when something else moves them, and the Slice knobs change no slice until the window is cut. A sketch is
  unchanged.
- Slice deck CCs are the fixed set (UC4 setup 15) in panel order: slice knobs 41 to 46, VARs 71 to 76, Cut into, Rev,
  Mute and All 101 to 107, Unselect, Invert, Reset, Reset All 91 to 94, transport 81 to 86. `Lab.deck.controls({ cc })`
  moves any of them.
- Page: a fader's label is a fixed width, so its value showing while it moves no longer pushes the controls beside
  it. `Lab.check()` finds any control whose value showing moves another.
- Slice deck: free time is the start. `Deck::Settings::clock.free` is true unless set, and `Lab.deck.controls` and
  `Lab.deck.transport` leave out Tempo and SYNC unless given `{ clock: true }`. The clock stays built but parked (the
  README says why: Position doesn't snap to the beat yet).
- Page: `deck.js`, the slice deck's page: `Lab.deck.controls()`, `Lab.deck.transport` (tape-deck keys, Tempo with
  FREE, SYNC lit, blinking or dark) and `Lab.deck.slices` (count keys, selection, per-slice knobs with VAR, Mute,
  All, the keyboard). Each slice's settings are read back from the hidden controls, so a saved project returns as
  it was. The README's new section, The slice deck, is the behaviour.
- Sound: `Deck.h`, the slice deck: Hold Music's sound whole (Buffer, Window, transport, the clock rule, Level, Pan,
  FX Send and the slices' sends, the Space, Balance, the ceiling), for any instrument built the same way. In the
  sketch as `lab.deck()`. Matches the Hold Music v38.12 sketch to within 1e-4 (the beat count is kept in double now).
- Page: large look, attenuverters are narrower and steady: the word (MOD, VAR) sits over the amount, the amount is in
  Barlow Semi Condensed with figures all one width in a box of fixed size, and the knob is closer to it. A long value
  under a knob no longer pushes its neighbours along. `Lab.check` measures touching labels by their writing.
- Page: with `readable: "large"` the main knobs are 60 px unless `knobSize` says otherwise.
- Page: `Lab.check()` also finds writing cut off (taller than its line, or clipped by its box) and control or key
  labels touching each other. Large section titles get a 28 px line, so they are no longer cut at the top.
- Page: `Lab.check()`, the panel standard checked on the page as shown: no writing under 10 px on screen (after
  `Lab.fit`), nothing spilling out of its section, a tooltip on every button, key and knob. With `?check` in the
  address it runs by itself, outlines what fails and shows a count.
- Parts: `key_sync`, a transport key with a chain link and SYNC under it, for a Sync that follows the song's clock.
  A key can now have both a symbol and a word on its face.
- Page: `Lab.ccSwitch()`, a CC pill (and the C key) that shows or hides every CC tag, hidden by default and
  remembered; every control's tooltip now ends with its CC. `Lab.presets(state, [[label, value], ...])`, a row of
  pills that set a control and light while it is there. `Lab.look` takes `readable: "large"` (the small print large
  enough for a panel shown at about half size) and `headers: "inline"` (a section's name and buttons on one line;
  the classes `float-label` and `fixed-buttons` float it over the controls or keep its buttons at the right).
- Page: `Lab.amount` takes `word` (another word than the look's on its readout) and `rest` (where it does nothing:
  0 for an amount from fully left, as a Vary).
- Library: `Window` Vary: each slice's Pitch, Level, Retrig, Nudge, Send and Reverse can move by a random amount,
  rolled anew each time round and held while the slice plays; rolls lean small, Pitch is cents below 1 semitone and
  whole semitones from 1 up. At 0 nothing is rolled. Tested.
- Library: every reverb space (Room to Space, and Spring) is stereo in. What differs between the sides goes through
  the same pre-delay, walls and tank with its sign kept, so a sound from the left is answered first from the left and
  the tail spreads from there; Spring's outer springs hear their own side. Mono or centred input is exactly as before,
  sample for sample, and costs nothing more. Pedal is unchanged. Tested.
- Library: `Window` Send: each slice's own amount (unsliced, the window's) of what is heard, in `sent()`, for a reverb
  or other effect. Grains on at 0.0427 s with nothing else is Grains off sample for sample, so a Grain knob can start
  where Grains off was. Tested.
- Library: `Window` slices are slots the playhead passes through, as an Octatrack's trigs. Nudge moves where a slot
  starts (micro-timing, half a slice either way); a slot that doesn't carry on from the one before starts sharp on its
  own first sound. Sync: `beat` makes the length whole beats, `clock` keeps the playhead in step with the song. Tested.
- Library: each slice of a `Window` has its own settings, as an Octatrack's parameter locks (`Window::slice()`):
  Chance (rolled each time round), Pitch, Level, Reverse (within the slice) and Retrig (its first part repeated);
  tested. In the sketch, `window().run({ locks })`.
- Library: slice keys 1 to 16 (four frames: up, lit, muted, lit while muted), MUTE and ALL keys, engraved in Barlow
  Semi Condensed (`page/fonts/`, OFL), close to TEAC's lettering; key labels use it too. `Lab.key` takes `frame` for
  the four-frame keys. `Lab.look({ fader: { track, cap } })` makes faders bigger.
- Library: the deck set, to go with the transport keys: `knob_deck`, `knob_deck_small` and `fader_cap_deck` (satin
  nickel, the keys' dark caps, an index lit amber). `Lab.look({ knob: "knob_deck", knob_small: "knob_deck_small",
  fader_cap: "fader_cap_deck" })` before a panel is made uses them; pages that don't ask keep the brass set.
  `Lab.look` also takes `knobSize` (the main knobs, 43 px unless asked) and `ticks` and `track` (the colours round a
  knob). The deck knob is a dark fluted cap in a nickel collar, a lit line to its edge. A seventh key, `key_power`.
- Library: transport keys, as on a tape deck (`key` in `blender/build_library.py`, six in `parts.json`: rec, stop,
  play, rev, rtz, eject). A satin collar with a lamp, a deep key with its symbol set in; lit, it is latched down and
  its symbol and lamp glow (red for Rec, amber for Play and Rev, white for the rest). `Lab.key` places one and works
  its control; `parts.html` has a working transport.
- Library: `Window.h`, for Hold Music v26. Clean and Grain are one engine: every grain is lined up on the waveform,
  so Grains on with Cloud, Shimmer and Width at 0 is as pure as Grains off, at any grain size (tested at 10 to 500 ms).
  Grains on adds Cloud (2 to 8 deep, sprayed), Shimmer (pitch moved a little, then some an octave up) and Width (each
  grain panned). Pitched up, grains read through an 8th-order filter, so they don't alias (tested 30 dB down).
  Speed glides. Slices: up to 32 equal parts, each on or off, cut in the sound with 3 ms fades (tested at any
  speed, backwards too). `restarts` sends it back to its start (RTZ), cutting what plays in 2 ms. `Settings::engine` is gone: `grains`, `cloud`, `shimmer`, `width`, `slices`, `off`. In the
  sketch, `window().run()` takes the same.
- A capsule can keep its own data with a project: `saveData` and `loadData`, saved after the parameters, compressed
  (`engine/StateData.h`). Older builds still load the parameters and skip it. For a frozen buffer's audio.
- Library: `Buffer::saved()` works at once after Freeze (it reads what isn't copied aside yet where it was recorded),
  and Freeze copies only what was recorded, so a short freeze is copied in a moment.
- Library: `Buffer.h`, always recording up to 10 minutes (16-bit, about 230 MB of stereo with its frozen copy), and
  `Window.h`, a window into it played in grains: Speed (-2 to 2, backwards below 0) is apart from Pitch, and Grain sets
  the grains' length. From Hold Music. In the sketch, `lab.buffer()` and its `window()`. Two engines: Clean (grains lined up on the
  waveform, so a chord stretched to any speed stays pure, and each hit plays once, on time, sharp; tested) and Grain.
  Samples are read with a cubic between them. A frozen buffer can be saved with a
  project (`saved()`) and come back frozen (`restore()`), converted if the rate has changed. A window has a transport (`playing`): stopped
  it fades out and holds still, played again it starts from its start. A window is a loop of exactly its length:
  nothing past its end is heard, and the join is a 10 ms equal-power crossfade, so it doesn't click wherever it falls.
- Library: `Freeze::peaks()` draws any part of the buffer from the sound itself, so a close-up shows every hit.
  `sizeOfRoom` makes Size a part of what lies from Position to the newest sound, so the knob is never dead. In the
  sketch, `lab.freeze` gives 800 peaks for the whole buffer and a close-up (`closeUp`), about 30 times a second.
- Page: a control's `help` shows when the pointer rests on it, on knobs, faders and buttons, and every attenuverter and
  Reset has one of its own.
- Library: `Freeze::clear()` empties the buffer; a loop playing fades out first, and it stays unfrozen until Freeze is
  let go. In the sketch, `lab.freeze` takes `clear`.
- Sketch: `Lab.waveBox` takes `colour` and `bars: false`, for several loops over one buffer. `Lab.sketch` takes a list
  of test sounds, a button each (`{ test: ["riff", "drums"] }`).
- Sketch: FINE. CC 99 (or Shift, or the header's Fine button) makes knobs from the controller move 12 times less,
  as in the plugin, and nothing jumps when it is let go. The template has the `fine` control and `Lab.fineButton`.
- Hover over the nameplate for the version and build number. The build number is the commit's date and time.
- Library: `Lab.input` says "0.0 dB" at zero in a plugin, not "+0.0 dB".
- Library: `Freeze` can measure Position from the newest sound (`fromNewest`): 0 is the loop ending at the freeze,
  and the knob reaches back only as far as the loop can go, so it never squeezes it. `zoom()` and `zoomAround()` give a
  close-up of the buffer around the loop. In the sketch, `lab.freeze` takes `fromNewest` and gives `zoom`.
- Library: `Onset.h` hears hits. `Freeze` hears the hits it records (`takeHit`), can start its loop on the nearest one
  (`snap`, with `sensitivity`), and `restart()` sends the playhead back to the loop's start, joined. In the sketch,
  `lab.freeze` takes `snap`, `sensitivity` and `restart`, and gives `hit`.
- Sketch: a trip-hop beat test sound, two bars at 90 BPM made in the page (`Lab.sketch (c, show, { test: "drums" })`).
- Sketches and `parts.html` sit on the faceplates' real walnut: one unmirrored board, raised cheeks with
  upright grain, wells of their own darker wood, and corner screws (`build_library.py --wood`). `parts.html`
  also shows `Lab.output` and the Space reverb.
- Library: `Rossler.h`, a smooth chaotic modulation source (one loop, no jumps between wings), from Hold Music.
  `planeOf (rossler)` for `Modulation.h`, and `lab.modulation("rossler")` in the sketch.
- Reverb: Space leans to Supermassive. After 40 ms a note swells in over about a second as a run of long
  echoes (120 to 340 ms) blurring into the wash, then hangs for about 18 s, wider than the speakers (L/R
  correlation -0.3, was 0). `spaces::Echoes`, `Space::echoes`.
- Reverb: Room is livelier. Its first reflections were 13 to 16 dB under the first bounce, with nothing from
  3 to 11 ms; now they are spread evenly and as strong as one another through the first 15 ms, brighter
  (hard walls), and the highs last 0.4 s. Space is clearer: nothing below 140 Hz feeds its tank, its lows die
  in 8 s, and its highs ring nearly as long as its mids (it measured flat to 63 Hz and 12 dB down at 8 kHz).
- Reverb: Plate sounds like steel. Highs reach you before lows (a falling whoosh on every hit, and through the
  tail), the highs ring for 1.8 s against 2.4 s in the mids, the lows are leaner, the tank holds still, with a
  lift above 2.5 kHz and little below 100 Hz (`spaces::Metal`, `Space::metal`).
- Reverb: a Space type (7), after Supermassive, Blackhole and the BigSky's Cloud: a diffusing cloud feeds
  a huge, deeply drifting tank, so it blooms in over half a second and hangs for about 12 s with soft
  highs. The sketch's buttons drop Pedal and end with Space; Pedal stays in the library as type 0.
- Reverb, after an independent review: no crackle when Size, Decay or Pre-delay move, a fade when the type
  changes; Plate instant, dark and full; Room with a strong tail and reflections from 2.5 ms; Chamber lean
  in the lows; Hall smoother; Spring with three springs, the jangle and its travel time; Shimmer climbing
  inside the tank; Bright from dark to fully open on every type.
- Reverb: Room, Chamber, Hall, Plate, Spring and Shimmer rebuilt (`sound/Spaces.h`) to measure like their
  spaces: each band's decay, the gap, the walls; a real dripping spring. Pedal is unchanged. Pre-delay and
  brightness now default to the type's own.
- Modulation is standard: every knob and fader has an attenuverter, and one source (Lorenz) moves them all at
  phases spread evenly round (`sound/Modulation.h`, `Lab.withMods`, `lab.modulation()`).
- An input stage is standard: Input in dB, Mute and an input meter (`sound/Input.h`, `Lab.input`), and
  `sketch.html` has it, with Reset and Reset Mod on every section.
- Reset buttons are standard: `params/Resets.h` for the capsule, `Lab.resets` for the page, and Reset and
  Reset Mod on every section of `sketch.html`.
- Library: `Drive.h`, level into a soft ceiling, 4 times oversampled.
- Library, from Sloth No More: `Freeze.h` (any length, mono or stereo), `Sloths.h`, `Breakup.h`, `Glide.h`,
  `lab.freeze()`, `lab.sloths()` and `lab.breakup()` for sketches, and `Lab.moved`, `Lab.movedFader`, `Lab.waveBox`.
- Library: `Spectrum.h` and `SpectralNodes.h`, a reusable FFT base with tilt, bin gate and freeze, and
  `sketch/spectral.html` to start a spectral pedal from.
- A capsule can have latency (`latencySamples`): the host is told, and bypass is delayed to match.
- UI: a capsule can supply its own whole page, `ui/index.html`, with images and fonts in any
  folders. `plugin.js` links its controls to the parameters (`window.plugin.link`), and the same
  file still opens in a browser as a mock-up. Capsules with only `ui/capsule.js` work as before.
- UI: right-clicking a control opens the MIDI menu without also moving it.
- UI: typed values work on a capsule's own page too. Mark the text that shows a value, or a
  control's name, with `data-value` and double-clicking it opens the typing box (`typing.js`).

## 0.2.0

- Typed values: every knob shows its value in its unit ("340 ms", "1.20 s", "12.0 kHz",
  "+6.0 dB", a step's name), and a value can be typed into it in those units. Any control can
  use the typing box (`value-entry.js`); a capsule may describe its controls itself (#2).
- MIDI: a controller button steps a pedal choice of any number of positions, not just 3.
- UI: `local-state.js` (`announceLocal`) lets a capsule's own controls redraw after changes
  made on the page, which JUCE's states don't report to their listeners; `value-entry.js`'s
  default setter now tells the listeners too, so typed values show.
- Editor: the window opens at the capsule's design size (`editorWidth`, `editorHeight` in
  `Capsule.h`), not a fixed 360 x 280.

## 0.1.0

- Plugin Starter: a pass-through with one parameter (Output Gain), a one-knob WebView UI, MIDI
  learn and the default CC map, cut from Time Looper 1.0.0.
