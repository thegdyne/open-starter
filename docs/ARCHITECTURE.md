# How it works

What the code does today, briefly. Agent-maintained: update it on the same branch when the
code it describes changes. Behaviour the plugin must have is in [SPEC.md](SPEC.md); each
parameter's range and default is in [CONTROLS.md](CONTROLS.md) (generated).

## Framework and capsule

`source/capsules/<name>/` holds everything specific to one plugin, in files with the same names
in every capsule, all in namespace `capsule`: its parameter lists (`Parameters.h`), its DSP
(`Capsule.h`: a `Capsule` class with `read`, `prepare` and `process`), its default MIDI map
(`midi-map.json`), its page or its controls, with its images and fonts (`ui/`), and its own tests (`tests/`). Everything else
in `source/` is the framework. `CAPSULE_DIR` in CMakeLists.txt picks the capsule: it is on the
include path, so the framework includes `<Capsule.h>` and `<Parameters.h>` by name, and CMake
builds only that capsule's sources, `ui/` folder, map and tests. There is one capsule, `example`.

## Signal path

Stereo out; the input is mono or stereo. In `PluginProcessor::processBlock`:

1. MIDI CCs are applied to parameters (`receiveMidi`, see SPEC.md "MIDI control").
2. A mono input is copied to the right channel.
3. The capsule's `process`, in place. The example capsule applies Output Gain
   (`OutputGain.h` in the capsule): -60 to 0 dB, ramped over 20 ms to each new value, linear in
   amplitude. At its default (0 dB) the plugin passes audio through unchanged.

No latency, unless the capsule has `latencySamples`: the host is told it, and bypass is as late, so
switching it doesn't jump (`engine/DryDelay.h`, which a capsule can use for its own dry signal too). The tail is none unless the capsule has `tailSeconds`. Bypassed (`processBlockBypassed`), MIDI is still applied and a mono input
is still copied to both sides; the capsule's `process` is not called. (The example's gain, on
re-enable, ramps from the last gain it rendered.)

## Parameters

`params/Params.h` has the parameter types; the capsule declares every host parameter in three
lists (floats, stepped, bools), in host order. The processor builds its parameter layout, its
state validation and the values it hands the capsule's `read` from those lists, and
`params/MidiMap.h` checks them against the capsule's `midi-map.json` at compile time. A capsule can have up to
512 parameters (`MidiLearn::maxControls`); `"cc": null` in the map means no default CC.

`params/Resets.h` is the standard Reset buttons: each puts a list of knobs back to their defaults, or
sends attenuverters to 0. The capsule keeps a `params::Resets`, feeds it the buttons once a block and
passes its moves out through `takeMoves`; `params::withResets` adds the buttons to `notSaved`. The page's
`Lab.resets` does the same on a click.

`params/PatchButtons.h` does the same for the patchable modulation grid (`source/library/rumination-lab/sound/PatchGrid.h`):
its Reset, its Example, and stepping a column to its next source. The example capsule doesn't use it.
The small knobs beside the dials (`PatchGrid.h`'s `Settings::direct`, `vintage/small-knobs.js`) are plain parameters, `<id>_amt` and `<id>_by`.
The page's Reset lets go of them; `PatchButtons.h` doesn't know of them yet, so a plugin that has them needs them in its Reset too.

Modulation and the input stage are library blocks (`source/library/rumination-lab/sound/Modulation.h`,
`Input.h`): a capsule uses them in `process` and sends their readings to its page through `live`.

## Optional extras

A capsule can have more than `read`, `prepare` and `process`; the list is in a comment in
`PluginProcessor.cpp` ("What a capsule may have"). Leaving one out costs nothing. One with
`setTempo` is given the host's tempo before each `process`, when the host has one. One with
`setHostTime` is given all the host says about time (`engine/HostTime.h`: playing, tempo, place, bar, meter,
cycle), each part only if the host gave it; the library's `Clock.h` takes it from there. One with
`takeMoves` is asked after each `process` which parameters it wants set, and the plugin sets them
as it does for a CC. One with `saveData` and `loadData` keeps data of its own with the project
(see State).

One with `sendMidi` plays MIDI: after each `process` it calls `out (sample, bytes, how many)` for each message, in order.
SysEx goes the same way, the whole message from `f0` to `f7`, any length. What came in is then not passed on, and a bypassed
plugin sends nothing. It also needs `NEEDS_MIDI_OUTPUT TRUE` in `CMakeLists.txt`; without it the build stops and says so.
`noteIn` and `sysexIn` are given notes (with their channel, if it takes three numbers) and whole SysEx messages that come in, before each `process`. All of it is in
`engine/MidiPorts.h`. As a CLAP the plugin hands its events to the host itself, since the CLAP wrapper drops SysEx; VST3 and
AU go through JUCE. Whether a host passes SysEx on to a device is up to the host.

## State

`getStateInformation` saves the parameter tree (root tag `PluginState`, `schemaVersion` 1)
plus the learned MIDI mappings. `setStateInformation` rejects the whole state, keeping the
current values, if the tag or schema version differs, a parameter appears twice, or a value
is not a finite number in range. Unknown parameter ids are dropped. Controls in the capsule's
optional `notSaved` list (a record button, triggers) are neither saved nor loaded.

A capsule with `saveData` and `loadData` keeps data of its own with the project (Hold Music's
frozen audio): `engine/StateData.h` puts it after the parameters' XML, as the tag `RLDT`, its size
and the data compressed. `loadData` gets it back, or nothing if the state has none, with
processing suspended. A build without it reads the XML as before and ignores what follows.

## MIDI

`engine/MidiLearn.h` holds the default map (from the JSON, via the generated
`MidiMapData.inc`) and the learned mappings, published to the audio thread as one bit mask of
controls per channel and CC. `PluginProcessor` owns it, calls `handle` for each CC on the
audio thread, and `takeLearned` on a 10 ms message-thread timer.

A capsule whose page shows one control for several parameters lists them in `midiShared`, with the
stepped parameter that picks between them in `midiSelector`: a CC for any of them then moves the
one that is picked. While a capsule's `midiFine` parameter (a bool) is on, CCs move knobs finely
(`MidiLearn::turn`): 12 times finer, or finer still where the capsule's `midiFineBy (id)` says (Hold Music: Position
and Size a fixed time a step, however long the recording).

## UI

`PluginEditor` is a `WebBrowserComponent` serving pages from binary data. The build embeds every
file in the capsule's `ui/` folder with its path (`source/ui/PageFiles.cmake`), and
`source/PageFiles.h` finds them by address. A capsule's page comes in one of two forms:

| `ui/` holds | The page is |
|---|---|
| `index.html` | That file, whole: any HTML, any number of controls. Nothing of the framework's is on it |
| `capsule.js`, no `index.html` | The framework's (`source/ui/index.html`), where `app.js` calls `capsule.js` to build the controls |

Either way, `ui/images/dial.png` is at `./images/dial.png` on the page and fonts work the same.
The framework's own files are always at `./plugin/` (so `ui/plugin/` is not allowed); without an
`index.html` they are at `./` too, after the capsule's.

### A page of its own

The page loads `<script type="module" src="./plugin/plugin.js"></script>` in its `<head>` (the
configure stops if it doesn't). From `DOMContentLoaded` on it has `window.plugin`:

- `plugin.link(id, control, element)` keeps a control and parameter `id` at the same value.
  `control` is any object with `getNormalisedValue()`, `setNormalisedValue(0..1)` and
  `valueChangedEvent.addListener(fn)`; `element` is what to right-click for MIDI learn (it
  needs a CSS position, for the badge).
- `plugin.tag(id, element)` changes which parameter an element stands for.
- `plugin.text(id)` gives the plugin's readout and its reading of typed text.
- Text marked `data-value`, inside its control's `data-param` element or naming a parameter itself
  (`data-value="mix"`), takes a typed value: double-click it (`typing.js`).
- `plugin.parameters` (every id) and `plugin.productName`.

The rules are in `page-link.js`: the plugin's value wins when the window opens, a change on
either side goes to the other without echoing, and changes made while the mouse button is down
are one gesture. Opened in a browser as a mock-up, the same file finds no `plugin.js` and
`window.plugin` is undefined, so it runs alone. `plugin.js` also sets up MIDI learn (with its
styles, `midi.css`) and the frame handshake. The page scales itself to the window.

### Shared libraries

Files that several capsules' pages use go in `source/library/<name>/page/`. A capsule's
`index.html` loads them as `../../../library/<name>/page/<file>`, which works opened from disk and
in the plugin. The build finds those names in `index.html` and embeds the `page/` folder of each
library it names, and no others; one with no files stops the build. Only `index.html` is searched,
so a library that a script or style sheet loads has to be named there too.

A page that loads anything from a library's `vintage/` folder gets that too, at `library/<name>/vintage/`. The rendered
pictures are large, so a page can name the ones it uses, and only those are embedded:
`<!-- pictures: knob_small vintage_dial vintage_screw -->`. Without that line, all of them are.

### Every page

Each float parameter gets a `WebSliderRelay` (the framework's page gives it a rotary knob, `rotary.js`);
each bool parameter gets a `WebToggleButtonRelay` (the framework's page draws none). Parameter values
reach the page through `WebParameterSync`, at most once a frame per control, and the next
frame waits for the page's `pluginFrameHandled`. MIDI learn is native functions (`midiLearn`,
`midiCancelLearn`, `midiForget`, `midiForgetAll`, `midiState`) called from `midi.js`. The
framework's page is drawn at the capsule's size (`capsule::editorWidth` and `editorHeight` in `Capsule.h`; 360 x 280
for the example), the window opens at that size, and it scales and resizes at that aspect ratio.

### Live values

A capsule can show more than its controls (meters, a waveform, playheads) by having
`live (out)` in its `Capsule`: it calls `out (name, span of floats)` for each list, on the
message thread, reading atomics its `process` writes. `WebParameterSync` asks for them with
each frame (30 a second), and `PluginEditor::sendLive` sends the lists that changed, rounded to
4 decimals. The page gets them with `plugin.onLive((values, changed) => ...)`. Nothing is sent
until the page asks, and everything is sent again after a frame the page never answered.

A capsule that makes pictures in `process` (a waveform, bars) should make them only while someone can see them. With
`pageOpen (bool)` it is told, on the message thread, when its page starts taking `live` and when the window closes: keep
that in an atomic, false to begin with, and leave the pictures out while it is false. Hold Music drew its waveform on the
sound thread with the window shut, and its slowest blocks took 16% of their time instead of 2%. A debug build always says open.

## Debug sessions

A play test, recorded: `scripts/build-local.sh --debug` builds and installs the plugin with a log in it, and
`scripts/debug-session.sh` records while it is played, then puts a zip of logs and pictures on the Desktop. It is the
build option `PLUGIN_DEBUG_LOG`, off by default. Off, `engine/DebugLog.h` and everything that calls it compile to
nothing. CMake refuses it where `CI` is set, `scripts/release.sh` refuses it, and `build-deb.sh` stops if a build has it.
A debug build says so in the nameplate's hover text and is built in `Builds/local-debug`.

`DebugLog` belongs to the processor, so it goes on with the window closed. It writes only while
`~/Desktop/plugin-debug` exists, which the script makes and takes away, one file for each copy of the plugin. The
message thread writes it, 30 times a second. The audio thread puts events in a queue (`engine/DebugEvents.h`) and sets
atomics: no locks, no allocation, no files.

Lines starting with `#` give the plugin, version, build, host, sample rate and block size. A line starting with `line,`
names the columns, and comes again if there are more of them later. In the rest, `line` is the line's number in the file
and `row` is one of:

| `row` | A line for |
|---|---|
| `event` | Something that happened, when it happened: a switch or stepped knob, `host start`, `host stop`, `host jump`, `host cycle`, `project loaded`, `sample rate`, a capsule's state, or `window` (the screen it is on, `x y width height`, or `closed`). `was` and `now` are the values before and after; for the host, the beat the song should have been at and the beat it was at |
| `knob` | A move of a smooth knob, as `event` |
| `state` | How everything stood: the host's time, `in_peak` and `out_peak`, every parameter (`param.<id>`, its own units), the capsule's `live` lists (`live.<name>.<n>`; one of over 16 values has only its loudest, `.peak`) and its own columns (`own.<name>`) |

`by` says who changed a parameter: `panel`, `midi`, `host` (automation), `plugin` (`takeMoves`) or `project`.
`song_beat` is the host's place at its last block. Host events are what the host said, before `Clock.h` makes sense of it.

A capsule adds columns with `debug (out)`, called on the message thread like `live`: `out ("window_s", 1.5)` is a
column, and a bool or whole number (`out ("armed", true)`) is also a state, whose changes are events. Reading `live` empties a
capsule's peaks, so while the page is taking them the log uses the page's copy.

## Typed values

Every knob (float or stepped parameter) has a readout, and a value can be typed into it in
the readout's own terms. `params/TypedValue.h` gives each parameter a default readout from
its table entry (`readout`: "340 ms", "1.20 s", "12.0 kHz", "+6.0 dB", a step's name;
decimal places follow the range), and reads typed text back (`typed::positionFor`: sweeps
the control end to end, describes each position, narrows in round the nearest match and
puts the control in the middle of that readout's span, so units convert, a step's name
selects it, and every readout types back to itself). A capsule may describe controls itself with
`static std::string describe (std::string_view id, const Settings&)` in its `Capsule`,
returning "" for the default; the example doesn't. `PluginProcessor::describeParameter`
and `positionForText` do this on the message thread, and the editor exposes them to the page
as native functions `describeParameters` and `positionForText`. On the page,
`plugin-text.js` (`pluginText(id)`) wraps the two calls, and `value-entry.js`
(`createValueEntry`) is the typing box for any readout: double-click, Enter, Escape, invalid
text marked. `rotary.js` uses it, and the example capsule hands its knobs `pluginText`.

JUCE's slider and toggle states call their listeners only for values the plugin sends, and
`WebParameterSync` doesn't send back a change the page made. `rotary.js` redraws itself
after its own changes; a capsule's own controls wrap their states with `announceLocal`
(`local-state.js`) so they can redraw from listeners alone. `value-entry.js`'s default setter
calls the listeners itself.
