#!/usr/bin/env bash
# Compiles voice-sketch.cc with the original engine into voice-page.html, which gives voice.html: one file that plays by itself.
# Needs Zig, as build.sh does. The engine is fetched once, at the commit below, into ${VOICE_SOURCE:-~/.cache/voice-source}.
set -euo pipefail
cd "$(dirname "$0")"
commit=f4cfa7697095a28d292bff758beb51deb49b5a86
from="${VOICE_SOURCE:-$HOME/.cache/voice-source}"
[ -d "$from/.git" ] || git clone -q https://github.com/pichenettes/eurorack "$from"
git -C "$from" checkout -q "$commit"
git -C "$from" submodule update -q --init stmlib
[ -z "$(git -C "$from" status --porcelain -- plaits stmlib)" ] || { echo "The engine in $from has been changed. It has to be the original."; exit 1; }
# TEST is her own switch for building off the module.
mapfile -t parts < <(find "$from/plaits/dsp" -name '*.cc' | sort)
${ZIG:-zig} c++ -target wasm32-wasi -mexec-model=reactor -std=c++17 -O3 -DTEST -Wno-everything -fno-exceptions -fno-rtti -s -I "$from" voice-sketch.cc "${parts[@]}" "$from"/plaits/resources.cc "$from"/stmlib/dsp/{units,atan}.cc "$from"/stmlib/utils/random.cc -o voice.wasm
python3 -I - << 'PY'
import base64, pathlib
page = pathlib.Path("voice-page.html").read_text()
pathlib.Path("voice.html").write_text(page.replace("/*SOUND*/", 'window.VOICE="' + base64.b64encode(pathlib.Path("voice.wasm").read_bytes()).decode() + '"'))
PY
[ -n "${KEEP_WASM:-}" ] || rm voice.wasm
