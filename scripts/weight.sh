#!/usr/bin/env bash
# How much of one processor core the built Standalone takes while it runs: the panel, and the
# rest (the sound). Fails when either is over its limit. While it is weighed the app plays itself, silently, and turns its
# own knobs (source/standalone/Exercise.h): one weighed with nothing going on passed at 34% and took far more in use. Linux. It opens on the machine's own screen, over ssh too.
#
#   scripts/weight.sh                      the release build
#   BUILD=build-linux scripts/weight.sh    the dev build, when it has a Standalone
#   IDLE=1 scripts/weight.sh             with nothing playing, to compare. A pass that way is not a pass
#   PANEL_LIMIT=60 SOUND_LIMIT=30 are the limits, in percent of a core at its full speed
#
# A processor with little to do runs slower, and the same work is then a bigger part of its time. So each
# thread's time is counted at the speed its core was going, against the fastest that core goes.
#
# Over the limit is a fault to fix, not a limit to raise: a panel that takes a core takes it from the music.
# Leave its window in view and don't touch it: covered up, the panel isn't drawn.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/identity.sh
APP="${APP:-${BUILD:-build-linux-release}/Pamplejuce_artefacts/Release/Standalone/$PRODUCT_NAME}"
[ -x "$APP" ] || { echo "error: no Standalone at $APP: run scripts/release.sh" >&2; exit 1; }

# Over ssh there is no screen, so it opens on the desktop you are logged in to on that machine.
if [ -z "${DISPLAY:-}" ]; then
    while IFS= read -r line; do export "$line"; done < <(systemctl --user show-environment 2>/dev/null | grep -E '^(DISPLAY|XAUTHORITY)=')
    [ -n "${DISPLAY:-}" ] || { echo "error: no screen to open it on: log in to this machine's desktop first" >&2; exit 1; }
fi

HOW="playing, its knobs turning"
if [ "${IDLE:-0}" = 1 ]; then HOW="idle"
elif grep -q PLUGIN_EXERCISE "$APP"; then export PLUGIN_EXERCISE=1
else HOW="idle: it was built from an older starter, so it can't play itself. It takes more in use"; fi

"$APP" >/dev/null 2>&1 &
APP_PID=$!
trap 'kill "$APP_PID" 2>/dev/null || true' EXIT

python3 - "$APP_PID" "$(basename "$APP")" "${PANEL_LIMIT:-60}" "${SOUND_LIMIT:-30}" "$HOW" <<'PY'
import glob, os, sys, time
root, name, panel_limit, sound_limit = int(sys.argv[1]), sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
how = sys.argv[5]
SECONDS = 8 if how.startswith("idle") else 20   # two knobs every two seconds
TICK = os.sysconf("SC_CLK_TCK")

def read(path):
    try:
        with open(path) as f:
            return f.read()
    except OSError:
        return ""

def family():
    parents = {}
    for path in glob.glob("/proc/[0-9]*/stat"):
        text = read(path)
        if text:
            parents[int(text.split(" ", 1)[0])] = int(text.rsplit(")", 1)[1].split()[1])
    found, more = set(), {root}
    while more:
        found |= more
        more = {p for p, up in parents.items() if up in found} - found
    return found

def threads(pids):
    out = {}
    for pid in pids:
        process = read(f"/proc/{pid}/comm").strip()
        for path in glob.glob(f"/proc/{pid}/task/[0-9]*/stat"):
            text = read(path)
            if text:
                f = text.rsplit(")", 1)[1].split()
                out[path] = (process, text[text.index("(") + 1:text.rindex(")")], int(f[11]) + int(f[12]), int(f[36]))
    return out

def speed(core):   # of its fastest: 1 when the machine doesn't say
    at = f"/sys/devices/system/cpu/cpu{core}/cpufreq/"
    now, most = read(at + "scaling_cur_freq"), read(at + "cpuinfo_max_freq")
    return min(1.0, int(now) / int(most)) if now.strip() and most.strip() else 1.0

time.sleep(8)
def gone(pid):
    text = read(f"/proc/{pid}/stat")
    return not text or ") Z " in text

if gone(root):
    sys.exit("error: it closed by itself")
pids, used, plain = family(), {}, 0
panels = [p for p in pids if read(f"/proc/{p}/comm").startswith("WebKitWebProces")]
last, start = threads(pids), time.time()
while time.time() - start < SECONDS:
    time.sleep(0.2)
    now, speeds = threads(pids), {}
    for path, (process, thread, ticks, core) in now.items():
        spent = ticks - last[path][2] if path in last else 0
        if spent > 0:
            speeds.setdefault(core, speed(core))
            used[(process, thread)] = used.get((process, thread), 0) + spent * speeds[core]
            plain += spent
    last = now
    # Closed, crashed or hung part way: it would weigh next to nothing, and pass.
    if gone(root):
        sys.exit(f"error: it closed by itself after {time.time() - start:.0f} of {SECONDS} seconds, so this is no weight")
    if panels and all(gone(p) for p in panels):
        sys.exit(f"error: its panel died after {time.time() - start:.0f} of {SECONDS} seconds, so this is no weight")
scale = 100 / TICK / (time.time() - start)
panel = round(scale * sum(v for (process, _), v in used.items() if process.startswith("WebKit")))
sound = round(scale * sum(v for (process, _), v in used.items() if not process.startswith("WebKit")))
if not any(process.startswith("WebKit") for process, _ in used):
    sys.exit("error: no panel was running")
print(f"{name}: panel {panel}% of a core (limit {panel_limit}), sound {sound}% (limit {sound_limit})")
top = sorted(used.items(), key=lambda x: -x[1])[:6]
print(f"  {how}")
print("  most of it: " + ", ".join(f"{process} / {thread} {v * scale:.0f}%" for (process, thread), v in top if v * scale >= 1))
print(f"  the cores were going at {100 * sum(used.values()) / max(1, plain):.0f}% of full speed")
if panel > panel_limit or sound > sound_limit:
    print("TOO HEAVY")
    sys.exit(1)
print("light enough")
PY
