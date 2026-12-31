#!/usr/bin/env bash
#
# Tests the plugins on this Mac, or one of them on a Linux workstation, by itself. Start it once and leave it: it watches the branches below, and tests what is
# new. What happened goes to the branch test-results, a file each, where Claude reads it. No Logic, nothing on GitHub's
# machines. Ctrl-C stops it. A newer version of itself, once it has passed, takes over from it.
#
#   each plugin   <its name>-next          built, unit tested, installed and played (hold-music-next, spectral-five-next):
#                                          this one, and every other one that is in ~/src
#   open-starter  starter-next             built and unit tested: the library, before it goes to main
#   open-starter  main                     the test host: its tests proved, then the other plugins played as installed
#
# A plugin is watched once it is in ~/src under its own name (~/src/hold-music). On Linux it is only this plugin, in the build container: built, unit tested, and its Standalone opened for 16 seconds to see
# how much of the processor the panel and the sound take (scripts/weight.sh). Its result is <its name>-linux.txt.
#
# Usage: scripts/auto-test.sh           keeps going
#        scripts/auto-test.sh --once    one round
#
# It works in folders of its own (~/src/<its name>-auto, ~/src/open-starter-auto), so nothing you have checked out moves.
# scripts/prove.txt: a commit with the new tests but not the fixes, then the tests that must fail on it, one a line:
# unit tests, or play tests after "play: " (that commit is then built and installed, and the newest put back after).

set -uo pipefail

home="${AUTO_TEST_HOME:-$(cd "$(dirname "$0")/.." && pwd)}"   # the results go to its test-results, whichever plugin they are of
starter_branch=starter-next
host_branch=main
starter="$HOME/src/open-starter-next-auto"
host="$HOME/src/open-starter-auto"
host_passed=""

# The plugins on this machine: the names of the repos in ~/src that are made with the library, each in a folder of its own name
# (hold-music). So a new one is found as soon as it is cloned. scripts/roll-out.sh asks for them with --plugins.
plugins() {
    local at name
    for at in "$HOME"/src/*/; do
        [ -e "$at.git" ] && [ -e "${at}source/library/rumination-lab/page/lab.js" ] || continue
        name=$(sed -n 's/^set(PRODUCT_NAME "\(.*\)")$/\1/p' "${at}CMakeLists.txt" 2>/dev/null | head -n 1)
        [ -n "$name" ] && [ "$(basename "$at")" = "$(printf '%s' "$name" | tr '[:upper:] ' '[:lower:]-')" ] && printf '%s\n' "$name"
    done
}

plugin() {   # its repo: the one the rounds below are of
    repo="$1"
    product=$(sed -n 's/^set(PRODUCT_NAME "\(.*\)")$/\1/p' "$repo/CMakeLists.txt" 2>/dev/null | head -n 1)
    capsule=$(sed -n 's/^set(CAPSULE_DIR "${CMAKE_CURRENT_SOURCE_DIR}\/\(.*\)")$/\1/p' "$repo/CMakeLists.txt" 2>/dev/null | head -n 1)
    [ -n "$product" ] && [ -n "$capsule" ] || return 1
    slug=$(printf '%s' "$product" | tr '[:upper:] ' '[:lower:]-')
    branch="$slug-next"
    work="$HOME/src/$slug-auto"
    log="$work.log"
}
[ "${1:-}" != --plugins ] || { plugins; exit 0; }
plugin "$home" || { echo "error: no PRODUCT_NAME or CAPSULE_DIR in $home/CMakeLists.txt" >&2; exit 1; }

say() { printf '==> %s\n' "$*" | tee -a "$log"; }

folder() {   # its repo, the folder, what to check out there
    [ -d "$2" ] || git -C "$1" worktree add --detach "$2" "$3" >>"$log" 2>&1 || return 1
    git -C "$2" checkout --force --detach "$3" >>"$log" 2>&1 && git -C "$2" submodule update --init --recursive >>"$log" 2>&1
}

unit_tests() {   # the folder
    (cd "$1" && cmake -S . -B Builds/local -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build Builds/local --target Tests) >>"$log" 2>&1
}

played() {   # the plugin's name, where to put what is heard, then more for the host
    local plugin="$HOME/Library/Audio/Plug-Ins/Components/$1.component" out="$2" player
    shift 2
    player=$(find "$host/Builds/play-test" -type f -name PlayTest -perm -u+x | head -n 1)
    rm -rf "$out"
    mkdir -p "$out"
    "$player" "$plugin" --out "$out" "$@"
}

test_host() {
    folder "$HOME/src/open-starter" "$host" "origin/$host_branch" || return 1
    (cd "$host" && cmake -S tools/play-test -B Builds/play-test -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build Builds/play-test --target PlayTest) >>"$log" 2>&1
}

wait_for_logic() {
    while pgrep -xq "Logic Pro"; do say "Logic is open: waiting for it to be quit before installing"; sleep 60; done
}

prove() {   # the new tests fail without the fixes
    local list="$work/scripts/prove.txt" commit name names=() plays=() good=0 comma='\,'
    [ -f "$list" ] || return 0
    [ "$(cat "$work.proved" 2>/dev/null)" != "$(cat "$list")" ] || return 0
    commit=$(head -n 1 "$list")
    while IFS= read -r name; do
        case "$name" in "") ;; "play: "*) plays+=("${name#play: }") ;; *) names+=("$name") ;; esac
    done < <(tail -n +2 "$list")
    cp "$list" "$work.list"
    rm -rf "$work.scripts"
    mkdir -p "$work.scripts"
    cp "$work/$capsule/playtests"/*.txt "$work.scripts/" 2>/dev/null
    local all=$((${#names[@]} + ${#plays[@]}))
    say "Checking that the $all new tests fail without the fixes ($commit)"
    folder "$repo" "$work" "$commit" && unit_tests "$work" || { say "PROVE: couldn't build $commit"; return 0; }
    for name in ${names[@]+"${names[@]}"}; do
        "$work/Builds/local/Tests" "${name//,/$comma}" >"$work.one" 2>&1   # a comma would be two names to Catch2
        cat "$work.one" >>"$log"
        if grep -q "test cases*:.*failed" "$work.one"; then good=$((good + 1))
        else say "PROVE: doesn't fail without the fix, so it proves nothing: $name"; fi
    done
    if [ "${#plays[@]}" -gt 0 ]; then
        wait_for_logic
        if (cd "$work" && scripts/build-local.sh) >>"$log" 2>&1; then
            printf '%s\n' "${plays[@]}" > "$work.only"
            played "$product" "$work.heard" --only "$work.only" "$work.scripts"/*.txt >"$work.one" 2>&1
            cat "$work.one" >>"$log"
            for name in "${plays[@]}"; do
                if grep -qxF "FAIL  $name" "$work.one"; then good=$((good + 1))
                else
                    say "PROVE: doesn't fail without the fix, so it proves nothing: $name"
                    grep -E "^        note: " "$work.one" | tee -a "$log"
                fi
            done
        else say "PROVE: couldn't build the plugin at $commit"; fi
    fi
    say "PROVE: $good of $all fail without the fixes, as they should"
    [ "$good" != "$all" ] || cp "$work.list" "$work.proved"
}

round() {   # the commit
    folder "$repo" "$work" "$1" || { say "FAILED: couldn't check out $1"; return 1; }
    say "Building the test host"
    test_host || { say "FAILED: the test host doesn't build"; return 1; }
    prove
    folder "$repo" "$work" "$1" || { say "FAILED: couldn't check out $1"; return 1; }
    say "Building the unit tests"
    unit_tests "$work" || { say "FAILED: it doesn't build"; return 1; }
    say "Unit tests"
    (cd "$work" && Builds/local/Tests) 2>&1 | tee -a "$log" | tail -n 3
    [ "${PIPESTATUS[0]}" = 0 ] || { say "FAILED: unit tests"; return 1; }
    (cd "$work" && Builds/local/Tests "[.write-controls-doc]") >>"$log" 2>&1
    if git -C "$work" diff --quiet -- docs/CONTROLS.md; then say "docs/CONTROLS.md is up to date"
    else
        say "docs/CONTROLS.md is out of date. It should be:"
        cat "$work/docs/CONTROLS.md" >>"$log"
        say "End of docs/CONTROLS.md"
    fi
    wait_for_logic
    say "Building and installing the plugin"
    (cd "$work" && scripts/build-local.sh) >>"$log" 2>&1 || { say "FAILED: the plugin's build or auval"; return 1; }
    rm -rf "$HOME/Library/Caches/AudioUnitCache"
    say "Play tests"
    "$host/scripts/test-plugin.sh" "$work" 2>&1 | tee -a "$log" | grep -E "^FAIL|^ +[a-z]+\.txt:|passed|Send this"
    [ "${PIPESTATUS[0]}" = 0 ] || { say "FAILED: play tests"; return 1; }
    # A commit that says [package] gets its release zip made as well, on the Desktop.
    if git -C "$work" log -1 --format=%B | grep -qF "[package]"; then
        say "Making the release zip"
        (cd "$work" && scripts/package-mac.sh) 2>&1 | tee -a "$log" | grep -E "PACKAGED|error:"
        [ "${PIPESTATUS[0]}" = 0 ] || { say "FAILED: the release zip"; return 1; }
    fi
    say "ALL PASSED: $(git -C "$work" log -1 --format='%h %s')"
}

starter_round() {   # the commit
    folder "$HOME/src/open-starter" "$starter" "$1" || { say "FAILED: couldn't check out $1"; return 1; }
    say "Building the library's unit tests"
    unit_tests "$starter" || { say "FAILED: it doesn't build"; return 1; }
    say "Unit tests"
    (cd "$starter" && Builds/local/Tests) 2>&1 | tee -a "$log" | tail -n 3
    [ "${PIPESTATUS[0]}" = 0 ] || { say "FAILED: unit tests"; return 1; }
    say "ALL PASSED: $(git -C "$starter" log -1 --format='%h %s')"
}

exceptions() {   # a plugin's name: what its play tests say of the plugin itself (not saved, loudest), without the tests, which are its own round's
    # From its newest tested commit, in git: the folder in ~/src can be on any branch.
    local slug at from capsule file
    slug=$(printf '%s' "$1" | tr '[:upper:] ' '[:lower:]-')
    at="$HOME/src/$slug"
    from="origin/$slug-next"
    git -C "$at" rev-parse -q --verify "$from" >/dev/null || from=origin/main
    capsule=$(git -C "$at" show "$from:CMakeLists.txt" 2>/dev/null | sed -n 's/^set(CAPSULE_DIR "${CMAKE_CURRENT_SOURCE_DIR}\/\(.*\)")$/\1/p' | head -n 1)
    [ -n "$capsule" ] || return 0
    git -C "$at" ls-tree --name-only "$from" "$capsule/playtests/" 2>/dev/null | grep '\.txt$' | while IFS= read -r file; do
        git -C "$at" show "$from:$file" | awk '
            { sub(/\r$/, ""); low = tolower($0) }
            low ~ /^[ \t]*test / { test = 1 }
            low ~ /^[ \t]*not saved / || (! test && low ~ /^[ \t]*loudest /)'
    done
}

host_round() {   # the commit
    local name status=0
    say "Building the test host"
    test_host || { say "FAILED: the test host doesn't build"; return 1; }
    say "Proving its tests"
    played "$product" "$work.heard" --prove 2>&1 | tee -a "$log" | grep -E "PROVED|MISSED"
    [ "${PIPESTATUS[0]}" = 0 ] || status=1
    # The others are told, not judged: what they fail is a finding for their own lists.
    while IFS= read -r name; do
        [ "$name" != "$product" ] || continue
        [ -d "$HOME/Library/Audio/Plug-Ins/Components/$name.component" ] || { say "$name isn't installed"; continue; }
        say "Playing $name as installed"
        exceptions "$name" > "$work.exceptions.txt"
        played "$name" "$work.heard" "$work.exceptions.txt" </dev/null 2>&1 | tee -a "$log" | grep -E "^FAIL|^        [^n]|passed"
    done < <(plugins)
    [ "$status" = 0 ] || { say "FAILED: a test of the test host's catches nothing"; return 1; }
    host_passed=1
    say "ALL PASSED: $(git -C "$host" log -1 --format='%h %s')"
}

linux_folder() {   # the commit. A copy of the repo, not a worktree: the container sees only the folder itself, and the build asks git its date
    [ -d "$work" ] || git clone --no-checkout "$repo" "$work" >>"$log" 2>&1 || return 1
    git -C "$work" fetch -q "$repo" "+refs/remotes/origin/*:refs/remotes/home/*" >>"$log" 2>&1 &&
        git -C "$work" checkout --force --detach "$1" >>"$log" 2>&1 && git -C "$work" submodule update --init --recursive >>"$log" 2>&1
}

linux_round() {   # the commit
    linux_folder "$1" || { say "FAILED: couldn't check out $1"; return 1; }
    say "Building the unit tests, in the container"
    (cd "$work" && scripts/run-in-container.sh scripts/container/cmake-build.sh build-linux Release Tests) >>"$log" 2>&1 || { say "FAILED: it doesn't build"; return 1; }
    say "Unit tests"
    (cd "$work" && scripts/run-in-container.sh ./build-linux/Tests) 2>&1 | tee -a "$log" | tail -n 4
    [ "${PIPESTATUS[0]}" = 0 ] || { say "FAILED: unit tests"; return 1; }
    say "Building the .deb and the VST3"
    (cd "$work" && scripts/release.sh) >>"$log" 2>&1 || { say "FAILED: the release build"; return 1; }
    if [ -x "$work/scripts/weight.sh" ]; then
        say "How heavy it is: it opens for half a minute and plays itself, silently. Leave its window in view"
        (cd "$work" && scripts/weight.sh) 2>&1 | tee -a "$log"
        [ "${PIPESTATUS[0]}" = 0 ] || { say "FAILED: too heavy, or it didn't run"; return 1; }
    fi
    # A commit that says [package] gets its .deb and VST3 put on the Desktop.
    if git -C "$work" log -1 --format=%B | grep -qF "[package]"; then
        local version; version=$(tr -d '[:space:]' < "$work/VERSION")
        mkdir -p "$HOME/Desktop"
        for file in "$work/build-linux-release/deb/${slug}_${version}_amd64.deb" "$work/build-linux-release/$slug-$version-vst3-linux.tar.gz"; do
            cp "$file" "$HOME/Desktop/" || { say "FAILED: no $(basename "$file")"; return 1; }
            say "PACKAGED: $(cd "$HOME/Desktop" && sha256sum "$(basename "$file")")"
        done
    fi
    say "ALL PASSED: $(git -C "$work" log -1 --format='%h %s')"
}

publish() {   # what it is of: its log goes to test-results as <that>.txt, without touching any folder
    local blob tree commit parent
    git -C "$home" fetch -q origin "+refs/heads/test-results:refs/remotes/origin/test-results" 2>/dev/null
    parent=$(git -C "$home" rev-parse -q --verify refs/remotes/origin/test-results)
    # The branch is public: no home folder or user name in it.
    blob=$(tail -c 400000 "$log" | LC_ALL=C sed -e "s#$HOME#~#g" -e "s#$(id -un)#user#g" | git -C "$home" hash-object -w --stdin) || return 1
    tree=$({
        [ -z "$parent" ] || git -C "$home" ls-tree "$parent" | awk -F '\t' -v gone="$1.txt" '$2 != gone && $2 != "latest.txt"'
        printf '100644 blob %s\t%s.txt\n' "$blob" "$1"
    } | git -C "$home" mktree) || return 1
    commit=$(git -C "$home" commit-tree "$tree" ${parent:+-p "$parent"} -m "$1: $(grep -E '^==> (ALL PASSED|FAILED)' "$log" | tail -n 1 | cut -c5- | cut -c1-80) [skip ci]") || return 1
    git -C "$home" push -q origin "$commit:refs/heads/test-results"
}

main() {
    local linux=""
    case "$(uname -s)" in
        Linux) linux=1
               command -v podman >/dev/null || { echo "error: needs podman (docs/LINUX.md)" >&2; exit 1; }
               [ -n "${DISPLAY:-}" ] || systemctl --user show-environment 2>/dev/null | grep -q '^DISPLAY=' || { echo "error: no screen to open the plugin on: log in to this machine's desktop first" >&2; exit 1; } ;;
        Darwin) ;;
        *) echo "error: this script runs on macOS and Linux" >&2; exit 1 ;;
    esac
    PATH="$PATH:/opt/local/bin:/opt/homebrew/bin:/usr/local/bin"
    # One at a time on a machine, whichever plugin it was started from: they use the same folders. A newer version taking over
    # is the same process, so it passes.
    local running="$HOME/src/.auto-test.pid" other_one
    other_one=$(cat "$running" 2>/dev/null)
    if [ -n "$other_one" ] && [ "$other_one" != "$$" ] && ps -o command= -p "$other_one" 2>/dev/null | grep -q auto; then
        echo "error: it is already running, in another window (process $other_one). Leave that one, or stop it first: kill $other_one" >&2; exit 1
    fi
    echo "$$" > "$running"
    local now="" tested="${AUTO_TESTED:-}" once="${1:-}" name other newer all=("$home") mine="$product"
    everyone() {   # looked for again each time round, so a new plugin needs no restart
        all=("$home")
        [ -z "$linux" ] || return 0
        while IFS= read -r name; do
            [ "$name" = "$mine" ] || all+=("$HOME/src/$(printf '%s' "$name" | tr '[:upper:] ' '[:lower:]-')")
        done < <(plugins)
    }
    everyone
    # one: what it is of, its repo, its branch, its round. Tests its newest commit if that hasn't been.
    one() {
        now=$(git -C "$2" rev-parse -q --short=7 --verify "origin/$3") || return 0
        case " $tested " in *" $1:$now "*) return 0 ;; esac
        tested="$tested $1:$now"
        : > "$log"
        say "$1 $now, $(date '+%d %b %H:%M')"
        "$4" "$now"
        # Twice, as the other machine may have sent its own just then.
        if publish "$1" || { sleep 5; publish "$1"; }; then echo "==> Sent to Claude."
        else cp "$log" "$work.$1.log"; echo "==> Couldn't push the result. It is in $work.$1.log: send that."; fi
    }
    if [ -n "$linux" ]; then echo "Watching $product. Leave this open. Ctrl-C stops it."
    else echo "Watching ${#all[@]} plugins. Leave this open. Ctrl-C stops it."; fi
    while true; do
        everyone
        for other in "${all[@]}"; do git -C "$other" fetch -q origin 2>/dev/null; done
        if [ -n "$linux" ]; then one "$slug-linux" "$repo" "$branch" linux_round
        else
            git -C "$HOME/src/open-starter" fetch -q origin 2>/dev/null
            one open-starter "$HOME/src/open-starter" "$starter_branch" starter_round
            for other in "${all[@]}"; do
                plugin "$other" || continue
                one "$slug" "$repo" "$branch" round
            done
            plugin "$home"
            one test-host "$HOME/src/open-starter" "$host_branch" host_round
        fi
        [ "$once" != "--once" ] || return 0
        # Started from a plugin, the newer version is that plugin's. Started from open-starter, it is main's.
        newer="$work/scripts/auto-test.sh"
        [ -f "$newer" ] || [ -z "$host_passed" ] || newer="$host/scripts/auto-test.sh"
        if grep -q "^main" "$newer" 2>/dev/null && ! cmp -s "$newer" "${BASH_SOURCE[0]}"; then
            cp "$newer" "$work.sh"
            echo "==> A newer version of this script takes over."
            AUTO_TEST_HOME="$home" AUTO_TESTED="$tested" exec bash "$work.sh"
        fi
        sleep 20
    done
}

main "$@"
