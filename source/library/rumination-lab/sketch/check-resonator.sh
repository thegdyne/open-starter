#!/usr/bin/env bash
# Plays sound/Resonator.h beside the engine it was written from and prints how far apart they are. --take writes tests/helpers/resonator_take.h too.
# Needs clang++. The engine is fetched once, at the commit below, into ${RESONATOR_SOURCE:-~/.cache/resonator-source}.
set -euo pipefail
cd "$(dirname "$0")"
commit=f4cfa7697095a28d292bff758beb51deb49b5a86
from="${RESONATOR_SOURCE:-$HOME/.cache/resonator-source}"
[ -d "$from/.git" ] || git clone -q https://github.com/pichenettes/eurorack "$from"
git -C "$from" checkout -q "$commit"
git -C "$from" submodule update -q --init stmlib
[ -z "$(git -C "$from" status --porcelain -- rings stmlib)" ] || { echo "The engine in $from has been changed. It has to be the original."; exit 1; }
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
{
    echo "#include \"$PWD/resonator-original.cc\""
    for part in rings/dsp/{fm_voice,part,resonator,string}.cc rings/resources.cc stmlib/dsp/units.cc; do echo "#include \"$part\""; done
} > "$work/all.cc"
# TEST is her own switch for building off the module.
clang++ -std=c++20 -O2 -ffp-contract=off -DTEST -w -I "$from" "$work/all.cc" -o "$work/check"
if [ "${1:-}" = --take ]; then "$work/check" ../../../../tests/helpers/resonator_take.h; else "$work/check"; fi
