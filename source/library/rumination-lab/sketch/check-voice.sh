#!/usr/bin/env bash
# Plays the library's synth voice beside the engine as it was published, and says how far apart they are. With --take, writes tests/helpers/synth_voice_take.h too.
# The engine is fetched once, at the commit below, into ${VOICE_SOURCE:-~/.cache/voice-source}.
set -euo pipefail
cd "$(dirname "$0")"
commit=f4cfa7697095a28d292bff758beb51deb49b5a86
from="${VOICE_SOURCE:-$HOME/.cache/voice-source}"
[ -d "$from/.git" ] || git clone -q https://github.com/pichenettes/eurorack "$from"
git -C "$from" checkout -q "$commit"
git -C "$from" submodule update -q --init stmlib
[ -z "$(git -C "$from" status --porcelain -- plaits stmlib)" ] || { echo "The engine in $from has been changed. It has to be the original."; exit 1; }
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
parts=()
while IFS= read -r part; do parts+=("$part"); done < <(find "$from/plaits/dsp" -name '*.cc' | sort)
# TEST is her own switch for building off the module.
${CXX:-c++} -std=c++20 -O2 -ffp-contract=off -DTEST -include cstdio -w -I "$from" voice-original.cc ../sound/SynthVoice.cpp "${parts[@]}" "$from"/plaits/resources.cc "$from"/stmlib/dsp/units.cc "$from"/stmlib/utils/random.cc -o "$work/check"
if [ "${1:-}" = --take ]; then "$work/check" "$work/take.h" && cp "$work/take.h" ../../../../tests/helpers/synth_voice_take.h; else "$work/check"; fi
