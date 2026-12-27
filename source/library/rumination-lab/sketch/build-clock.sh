#!/usr/bin/env bash
# Compiles master-clock.cc into clock-page.html, which gives master-clock.html: one file that plays by itself.
# Needs Zig, as build.sh does.
set -euo pipefail
cd "$(dirname "$0")"
${ZIG:-zig} c++ -target wasm32-wasi -mexec-model=reactor -std=c++23 -O3 -ffast-math -fno-exceptions -fno-rtti -s master-clock.cc -o clock.wasm
python3 -I - << 'PY'
import base64, pathlib
page = pathlib.Path("clock-page.html").read_text()
sound = base64.b64encode(pathlib.Path("clock.wasm").read_bytes()).decode()
pathlib.Path("master-clock.html").write_text(page.replace("/*WASM*/", f'window.CLOCK="{sound}"'))
PY
rm clock.wasm
