#!/usr/bin/env bash
# Compiles pt2399.cc into pt2399-page.html, which gives pt2399.html: one file that plays by itself.
# Needs Zig, as build.sh does.
set -euo pipefail
cd "$(dirname "$0")"
${ZIG:-zig} c++ -target wasm32-wasi -mexec-model=reactor -std=c++23 -O3 -ffast-math -fno-exceptions -fno-rtti -s pt2399.cc -o chip.wasm
python3 -I - << 'PY'
import base64, pathlib
page = pathlib.Path("pt2399-page.html").read_text()
sound = base64.b64encode(pathlib.Path("chip.wasm").read_bytes()).decode()
pathlib.Path("pt2399.html").write_text(page.replace("/*WASM*/", f'window.CHIP="{sound}"'))
PY
rm chip.wasm
