#!/usr/bin/env bash
# Compiles complex.cc into complex-page.html, with the recordings to compare with, which gives complex.html: one file that plays by itself.
# Needs Zig, as build.sh does.
set -euo pipefail
cd "$(dirname "$0")"
${ZIG:-zig} c++ -target wasm32-wasi -mexec-model=reactor -std=c++23 -O3 -ffast-math -msimd128 -fno-exceptions -fno-rtti -s complex.cc -o complex.wasm
python3 -I - << 'PY'
import base64, pathlib
packed = lambda name: base64.b64encode(pathlib.Path(name).read_bytes()).decode()
takes = ",".join(f'"{f.stem}":"{packed(f)}"' for f in sorted(pathlib.Path("complex-takes").glob("*.mp3")))
page = pathlib.Path("complex-page.html").read_text()
pathlib.Path("complex.html").write_text(page.replace("/*WASM*/", f'window.COMPLEX="{packed("complex.wasm")}";window.TAKES={{{takes}}}'))
PY
rm complex.wasm
