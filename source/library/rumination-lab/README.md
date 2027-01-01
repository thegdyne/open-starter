# Rumination Lab

What Rumination Lab pedals are made of. ForeHead Looper uses all of it.

## One owner

`source/library/` belongs to Open Starter's `main`. A plugin has a copy and never edits it: a change
goes into Open Starter first, then the plugin takes the whole folder again. With the starter as the
remote `starter` (the README's way to start a plugin), on a branch:

```bash
git fetch starter
git rm -rq source/library
git checkout starter/main -- source/library
git commit -m "Library from open-starter $(git rev-parse --short starter/main)"
```

Before a release, `git fetch starter && git diff --stat starter/main -- source/library` shows
whether the copy has drifted. No output means it hasn't.

## Light: every panel, every time

A panel must never take the processor from the music. On Linux nothing but the processor draws it.

- Nothing is drawn again unless it has changed. A page that draws by itself uses `Lab.eachFrame(draw)`, and returns early when nothing is new.
- What moves by itself goes through `Lab.inTurn(el, draw)`; words and numbers that change by themselves through `Lab.write(el, text)`, in an `.own-box` of a fixed size.
- The screen (a canvas in `.display` or `.screen`) and the rest of the panel are never drawn in the same frame, or Linux paints everything between them: that took Sloth No More to 96% of a core. Never draw one from your own `requestAnimationFrame`: `?check` fails it.
- How fast is set on the page. Nothing: about 15 times a second each, or 30 for a screen that moves alone. `<html data-turn="14">`: twice that. `data-screen-turns="3"` as well: the screen three times for each of the panel's. Start with nothing, and raise it only while `scripts/weight.sh` passes.
- A mark that follows the sound (a dot on a ring, a fader's line) is drawn through `Lab.onlyNew(draw)`, so one that hasn't moved costs nothing.
- Move things with `transform`, never `left`, `bottom` or `width`: those make the browser measure the whole page again.
- No `filter` on anything big, and no wide soft `box-shadow` on or under anything that moves. A shadow that never moves belongs in the rendered picture.
- Rendered pictures are kept no bigger than twice the size they are shown at.
- `?check` on the sketch, then `scripts/weight.sh` on the built plugin, before it goes to anyone: panel 60% of a core at most, sound 30%. It is weighed while it plays and its knobs turn: what a page draws of its own (lamps, rings, numbers) has to follow these rules too, or it fails there.

## Sound (`sound/`)

Header-only C++ (`Grains` and `SynthVoice` have a `.cpp` too), namespace `rumination`. Each has `prepare (sampleRate)` and can be used alone.

| File | What it is |
|---|---|
| `Reverb.h` | The reverb: Pedal (Time Looper's plate as it was) and Rumination Lab's six spaces |
| `Spaces.h` | Room, Chamber, Hall, Plate, Spring, Shimmer and Space, each voiced to measure like its space: Dattorro's tank with a decay set per band, the walls' early reflections, a dispersive two-spring tank (Välimäki, Parker and Abel), a dispersing steel sheet for the plate, a blooming cloud and an octave shimmer. Its targets are in the file; `tests/Library.cpp` measures them |
| `ComplexOscillator.h` | A voice made of two oscillators, A and B, that meet in one of three ways: each pushes the other's phase, a stack of sines built on A, or bursts of A started by B. Morph, Fold, Mod and Damp, either can be master, and `restart()` for a note. Mono, in Hz. Built from measurements of a Loquelic Iteritas, false notes and all, and the same at every host rate. `sketch/complex.html` plays it beside the real one. Measured at two pitches only: the rest is worked out |
| `SpringTank.h` | A real spring tank, for the drip, the jangle and the splash, built from measurements of a long two-spring one (4FB3A1B) in an NLC Big Room. Each spring is a line of ten uneven lengths, hooked together in the middle as the real ones are. Each swings two ways at once, slightly out of tune, which doubles its notes and makes the ring sway. Its lengths, drip, ring, tone and two ceilings were measured; how uneven the coils are was found by search, to match the recording and how it wavers as it fades. Drive is how hard it is hit and never makes it quieter, Feedback hangs at 0.8 and howls past it, `kick` knocks it, from a fingertip to a crash, Leak is the dry highs that get straight across. Mono, 96 samples late. `sketch/spring.html` is it beside the real one, with a blind test, from `sketch/build-spring.sh`. `Spaces.h` has the older spring, and is unchanged |
| `Wash.h` | A reverb to play like an instrument, and not a room, built from measurements of a hardware module. Size, Dense (the same echoes, moved apart), Regen (fades, stays, or grows), Tone, Index and Speed (the delays move), Mix, limit, distort or shimmer, blend, glide or jump when Size moves, and Hold. The echoes, fades, tone and wobble were measured; the exact wiring between its delays was found by search and is near, not known. `sketch/wash.html` is it to play beside the recordings, from `sketch/build-wash.sh`. The page has the module's names: Blend is `mix`, FSU is `hold`, LIM, DST and SHM are `style`, BND, LRP and JMP are `change`. Put a `Limiter` after it |
| `Drive.h` | Level into a soft ceiling, 4 times oversampled; untouched at 0 dB |
| `Heat.h` | Distortion, four circuits that each do something different: Tape, Tube, Crunch and Fuzz. Drive changes the sound, not the loudness; Low and High belong to the circuit. From Noise Engine |
| `Fold.h` | A wavefolder: Amount, Offset for even overtones, Mix. From Noise Engine |
| `TapeEcho.h` | A worn tape echo: three heads, wow, flutter, worn patches, tape drive and a real spring. Every repeat is worse than the last, and Feedback runs away safely. From Noise Engine. Time is free, or a `Division` of the song. `Echo.h` is the clean one, with ping-pong and hold |
| `Crush.h` | An early sampler: Rate, Bits, Hiss, Tone, Mix. At 4 bits it is the Gloop firmware's, sample for sample. From Noise Engine |
| `Filter.h` | The filter before `Whalesong.h`, kept for what already uses it, and for 24 dB, Drive that isn't louder, and Follow. It growls and sings: low, band, high or notch, 12 or 24 dB, Drive inside it, and Follow, which opens it with how loud the sound is. `FilterCore` and `FilterKnobs` are its insides, for building others. From Noise Engine |
| `Whalesong.h` | **The filter to use in anything new** (Gareth, 28 Dec 2026). A two-pole filter whose resonance sings like a whale: it swells, bends and leans to one side. Low, band, high and notch at once, and Wild, which drives the ringing far harder. A best effort at the God's Box Humpback, worked out from its published circuit with its part values, not measured against one. Under twice the work of `Filter` |
| `DualFilter.h` | Heat into two of them, in a row or side by side, with sweeps in time and filter 2 locked to filter 1. Grain, Shake and Ring make it crumble, snarl and ring. For tearing a loop apart. From Noise Engine |
| `Chorus.h` | One to four copies drifting in pitch, from the synth choruses of 1982 to a string machine. Depth in cents, a true Spread, feedback, in time with the song or free. From Noise Engine |
| `Flanger.h` | Tape: two machines crossing over each other, through zero. Jet: the pedals of the later 1970s, fed back until it whistles. Let Go and Bounce are the thumb on the reel, on the beat if you like. 96 samples late |
| `FineLine.h` | A short delay line read anywhere between samples with the highs intact, for anything that moves a delay a little |
| `Wheel.h` | What turns a chorus or a flanger: free, or once every `Division` of the song |
| `Isolator.h` | A DJ's isolator: lows, middle and highs from gone to 12 dB up, a kill for each, movable crossovers that always add up flat, and a Lo Cut. From Noise Engine |
| `Compressor.h` | A bus compressor, from glue to flattened, with true times, a two-speed Auto release, Auto makeup that keeps it as loud as it came, and another sound to listen to, for ducking. From Noise Engine |
| `Limiter.h` | Nothing passes its Ceiling, between the samples either; Push drives the sound into it. 72 samples late. From Noise Engine |
| `FourTimes.h` | Runs any curve at 4 times the rate, 48 samples late, and `Smoothed`, which keeps a curve's corners from folding back. `Drive`, `Heat` and `Fold` use it: a new distortion does too |
| `Biquad.h` | One filter for one channel: low-pass, high-pass, shelves, a bell |
| `Echo.h` | Stereo delay: ping-pong, tone, flutter, hold, tape-like time changes. Time is free, or a `Division` of the song |
| `EchoTime.h` | How long an echo should be, for the inside of `Echo` and `TapeEcho`: seconds, or a note length at the song's tempo, halved until it fits, with a bend in octaves |
| `Slip.h` | Pitch shifter with a harmony voice, forwards and backwards |
| `Looper.h` | Record, overdub and four playback heads with position, size, pitch, level and pan. Position is where a head's window starts and Size grows it to the right, squeezed near the loop's end. 20 ms joins, equal power on a smaller window and straight on the whole loop; a head fades in over 15 ms |
| `Lorenz.h` | Four slow chaotic modulation sources |
| `Spectrum.h` | Sound to frequency bins and back (an FFT), any size: the base for a spectral pedal |
| `SpectralNodes.h` | What to do to the bins: tilt, gate and freeze, each on its own. A freeze is kept when a host prepares again at the same rate |
| `Capacitors.h` | Charge up as heads go round, then burst: fold, ring, throw the head and kick the Lorenz |
| `Freeze.h` | Always recording the last few seconds, mono or stereo; frozen, loops a part with Position, Size and Pitch. Moves slide and never bend the pitch. `prepare (rate, seconds, channels)`. Position from the oldest or the newest (`fromNewest`), a close-up around the loop (`zoom`), hits (`snap`, `takeHit`) and `restart` |
| `Buffer.h` | Always recording up to 10 minutes, mono or stereo (16-bit); frozen, holds what it had and carries on recording. `clear()`, `peaks()` for a close-up drawn from the sound itself, and `saved()` / `restore()` so a frozen buffer comes back with its project |
| `Window.h` | A window into a frozen `Buffer`, played in grains: Position, Size (of what lies from Position to the newest sound, or with `keepLength` of all that is recorded, so Position slides it), Pitch, Speed (-2 to 2, backwards below 0, gliding) apart from Pitch, and a transport. Every grain is lined up on the waveform (WSOLA), so a held chord stays pure at any speed and grain size, and each hit plays once, on time and sharp. Pitched up, grains are read through a filter so they don't alias. Grains on: Grain's length, Cloud, Shimmer and Width, all clean at 0. Slices: up to 32 equal parts, each one on or off. A loop of exactly its length |
| `Deck.h` | The slice deck, whole: a `Buffer` worked like a tape deck, one `Window` cut into slices, its Gain, Level, Pan and FX Send, the slices' sends, a Space (`Reverb`), Balance and the ceiling, in time with the host. Hold Music's sound; see The slice deck below |
| `Grains.h` | A grain cloud: always recording the last 4 seconds, and playing them back as up to 32 grains over the live sound. Density, Time, Size, Shape and Pitch, a Random for each of the last four, Feedback into the recording, Mix, a reverb last, and frozen. `look()` is the recording and every grain, to draw. Settings are knob positions. The engine is Emilie Gillet's own code, MIT licence, in `grains/`: leave it as it is. It has a `Grains.cpp`, which a plugin's build finds by itself and a sketch has to compile too. 12 samples late at 48 kHz, under 2 ms at other rates |
| `Clock.h` | The host's time made safe to build on: following or free, the beat, bar, unit and tempo every few samples, and when it started, stopped or jumped. See Time below |
| `OwnSong.h` | The song of an instrument that runs with no DAW: Play, a tempo and Tap, told to `Clock` as a DAW would tell it |
| `LinkedSong.h` | `OwnSong`, in time with other apps on this machine or the same network, Bitwig too, by Ableton Link. Only with `PLUGIN_LINK` on |
| `Timeline.h` | Which beat each recorded sample fell on, beside a tape. Beats between two places, the sample of a beat, and Rec's loop on the grid |
| `Phase.h` | Where a loop is, from the clock, and how fast to go through it to stay in time |
| `Division.h` | The clock's tap: 8 bars to 1/128, dotted and triplet too. How long one is, and how far through it the song is, from the bar line |
| `Sloths.h` | Three slow chaotic double scrolls, each seen from three sides, seeded so two copies differ |
| `Breakup.h` | A PT2399 pushed too far: clean up to 1200 ms of delay, then a 1-bit coder whose clock falls away |
| `DelayNoMore3.h` | Three PT2399 delays in a ring, each with its own way in and out: back into itself, back into the one before, and on into the next. All at 0 they are three plain delays; at `wiredPass` it is the module's ring, and howls. The wiring is that of Delay No More 3 by Andrew Fitch of Nonlinearcircuits, the sound Sloth No More's, sample for sample. `together` works all three from two knobs. `sketch/delay-no-more-3.html` is it to play, and `sketch/delay-no-more-3.h` the example of loading it. Chip, 0 as it starts, brings in the chip itself from `Pt2399.h`. Its name is for the library only: not for a panel or a release |
| `Pt2399.h` | The PT2399 delay chip, as a model of how it works: 45,056 single bits going round, so its noise grows with the delay time. Its clock can be driven, and stopped. `Pt2399Loose` gives three of them their drift, hiss and faults. Fitted to published measurements; what is a guess is said at its top. `sketch/pt2399.html` is the page it was judged on, from `sketch/build-pt2399.sh` |
| `Onset.h` | Hears hits (a drum, a plucked note, a syllable): a fast envelope jumping clear above a slow one |
| `Rossler.h` | A smooth chaotic modulation source: one loop, no jumps between wings |
| `Lfo.h` | An LFO: sine, triangle, ramp, square, hump and random, free (down to once in twenty minutes) or once every `Division` of the song. Skew pushes the middle of any wave to one side. `LfoPair` is two, each with Step: its own sine, caught as the other comes round. Any column can read one from its own place in the turn |
| `RiseFall.h` | An envelope with a Rise, a Fall and a Curve that bends both. A trigger sends it up and down once, or on Cycle it goes round by itself. `Trigger` makes one from any movement that comes up through 0 |
| `LevelFollower.h` | Follows how loud a sound is against its own recent loudest, with a Rise and a Fall, and gives a gate while it is loud enough |
| `Modulation.h` | The standard modulation: one source (Lorenz by default) as a plane, each modulated control at its own phase of it, through its attenuverter, in its own travel. `Targets<N>` does a capsule's list |
| `PatchGrid.h` | The patchable modulation grid: any column follows any source, any row moves any target. `Rises` and `Steps` are for a target that is hit or switched. See The patchable grid below |
| `MatrixMixer.h` | A matrix mixer whose ins and outs can be changed, for sound and movement at once. Any effect can feed any other, or itself. See The matrix mixer below |
| `Input.h` | The standard input stage: level in dB and Mute, smoothed, bad samples cleaned out, peaks for the meter |
| `Breath.h` | Lungs and the pressure they make: they empty as they are blown, and breaths are taken between notes. For anything blown |
| `Reed.h` | An exciter: a moving reed with the tongue, its bite as it catches, and a slipping lip. A duduk's, or with other numbers a clarinet's |
| `Tube.h` | A resonator: a straight tube open at the far end, with a vent. Slides or leaps to a new length |
| `Resonator.h` | Rings when something hits it: a sound going in, or a note plucking it. Six types (bars and bells, sympathetic strings, one string, FM, strings in chords, a string in a room), 1 to 4 notes, Frequency, Structure, Brightness, Damping and Position. Written from Emilie Gillet's own engine (MIT licence, kept in the file) and identical to it: `sketch/check-resonator.sh` plays both and compares. Chords by Bryan Noll. The module's name isn't for a panel or a release. 24 samples late at 48 kHz. See The resonator below |
| `SynthVoice.h` | A synth voice with 24 models: filtered and folded waves, three banks of FM presets, wavetables, chords, speech, grains, noise, a string, bars and drums. All played from the same four dials, and an instrument offers the ones it wants. `about` has each one's name and what its dials do, for a panel. The engine is Emilie Gillet's own code (MIT licence, `sound/synth-voice/`), and `sketch/check-voice.sh` compares the two. The module's name isn't for a panel or a release. See The synth voice below |
| `OneRate.h` | Runs something that only works at 48 kHz in a plugin at any rate, so it sounds the same at all of them |
| `Movement.h` | What moves a note: slurs, leaps, vibrato in surges, leaning in and giving way |
| `Noise.h` | Air that isn't note: hiss in bursts with the reed, a puff, what is left at the end, and the breath in |
| `Random.h` | Where every random thing starts: one seed for a plugin, a stream of its own for each part by name, and every shape of chance. See Random and noise below |
| `NoiseSource.h` | What every noise source is, so any of them can be loaded the same way, as a sound, a movement or both |
| `Hiss.h` | Brown, pink and white, and every slope between. Uneven, it swells like worn tape, then jumps like a bad transistor |
| `Velvet.h` | Velvet noise: even clicks, up or down by chance, from ticks to something smoother than white. Width makes it darker |
| `Crackle.h` | Pops and dust in flurries, from one every 2 seconds to 2,000 a second. Size takes it from dust to scratches with a thump |
| `Hum.h` | Mains hum at 50 or 60 Hz, up to a rectifier's hard buzz, never quite still |
| `Chip.h` | A delay chip's clock run far too slow: its whine, then clunks, zipper and stalls. `pace()` drives another clock with its faults |
| `Wander.h` | Slow drift with no cycle and no sides, and Shake for quick flicker. A movement, not a sound |
| `Clicks.h` | Clicks placed between the samples, the same at any rate. `underOne` keeps rare peaks in |
| `Seed.h` | `freshSeed()`: a new seed for each copy of a plugin, for `Sloths`, `Rossler::start`, `Window` and `Deck`. `Chance`: the same chances from the same seed, for the instrument parts |
| `Melody.h` | A melody player for any tone: two styles of riff (hooks, or rolling round two chords) from a seed, in a key and scale, in time with the song. Busy fills it in, Change makes it wander, Repeat goes round, Bars and Rest make it come and go. It makes no sound: it gives notes on and off, with pitch and force. See The melody player below |
| `Hooks.h` | The riffs themselves, MelodyMKR's own: a seed is the same song in both, so it never changes. `Thrower` is its Dice |
| `Scale.h` | Four scales, and `Quantiser`, which pulls any moving pitch onto one without chattering |
| `Glide.h` | Shared small things: `Glide`, `turnBack` (modulation past an end turns back), `glideOver`, `isSane`, `tickSamples` |

### Sockets: what goes in and what comes out

Like the jacks on a module. There are four kinds:

| Socket | Carries | In code |
|---|---|---|
| Sound | Audio | `Frame tick (Frame in)`, or `tick()` for one that only gives it |
| Movement | Modulation: a number, -1 to 1 or 0 to 1 | A plain value, read every tick |
| Notes | On and off, pitch, how hard | `Melody::Event`: `isOn`, `hz`, `force`, and `at`, how many samples in |
| Clock | Where the song is, and its tempo | `time (now)`, with what `Clock::tick` gave |

**The rule for a new part.** It has only the sockets it needs, and says which at the top of its file. It takes the clock by `time (now)`, before
each `tick`, and never has a clock or a tempo of its own. A volume, a tone or a tempo that is only there for trying it out belongs to its page in
`sketch/`, marked as a stand-in. Older parts stay as they are, as plugins use them.

Sync says whether a part can keep time with the song: with the DAW's tempo, or the instrument's own when there is no DAW.

| Sync | What it means |
|---|---|
| Free or in time | You choose. Free is in ms or Hz and takes no notice of the tempo. In time is in note lengths and goes with it |
| In time only | Always in note lengths |
| Free only | It has a time or a speed of its own, but can't go with the tempo |
| No time | There is nothing in it to go with a tempo |

| Part | In | Out | Sync |
|---|---|---|---|
| **Sources** | | | |
| `Hiss`, `Velvet`, `Crackle`, `Hum`, `Chip` |  | Sound, movement | No time |
| `ComplexOscillator` | Pitch A and B in Hz, `restart()` | Sound | No time |
| `SynthVoice` | Notes, movement | Sound | No time |
| `Melody` |  | Notes | In time only |
| `Lfo` |  | Movement | Free or in time |
| `Lorenz`, `Rossler`, `Sloths`, `Wander` |  | Movement | Free only |
| **Effects** | | | |
| `Drive`, `Heat`, `Fold`, `Crush`, `Breakup` | Sound | Sound | No time |
| `Echo`, `TapeEcho` | Sound | Sound | Free or in time |
| `Reverb` | Sound | Sound | No time |
| `SpringTank` | Sound | Sound | No time |
| `Wash` | Sound, movement | Sound | Free only |
| `DelayNoMore3` | Three sounds | Three sounds | Free only |
| `Pt2399` | Sound, and how fast its clock runs | Sound | Free only: its clock is what drives it |
| `Filter` | Sound, movement | Sound | No time |
| `Whalesong` | Sound, movement | Sound | No time |
| `DualFilter` | Sound | Sound | In time only: its sweeps |
| `Chorus`, `Flanger` | Sound | Sound | Free or in time |
| `Isolator`, `Limiter`, `Input` | Sound | Sound | No time |
| `Slip` | Sound | Sound | Free only |
| `Compressor` | Sound, and a second one to duck to | Sound | No time |
| `Resonator` | Sound, notes, movement | Sound | No time |
| `Spectrum`, with `SpectralNodes`: `SpectralTilt`, `SpectralGate`, `SpectralFreeze` | Sound | Sound | No time |
| **Recorders** | | | |
| `Looper`, `Freeze` | Sound | Sound | Free only |
| `Buffer` | Sound | What it recorded, for `Window` | No time |
| `Window` | A `Buffer` | Sound | Whatever plays it says |
| `Grains` | Sound, movement | Sound | Free only |
| `Deck` | Sound | Sound | Free or in time: its own `Clock`, from the host |
| `Capacitors` | Sound, a `Looper`'s heads | Sound, a push to `Lorenz` | Free only |
| **From one kind to another** | | | |
| `LevelFollower` | How loud a sound is | Movement, a gate | No time |
| `Onset` | How loud a sound is | A trigger | No time |
| `RiseFall` | A trigger | Movement | Its trigger can be in time. On Cycle, free only |
| `Trigger` | Movement | A trigger | No time |
| `Quantiser` | Movement, as a pitch | A note's pitch, a trigger | No time |
| **Patching** | | | |
| `PatchGrid`, `Modulation` | Movement | Movement | No time |
| `MatrixMixer` | Sound, movement | Sound, movement | No time |
| **Time** | | | |
| `Clock` | The host's time | The clock |  |
| `Division`, `Wheel`, `Phase`, `Timeline` |  |  | For building parts that keep time |

`Breath`, `Reed`, `Tube`, `Movement` and `Noise` are the insides of a blown instrument and plug into each other. `Biquad`, `Clicks`, `FineLine`,
`EchoTime`, `FourTimes`, `Frame`, `Glide`, `Hooks`, `OneRate`, `Random`, `Scale`, `Seed`, `Spaces` and `NoiseSource` are what the others are built from, and have no sockets.

### Standard on every pedal

**Modulation.** Every knob and fader has an attenuverter, -1 to 1, except Input, Mix and Output and the
modulation's own speed. One source moves them all: seen as a pair of signals (a, b), control k of n takes
a cos θ + b sin θ with θ k/n of a turn, so four controls are in quadrature and more spread evenly round.
Its attenuverter scales that across the control's own 0 to 1 travel, and past an end it turns back.
`Modulation.h`'s `Targets` does this for a capsule from a list of `Target { &knob, &knobMod }`, every
`tickSamples` (32), counted from the start so the host's buffer size doesn't change the sound; `live()`
sends its normalised values as "moved", and the page calls `Lab.showMoved (c, live.moved)`. `Lorenz` is
the default source; `planeOf` takes `Rossler` and `Sloths` too (the sketch's `lab.modulation("rossler")`), and
any new source only needs a `planeOf`.

**More than one thing that moves.** On a panel with several movers (LFOs, an envelope, a follower), every dial has a small knob beside it, whether or not
there is a grid as well. Press a mover's Out, then turn the small knob: right pushes the dial up, left pulls it down, the middle is off. One
mover to a small knob, and it adds to what the grid does. See The small knobs below. An effect with one mover keeps the standard modulation above.

**Free or in time.** Anything that can keep time with the song looks and works the same: `Lab.timed`. One knob, with what it is set to in
words under it, and a Free / In time switch. Free, the knob is smooth, in ms or Hz. In time, it steps through note lengths, so it is never dead,
and the words say both (`1/4 = 600 ms`). Turned up, a time gets longer and a speed quicker, either way. Each remembers where it was, and only the
one in use hears its CC. A part that can't be free has the same knob and says In time only. `Lab.timedControls` makes its controls, and in a
sketch's SOUND `lab.every (c, id)` is the part's `every`. Call it Free and In time, never Sync, Every or Clock. `sketch/in-time.html` has all of them.

**In and Out.** `Lab.signals (id, name, { into, out })` is a box's heading with a lamp each side, as bright as what goes in and what comes out: amber
for sound, blue for movement. In lit and Out dark, the box is keeping it. Both dark, nothing reaches it. A side the box hasn't got has no lamp. A
sketch's SOUND says `lab.signal (id, "in", input)` once a block; a plugin's page calls `Lab.showSignals` with the levels it is sent. They are lamps,
not meters: they say that something is there, not how loud it is. `inline` puts the words beside them, for a full panel. `sketch/matrix-mixer.html` has
them on every box. A panel with several boxes has them from the start; one with a single effect has its Input and Output meters.

**Input.** `input_level` (-24 to 12 dB) and `input_mute`, through `Input.h` before anything else. Bypass
takes the sound as it came. The page has `Lab.input (c)` in its header.

**Time.** Whatever keeps time with the host does it through `Clock`, `Timeline` and `Phase`, never from the tempo itself. The capsule's
`setHostTime` gives `Clock::block` the host's time; each tick, `Clock::tick` gives the beat, `Timeline::note` writes it
down beside what is recorded, and `Phase::tick` says where the loop is. The rules:
- Beats are quarter notes. The grid's unit is the meter's lower number: eighths in 6/8 and 7/8.
- A loop is 1, 2, 4, 8, 16... bars (`Timeline::doubled`), from a bar line. Under three quarters of a bar, 1, 2, 4... units.
  So it fits any cycle that is too, and slices fall on the beat.
- The host starts: the bar it is in is the loop's bar 1. Then the loop goes where the song goes, cycles and jumps too.
- The tempo changes: the loop stretches. At the tempo it was recorded at, it isn't stretched at all.
- Speed or Rev changes: the loop carries on from where it is, and joins the song again on the next bar once back at 1.
- Restart waits for the next bar. The host stops: the loop plays on, free, from where it is.
- Anything that turns once every so many notes or bars (a sweep, an echo's time) takes its length and its place from
  `Division`, the clock's tap. On the page the lengths are `Lab.DIVISIONS`, in the same order.
- An effect must not stop when the song does: give its clock a tempo with `Clock::alone`. A loop doesn't.
- One clock for an instrument, and every part takes its time from it. A part has a `Division`, never a tempo of its own.
- In a DAW the clock is the DAW's. With no DAW, `OwnSong` stands in for it, or `LinkedSong` to be in time with other apps. No part
  knows the difference. Notes play while the song does (`now.following && ! now.own`); movement carries on when it stops.
- Place is where the loop should be. A player cuts to it only when `jumped`; otherwise it eases there.

**Instrument parts.** `Breath`, `Reed`, `Tube`, `Movement` and `Noise` make an instrument, and `tests/InstrumentParts.cpp` is
the example of putting them together. An instrument is a recipe: which parts, plus its own numbers (tuning, the balance of
its overtones, levels), and those stay in the capsule. Their sound was matured by ear at 128 samples a block of controls, so
run the controls that often, counted from the start.
- An exciter and a resonator meet `fastSteps` times a sample. The resonator says what is arriving, the exciter answers with
  what it adds, and the resonator puts that in. A bow or another tube uses the same three calls.
- Enhancing never changes what is already made: a new behaviour is a new setting whose starting value is exactly the old
  sound, and the take in the test holds it there.

**Random and noise.** Anything new that needs chance, noise or drift takes it from `Random.h`, and never writes its own.
- A plugin has one seed: `Random random { freshSeed() }`. A test gives a fixed one.
- Each part gets a stream by name: `random.stream ("hiss").stream ("left")`. It depends on the seed and the names alone, so
  adding a part or drawing more in one never changes another. Two with the same name are the same: give each its own.
- For noise, load a noise source. For slow movement that never repeats, `Wander`. For an event now and then, `Random::wait`.
- A new noise source meets `NoiseSource`, is about as loud across its settings (-22 LUFS), and sounds the same at 44.1, 48 and
  96 kHz. Crackle and sparse Velvet are the exception: there a click keeps its size, so fewer are quieter.
- `tests/NoiseSources.cpp` holds what each setting does, and fails a new file with one of the usual ways to make random numbers.
- The older effects keep their own random lines, and the instrument parts keep `Chance`: their sounds were settled with them.
- Eight of them roll the same in every copy until they are given a stream: `tape.start (random.stream ("tape"))`. Anything new
  does that. `TapeEcho`, `Crush`, `Flanger`, `Filter`, `DualFilter`, `Capacitors`, `SpectralFreeze`
  and `Reverb`, for its Spring.
- `sketch/noise-sources.html` is all of them to play, made by `sketch/build-noise.sh`.

**Resets.** Each section with knobs has a Reset and a Reset Mod (`params/Resets.h`, `Lab.resets`).

**Buffers.** A window into a buffer is a loop of exactly its length. Whatever plays it (grains, a
playhead, a head) never reads past the window's end: a read that reaches the end carries on from the
start, and the last 10 ms crossfade, equal power, into what leads into the start. So a loop cut on the
notes you selected is exactly those notes, and the join doesn't click wherever it falls, with no
zero-crossing snap. Grains overlap with a raised cosine, each placed where its waveform continues the
one before, so at Speed 1 and Pitch 0 they add up to the sound itself and away from it no note beats or
cancels. Pitched up, grains don't alias. A slice turned off is never heard, cut where it is in the sound.
`Window.h` does all of this: a new buffer player uses it, or does the same and has the same test
(`tests/Library.cpp`, "a window is a loop of exactly its length").

### The melody player

`Melody.h` goes between a `Clock` and anything with a pitch and an envelope:

```cpp
melody.prepare (random.stream ("melody"));
melody.set ({ .seed = 1234, .key = 9, .scale = 2, .busy = 0.5 });
melody.play (true);
melody.time (now);                                 // what Clock::tick (n) gave
for (const auto& e : melody.tick (n))              // e.at samples into these n
    e.isOn ? tone.strike (e.hz, e.force) : tone.release();
```

- One note at a time, and each is let go before the next. A drone needs its level opened by an envelope, or it only slides about.
- The settings are all a project has to save. Change isn't saved: it starts from the riff again.
- No setting strikes a note. A new one is heard from the next note that is due.
- A panel's Reset puts Change at 0 and Busy at 0.5, where they start. The rest stays.
- Bars and Rest let it come and go: 1 bar on and 7 off, say. `restsFor()` is how many bars until it is back: show it, or silence looks like a fault.
- `sketch/melody.html` is it to play, made by `sketch/build-melody.sh`. `tests/Melody.cpp` holds what each setting does.

### The resonator

```cpp
resonator.prepare (rate, random.stream ("resonator"));
resonator.set ({ .type = Resonator::Type::bars, .notes = 2, .fed = false });
resonator.move ({ .bend = semitones });            // movement, added to the settings
resonator.strike (hz, force);                      // from Melody, or keys
out = resonator.tick (in);
```

- `fed` is the cable in the module's In. Off, a strike plucks it. On, the sound sets it ringing and a strike only moves it to a note.
- `hearsStarts`, when fed: a sharp start in the sound goes on to the next note, so what was ringing rings on.
- There is no release: Damping says how long it rings. With 2 to 4 notes, each takes the next place and the oldest is let go.
- Notes struck together follow each other 10 ms apart, as a quick strum.
- Out comes a pair: with one note two halves of the sound, with more the notes in turn. For mono, add both and halve it.
- The type and the number of notes start it afresh, so they are not for modulation. The rest is.
- It is big (about 220 KB). Keep it as a member of the plugin.
- `sketch/resonator.html` is it to play, made by `sketch/build-resonator.sh`. `tests/Resonator.cpp` holds it to a take of the original.

### The synth voice

```cpp
voice.prepare (rate, random.stream ("voice"));
voice.set ({ .model = SynthVoice::Model::folder, .harmonics = 0.3 });
voice.move ({ .bend = semitones });                // movement, added to the settings
voice.strike (hz, force);                          // from Melody, or keys
voice.release();                                   // only the three FM banks hear it
out = voice.tick().left;                           // right is another side of the same sound, not the other half of a pair
```

- An instrument offers the models it wants: a switch with four, say, each a `Model`. They all load, about 220 KB in the plugin, and only the one chosen runs.
- `about[model]` is its name, what Harmonics, Timbre and Morph do in it, and what comes out on the right.
- `drones`: it plays without stopping and a strike only moves it to a note. Off, it is silent until struck.
- Decay and Colour are how a strike dies away. `timbreByStrike`, `pitchByStrike` and `morphByStrike` are how far it moves each on the way.
- Chip holds a struck note until the next unless `timbreByStrike` is off 0. A panel without that dial should set it.
- `picked()` is the FM preset (0 to 31) or the chord (0 to 10), to show. In those Harmonics goes in steps.
- Changing the model is a cut, as on the module. Turn it down first if it is sounding.
- Silent for half a second, it rests and takes next to nothing. Struck bars takes the most: about ten times Two waves.
- `sketch/voice.html` is it to play, with every model, made by `sketch/build-voice.sh`. `tests/SynthVoice.cpp` holds it to a take of the original.

## Panel (`page/`)

`lab.js` makes the controls, `lab.css` draws the rest, `parts/` has the rendered pictures.
Open `parts.html` in a browser to see every part working, on the sketches' walnut (`sketch/sketch.css`); its
script is the example to copy.

`Lab.withMods (list)` adds an attenuverter (`<id>_mod`) for every knob and fader in a control list, and
`Lab.knob` and `Lab.fader` then draw it beside the control, with its phase as the tag. `Lab.input (c)` is
the input strip. `Lab.resets` puts a section's Reset and Reset Mod buttons in its label.
`Lab.moved` and `Lab.movedFader` put an attenuverter beside a knob or fader, and a dot and line to
where modulation took it. `Lab.waveBox` draws a recorded buffer and its loop box on a canvas.

`deck.js` (load after `lab.js`) is the slice deck's page: `Lab.deck.controls()` its control list,
`Lab.deck.transport (c, el)` the transport keys with Tempo and SYNC, `Lab.deck.slices (c, el)` the whole Slices
section. See The slice deck below. In a plugin give both `{ sound: true }`: the capsule then does the transport and the
count keys, so a controller works them with the window closed, and the page shows them. Each slice's settings on the page
follow their hidden controls, so a saved project or the capsule moving them is shown, and the Slice knobs change nothing
until the window is cut.

`Lab.look ({ readable: "large", headers: "inline" })` is the look for a panel shown at about half its size: no
writing under 20.5 px, section titles on the line with their buttons. `Lab.check()` holds a panel to that: with
`?check` in the address it outlines in red any writing under 10 px on screen, cut off or touching other writing,
anything spilling out of its section and any control without a tooltip, and says "all good" when there is none.
`Lab.ccSwitch()` shows or hides every CC number; `Lab.presets` puts a row of set values under a knob.

A pedal's `ui/index.html` loads them as `../../../library/rumination-lab/page/...`, which works
opened from disk and in the plugin. The build embeds the library only for pages that load it.

A FINE button takes three things: a bool in `Parameters.h`, a `"reaction": "momentary"` toggle for it in
`midi-map.json`, and `static constexpr const params::BoolParameter* midiFine = &param::fine;` in the
`Capsule`, with its id in `notSaved`. `Lab.fineButton` is its button, and also listens for Shift.

## The slice deck

Hold Music's behaviour, kept here so the next instrument of its kind starts from it. The sound is `sound/Deck.h`
(`lab.deck()` in a sketch), the page `page/deck.js`; Hold Music's sketch is the example. What it does:

**Buffer and transport.** Always recording up to ten minutes. Rec, Play and Rev are one at a time, as on a tape
deck, and Stop is lit while none is. It opens recording. Rec pressed again stops recording and plays. Play goes
forwards from the window's start, Rev backwards from its end, each stopping recording first. Stopped, the window
fades out in 15 ms. RTZ sends it back to its start; Eject empties the buffer and records again.

**Time.** Free: Size in seconds, Speed smooth from -2 to 2. That is the start.

**SYNC** (`Deck::Settings::sync`, off at the start). Off: free, whatever the host does. On, by the rules in Time above:
- A window whose sound was recorded with the host playing is on its beats: its start steps in units, its length
  through 1, 2, 4, 8, 16... bars, or units under a bar. `Reading::beat` is true, and `beats` its length.
- A window mostly of sound from while the host wasn't playing has no beats. It stays free, and `beat` is false.
- Position never shortens the loop or takes it off its beats: it stops where the recorded beats do.
- Moving Position slides the window over the sound: what is playing goes on, each beat still on its own.
- Speed steps (x-2, -1, -0.5, -0.25, 0, 0.25, 0.5, 1, 2) while the host plays; it is smooth while it is stopped.
- The host stopped, Play starts from the loop's start. The host playing, Play joins the song.

The beats are written down beside the tape whether SYNC is on or off, so SYNC can be turned on after recording. On the
page it is the first transport key, left of Rec, and starts on (`{ sync: true }` in `deck.js`): lit in time, blinking while the host is stopped.

**The window.** Position (its start, oldest on the left: it slides the window, keeping its length up to the newest sound), Size (its length, a part of all that is recorded),
Speed (-2 to 2, apart from pitch), Pitch, Grain (10 to 500 ms; Tight 20, Normal 43, Smooth 150 under it), Pan
(equal power), FX Send, Gain (`Settings::boost`: it lifts a quiet take, untouched at 0 dB, saturating softly towards full level), then Level. Each has an attenuverter (MOD). Hold End (or Ctrl or Alt held): Position moves
the start and the end stays put. On its beats (`Settings::holdEnd`) the start moves so the loop is 1, 2, 4... whole bars, to that end.

**Slices.** Cut into 2, 4, 8 or 16 (the lit key again: none). Cutting starts every slice plain and unmuted, with
none selected; until cut, the slice controls are dimmed and the title says how to cut. A slice key selects that
slice; Shift, or another slice key held, adds or takes away, so the knobs set every slice chosen; All sets every
slice. Unselect (Esc) selects nothing, so the knobs change nothing; Invert (I) swaps the selection. Mute mutes or
unmutes the selection; held, slice keys pressed mute or unmute those. Reset puts the selection back to plain, Reset
All every slice. Each slice has, in the order the sound goes through them: Chance (rolled each time round), Pitch (on
the window's), Retrig (its start repeated 2, 3, 4 or 8 times), Nudge (up to half a slice early or late), Level, FX
Send (on top of the window's), and Rev. Each but Chance has a VAR: a random amount rolled each time round as the
playhead leaves the slice, leaning small; at 0 nothing moves. Keyboard: arrows pick slices, Shift or Alt with them
nudge, M mutes, 0 resets Nudge, Space plays or stops, R records.

**Sends and the Space.** The window's FX Send and each slice's on top go, after Level and Pan, into the Space (the
library Reverb, stereo in: Room to Space, Size, Decay, Tone, Return). It comes back with the window. At the start:
Hall, Size 1.15, Decay 1.60, Tone 50%, Return 100%, FX Sends 0%; free time; no slices.

**Mix.** Balance: both at full in the middle, down only the input, up only the window. Then a ceiling that leaves
anything under 0.9 alone and never reaches 1. With `Settings::inputUntilPlaying`, Balance turns the input down only while the window
plays: recording, or stopped, the input is heard in full, so it can start fully up (the loop alone) without silencing what is recorded.

**What works just now.** A control always shows whether it is working, waiting or doing nothing, and why. `Lab.working (c, { idle, waits,
notes, say })` does it for any page: it says why something changes nothing just now, in its tooltip and when it is moved; it blinks what
waits for the bar. `Reading::restarting` (RTZ), `joining` (Speed back at 1) and `stretching` (else Grain does nothing) are what the sound knows.
Every new control needs the question asked: when does moving this change nothing?
**Grey means it can't be used**, and nothing else: a slice's controls before there are any slices (`dim-key`). What can be set ready for later
stays bright, and says in words what it is waiting for. And whatever a grid can pick is never blocked while it is being patched, grey or not;
`?check` fails a panel where it is. A part can bring a check of its own: `Lab.check.also (fn)`.

**MIDI.** The fixed set (UC4 setup 15, the plugin's two groups) in panel order. First group: encoders 21 to 28 the
window (Position, Size, Speed, Pitch, Grain, Pan, FX Send, then Input), faders 51 to 57 Level, the Space's Size, Decay,
Tone and Return, Balance and Rate, green 81 to 88 Rec, Stop, Play, Rev, RTZ, Eject, Hold End and SYNC, pushes 111 to 118 the
window's Reset and Reset Mod, Tight, Normal, Smooth, Input Mute, Space Type and Mix Reset; 99 FINE. Second group:
encoders 41 to 46 the slices' Chance, Pitch, Retrig, Nudge, Level and FX Send, faders 71 to 76 their VARs in the same
order, green 101 to 107 Cut into 2, 4, 8, 16, Rev, Mute and All, pushes 91 to 97 Unselect, Invert, Reset, Reset All,
the Space's Reset and Reset Mod, and Mix Reset Mod. The deck's own are in `deck.js`; the rest are the plugin's.

**Rec marks the loop.** The buffer never stops recording; Rec only says where the loop is. Pressing Rec (or Eject)
marks its start: a hit up to 30 ms before the press, else the first hit after it (Onset.h), else the press. Letting
go of Rec freezes and plays, and marks its end: a hit up to 30 ms before, else that moment. Position and Size are set
to that stretch (`Reading::markedPosition`, `markedSize`, counted by `marked`; the deck plays it at once), and can be
moved after. `Settings::marks` turns it off. With SYNC and the host playing, the loop is 1, 2, 4, 8, 16... bars from a
bar line (or units when it is short), whichever is nearest: let go of early, it records on to the last bar line, and only then freezes and plays
(`Reading::waitingForBar`); late, it ends on the bar just passed.

**Saved with the project.** Every control, each slice's own settings (hidden controls `lock_<k>_<what>`), and, frozen,
the buffer itself with its beats (`Deck::saved()` and `restore()`), so it reopens frozen, playing and in time.

**Next, not built:** a Grid for the beat (1/16 to 4
bars, Size in steps of it, the count kept in steps); per-slice Pan; a slice playing another slice's sound (Source);
Length; Conditions.

## The patchable grid

Sine of Our Times' modulation, kept here so any instrument can have it: a modular patch for movement, with no sound going
through it. Use it when an instrument has several things that move by themselves and patching
them is part of playing it, with a small knob beside every dial as well (below). A plain effect keeps the standard modulation (`Modulation.h`).

| File | What it does |
|---|---|
| `sound/PatchGrid.h` | Works out where every target is. The instrument gives it a `Signal` for each source and a `Travel` for each target |
| `params/PatchButtons.h` (in `source/`) | Reads its controls in the capsule, and does Reset, Example and a column's next source with the window closed |
| `vintage/patch-grid.js`, `patch-grid.css` | The panel: `Vintage.patchGrid.controls (spec)` its controls, `Vintage.patchGrid (c, el, spec)` the grid and its patching |

The rules, all from Gareth playing it:
- A name says section, then control. Sources and targets are picked the same way: press the name, then click the thing.
- Every knob starts at 0, and Example holds a pattern to start from. A column shouldn't start on a source that needs an input.
- The same source in two or more columns gives each its own phase of it, spread evenly from 0 degrees. Give a chaos's two sides by `planeOf`
  (`Modulation.h`): the Lorenz's own x and y go nearly together, so columns at 90 degrees would too.
- Coupling is how much of it is at work. At 0 nothing moves. It can be moved by the grid, but never up from 0.
- Each source has an amount, -1 to 1, and an offset (`Signal::amount`, `offset`): turn it down, upside down, or move its whole swing.
  They belong to the source, on its own pane, so the grid stays one knob to a crossing.
- A control shows movement only while something moves it: a send or a small knob is turned up into it. `moved (null)` says nothing does, and every mark
  then draws nothing; a number is where it has been moved to. `?check` turns every one, moved and not, and looks. Each source has its own display on the screen.
- A column whose source has nothing coming in says so.

A pushed target stops at the end of its `Travel`; it doesn't turn back, as the standard modulation does.

Sine of Our Times still has its own copy, from before this one.

## The small knobs

Moving a dial with no column or row used up, from Times of Our Sines. The standard for any panel with more than one mover.
`sketch/matrix-mixer.html` has one on all 27 of its dials, and on all 16 of its grid's knobs.

| File | What it does |
|---|---|
| `sound/PatchGrid.h` | `Settings::direct`, one to a target: how far, -1 to 1, and which source. `MatrixMixer.h` has it too. `Settings::sendDirect` is the same for each of the grid's own knobs. At 0 the sound is exactly what it was |
| `vintage/small-knobs.js`, `small-knobs.css` | `Vintage.smallKnobs.controls (spec)` its controls, `<id>_amt` and `<id>_by`; `Vintage.smallKnobs (c, spec)` the small knobs and the Outs that are pressed |

The rules, from Gareth playing it:
- Press an Out, then turn. The Out is the lamp in the box's name (`Lab.signals`) and its word, so it takes no room. Press it again, or Escape, to stop.
- Every mover has a colour of its own, worn by its Out and by the ring of every small knob it moves, which glows as it moves. The colours are
  `Vintage.smallKnobs.colours`. None is near green, amber or orange.
- While an Out is pressed, green is where it goes, through the grid as well, and amber is where it could.
- Turned to the middle, it lets go of its mover. Turned right through the middle in one go, it keeps it.
- Turned with no Out pressed, it goes back and says to press one.
- A click on one that is set shows what moves it and where else that goes. With another Out pressed, turning gives it to that one.
- A dial that can't be moved just now (a rate that is in time) shows a dotted ring and says why (`held`).
- Its lit ring stays clear of the dial's own. `beside` puts it there, and gives the room it takes.
- The grid's Reset lets go of all of them (`also`). In a plugin, give the capsule's Reset the same list.
- **On a grid's own knobs too** (Gareth, 31 Dec 2026, from Rack: "feels perfect"): one mover opens and closes several sends, with no column used up. They
  sit in the corner between four knobs, and the knob's ring shows where its send is now. One on a knob whose job changes, sound to movement or back, lets go.
  `Vintage.patchGrid.sends`, `grid.joins` and `small.onGrid` do the panel's side, `Patch::amounts` and `movedBy` (`params/PatchButtons.h`) the capsule's.
- **An LFO that is played goes to 100 Hz, or 1/128 in time** (Gareth, 31 Dec 2026): `lengths: Lab.LFO_LENGTHS`, and its `Travel` up to 100. A sweep, such as
  a chorus's, stays at 1/16. A send that a small knob moves is smoothed over 2 ms, not 10, or a fast LFO would be lost in it.
- With Coupling, they go as far as it is set. A mover can move another: each is moved by where the others were a moment before, and all stop at -1 and 1.

## The matrix mixer

The patchable grid with sound able to go through it as well: `sound/MatrixMixer.h`, with the grid's own panel and buttons.
`sketch/matrix-mixer.html` is it to play, and `sketch/matrix-mixer.h` the example of using it. What a knob does follows from
what its column and row are patched to:

| Column | Row | The knob is |
|---|---|---|
| A sound | A sound's way in, or the output | How much of it goes in |
| A sound | Any other control | How far it moves it, by how loud it is |
| A movement | A sound's way in | How far it moves that way in's level |
| A movement | Any other control | How far it moves it |

The rules, from Gareth playing it:
- 4 x 4, and no bigger. More is too much to follow, and too much for a controller: 16 knobs are the UC4's two banks of eight.
- It loads with the input into the output at 50% and every other knob at 0 (`starts`). You build the rest.
- A column is patched by pressing its name, then anywhere on the source's own pane, which lights.
- A knob that changes from sound to movement, or back, goes to 0.
- Orange lines carry sound, blue ones movement.
- Paths that meet are kept in step: give the mixer how late each effect is, or a late one mixed with the dry sound hollows it out.
  A plugin reports the mixer's `latencySamples()`.
- Anything can be patched at any time, so nothing is greyed out. A control that does nothing for want of a patch says what to turn up.

A sound can't yet move a control at audio speed.

## Trying an idea (`sketch/`)

`sketch.html` is one small file to copy and change, by hand or with an AI: a panel, a list of
controls and the sound, in a browser. It loads the parts and the real sound blocks from this repo
on GitHub (the commits in its links), so it works from anywhere that is online. The comment at its
top is the guide. After changing `sound/`, run `sketch/build.sh` so the browser gets the same, and
`sketch/publish.sh` so sketches load it: the site that serves them takes nothing from a repo over 50 MB, so
what they need is on two small branches, `sketch-parts` and `sketch-vintage`.

The effects from Noise Engine each have a page to hear them against the original: `heat-and-fold.html`,
`tape-echo-and-crush.html`, `filter-and-dual-filter.html`, `isolator-compressor-limiter.html` and `chorus-and-flanger.html`.

`spectral.html` is the same for a spectral pedal: Spectral Five, with drive, tilt, bin gate, freeze and two
empty slots for your own. `N` in its sound is the FFT size. Its sound is written out in the page, and the
C++ for it is `Drive.h`, `Spectrum.h` and `SpectralNodes.h`.

## Pictures (`blender/`)

`library.html` shows every picture there is, with the name a page asks for it by.
`sketch.html` loads both sets, and its guide says how to use each part.

`theme.json` has the colours and `parts.json` the shared parts. A pedal only renders its own
panel, from the boxes in its `panel.json`. `build_library.py` says how at the top. Its `--wood` renders the
board, cheeks, well and corner screws that sketches are drawn on, from the faceplates' own walnut.

`nameplate.py` burns a pedal's name into a wooden plaque, with its look in `nameplate.json`. The page
has `<div class="nameplate picture"><img src="./assets/nameplate.png" alt="Canon"></div>`, and
`--page` renders the picture from the name in its `alt`. A sketch needs no render:
`<div class="nameplate">Canon</div>` writes the name on the bare plaque.

`vintage.py` renders a second set, apart from the shared parts: burgundy Bakelite, tarnished brass and chipped
enamel, after 1950s tape recorders, and a chrome slide switch. Its parts and colours are in `vintage.json`, its pictures in
`vintage/`, and `vintage/gallery.html` shows them working. `vintage/panes.html` is
the example to copy: one panel with a surface for each job, from `vintage.css` and `vintage.js`,
and `vintage/controls.html` has every knob, the toggle switch and the send matrix. `Vintage.meter` is a needle on a
scale from - to +, for how far modulation is pushing something, and `Vintage.neon` is
a neon bar tube that shows the level of a source. `Vintage.eye` is a green
magic eye that closes as a level rises. `Vintage.pins` is a send matrix set with coloured pins.
`Vintage.valve` is a clear valve whose heater warms.

In a plugin, load `vintage/vintage.css`, `strips.js` and `vintage.js` as the shared parts are loaded
(`../../../library/rumination-lab/vintage/...`), and name the pictures the page uses in a
`<!-- pictures: ... -->` line (`source/ui/PageFiles.cmake`): all of them together are over 60 MB.

## A new pedal

Start from its sketch: the control list and the panel carry over, and its new sound code is ported.

1. `source/capsules/<name>/`: `Parameters.h`, `midi-map.json` and `Capsule.h`, which includes the
   sound blocks it wants and says how they are joined. Every section with knobs has a Reset, and one
   with attenuverters a Reset Mod: `params/Resets.h` in the capsule, `Lab.resets` on the page.
2. `panel.json`, then render it.
3. `ui/index.html`: place the parts over the boxes, and `plugin.link(id, state, el)` each one.
   Then render its nameplate.
4. Its name, codes and `CAPSULE_DIR` at the top of `CMakeLists.txt`.
