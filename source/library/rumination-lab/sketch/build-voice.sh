#!/usr/bin/env bash
# Compiles voice.cc into voice-page.html, which gives voice.html: one file that plays by itself.
# Needs Zig, as build.sh does.
set -euo pipefail
cd "$(dirname "$0")"
${ZIG:-zig} c++ -target wasm32-wasi -mexec-model=reactor -std=c++23 -O3 -DNDEBUG -fno-exceptions -fno-rtti -s voice.cc -o voice.wasm
python3 -I - << 'PY'
import base64, pathlib
page = pathlib.Path("voice-page.html").read_text()
pathlib.Path("voice.html").write_text(page.replace("/*SOUND*/", 'window.VOICE="' + base64.b64encode(pathlib.Path("voice.wasm").read_bytes()).decode() + '"'))
PY
[ -n "${KEEP_WASM:-}" ] || rm voice.wasm
