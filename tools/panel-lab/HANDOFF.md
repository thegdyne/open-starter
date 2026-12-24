# Smooth panels on Linux

For Claude Code on Gareth's workstation (Fedora, GNOME on Wayland, WebKitGTK 2.54.3). Written 24 Dec 2026. Delete this file when it is done.

## Goal
Meters, needles, dials' lights and waveforms at 60 redraws a second, the panel under 60% of a core (`scripts/weight.sh`), the same look.

A light pass: the few big causes only, one at a time, measured before and after. No reworking whole panels. Three jobs, in order. Stop when the goal is met.

## Where it stands
JUCE turns graphics card drawing off in the Linux web view, so the processor draws every panel. The first fix ("Light on Linux" and the commits after it) cut how often things redraw, which got the load down but looks jerky. Twice the rate with today's code, in 2.54.3 with no graphics card:

| | Screen at about 15 a second | Twice that |
|---|---|---|
| Sine of Our Times | 30% | 53% |
| ForeHead Looper, waveform moving | 48% | 86% |

On this workstation: Sine of Our Times 20%, Hold Music 15%, Bad Channel 90%. The rest: `~/Desktop/linux-results.txt`.

## Job 1: the graphics card
`JUCE/modules/juce_gui_extra/native/juce_WebBrowserComponent_linux.cpp` sets the hardware acceleration policy to 2, never. `scripts/container/cmake-build.sh` already edits that file for a build and puts it back. Have it read an environment variable while the plugin runs, off by default (0 on demand, 1 always, 2 never).

Look up why JUCE turned it off first. The risk is a blank or crashing panel on some graphics cards or in a DAW. Run Sine of Our Times both ways: does it open, is it smooth to Gareth, what does weight.sh say. It becomes the default only after Bitwig on the synth machine and Martin's Ubuntu machine have been tried, and a machine without a working graphics card must still get a panel.

## Job 2: one flat picture behind everything
A redraw repaints all that is under the moving part: wood, plates, screws, shadows, scales, print. Make what never moves one picture at the size it is shown at. `still` and `shrink` in `source/library/rumination-lab/page/lab.js` are a start. The rendered pictures are fine; stretching and shading them live is what costs. Then raise the rates in `inTurn` and `eachFrame` (the two 28s, in ms) as far as the limit allows.

## Job 3: Bad Channel, 90%
Not looked into. Suspects from reading its page: whole sections dimmed with `opacity`, and `redraw()` on every live message.

## Known about WebKitGTK 2.54
Several small parts changing at once cost far more than one. It repaints the frame before's area too. A word or number that changes makes it measure and draw the whole page, unless it goes through `Lab.write` in a box of its own.

## Rules
- Build only through the scripts (`docs/LINUX.md`). Nothing on GitHub's machines.
- Work on `starter-smooth-panels` here, and on a new branch `<plugin>-smooth` in a plugin's repo. Don't push to `main`, `starter-next` or any `<plugin>-next`: another session owns those and the releases.
- A change every plugin should have is one commit of its own, so `scripts/roll-out.sh` can take it.
- Smooth is Gareth's call: open the app and ask him.
- When done, write what changed, the numbers before and after and the commits at the top of this file, and push.
