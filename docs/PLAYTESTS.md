# Play tests

`scripts/test-plugin.sh` plays a finished plugin in a small test host (`tools/play-test`) as a DAW would, faster than
real time, and says PASS or FAIL. The host knows nothing of the plugin but its sound and its controls, so it tests any
plugin, from any repo, without changing it. It says what is broken; it doesn't say what sounds good.

    scripts/test-plugin.sh                      this repo's plugin: built, tested, auval, played
    scripts/test-plugin.sh --installed          played as it is installed now
    scripts/test-plugin.sh ~/src/bad-channel    another repo's plugin, as it is installed now

If anything fails, a zip goes on the Desktop: the report, the sound that went in and came out of each failure, and, from
a debug build, its log.

## What every plugin gets

Opening; sample rates and block sizes; play, stop, cycle, jump, tempo and meter; each control end to end; controls
thrown about at once; a project saved and opened again. A test fails if the sound breaks (not a number, or over +24 dB),
goes silent where it shouldn't, or a control comes back different.

## A plugin's own

Text files in its capsule's `playtests/` folder, one step a line, `#` for a comment. Each test starts with the plugin
just opened.

    test Rec let go of in the fifth bar gives four bars
    input beats
    set Rec On
    play
    run 4.7 bars
    set Rec Off
    listen 9 bars
    expect loop 4 bars

| Step | |
|---|---|
| `tempo 120`, `meter 7/8` | 120 and 4/4 to start with |
| `cycle 1 5`, `cycle off` | From bar 1 to the start of bar 5 |
| `at bar 3` | Moves the playhead |
| `play`, `stop` | The host's |
| `play from old bar 9` | As `play`, but the first block says bar 9, as Logic's does after the playhead has moved |
| `input beats`, `drums`, `tone 217.3`, `off` | What goes in: off to start with. Beats and drums follow the song, as a track does. The tone is held, at that pitch (220 if none is given) |
| `set Speed 0.5`, `set Rec On` | A control by its name (or its id), in its own terms |
| `run 4.7 bars`, `2 beats`, `0.5 seconds` | Plays on |
| `listen 9 bars` | Plays on, and keeps it for the `expect` lines after it |
| `listen from here` | Keeps everything from here to the next `expect`, whatever is done till then |
| `reopen` | Saves the project, closes it and opens it again |
| `save` | Keeps what a project would save now |
| `load` | Loads that into the plugin as it is, half way through a second of playing: what it was doing is still going on |

| `expect` | Passes if |
|---|---|
| `sound`, `silence` | Over -60 dB, under -80 dB |
| `peak under -6 dB`, `peak over -20 dB` | |
| `loop 4 bars` (or `beats`) | Those beats come round, in order, none missing |
| `in time within 5 ms` | Every beat heard is that near a beat of the song |
| `lined up with the song` | Each beat plays where it was recorded in the song, give or take whole loops |
| `on the bar` | Each plays on the beat of the bar it was recorded on |
| `no clicks` | Always, for now: it reports any sudden jump in a held tone, over -40 dB of it. Use a pitch that doesn't fit the loop, such as 217.3 |
| `nothing between beats` | Always, for now: it reports sound over -60 dB in the gaps between beat sounds |

`loop`, `in time`, `lined up` and `on the bar` need `input beats` while recording: every beat's sound is different (64 of them), so the output says which
beat is playing and when.

`not saved Edge`, outside any test, names a control that a project isn't meant to keep. `loudest 40 dB` is for a plugin whose controls can
ask for more than +24 dB: over that, it has blown up.

`PlayTest <plugin> --out <folder> --prove` proves the tests themselves: the host puts a fault in the sound, one for each
standard test and for the click checks, and each has to be caught.

A bug found by ear gets a test here first, that fails, and then its fix.
