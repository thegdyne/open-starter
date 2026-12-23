#!/usr/bin/env bash
#
# Records a play test of a debug build (scripts/build-local.sh --debug), any plugin's: the log each copy of it writes, and
# a picture of the screen it is on each time something happens, named for its line in the log. Ctrl-C ends it and puts one
# zip on the Desktop.
#
# Usage: scripts/debug-session.sh      then play, with the plugin's window open for pictures
#
# The log goes on with the window closed; the pictures don't. No sound is recorded.
# macOS asks once to let the terminal record the screen: System Settings, Privacy & Security, Screen & System Audio
# Recording. Everything on that screen is in the pictures.
#
# The zip holds logs/ (docs/ARCHITECTURE.md, Debug sessions), shots/ and events.csv, which ties one to the other.

set -uo pipefail

[ "$(uname -s)" = "Darwin" ] || { echo "error: this script only runs on macOS" >&2; exit 1; }

folder="$HOME/Desktop/plugin-debug"   # while it exists, debug builds log to it (source/engine/DebugLog.cpp)
every=15                              # seconds between pictures when nothing happens
settle=4                              # quarter seconds a knob can keep moving before it gets a picture anyway
root="$(mktemp -d)" || exit 1
work="$root/session"
mkdir -p "$work/shots"

if ! screencapture -x -t jpg "$work/test.jpg" 2>/dev/null || [ ! -s "$work/test.jpg" ]; then
    echo "error: can't take a picture. Allow the terminal in System Settings, Privacy & Security, Screen & System Audio Recording, then reopen it." >&2
    exit 1
fi
rm -f "$work/test.jpg"

if [ -e "$folder" ]; then
    if [ -f "$folder/session.pid" ] && kill -0 "$(cat "$folder/session.pid")" 2>/dev/null; then
        echo "error: a session is already being recorded" >&2
        exit 1
    fi
    mv "$folder" "$folder-unfinished-$(date +%Y%m%d-%H%M%S)" || exit 1
    echo "The last session was cut off. Its logs are on the Desktop, in plugin-debug-unfinished."
fi
mkdir "$folder" || exit 1
echo $$ > "$folder/session.pid"
echo "log,log_line,time_s,song_beat,what,picture" > "$work/events.csv"

# One of each of these for each log.
count=0
files=() rest=() columns=() plugins=() screens=() moved=() moving=() last=()
line=() seconds=() beat=()

shoot() {   # the screen ("x y width height"), the picture
    local x y w h
    if read -r x y w h <<< "$1" && [ -n "$h" ]; then
        screencapture -x -t jpg -R"$x,$y,$w,$h" "$2" 2>/dev/null
    fi
    [ -s "$2" ] || screencapture -x -t jpg "$2" 2>/dev/null
    sips -Z 1700 -s formatOptions 55 "$2" >/dev/null 2>&1
    return 0
}

found() {   # a plugin, its build number: says so, and warns if this repo makes that plugin and has another commit out
    echo "$1 found, build $2."
    local here product
    here="$(cd "$(dirname "$0")/.." && pwd)"
    product=$(sed -n 's/^set(PRODUCT_NAME "\(.*\)")$/\1/p' "$here/CMakeLists.txt" 2>/dev/null | head -n 1)
    [ "$product" = "$1" ] || return 0
    local now
    now=$(TZ=UTC0 git -C "$here" log -1 --date=format-local:%y%m%d.%H%M --format=%cd 2>/dev/null)
    [ -z "$now" ] || [ "$now" = "$2" ] || echo "WARNING: the commit checked out here is build $now. Is the DAW still running the old one? Build, then quit and reopen it."
}

find_logs() {
    local file i
    for file in "$folder"/*.csv; do
        [ -f "$file" ] || continue
        for ((i = 0; i < count; i++)); do
            [ "${files[i]}" = "$file" ] && continue 2
        done
        eval "exec $((10 + count))< \"\$file\"" || continue
        files[count]="$file" rest[count]="" columns[count]="" plugins[count]="" screens[count]="closed"
        moved[count]="" moving[count]=0 last[count]=0 line[count]="" seconds[count]="" beat[count]=""
        count=$((count + 1))
    done
}

# Reads what is new in log $1, and takes a picture if something happened.
read_log() {
    local i="$1" text name what="" knob=0 at k clock picture
    local cell names
    while true; do
        if ! IFS= read -r -u $((10 + i)) text; then
            rest[i]="${rest[i]}$text"   # a line not finished yet
            break
        fi
        text="${rest[i]}$text"
        rest[i]=""
        case "$text" in
            "# plugin: "*) plugins[i]="${text#\# plugin: }"; continue ;;
            "# build: "*) found "${plugins[i]}" "${text#\# build: }"; continue ;;
            "#"* | "") continue ;;
        esac
        set -f
        IFS=, cell=($text)
        if [ "${cell[0]}" = line ]; then
            # Where the columns this needs are, by name.
            columns[i]=""
            for name in line time_s song_beat row what now; do
                at=-1
                for ((k = 0; k < ${#cell[@]}; k++)); do
                    [ "${cell[k]}" = "$name" ] && { at=$k; break; }
                done
                columns[i]="${columns[i]} $at"
            done
            unset IFS
            set +f
            continue
        fi
        unset IFS
        names=(${columns[i]})
        set +f
        [ "${#names[@]}" = 6 ] || continue
        line[i]="${cell[${names[0]}]:-}"
        seconds[i]="${cell[${names[1]}]:-}"
        beat[i]="${cell[${names[2]}]:-}"
        name="${cell[${names[4]}]:-}"
        case "${cell[${names[3]}]:-}" in
            event)
                [ "$name" = window ] && screens[i]="${cell[${names[5]}]:-}"
                what="$what; $name=${cell[${names[5]}]:-}"
                ;;
            knob)
                knob=1
                case " ${moved[i]} " in *" $name "*) ;; *) moved[i]="${moved[i]} $name" ;; esac
                ;;
        esac
    done
    [ -n "${line[i]}" ] || return 0

    # A knob gets its picture once it is let be, or every second or so while it isn't.
    [ "$knob" = 0 ] || moving[i]=$((${moving[i]} + 1))
    clock=$(date +%s)
    if [ -z "$what" ]; then
        if [ -n "${moved[i]}" ]; then
            [ "$knob" = 0 ] || [ "${moving[i]}" -ge "$settle" ] || return 0
        elif [ $((clock - ${last[i]})) -ge "$every" ]; then
            what="; nothing"
        else
            return 0
        fi
    fi
    [ -z "${moved[i]}" ] || what="$what; moved${moved[i]}"
    moved[i]="" moving[i]=0 last[i]=$clock
    picture=""
    if [ "${screens[i]}" != closed ]; then
        picture=$(printf 'copy%d-line%07d.jpg' $((i + 1)) "${line[i]}")
        (sleep 0.3; shoot "${screens[i]}" "$work/shots/$picture") &   # once the screen shows it
    fi
    echo "$(basename "${files[i]}"),${line[i]},${seconds[i]},${beat[i]},${what#; },$picture" >> "$work/events.csv"
}

finish() {
    local i name="plugin"
    trap '' INT TERM HUP
    unset IFS
    set +f
    echo
    echo "Finishing..."
    for ((i = 0; i < count; i++)); do read_log "$i"; done
    wait
    mv "$folder" "$work/logs"
    sleep 1.5   # each copy of the plugin sees the folder is gone, and closes its log
    rm -f "$work/logs/session.pid"
    if [ "$count" = 0 ]; then
        echo "No log: no debug build was open. Build one with scripts/build-local.sh --debug, then reopen the DAW." >&2
        exit 1
    fi
    [ -z "${plugins[0]}" ] || name=$(printf '%s' "${plugins[0]}" | tr '[:upper:] ' '[:lower:]-')
    name="$name-session-$(date +%Y%m%d-%H%M%S)"
    mv "$work" "$root/$name"
    (cd "$root" && zip -qr "$HOME/Desktop/$name.zip" "$name") || { echo "error: no zip. Everything is in $root/$name" >&2; exit 1; }
    echo "$count log(s), $(($(wc -l < "$root/$name/events.csv") - 1)) moments, $(find "$root/$name/shots" -name '*.jpg' | wc -l | tr -d ' ') pictures, $(du -h "$HOME/Desktop/$name.zip" | cut -f1)"
    echo "Send this: $HOME/Desktop/$name.zip"
    rm -rf "$root"
    exit 0
}
trap finish INT TERM HUP

echo "Recording. Play, with the plugin's window open. To mark something wrong, flick any switch twice. Ctrl-C here to finish."
while true; do
    sleep 0.25
    find_logs
    for ((n = 0; n < count; n++)); do read_log "$n"; done
done
