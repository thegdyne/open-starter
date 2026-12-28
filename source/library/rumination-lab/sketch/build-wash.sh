#!/usr/bin/env bash
# Compiles wash.cc into wash-page.html, with the voice and the recordings to compare with, which gives wash.html: one file that plays by itself.
# Needs Zig, as build.sh does.
set -euo pipefail
cd "$(dirname "$0")"
${ZIG:-zig} c++ -target wasm32-wasi -mexec-model=reactor -std=c++23 -O3 -ffast-math -msimd128 -fno-exceptions -fno-rtti -s wash.cc -o wash.wasm
python3 -I - << 'PY'
import base64, pathlib
packed = lambda name: base64.b64encode(pathlib.Path(name).read_bytes()).decode()
takes = ",".join(f'"{f.stem}":"{packed(f)}"' for f in sorted(pathlib.Path("wash-takes").glob("*.mp3")))
page = pathlib.Path("wash-page.html").read_text()
pathlib.Path("wash.html").write_text(page.replace("/*WASM*/", f'window.WASH="{packed("wash.wasm")}";window.VOICE="{packed("wash-voice.mp3")}";window.TAKES={{{takes}}}'))
PY
rm wash.wasm
