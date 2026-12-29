# The grain engine behind `Grains.h`

By Emilie Gillet, MIT licence (`LICENSE`, and at the top of each file). From https://github.com/pichenettes/eurorack, folders `beads/dsp`
and `stmlib`, commit f4cfa7697095a28d292bff758beb51deb49b5a86. She asks that the names of her modules aren't used for what is made from them, so
they are in no name here but her own folders and namespaces.

Don't edit or tidy these files: the sound is right because they are hers. What was changed, none of it heard:

- `#include` lines give the way from the file they are in, so nothing has to be set in a build.
- 12 arrays have a fixed size, `kMostFrames` (`Grains.cpp`), in place of one given while running, which Windows compilers don't take.
- Her random number is one for each thread, so two copies in a project can't disturb each other. `Grains.cpp` keeps each copy's own.
- `resources.cc` has only the table that is used. Her synth voice isn't here.

`stmlib` is also used by `../SynthVoice.cpp` (`limiter.h`, `polyblep.h`, `rsqrt.h` and `buffer_allocator.h` by it alone). Nothing else includes any of this.
