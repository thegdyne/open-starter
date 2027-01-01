# Linux: build and run in Bitwig

## Needs on the machine that runs it
- x86_64 Linux with glibc 2.38 or newer (Ubuntu 24.04, Mint 22, Fedora 40+)
- WebKitGTK 4.1 runtime for the panel: `webkit2gtk4.1` (Fedora) or `libwebkit2gtk-4.1-0` (Ubuntu, Mint). Without it the plugin runs but the panel is blank
- GTK 3

## Building and testing: the scripts, and only the scripts

Everything runs in the `peculiar-juce-build` container (packaging/linux/Containerfile) through these scripts. Never call `podman` on the repo directly, and never start a second container on it by hand: `scripts/run-in-container.sh` mounts the repo with a shared SELinux label (`:z`; `:Z` lets two containers relabel it under each other), keeps the compiler cache in `~/.cache/ccache-peculiar-juce`, and makes a second run wait on `build-linux/.lock`. The image and the cache are shared by every plugin made from this starter.

| Script | What it does | When |
|---|---|---|
| `scripts/quick-vst3.sh [tag]` | Incremental Release VST3 and Tests in `build-linux`, without link-time optimisation, then only the tests for the tag (default `[midi]`); `--no-tests` builds the VST3 only. 30-40 s for a one-file change | Every change while iterating |
| `scripts/install.sh` | Installs the VST3 from `build-linux` (the dev build) on the synth box and checks its sha256 matches, then says to restart Bitwig with `rs synth 'systemctl --user -M synth@ restart synth-host.service'`; `BUILD=build-linux-release scripts/install.sh` installs the release build | After quick-vst3.sh |
| `scripts/full-test.sh` | Every suite: Release (`build-linux`) and Debug (`build-linux-debug`) | When asked; CI runs the full suite on pull requests |
| `scripts/release.sh` | The .deb (Standalone and VST3) and the VST3 tarball, with link-time optimisation, in `build-linux-release` | For a package |
| `scripts/weight.sh` | Runs the built Standalone, playing itself silently with its knobs turning, and says how much of a processor core the panel and the sound take (`IDLE=1`: with nothing going on, to compare). A looper has nothing recorded in it. Fails over 60% and 30%, or if the app or its panel stops part way | After release.sh, on the workstation, before a release |
| `scripts/build-linux.sh <plugin>...` | On the workstation: builds plugins' release files from their `<name>-next`, each in `~/src/<name>-linux`, and weighs them. `scripts/publish.sh` takes only what it passed | Before publishing |
| `scripts/run-in-container.sh <command>` | Anything else in the container, e.g. `scripts/run-in-container.sh ./build-linux/Tests "[.write-controls-doc]"` | |

While iterating use quick-vst3.sh only; never the full Debug suite. The first run of full-test.sh, or of release.sh, builds each new folder from scratch and takes a while; after that only what changed compiles.

Releases come from `build-linux-release/`, never from `build-linux/`, which is the dev build without link-time optimisation. Outputs there, where `<slug>` is PRODUCT_NAME in lower case with hyphens for spaces (`scripts/identity.sh`):
- `deb/<slug>_<version>_amd64.deb`: Standalone and VST3 for Ubuntu and Mint
- `<slug>-<version>-vst3-linux.tar.gz`: the VST3 bundle on its own

The editor test opens the real window and WebView and floods it with MIDI CCs, so it needs a display and is left out of normal runs:

    scripts/run-in-container.sh xvfb-run -a ./build-linux/Tests "[.editor]"

`packaging/linux/install-vst3.sh <ssh host> [user]` installs on another machine (install.sh calls it for the synth box).

## Bitwig
1. Settings > Locations > Plug-in Locations: `~/.vst3` listed and ticked, then rescan
2. Settings > Plug-ins: hosting mode by Vendor (the default) is fine
3. Browser: search for the plugin's name, drop it on an audio track or after an instrument

## VST3 thread probe

`tools/vst3-thread-probe` is a small VST3 host. It checks that the built plug-in reports MIDI-driven parameter changes to the host only from threads the host owns. It loads the VST3 with no editor open and sends a sweep of one CC (by default the first default CC in the capsule's map, `source/capsules/<name>/midi-map.json`) on channel 16 into `process()` from an audio thread. Then it counts, for every parameter, which thread each change reached the host on. A VST3 plug-in may call the host's edit methods only from the host's UI thread; changes made while processing go back through `process()`. A call from any other thread can hang the host's audio thread. The `[midi][thread]` tests check the same rule inside the test binary; the probe checks the real VST3 wrapper.

Build it (off by default; the option stays set in `build-linux` once on):

```bash
scripts/run-in-container.sh cmake -B build-linux -DPLUGIN_VST3_PROBE=ON .
scripts/run-in-container.sh scripts/container/cmake-build.sh build-linux Release Vst3ThreadProbe
```

Run it on the built VST3 (optional: seconds, default 4, then the CC, default the first default CC). It needs no display:

```bash
scripts/run-in-container.sh ./build-linux/Vst3ThreadProbe_artefacts/Release/Vst3ThreadProbe "build-linux/Pamplejuce_artefacts/Release/VST3/<PRODUCT_NAME>.vst3"
```

Exit codes: 0, every change reached the host on the audio thread (through `process()`) or the host's UI thread; 1, some arrived on another thread; 2, it could not load the plug-in or it has no parameters.

## Why the build script edits JUCE
JUCE opens WebKit and GTK by their development file names (`libwebkit2gtk-4.1.so`), which only exist when the `-dev` packages are installed. `scripts/container/cmake-build.sh` switches those to the runtime names (`.so.0`) for the build and puts the JUCE file back afterwards, so the submodule stays clean.

JUCE sends the panel everything through a pipe, and when a signal comes half way through a message the rest of it is lost. The panel understands nothing after that, and dies. The same script mends it, so all of every message is sent. It stops the build if JUCE no longer has the line it changes.

JUCE also has the panel never draw with the graphics card. The same script makes it read `PLUGIN_PANEL_GPU` from the environment when the panel opens: `1` always, `0` on demand (deprecated in WebKitGTK 2.54), anything else or unset never, as JUCE has it. The panel runs in a child process that gets the plugin's environment, so set it for the host or the Standalone:

```bash
PLUGIN_PANEL_GPU=1 scripts/weight.sh
```

It is a switch for trying the card, and changes nothing else: the page takes turns and has the light look either way. `Lab.fit` scales the panel with `zoom` on Linux, which the graphics card draws sharp; elsewhere with a transform.

JUCE turned it off in 2017 for a web view in a Parallels virtual machine with 3D acceleration. With it on, a machine whose graphics card or driver does not work with WebKit can get a blank panel or one that crashes.
