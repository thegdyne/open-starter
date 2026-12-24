#!/usr/bin/env bash
# Takes one change from this repo into every plugin made from it, as a new patch version, ready to test and package.
#
#   scripts/roll-out.sh <commit or first..last> [plugin...]     try it: says which plugins it fits, changes nothing
#   scripts/roll-out.sh --push <commit or first..last> [plugin...]   makes the branches and pushes them
#   note="Lighter on Linux" scripts/roll-out.sh ...   what the plugins' changelogs say, if not the commit's first line
#
# Only that change goes, not the whole library, so nothing else in a released plugin moves (its sound, say). Each plugin
# gets it on <its name>-next, from its main, with its patch version one up and [package] in the message, so
# scripts/auto-test.sh tests it and makes its files. The plugins are the repos in ~/src that auto-test.sh knows, or those
# named (hold-music). It works in copies of its own, so nothing you have checked out moves. One it doesn't fit is left as
# it is and said. Docs, the changelog and the example plugin don't go.
set -euo pipefail
cd "$(dirname "$0")/.."
push=""
[ "${1:-}" != --push ] || { push=1; shift; }
[ $# -gt 0 ] || { sed -n '2,/^set /p' "$0" | sed '$d; s/^# \{0,1\}//'; exit 2; }
range="$1"; shift
[[ "$range" == *..* ]] || range="$range^..$range"
first=$(git rev-parse --verify "${range%%..*}^{commit}") last=$(git rev-parse --verify "${range##*..}^{commit}")
what=$(git log -1 --format=%s "$last")
if [ $# -gt 0 ]; then plugins=("$@")
else
    plugins=()
    while IFS= read -r name; do plugins+=("$name"); done < <(sed -n 's/^others=(\(.*\))$/\1/p' scripts/auto-test.sh | grep -o '"[^"]*"' | tr -d '"' | tr '[:upper:] ' '[:lower:]-')
fi
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
git diff --binary "$first" "$last" -- source scripts packaging ':!source/capsules' ':!source/library/*/sketch' ':!scripts/roll-out.sh' > "$work/change.patch"
[ -s "$work/change.patch" ] || { echo "error: nothing in $range that plugins share" >&2; exit 1; }
status=0
for plugin in "${plugins[@]}"; do
    repo="$HOME/src/$plugin" copy="$work/$plugin"
    [ -e "$repo/.git" ] || { echo "$plugin: isn't in ~/src, left out"; continue; }
    git -C "$repo" fetch -q --prune origin
    if git -C "$repo" rev-parse -q --verify "origin/$plugin-next" >/dev/null && [ "$(git -C "$repo" rev-list --count "origin/main..origin/$plugin-next")" != 0 ]; then
        echo "$plugin: $plugin-next has work of its own that isn't on main, left out"; status=1; continue
    fi
    git clone -q --no-checkout "$repo" "$copy"
    git -C "$copy" fetch -q "$repo" "+refs/remotes/origin/*:refs/remotes/home/*"
    git -C "$copy" fetch -q "$PWD" "$last"   # the change's own files, for a three way merge
    git -C "$copy" switch -q -c "$plugin-next" home/main
    # Files the plugin's older library doesn't have aren't given to it.
    skip=()
    while IFS= read -r file; do
        [ -e "$copy/$file" ] || ! git cat-file -e "$first:$file" 2>/dev/null || skip+=("--exclude=$file")
    done < <(git diff --name-only "$first" "$last")
    if ! git -C "$copy" apply --3way --index ${skip[@]+"${skip[@]}"} "$work/change.patch" >"$work/said" 2>&1; then
        echo "$plugin: DOESN'T FIT: $(git -C "$copy" diff --name-only --diff-filter=U | tr '\n' ' ')$(grep '^error' "$work/said" | head -2 || true)"
        status=1; continue
    fi
    version=$(tr -d '[:space:]' < "$copy/VERSION")
    next="${version%.*}.$((${version##*.} + 1))"
    # A main that is past its last release is already the next version.
    git -C "$copy" ls-remote --exit-code --tags "$(git -C "$repo" remote get-url origin)" "v$version" >/dev/null 2>&1 || next="$version"
    echo "$next" > "$copy/VERSION"
    # Everything else a release has its version in, and the script that makes the Mac zip where an older one hasn't got it.
    sed -i.bak -e "s/^VERSION=\"$version\"/VERSION=\"$next\"/" -e "s/version=\"\${1:-$version}\"/version=\"\${1:-$next}\"/" "$copy/scripts/install-mac.sh"
    sed -i.bak -E "s/${plugin}_${version//./\\.}(-[0-9]+)?_amd64/${plugin}_${next}_amd64/g; s/${plugin}-${version//./\\.}-vst3/${plugin}-${next}-vst3/g" "$copy/README.md"
    rm -f "$copy/scripts/install-mac.sh.bak" "$copy/README.md.bak"
    [ -e "$copy/scripts/package-mac.sh" ] || cp scripts/package-mac.sh "$copy/scripts/"
    if [ "$next" != "$version" ]; then
        awk -v head="## $next" -v what="- ${note:-$what}" '
            !done && /^## Unreleased/ { print head; print ""; print what; done = 1; getline; if ($0 != "") print; next }
            !done && /^## / { print head; print ""; print what; print ""; done = 1 }
            { print }' "$copy/CHANGELOG.md" > "$work/changelog" && cp "$work/changelog" "$copy/CHANGELOG.md"
    fi
    git -C "$copy" add -A
    git -C "$copy" -c user.name="$(git config user.name || echo roll-out)" -c user.email="$(git config user.email || echo roll-out@localhost)" \
        commit -q -m "$next: $what [package]" -m "From open-starter $(git rev-parse --short "$last"), by scripts/roll-out.sh."
    if [ -n "$push" ]; then
        # Not forced: main has all of the last round's branch (looked at above), so this only adds to it.
        git -C "$copy" push -q "$(git -C "$repo" remote get-url origin)" "HEAD:refs/heads/$plugin-next" && echo "$plugin: $version to $next, pushed to $plugin-next"
    else echo "$plugin: fits, $version to $next"; fi
done
exit "$status"
