# Brass: where to start

Nothing is built. Start with the smallest sketch: one low note and the breath.

Breath pushes a pair of lips open, they beat shut, puffs of air go into a tube, and the tube tells the lips when to open again. Blown hard, the wave steepens on its way to the bell, and that is the metal in the sound: louder is much brighter. That change is what to get right first.

| Piece | From |
|---|---|
| Breath, lungs, movement, noise | `makeBreath`, `makeMovement`, `makeNoise` in Wind's sketch 8, as they are |
| The tube | The set of modes, `makeModes` in `../tine/SKETCH-tine-v2.html`, with `arriving()` and `put()` |
| New: the lips | Our own code. The base calculation is swtdr34mz's: `dsp/lips.h` in https://github.com/swtdr34mz-afk/HEILIGS-BLECHLE, MPL-2.0 |
| New: the steepening, and what the bell lets out | The same file |

Take the idea and the figures, write our own, and keep the credit and licence with whatever is used.

Measure a real one first: TinySOL, trombone, horn and tuba, CC BY 4.0 (https://zenodo.org/records/3685367), and the University of Iowa's trumpet, free to use (theremin.music.uiowa.edu).

- Let the lips move by themselves. Don't draw them.
- What repeats has to drift, remembering where it was, not jitter.
- Check the pitch: a reed on a set of modes pulled the note up to 50 cents flat, and a quarter of the push cured it.
- Dial ranges belong to the instrument. Dim a dial that does nothing.
