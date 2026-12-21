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
| `Reverb.h` | Time Looper's Dattorro plate and its seven types (`../timelooper/`), at any sample rate |
| `Drive.h` | Level into a soft ceiling, 4 times oversampled; untouched at 0 dB |
| `Echo.h` | Stereo delay: ping-pong, tone, flutter, hold, tape-like time changes |
| `Slip.h` | Pitch shifter with a harmony voice, forwards and backwards |
| `Looper.h` | Record, overdub and four playback heads with position, size, pitch, level and pan |
| `Lorenz.h` | Four slow chaotic modulation sources |
| `Spectrum.h` | Sound to frequency bins and back (an FFT), any size: the base for a spectral pedal |
| `SpectralNodes.h` | What to do to the bins: tilt, gate and freeze, each on its own |
| `Capacitors.h` | Charge up as heads go round, then burst: fold, ring, throw the head and kick the Lorenz |
| `Freeze.h` | Always recording the last few seconds, mono or stereo; frozen, loops a part with Position, Size and Pitch. Moves slide and never bend the pitch. `prepare (rate, seconds, channels)` |
| `Sloths.h` | Three slow chaotic double scrolls, each seen from three sides, seeded so two copies differ |
| `Breakup.h` | A PT2399 pushed too far: clean up to 1200 ms of delay, then a 1-bit coder whose clock falls away |
| `Glide.h` | Shared small things: `Glide`, `turnBack` (modulation past an end turns back), `glideOver`, `isSane`, `tickSamples` |

### Modulating many controls

From Sloth No More. Work controls and modulation out every `tickSamples` (32), counted from the start, so the host's
buffer size doesn't change the sound. Each modulated control has an attenuverter, -1 to 1, beside it. Give each kind
of control (times, levels, places) all the sources in a different order and from a different side (x, y or z), so no
two controls of a kind move together. Add the movement to the setting and `turnBack` at the ends, so a control set at
its end still moves. On the page, `Lab.moved` and `Lab.movedFader` show where it went.

### A spectral pedal

One `Spectrum`, and the nodes you want in the function it calls with the bins:

```cpp
static constexpr int size = 512, latencySamples = size;   // the host is told, and bypass is as late

const auto wet = spectrum.tick (in, [&] (Bins left, Bins right) {
    tilt.apply (left, right);
    gate.apply (left, right);
    // your own: change left[k] and right[k]
    freeze.apply (left, right);
});
```

Mix the wet with a dry signal from an `engine::DryDelay` (`../../engine/DryDelay.h` from a capsule)
prepared with the same size. Bigger sizes tell
low and close notes apart; smaller ones are quicker and keep hits sharp (512 is 11 ms at 48 kHz, 2048 is
43). Anything that distorts goes before the `Spectrum`, where it can add harmonics: `Drive.h` does
that. Add its `latencySamples` to the `Spectrum`'s, for the host and for the dry signal.

## Panel (`page/`)

`lab.js` makes the controls, `lab.css` draws the rest, `parts/` has the rendered pictures.
Open `parts.html` in a browser to see every part working; its script is the example to copy.

`Lab.resets` puts a section's Reset and Reset Mod buttons in its label.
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
panel, from the boxes in its `panel.json`. `build_library.py` says how at the top.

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
