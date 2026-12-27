#!/usr/bin/env bash
# Compiles grains.cc into grains-page.html, which gives grains.html: one file that plays by itself.
# Needs Zig, as build.sh does.
set -euo pipefail
cd "$(dirname "$0")"
${ZIG:-zig} c++ -target wasm32-wasi -mexec-model=reactor -std=c++23 -O3 -DNDEBUG -fno-exceptions -fno-rtti -s grains.cc ../sound/Grains.cpp -o grains.wasm
python3 -I - << 'PY'
import base64, pathlib
b64 = lambda f: base64.b64encode(pathlib.Path(f).read_bytes()).decode()
page = pathlib.Path("grains-page.html").read_text()
pathlib.Path("grains.html").write_text(page.replace("/*SOUND*/", f'window.GRAINS="{b64("grains.wasm")}";window.VOICE="{b64("grains-voice.wav")}"'))
PY
rm grains.wasm
