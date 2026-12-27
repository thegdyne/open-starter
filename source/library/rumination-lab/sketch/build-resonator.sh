#!/usr/bin/env bash
# Compiles resonator-sketch.cc with the original engine into resonator-page.html, which gives resonator.html: one file that plays by itself.
# Needs Zig, as build.sh does. The engine is fetched once, at the commit below, into ${RESONATOR_SOURCE:-~/.cache/resonator-source}.
set -euo pipefail
cd "$(dirname "$0")"
commit=f4cfa7697095a28d292bff758beb51deb49b5a86
from="${RESONATOR_SOURCE:-$HOME/.cache/resonator-source}"
[ -d "$from/.git" ] || git clone -q https://github.com/pichenettes/eurorack "$from"
git -C "$from" checkout -q "$commit"
git -C "$from" submodule update -q --init stmlib
[ -z "$(git -C "$from" status --porcelain -- rings stmlib)" ] || { echo "The engine in $from has been changed. It has to be the original."; exit 1; }
# TEST is her own switch for building off the module.
parts=(rings/dsp/{fm_voice,part,resonator,string}.cc rings/resources.cc stmlib/dsp/units.cc stmlib/utils/random.cc)
${ZIG:-zig} c++ -target wasm32-wasi -mexec-model=reactor -std=c++17 -O3 -DTEST -Wno-everything -fno-exceptions -fno-rtti -s -I "$from" resonator-sketch.cc "${parts[@]/#/$from/}" -o resonator.wasm
python3 -I - << 'PY'
import base64, pathlib
b64 = lambda f: base64.b64encode(pathlib.Path(f).read_bytes()).decode()
page = pathlib.Path("resonator-page.html").read_text()
pathlib.Path("resonator.html").write_text(page.replace("/*SOUND*/", f'window.RESONATOR="{b64("resonator.wasm")}";window.VOICE="{b64("resonator-voice.wav")}"'))
PY
rm resonator.wasm
