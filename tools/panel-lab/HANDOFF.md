# Smooth panels on Linux

## Done so far (24 Dec 2026)
- **Job 1, the graphics card.** `PLUGIN_PANEL_GPU` (1 always, 0 on demand, else never, the default) read when the panel opens: `scripts/container/cmake-build.sh`, starter f9f72cd, Sine of Our Times e6703d3 on `sine-of-our-times-smooth`. JUCE turned it off in 2017 for a Parallels VM with 3D acceleration (JUCE a1794b1143); nothing newer. Sine of Our Times panel: 15% never, 5% always, 6% on demand. Gareth: looks right, still jerky at today's rates (job 2). Not yet tried: Bitwig on the synth machine, Martin's Ubuntu, a machine without a working card.
- **Soft with the graphics card**, all over: `Lab.fit` scaled with a transform, which the card path draws unscaled and stretches. Now `zoom`: starter c9ffcdd, Sine of Our Times e0a1a8b. Sharpness (Laplacian) 0.062 before, 0.054 card with transform, 0.068 both ways with zoom; weight unchanged; pointer hits and Lab.check's scale the same.
- **Job 3 done before job 2, Bad Channel 95% to 30%** (`bad-channel-smooth` c337f03). Not opacity, nor the canvas size (2× size made no difference), nor redraw() per message as such: the scope and the four capacitors drawn in the same frame, so WebKit repainted all between them. Both through `Lab.inTurn` now. Gareth: same, fine. Its library is older than the starter's (no bbc7165, no Lab.check): bbc7165 alone measured no gain, so it is left to roll-out.sh.
- Sine of Our Times' matrix valves step when they drift slowly whatever the rate: 63 frames in the strip, ~1.6 px a frame. Judge smoothness on the screen, the drift trace and the meter needle.
- Job 2 (the flat picture) skipped, Gareth's call.
- **Card on draws every frame**, starter 4bc9331: the editor tells the page (`panelCard`) and sends live values every frame; Lab takes no turns and keeps the full look. Card off is as it was (28 ms turns, live every other frame). **Zoom only on Linux**, starter f38351a. Same commits on `sine-of-our-times-smooth`, `forehead-looper-smooth`, `bad-channel-smooth`.
- weight.sh, panel, card off / on: Sine of Our Times 14% / **94%**, ForeHead Looper 24% / 34%, Bad Channel 23% / 22%. Sine over the limit with the card: its main thread 73%, compositor 21%, Skia's CPU painting workers 19% (panel-lab stand-in); WebKitGTK 2.54 still paints the page on the processor with the card, so painting all of it every frame costs. Not looked into further.
- Then, Gareth's call: no fallback; the card stays off by default and `PLUGIN_PANEL_GPU` is only a switch for trying it, the page isn't told (29c7eb7). A turn every screen frame (14 ms) and live values every frame, card off: Sine of Our Times 21%, ForeHead Looper 36%, **Bad Channel 64%**, over the limit, so back to 28 ms and every other frame (b591609). As it stands: the panels as before this pass, plus the switch, zoom on Linux and Bad Channel's turns.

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
