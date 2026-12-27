#!/usr/bin/env bash
# Compiles melody.cc into melody-page.html, which gives melody.html: one file that plays by itself.
# Needs Zig, as build.sh does.
set -euo pipefail
cd "$(dirname "$0")"
${ZIG:-zig} c++ -target wasm32-wasi -mexec-model=reactor -std=c++23 -O3 -ffast-math -fno-exceptions -fno-rtti -s melody.cc -o melody.wasm
python3 -I - << 'PY'
import base64, pathlib
page = pathlib.Path("melody-page.html").read_text()
sound = base64.b64encode(pathlib.Path("melody.wasm").read_bytes()).decode()
pathlib.Path("melody.html").write_text(page.replace("/*WASM*/", f'window.MELODY="{sound}"'))
PY
rm melody.wasm
