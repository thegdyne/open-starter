#!/usr/bin/env bash
# Compiles grains.cc with the original engine into grains-page.html, which gives grains.html: one file that plays by itself.
# Needs Zig, as build.sh does. The engine is fetched once, at the commit below, into ${GRAINS_SOURCE:-~/.cache/grains-source}.
set -euo pipefail
cd "$(dirname "$0")"
commit=f4cfa7697095a28d292bff758beb51deb49b5a86
from="${GRAINS_SOURCE:-$HOME/.cache/grains-source}"
[ -d "$from/.git" ] || git clone -q https://github.com/pichenettes/eurorack "$from"
git -C "$from" checkout -q "$commit"
git -C "$from" submodule update -q --init stmlib
[ -z "$(git -C "$from" status --porcelain -- beads stmlib)" ] || { echo "The engine in $from has been changed. It has to be the original."; exit 1; }
# TEST is her own switch for building off the module.
parts=(beads/dsp/{processor,mu_law,delay_clock,delay_controller,trigger_generator}.cc beads/resources.cc stmlib/dsp/units.cc stmlib/utils/random.cc)
${ZIG:-zig} c++ -target wasm32-wasi -mexec-model=reactor -std=c++17 -O3 -DTEST -Wno-everything -fno-exceptions -fno-rtti -s -I "$from" grains.cc "${parts[@]/#/$from/}" -o grains.wasm
python3 -I - << 'PY'
import base64, pathlib
b64 = lambda f: base64.b64encode(pathlib.Path(f).read_bytes()).decode()
page = pathlib.Path("grains-page.html").read_text()
pathlib.Path("grains.html").write_text(page.replace("/*SOUND*/", f'window.GRAINS="{b64("grains.wasm")}";window.VOICE="{b64("grains-voice.wav")}"'))
PY
rm grains.wasm
