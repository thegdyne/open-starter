# The engine behind `SynthVoice.h`

By Emilie Gillet, MIT licence (`LICENSE`, and at the top of each file). From https://github.com/pichenettes/eurorack, folder `plaits`,
commit f4cfa7697095a28d292bff758beb51deb49b5a86. What it needs of her `stmlib` is with the grain cloud's, in `../grains/stmlib`: one copy for both.
She asks that the names of her modules aren't used for what is made from them, so they are in no name here but her own folders and namespaces.

Don't tidy these files: the sound is right because they are hers. What was changed:

- `#include` lines give the way from the file they are in, so nothing has to be set in a build.
- An empty table in `resources.cc` has a 0 in it, as some compilers don't take an empty one.
- Limits, all marked `Rumination Lab`. Her code reads past the end of some tables. The module gets away with that; a plugin could crash. In
  Folder, Terrain, Wavetable and the sine it only happens at the far ends of the knobs, and nothing inside them is changed.
- Speech: Harmonics turned from words to sounds in the middle of a word made it read far past
  the end of a table, and play whatever was there. Now the word stops. And after the last sound in that table it doesn't read a next one.

Of the speech changes only the first can be heard, and only there. Her code also leaves some values unset when it starts, which are 0 on her module:
`SynthVoice.cpp` gives it memory that is all 0.

The 96 presets of the three FM banks are as she published them, in `resources.cc`. Their names are those of well known banks for a 1980s FM synth, so
see that they are all right to give out before a release that has them.

Nothing but `../SynthVoice.cpp` includes them. `../../sketch/check-voice.sh` compares the part with her code as it was published.
