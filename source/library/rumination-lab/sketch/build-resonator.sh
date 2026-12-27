#!/usr/bin/env bash
# Compiles resonator.cc into resonator-page.html, which gives resonator.html: one file that plays by itself.
# Needs Zig, as build.sh does.
set -euo pipefail
cd "$(dirname "$0")"
${ZIG:-zig} c++ -target wasm32-wasi -mexec-model=reactor -std=c++23 -O3 -ffast-math -fno-exceptions -fno-rtti -s resonator.cc -o resonator.wasm
python3 -I - << 'PY'
import base64, pathlib
b64 = lambda f: base64.b64encode(pathlib.Path(f).read_bytes()).decode()
page = pathlib.Path("resonator-page.html").read_text()
pathlib.Path("resonator.html").write_text(page.replace("/*SOUND*/", f'window.RESONATOR="{b64("resonator.wasm")}";window.VOICE="{b64("resonator-voice.wav")}"'))
PY
rm resonator.wasm
