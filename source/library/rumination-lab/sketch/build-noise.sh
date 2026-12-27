#!/usr/bin/env bash
# Compiles noise-sources.cc into noise-page.html, which gives noise-sources.html: one file that plays by itself.
# Needs Zig, as build.sh does.
set -euo pipefail
cd "$(dirname "$0")"
${ZIG:-zig} c++ -target wasm32-wasi -mexec-model=reactor -std=c++23 -O3 -ffast-math -fno-exceptions -fno-rtti -s noise-sources.cc -o noise.wasm
python3 -I - << 'PY'
import base64, pathlib
page = pathlib.Path("noise-page.html").read_text()
sound = base64.b64encode(pathlib.Path("noise.wasm").read_bytes()).decode()
pathlib.Path("noise-sources.html").write_text(page.replace("/*WASM*/", f'window.NOISE="{sound}"'))
PY
rm noise.wasm
