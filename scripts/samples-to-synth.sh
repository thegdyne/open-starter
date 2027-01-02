#!/usr/bin/env bash
# Puts samples for SamplePLYR on the synth box, as WAV. Run it on a Mac. The samples here aren't changed.
#
#   scripts/samples-to-synth.sh <folder>      with a folder in it for each beat, called by its number
#
# A beat's folder on the box is replaced by the one here. Beats that aren't here are left alone. Then press Look again in SamplePLYR.
# SYNTH_BOX: where, if not synth@synth. SYNTH_VIA: a machine to go through, if the box can only be reached from there.
set -euo pipefail
[ $# = 1 ] && [ -d "$1" ] || { echo "usage: scripts/samples-to-synth.sh <folder with a folder for each beat>" >&2; exit 2; }
command -v afconvert >/dev/null || { echo "error: run this on a Mac" >&2; exit 1; }
BOX="${SYNTH_BOX:-synth@synth}"
there() { if [ -n "${SYNTH_VIA:-}" ]; then ssh "$SYNTH_VIA" "ssh $BOX $(printf %q "$1")"; else ssh "$BOX" "$1"; fi; }

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
sent=0 beats=()
for folder in "$1"/*/; do
    beat=$(basename "$folder")
    [[ "$beat" =~ ^[1-9][0-9]*$ ]] || { echo "left out: $beat isn't a beat's number"; continue; }
    mkdir "$WORK/$beat"
    count=0
    for file in "$folder"*; do
        [ -f "$file" ] || continue
        name=$(basename "$file")
        to="$WORK/$beat/${name%.*}.wav"
        [ ! -e "$to" ] || to="$WORK/$beat/$name.wav"   # the same name with another ending
        if afconvert -f WAVE -d LEI16@48000 "$file" "$to" 2>/dev/null; then
            count=$((count + 1))
        else
            rm -f "$to"
            echo "left out: $beat/$name isn't a sound this Mac can open"
        fi
    done
    echo "beat $beat: $count samples"
    sent=$((sent + count))
    if [ "$count" -gt 0 ]; then beats+=("$beat"); else rmdir "$WORK/$beat"; fi
done
[ "$sent" -gt 0 ] || { echo "error: no samples in $1" >&2; exit 1; }

COPYFILE_DISABLE=1 tar -C "$WORK" -cz "${beats[@]}" | there "set -e; cd; mkdir -p .config/SamplePLYR/samples; rm -rf .config/SamplePLYR/new; mkdir .config/SamplePLYR/new; tar -C .config/SamplePLYR/new -xz; cd .config/SamplePLYR; for b in ${beats[*]}; do rm -rf samples/\$b; mv new/\$b samples/; done; rmdir new"
got=$(there "cd .config/SamplePLYR/samples && find ${beats[*]} -type f -name '*.wav' | wc -l" </dev/null | tr -d ' ')
[ "$got" = "$sent" ] || { echo "error: $sent samples were sent and $got are there" >&2; exit 1; }
echo "DONE: $sent samples on the box. Press Look again in SamplePLYR."
