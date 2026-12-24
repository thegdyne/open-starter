#!/usr/bin/env bash
# What a plugin's panel costs in WebKitGTK 2.54 with no graphics card, as JUCE sets it up. After setup.sh, as root.
#
#   tools/panel-lab/run.sh <plugin repo> [js to run first] [css to add]
#
# HOST=sine-of-our-times.js puts that stand-in for the plugin behind the page, with everything on it moving. Without one the page
# runs as it does opened from disk (ForeHead Looper's moves by itself, the others are still).
set -euo pipefail
LAB="${LAB:-/opt/webkit-254}" here="$(cd "$(dirname "$0")" && pwd)" repo="$(cd "$1" && pwd)"
mkdir -p "$LAB/src/lab" "$LAB/src/plugin"
for pair in "$here:lab" "$repo:plugin"; do umount "$LAB/src/${pair##*:}" 2>/dev/null || true; mount --bind "${pair%:*}" "$LAB/src/${pair##*:}"; done
timeout 60 chroot "$LAB" /usr/bin/env -i PATH=/usr/bin:/bin HOME=/root LANG=C.UTF-8 WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 HOST="${HOST:-}" JS="${2:-}" CSS="${3:-}" \
    xvfb-run -a -s "-screen 0 1700x1200x24" python3 /src/lab/page.py /src/plugin 2>&1 | tail -1
