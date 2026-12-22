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

## Sound (`sound/`)

Header-only C++, namespace `rumination`. Each has `prepare (sampleRate)` and can be used alone.

| File | What it is |
|---|---|
| `Reverb.h` | The reverb: Pedal (Time Looper's plate as it was) and Rumination Lab's six spaces |
| `Spaces.h` | Room, Chamber, Hall, Plate, Spring, Shimmer and Space, each voiced to measure like its space: Dattorro's tank with a decay set per band, the walls' early reflections, a dispersive two-spring tank (Välimäki, Parker and Abel), a dispersing steel sheet for the plate, a blooming cloud and an octave shimmer. Its targets are in the file; `tests/Library.cpp` measures them |
| `Drive.h` | Level into a soft ceiling, 4 times oversampled; untouched at 0 dB |
| `Echo.h` | Stereo delay: ping-pong, tone, flutter, hold, tape-like time changes |
| `Slip.h` | Pitch shifter with a harmony voice, forwards and backwards |
| `Looper.h` | Record, overdub and four playback heads with position, size, pitch, level and pan |
| `Lorenz.h` | Four slow chaotic modulation sources |
| `Spectrum.h` | Sound to frequency bins and back (an FFT), any size: the base for a spectral pedal |
| `SpectralNodes.h` | What to do to the bins: tilt, gate and freeze, each on its own |
| `Capacitors.h` | Charge up as heads go round, then burst: fold, ring, throw the head and kick the Lorenz |
| `Freeze.h` | Always recording the last few seconds, mono or stereo; frozen, loops a part with Position, Size and Pitch. Moves slide and never bend the pitch. `prepare (rate, seconds, channels)`. Position from the oldest or the newest (`fromNewest`), a close-up around the loop (`zoom`), hits (`snap`, `takeHit`) and `restart` |
| `Buffer.h` | Always recording up to 10 minutes, mono or stereo (16-bit); frozen, holds what it had and carries on recording. `clear()`, `peaks()` for a close-up drawn from the sound itself, and `saved()` / `restore()` so a frozen buffer comes back with its project |
| `Window.h` | A window into a frozen `Buffer`, played in grains: Position, Size (of what lies from Position to the newest sound), Pitch, Speed (-2 to 2, backwards below 0, gliding) apart from Pitch, and a transport. Every grain is lined up on the waveform (WSOLA), so a held chord stays pure at any speed and grain size, and each hit plays once, on time and sharp. Pitched up, grains are read through a filter so they don't alias. Grains on: Grain's length, Cloud, Shimmer and Width, all clean at 0. Slices: up to 32 equal parts, each one on or off. A loop of exactly its length |
| `Sloths.h` | Three slow chaotic double scrolls, each seen from three sides, seeded so two copies differ |
| `Breakup.h` | A PT2399 pushed too far: clean up to 1200 ms of delay, then a 1-bit coder whose clock falls away |
| `Onset.h` | Hears hits (a drum, a plucked note, a syllable): a fast envelope jumping clear above a slow one |
| `Rossler.h` | A smooth chaotic modulation source: one loop, no jumps between wings |
| `Modulation.h` | The standard modulation: one source (Lorenz by default) as a plane, each modulated control at its own phase of it, through its attenuverter, in its own travel. `Targets<N>` does a capsule's list |
| `Input.h` | The standard input stage: level in dB and Mute, smoothed, bad samples cleaned out, peaks for the meter |
| `Glide.h` | Shared small things: `Glide`, `turnBack` (modulation past an end turns back), `glideOver`, `isSane`, `tickSamples` |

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

**Input.** `input_level` (-24 to 12 dB) and `input_mute`, through `Input.h` before anything else. Bypass
takes the sound as it came. The page has `Lab.input (c)` in its header.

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

## Panel (`page/`)

`lab.js` makes the controls, `lab.css` draws the rest, `parts/` has the rendered pictures.
Open `parts.html` in a browser to see every part working, on the sketches' walnut (`sketch/sketch.css`); its
script is the example to copy.

`Lab.withMods (list)` adds an attenuverter (`<id>_mod`) for every knob and fader in a control list, and
`Lab.knob` and `Lab.fader` then draw it beside the control, with its phase as the tag. `Lab.input (c)` is
the input strip. `Lab.resets` puts a section's Reset and Reset Mod buttons in its label.
`Lab.moved` and `Lab.movedFader` put an attenuverter beside a knob or fader, and a dot and line to
where modulation took it. `Lab.waveBox` draws a recorded buffer and its loop box on a canvas.

A pedal's `ui/index.html` loads them as `../../../library/rumination-lab/page/...`, which works
opened from disk and in the plugin. The build embeds the library only for pages that load it.

A FINE button takes three things: a bool in `Parameters.h`, a `"reaction": "momentary"` toggle for it in
`midi-map.json`, and `static constexpr const params::BoolParameter* midiFine = &param::fine;` in the
`Capsule`, with its id in `notSaved`. `Lab.fineButton` is its button, and also listens for Shift.

## Trying an idea (`sketch/`)

`sketch.html` is one small file to copy and change, by hand or with an AI: a panel, a list of
controls and the sound, in a browser. It loads the parts and the real sound blocks from this repo
on GitHub (the commit in its links), so it works from anywhere that is online. The comment at its
top is the guide. After changing `sound/`, run `sketch/build.sh` so the browser gets the same.

`spectral.html` is the same for a spectral pedal: Spectral Five, with drive, tilt, bin gate, freeze and two
empty slots for your own. `N` in its sound is the FFT size. Its sound is written out in the page, and the
C++ for it is `Drive.h`, `Spectrum.h` and `SpectralNodes.h`.

## Pictures (`blender/`)

`theme.json` has the colours and `parts.json` the shared parts. A pedal only renders its own
panel, from the boxes in its `panel.json`. `build_library.py` says how at the top. Its `--wood` renders the
board, cheeks, well and corner screws that sketches are drawn on, from the faceplates' own walnut.

`nameplate.py` burns a pedal's name into a wooden plaque, with its look in `nameplate.json`. The page
has `<div class="nameplate picture"><img src="./assets/nameplate.png" alt="Canon"></div>`, and
`--page` renders the picture from the name in its `alt`. A sketch needs no render:
`<div class="nameplate">Canon</div>` writes the name on the bare plaque.

## A new pedal

Start from its sketch: the control list and the panel carry over, and its new sound code is ported.

1. `source/capsules/<name>/`: `Parameters.h`, `midi-map.json` and `Capsule.h`, which includes the
   sound blocks it wants and says how they are joined. Every section with knobs has a Reset, and one
   with attenuverters a Reset Mod: `params/Resets.h` in the capsule, `Lab.resets` on the page.
2. `panel.json`, then render it.
3. `ui/index.html`: place the parts over the boxes, and `plugin.link(id, state, el)` each one.
   Then render its nameplate.
4. Its name, codes and `CAPSULE_DIR` at the top of `CMakeLists.txt`.
