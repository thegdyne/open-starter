# Plugin Starter

The starting point for a new Rumination Lab plugin: a JUCE plugin (AU, AUv3, VST3, CLAP
and Standalone; AU and AUv3 on macOS only) that passes audio through with one parameter, Output
Gain. It has a WebView UI with one knob, MIDI learn, and a default MIDI CC map that is checked
at build time. It was cut from Time Looper 1.0.0 and is built on the [Pamplejuce](https://github.com/sudara/pamplejuce)
template.

The plugin-specific code (parameters, DSP, controls, default MIDI map) lives in one capsule,
`source/capsules/example/`; everything else is the framework. What the code does:
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md). How we work:
[CONTRIBUTING.md](CONTRIBUTING.md). Instructions for coding agents: [CLAUDE.md](CLAUDE.md).

## How to make a plugin

1. **Sketch it.** Copy the sketch, which holds its own instructions for an AI, and give the copy to
   Gemini, Claude or whichever you like:

   ```bash
   cp source/library/rumination-lab/sketch/sketch.html ~/Desktop/my-idea.html
   ```

   Say: "Read the comment at the top of this file and follow it. My idea is: ..."

   Its controls use the fixed CCs that setup 15 on the UC4 sends (`rig patch load rumination-lab`, in
   [rig-ctl](https://github.com/thegdyne/rig-ctl)), so select setup 15 and play.

   Save each version it gives you as an `.html` file and open it in Chrome to play it. Opened from
   disk is best: a chat's own preview may block the sound or MIDI. When you like it, say "It's
   finished, fill in NOTES" and save that version.
2. **Name it.** Pick the plugin's name, and a four-character code no other plugin of yours uses.
3. **Make its repo:** step 1 of "Start a new plugin", below.
4. **Have it built.** Give Claude the finished sketch and say: "New plugin from Open Starter. Name:
   ... Code: ... Repo: thegdyne/... The sketch is attached. Follow the repo's README from step 2 of
   Start a new plugin, and turn it into the plugin."
5. **Render its panel and nameplate** in Blender, with the commands you're given
   ([how](source/library/rumination-lab/README.md)).
6. **Build it and play it** (Build, test, validate, below). Say what to change, and go round again.
7. **Release it** (Release, below).

## Start a new plugin

1. Make an empty repo for it on GitHub, then start it from this repo's `main`. The starter stays
   as the remote `starter`, so later improvements can be fetched from it:

   ```bash
   git clone --no-tags -o starter https://github.com/thegdyne/open-starter.git my-plugin
   cd my-plugin
   git remote add origin git@github.com:thegdyne/my-plugin.git
   git submodule update --init --recursive
   git push -u origin main
   ```

2. Rename it (the table below). Everything else reads these values: the scripts read
   `CMakeLists.txt` through `scripts/identity.sh`, CI reads them from the CMake build, and
   auval reads the codes from the built AU.
3. Set `VERSION`, start `CHANGELOG.md`, and write `docs/SPEC.md`.
4. Make the plugin's capsule. Copy `source/capsules/example/` to `source/capsules/<name>/` and
   set `CAPSULE_DIR` in `CMakeLists.txt` to it. Nothing in the copy is renamed: every capsule
   uses the same file names and the namespace `capsule`, and only the capsule in
   `CAPSULE_DIR` is built. Then change what is inside it:
   - `Parameters.h`: your parameters, in the `floats`, `stepped` and `bools` lists.
   - `Capsule.h`: `Settings`, `read` and your DSP in `prepare` and `process`.
   - `midi-map.json`: one entry per parameter (`"cc": null` for no default CC). The build stops if one is
     missing or extra.
     Keep the CCs the sketch used. They come from one fixed list (CONTROLLER, at the top of
     [sketch.html](source/library/rumination-lab/sketch/sketch.html)), which is what setup 15 on the
     UC4 sends, so a new plugin needs no controller mapping. A FINE button is CC 99. A choice on a
     button needs `"values": "pedal"`, so that each press steps it.
     For any other CC, keep off 0 and 32 (bank select), 120 to 127 (channel mode messages), which hosts
     may not pass on, 5 (portamento time), 1 to 8 (Bitwig's remote controls), and 7, 10 and 64 (volume,
     pan and sustain).
   - `ui/`: the page. Put your own `index.html` there, with its images and fonts in any folders,
     or keep `capsule.js` to draw controls on the framework's page
     ([docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), UI).
   - Sound blocks, panel parts and rendered pictures to build it from are in `source/library/`
     ([source/library/rumination-lab/README.md](source/library/rumination-lab/README.md)).
   - `tests/`: your DSP's tests. The framework tests use your first knob and its CC, so they
     need no changes.
5. Build, test and validate (below), then regenerate `docs/CONTROLS.md`. On a Mac:

   ```bash
   ./Builds/Tests "[.write-controls-doc]"
   ```

   On Linux:

   ```bash
   scripts/run-in-container.sh ./build-linux/Tests "[.write-controls-doc]"
   ```

### Once it is released

People's projects depend on these, so they stay as released:

- **Parameter ids:** never rename or reuse one. A project's value for an id the plugin doesn't
  know is dropped.
- **Ranges:** never change one. A project with a value outside the new range is rejected whole, and
  automation and CCs land on different values even when it loads.
- **New parameters:** give them a `versionHint` one higher than the last release's: 1 in the first
  release, 2 for those added in the next. Audio Unit hosts use it to keep the order they know.
- **New default CCs** work in old projects too: only learned mappings are saved. The exception is a
  project that has learned that CC, on that channel, for another control.

### What to rename

| Identifier | Starter value | File | Line or key |
|---|---|---|---|
| Product name (shown in DAWs, bundle and package names, UI heading) | `Plugin Starter` | `CMakeLists.txt` | line 26, `set(PRODUCT_NAME ...)` |
| Bundle ID (also the CLAP id) | `com.ruminationlab.pluginstarter` | `CMakeLists.txt` | line 29, `set(BUNDLE_ID ...)` |
| Plugin code (4 characters, unique within Rmlb) | `Pstr` | `CMakeLists.txt` | line 33, `set(PLUGIN_CODE ...)` |
| Manufacturer code | `Rmlb` (keep) | `CMakeLists.txt` | line 32, `set(PLUGIN_MANUFACTURER_CODE ...)` |
| Company | `Rumination Lab` (keep) | `CMakeLists.txt` | line 27, `set(COMPANY_NAME ...)` |
| AU type | `aumf` (keep while the plugin uses MIDI learn: an `aufx` effect gets no MIDI) | `CMakeLists.txt` | line 93, `AU_MAIN_TYPE` |
| Capsule folder | `source/capsules/example` | `CMakeLists.txt` | line 38, `set(CAPSULE_DIR ...)` |
| Release repo, product name, version and AU codes (for `install-mac.sh`, which runs without the repo) | `OWNER/REPO` placeholder, and the values above | `scripts/install-mac.sh` | lines 16 to 19 |
| CI repo (for `install-ci-build.sh`) | `OWNER/REPO` placeholder | `scripts/install-ci-build.sh` | line 22, `REPO` |
| Agent App repo | `OWNER/REPO` placeholder | `scripts/agent-token.sh` | line 7, `REPO` |
| MIDI map's plugin name (a label; the build does not read it) | `Plugin Starter` | `<capsule>/midi-map.json` | key `plugin` |

Not renamed:

- `PROJECT_NAME` stays `Pamplejuce` (`CMakeLists.txt` line 24). It is the internal CMake target
  name, seen only in build output (`Builds/Pamplejuce_artefacts`, target `Pamplejuce_VST3`), never
  in a host. The scripts and CI use those paths.
- The state's root tag, `PluginState` (`source/PluginProcessor.cpp`). Each host keeps every
  plugin's state apart, so it can stay as it is. Never change it once a plugin is released.
- The Linux build container, `peculiar-juce-build`, and its compiler cache are shared by every
  plugin.

## Build, test, validate

macOS:

```bash
cmake -B Builds -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build Builds --config Release
ctest --test-dir Builds --output-on-failure
pluginval --strictness-level 10 --validate "Builds/Pamplejuce_artefacts/Release/VST3/Plugin Starter.vst3"
scripts/build-local.sh
auval -strict -v aumf Pstr Rmlb
```

`scripts/build-local.sh` builds the AU and VST3, installs them in `~/Library/Audio/Plug-Ins` and
runs `auval -strict` with the codes from the built AU. The last line runs auval by hand.
`scripts/test-plugin.sh` does all of that and then plays the plugin in a test host ([docs/PLAYTESTS.md](docs/PLAYTESTS.md)).
For a play test by hand, `scripts/build-local.sh --debug` and then `scripts/debug-session.sh` record what was done, what the
plugin did and what the screen showed, in one zip ([docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), Debug sessions).
pluginval comes from [Tracktion's releases](https://github.com/Tracktion/pluginval/releases).

Linux (the build container, [docs/LINUX.md](docs/LINUX.md)):

```bash
scripts/quick-vst3.sh "[midi]"
scripts/run-in-container.sh ./build-linux/Tests
scripts/release.sh
```

CI (`.github/workflows/build_and_test.yml`) builds on macOS and runs the tests, pluginval and
auval for pull requests and pushes to `main`. Each run keeps the macOS build as an artifact,
`<PRODUCT_NAME>-<VERSION>-macOS.zip`.

### Leave it testing

`scripts/auto-test.sh`, left running on a Mac, tests every push to a plugin's `<name>-next` branch by itself: it builds it, runs the
unit tests, installs it, plays it in a test host (`tools/play-test`), and pushes the log to the branch `test-results` of the plugin it
was started from. It does this for every plugin cloned into `~/src` under its own name (`~/src/hold-music`), so **a new plugin needs
only to be cloned there and have a `<name>-next` branch.** Start it from the newest plugin, which has the newest
copy of the script. Nothing runs on GitHub's machines. A commit message with `[package]` in it
makes the release zip too. To prove new tests, put a commit with the tests but not the fix in `scripts/prove.txt`, and the tests'
names under it.

`scripts/build-linux.sh <name>`, on the Linux workstation, builds a plugin's `.deb` and VST3 from the same branch and weighs it
(`scripts/weight.sh`: the panel at most 60% of a processor core, the sound 30%). It clones one it hasn't seen. The results go to this
repo's branch `linux-results`.

## Taking a change into every plugin

`scripts/roll-out.sh <commit>` says which plugins in `~/src` a change to the starter fits; with `--push` it puts it on each one's
`<name>-next` branch with the patch version one up and `[package]`, so `scripts/auto-test.sh` tests it and makes its files. Only that
change goes, so keep it in a commit of its own.

## Release

Three steps, for a new plugin too. Nothing is built or tested on GitHub's machines.

1. **Mac:** a commit with `[package]` on `<name>-next`, with `VERSION`, the same version in `scripts/install-mac.sh`, and the
   changelog set. `scripts/auto-test.sh` tests it and puts the zip on the Desktop.
2. **Workstation:** `scripts/build-linux.sh <name>`.
3. **Mac:** a branch `release-<VERSION>`: the tested commit and one more, with only the README and changelog in it. Then
   `LINUX=<user>@<workstation> scripts/publish.sh <name>`. It checks that every file is of the tested commit, and that it was light
   enough, before it publishes anything. Turn release immutability on first (repo Settings, General, Releases).

By hand, or for Windows:

1. Set `VERSION`, the same version in `scripts/install-mac.sh`, and `CHANGELOG.md`, and merge to `main`.
2. Linux: `scripts/release.sh` builds the `.deb` (Standalone and VST3) and the VST3 tarball.
   Then open the standalone app with no saved settings (move `~/.config/<PRODUCT_NAME>.settings` aside): Options,
   Audio/MIDI Settings must show 48000 Hz and 512 samples, or the nearest the device has.
3. macOS: `scripts/package-mac.sh` builds the zip on your own Mac, for both kinds of Mac, and checks it.
4. Windows (VST3 and Standalone, not signed): run the `Windows` workflow on `main` from the
   repo's Actions tab, then download its artifact and take the zip out of it. Nothing tests that
   build, so try it on a Windows machine.
5. Tag the commit `v<VERSION>` and push the tag. Create the release as a draft with the macOS
   and Windows zips: `gh release create v<VERSION> <zips> --draft --verify-tag`. Upload the Linux
   files to the same draft from the machine that built them: `gh release upload v<VERSION> <files>`.
   GitHub replaces the spaces in file names with dots (`Plugin.Starter-0.1.0-macOS.zip`), which is
   the name `scripts/install-mac.sh` downloads.
6. Add the checksums once all four files are on the draft: `gh release download v<VERSION> -D
   <empty folder>`, then in that folder `shasum -a 256 * > SHA256SUMS` and `gh release upload
   v<VERSION> SHA256SUMS`. `scripts/install-mac.sh` refuses a zip that doesn't match it.
7. Publish: `gh release edit v<VERSION> --draft=false`. The installer works only once the release
   is published. With release immutability on (repo Settings, General, Releases; turn it on before
   a plugin's first release), the tag and the files can't be changed after this: a mistake means
   releasing the next version.
