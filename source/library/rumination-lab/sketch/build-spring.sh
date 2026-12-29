#!/usr/bin/env bash
# Compiles spring.cc into spring-page.html, with the sounds and the real spring's recording, which gives spring.html: one file that plays by itself.
# Needs Zig, as build.sh does.
set -euo pipefail
cd "$(dirname "$0")"
${ZIG:-zig} c++ -target wasm32-wasi -mexec-model=reactor -std=c++23 -O3 -ffast-math -msimd128 -fno-exceptions -fno-rtti -s spring.cc -o spring.wasm
python3 -I - << 'PY'
import base64, pathlib
packed = lambda name: base64.b64encode(pathlib.Path(name).read_bytes()).decode()
data = f'window.SPRING="{packed("spring.wasm")}";window.REAL="{packed("spring-takes/real-spring.s24")}";'
data += f'window.SOUNDS={{drums:"{packed("spring-takes/drums.mp3")}",voice:"{packed("wash-voice.mp3")}",chords:"{packed("spring-takes/chords.mp3")}"}}'
pathlib.Path("spring.html").write_text(pathlib.Path("spring-page.html").read_text().replace("/*WASM*/", data))
PY
rm spring.wasm
