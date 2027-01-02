# SamplePLYR

A sample player for live sets by Rumination Lab. You choose the samples. It plays them over a whole beat, one at a time, starting where the
beat's own drums come in or drop out, or 8, 16, 32 or 64 bars on from there. Not released yet.

## Your samples

One folder for each beat, called by its number:

    ~/.config/SamplePLYR/samples/1/        on Linux
    ~/Library/SamplePLYR/samples/1/        on a Mac

Use WAV. AIFF and FLAC open too. Up to 64 samples a beat and 10 minutes each. They are read into memory and never changed: silence before the
sound is skipped, the loudness is evened out, and the end fades. **No samples go in this repo.**

From a Mac to another machine, turned into WAV on the way:

    scripts/samples-to-synth.sh ~/Music/my-samples

Then press **Look again**.

## Set it up in Bitwig

1. Make an instrument track and put SamplePLYR on it.
2. To follow [SeedPLYR](https://github.com/thegdyne/drumlogue-tools), put a **Note Receiver** before it, with SeedPLYR's track as its source.
   SamplePLYR says "Following SeedPLYR" when it hears it.

Without SeedPLYR it plays the beats in order, from bar 1 of the first when the DAW starts. Their lengths, and where their drums change,
come from SeedPLYR's file, `~/.config/Seed Player/beats.json`. Without that, each folder is a beat of 192 bars.

## Play it

- **New** picks again from your samples and where they go. **Back** goes to the plan before. The plan is saved with the project.
- **Amount** is how much of the beat has samples on it. Less takes some away, more brings the same ones back, and none of them moves.
- **Out** silences them at once. Pressed again, they come straight back: from where a sample would have got to, or the next one there and then.
- **Space** is a reverb. It rings on after a sample ends.
- **A pad** plays its sample now. **In** takes one out of the plan. A sample put back, or a new file, comes in with the next New.

Amount is CC 21, Space 22. New, Back and Out are CC 81 to 83. Right-click a control to give it another.

## Build it

From this folder, after `git submodule update --init --recursive`:

    scripts/build-local.sh       a Mac: AU and VST3
    scripts/to-synth.sh          Linux: builds the CLAP and copies it to another machine

More: [docs/LINUX.md](docs/LINUX.md), [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md). The page it was made from, which plays by itself in a
browser: `source/capsules/sampleplyr/sketch/index.html`.

It is made from [open-starter](https://github.com/thegdyne/open-starter), whose shared library comes with it.
Licence: AGPL v3, in [LICENSE](LICENSE).
