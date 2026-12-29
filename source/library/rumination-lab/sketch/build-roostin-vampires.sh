#!/usr/bin/env bash
# Compiles roostin-vampires.cc into roostin-vampires-page.html, with the voice, knob, switch, screws and lettering, which gives
# roostin-vampires.html: one file that plays by itself. Needs Zig, as build.sh does, and Python's Pillow for the pictures.
set -euo pipefail
cd "$(dirname "$0")"
${ZIG:-zig} c++ -target wasm32-wasi -mexec-model=reactor -std=c++23 -O3 -ffast-math -msimd128 -fno-exceptions -fno-rtti -s roostin-vampires.cc -o roostin-vampires.wasm
python3 -I - << 'PY'
import base64, io, pathlib
from PIL import Image
b64 = lambda data: base64.b64encode(data).decode()
packed = lambda name: b64(pathlib.Path(name).read_bytes())
def strip(name, across, frames):
    out = io.BytesIO()
    Image.open(f"../vintage/vintage_{name}_strip.png").convert("RGBA").resize((across, across * frames), Image.LANCZOS).save(out, "WEBP", quality=86)
    return "data:image/webp;base64," + b64(out.getvalue())
fonts = f'''@font-face{{font-family:Rocker;src:url(data:font/woff2;base64,{packed("new-rocker.woff2")})}}
@font-face{{font-family:Barlow;src:url(data:font/ttf;base64,{packed("../page/fonts/BarlowSemiCondensed-Medium.ttf")})}}'''
page = pathlib.Path("roostin-vampires-page.html").read_text()
for mark, what in {"/*FONTS*/": fonts, "/*KNOB*/": strip("knob_pointer", 240, 64), "/*TOGGLE*/": strip("toggle", 192, 3), "/*SCREW*/": strip("screw", 96, 4),
                   "/*SOUND*/": f'window.WASH="{packed("roostin-vampires.wasm")}";window.VOICE="{packed("wash-voice.mp3")}"'}.items():
    assert mark in page, mark
    page = page.replace(mark, what)
pathlib.Path("roostin-vampires.html").write_text(page)
PY
rm roostin-vampires.wasm
