#!/usr/bin/env bash
# Builds plugins' Linux files on the workstation and weighs them, ready for scripts/publish.sh. Run it there, over ssh or not,
# with someone logged in to its desktop and the screen unlocked: each app opens for half a minute and plays itself, silently.
#
#   scripts/build-linux.sh <plugin>...     hold-music, say. A plugin new to this machine is cloned
#   scripts/build-linux.sh                 every plugin it has built before
#
# Each is built from its <name>-next in ~/src/<name>-linux, a folder nothing else uses. build-linux-release/passed.txt there says
# which commit the files are of, written only once they are built and light enough: publish.sh takes no others. What happened
# also goes to this repo's branch linux-results, a file each, where Claude reads it.
set -uo pipefail
cd "$(dirname "$0")/.."

main() {
    [ "$(uname -s)" = Linux ] || { echo "error: run this on the Linux workstation" >&2; exit 1; }
    local here="$PWD" owner plugin folder built version log text status=0 names=("$@")
    owner=$(git remote get-url origin | sed -E 's#^.*[:/]([^/]+/)[^/]+$#https://github.com/\1#')
    if [ $# = 0 ]; then for folder in "$HOME"/src/*-linux/; do [ -d "$folder/build-linux-release" ] && names+=("$(basename "$folder" -linux)"); done; fi
    [ ${#names[@]} -gt 0 ] || { echo "usage: scripts/build-linux.sh <plugin>..." >&2; exit 2; }
    for plugin in "${names[@]}"; do
        folder="$HOME/src/$plugin-linux" log="$HOME/src/$plugin-linux.log"
        built="$folder/build-linux-release/passed.txt"
        echo "== $plugin"
        rm -f "$built"
        if { [ -d "$folder" ] || git clone "$owner$plugin" "$folder"; } >"$log" 2>&1 && cd "$folder" && {
                git fetch origin "$plugin-next" && git checkout --force --detach FETCH_HEAD && git submodule update --init --recursive && scripts/release.sh; } >>"$log" 2>&1; then
            # This repo's own scale, so one that is older than it is weighed the same way.
            text=$(APP="$folder/build-linux-release/Pamplejuce_artefacts/Release/Standalone/$(source scripts/identity.sh && echo "$PRODUCT_NAME")" "$here/scripts/weight.sh" 2>&1)
            if [ $? = 0 ]; then git rev-parse HEAD > "$built"; else status=1; fi
        else
            text=$(echo "BUILD FAILED"; tail -n 5 "$log")
            status=1
        fi
        cd "$here" || exit 1
        text="$(git -C "$folder" log -1 --format='%h %s' 2>/dev/null)"$'\n'"$text"
        echo "$text"
        send "$plugin" "$text" || echo "(couldn't push that to linux-results: git push has to work on this machine)"
    done
    [ "$status" = 0 ] && echo "ALL READY" || echo "NOT ALL READY"
    return "$status"
}

send() {   # the plugin, what to say of it: onto linux-results, without touching any folder. No home folder or user name in it.
    local blob tree commit parent
    git fetch -q origin "+refs/heads/linux-results:refs/remotes/origin/linux-results" 2>/dev/null
    parent=$(git rev-parse -q --verify refs/remotes/origin/linux-results)
    blob=$(printf '%s\n' "$2" | sed -e "s#$HOME#~#g" -e "s#$(id -un)#user#g" | git hash-object -w --stdin) || return 1
    tree=$({
        [ -z "$parent" ] || git ls-tree "$parent" | awk -F '\t' -v gone="$1.txt" '$2 != gone'
        printf '100644 blob %s\t%s.txt\n' "$blob" "$1"
    } | git mktree) || return 1
    commit=$(git -c user.name=build-linux -c user.email=build-linux@localhost commit-tree "$tree" ${parent:+-p "$parent"} -m "$1: $(tail -n 1 <<<"$2" | cut -c1-60) [skip ci]") || return 1
    GIT_TERMINAL_PROMPT=0 git push -q origin "$commit:refs/heads/linux-results"
}

main "$@"
