#!/usr/bin/env bash
# Builds one format of the plugin for Linux and puts it in user synth's plug-in folder on the synth box. For trying a
# build: a release goes through synth-payload. Run it on the Linux workstation, over ssh or not. It doesn't restart Bitwig.
#
#   scripts/to-synth.sh            the CLAP
#   scripts/to-synth.sh vst3       the VST3
#
# SYNTH_BOX: where, if not synth@synth (the ssh alias, as user synth: no password on the box is needed).
set -euo pipefail
cd "$(dirname "$0")/.."
[ "$(uname -s)" = Linux ] || { echo "error: run this on the Linux workstation" >&2; exit 1; }
source scripts/identity.sh
FORMAT="${1:-clap}"
case "$FORMAT" in
    clap) TARGET=Pamplejuce_CLAP KIND=CLAP ;;
    vst3) TARGET=Pamplejuce_VST3 KIND=VST3 ;;
    *) echo "usage: scripts/to-synth.sh [clap|vst3]" >&2; exit 2 ;;
esac
BOX="${SYNTH_BOX:-synth@synth}"
scripts/run-in-container.sh scripts/container/cmake-build.sh build-linux Release "$TARGET"
FOLDER="build-linux/Pamplejuce_artefacts/Release/$KIND"
NAME="$PRODUCT_NAME.$FORMAT"
[ -e "$FOLDER/$NAME" ] || { echo "error: no $FOLDER/$NAME" >&2; exit 1; }
sums() { find "$NAME" -type f -exec sha256sum {} + | sort -k 2; }
tar -C "$FOLDER" -cz "$NAME" | ssh "$BOX" "mkdir -p ~/.$FORMAT && rm -rf ~/.$FORMAT/'$NAME' && tar -C ~/.$FORMAT -xz"
HERE=$(cd "$FOLDER" && sums)
THERE=$(ssh "$BOX" "cd ~/.$FORMAT && find '$NAME' -type f -exec sha256sum {} + | sort -k 2")
[ "$HERE" = "$THERE" ] || { echo "error: what is on the box is not this build" >&2; exit 1; }
echo "INSTALLED: $NAME, $(git log -1 --format='%h %s'), in ~/.$FORMAT on the box"
