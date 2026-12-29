# Roostin' Vampires

A reverb to play like an instrument, by Rumination Lab. It goes from clean, separate echoes to a tail that never fades, and past that
to one that builds until it howls. Five bats hang over the controls and open their eyes as the tail gets louder.

Built from measurements of a hardware reverb module: a computer turned its knobs, played sounds through it and recorded what came back
([module-capture](https://github.com/thegdyne/module-capture)). The code is our own. The reverb is `Wash.h`, in the shared library.

Not released yet.

## Controls

| Control | What it does | Default CC |
|---|---|---|
| Blend | Dry to wet | 59 |
| Regen | A few repeats at the left. From the middle the tail never fades, and further up it builds | 21 |
| Tone | Left takes highs off the tail on every trip, right takes lows | 22 |
| Speed | How fast Index moves. It does nothing with Index in the middle | 23 |
| Size | The time between the echoes, 4 to 336 ms | 24 |
| Index | Moves the echoes: left wanders, right wobbles, the middle is still | 25 |
| Dense | Fully left, every echo lands on the beat of Size. Up, the same echoes move apart into a reverb | 26 |
| LIM, DST, SHM | What the tail goes through: a clean limit, distortion, or a shimmer an octave up | 81 |
| BND, LRP, JMP | When Size or Dense moves, the tail blends, glides (and bends in pitch) or jumps | 82 |
| HOLD | While it is held: nothing new gets in and the tail builds. It makes a sound with nothing playing | 83 |

Drag a knob, with Shift for fine. Double-click puts it back. Right-click a control for MIDI learn.

## Build it on a Mac

```bash
git submodule update --init --recursive
scripts/build-local.sh
```

It was started from [open-starter](https://github.com/thegdyne/open-starter), the remote `starter`. How it is put together:
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md). How we work: [CONTRIBUTING.md](CONTRIBUTING.md).

Lettering: New Rocker and Barlow Semi Condensed, both under the SIL Open Font License
(in `source/capsules/roostin-vampires/ui/assets/`).
