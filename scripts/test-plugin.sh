#!/usr/bin/env bash
#
# Tests a plugin on this Mac from end to end: builds it, runs its tests and auval, then plays it in a test host as a DAW
# would (docs/PLAYTESTS.md). Anything that fails is played again at normal speed with the debug log on, and it all goes
# in one zip on the Desktop. It changes no code.
#
# Usage:
#   scripts/test-plugin.sh                      this repo's plugin, built with the debug log
#   scripts/test-plugin.sh --installed          as it is installed now: nothing built but the test host
#   scripts/test-plugin.sh ~/src/bad-channel    another repo's plugin, as it is installed now

set -euo pipefail

say() { printf '==> %s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 2; }

main() {
    [ "$(uname -s)" = "Darwin" ] || die "this script only runs on macOS"
    PATH="$PATH:/opt/local/bin:/opt/homebrew/bin:/usr/local/bin"

    local here repo="" installed=0 arg
    here="$(cd "$(dirname "$0")/.." && pwd)"
    for arg in "$@"; do
        case "$arg" in
            --installed) installed=1 ;;
            -*) die "no option $arg" ;;
            *) [ -z "$repo" ] || die "one plugin at a time"; repo="$(cd "$arg" && pwd)" ;;
        esac
    done
    [ -n "$repo" ] || repo="$here"
    [ "$repo" = "$here" ] || installed=1
    [ -f "$repo/CMakeLists.txt" ] || die "no plugin in $repo"

    local product capsule slug
    product=$(sed -n 's/^set(PRODUCT_NAME "\(.*\)")$/\1/p' "$repo/CMakeLists.txt" | head -n 1)
    capsule=$(sed -n 's/^set(CAPSULE_DIR "${CMAKE_CURRENT_SOURCE_DIR}\/\(.*\)")$/\1/p' "$repo/CMakeLists.txt" | head -n 1)
    [ -n "$product" ] || die "no PRODUCT_NAME in $repo/CMakeLists.txt"
    slug=$(printf '%s' "$product" | tr '[:upper:] ' '[:lower:]-')

    cd "$here"
    git submodule update --init --recursive
    if [ "$installed" = 0 ]; then
        scripts/build-local.sh --debug
        say "Running the tests"
        cmake --build Builds/local-debug --target Tests
        ./Builds/local-debug/Tests
    fi

    say "Building the test host"
    cmake -S tools/play-test -B Builds/play-test -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null
    cmake --build Builds/play-test --target PlayTest
    local host
    host=$(find Builds/play-test -type f -name PlayTest -perm -u+x | head -n 1)
    [ -n "$host" ] || die "the test host didn't build"

    local plugin="$HOME/Library/Audio/Plug-Ins/Components/$product.component"
    [ -d "$plugin" ] || die "$product isn't installed ($plugin)"
    local scripts=() file
    for file in "$repo/$capsule/playtests"/*.txt; do
        [ -f "$file" ] && scripts+=("$file")
    done

    local name results status=0
    name="$slug-play-tests-$(date +%Y%m%d-%H%M%S)"
    results="$here/Builds/play-test-results/$name"
    mkdir -p "$results"
    say "Playing $product, installed $(date -r "$plugin/Contents/MacOS/$product" '+%d %b %H:%M'), ${#scripts[@]} script(s) of its own"
    "$host" "$plugin" --out "$results" ${scripts[@]+"${scripts[@]}"} || status=$?
    [ "$status" != 0 ] || { say "ALL PASSED"; return 0; }
    [ "$status" = 1 ] || say "The plugin or the test host stopped during the last test named above."

    # Again, for the log. A plugin built without it (or one that has stopped the host) has none, and that is fine.
    local folder="$HOME/Desktop/plugin-debug"   # source/engine/DebugLog.cpp
    if [ "$status" = 1 ] && [ ! -e "$folder" ]; then
        say "Playing what failed again, at normal speed, for the log"
        mkdir "$folder" "$results/again"
        "$host" "$plugin" --out "$results/again" --normal-speed --only "$results/failed.txt" ${scripts[@]+"${scripts[@]}"} >/dev/null || true
        mv "$folder" "$results/logs"
        rm -rf "$results/again"
        rmdir "$results/logs" 2>/dev/null || true
    fi
    [ ${#scripts[@]} = 0 ] || cp "${scripts[@]}" "$results/"
    (cd "$results/.." && zip -qr "$HOME/Desktop/$name.zip" "$name")
    say "Send this: $HOME/Desktop/$name.zip"
    return 1
}

main "$@"
