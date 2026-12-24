#!/usr/bin/env bash
# Publishes plugins that have passed: the Mac zip, the .deb, the Linux VST3 and their checksums, on GitHub. Run it on the Mac.
#
#   LINUX=<user>@<workstation> scripts/publish.sh <plugin>...      hold-music, say
#
# For each it needs: its branch release-<VERSION>, one commit of words (README, changelog) on top of its <name>-next; that
# <name>-next passed and packaged by auto-test.sh, with the zip on this Desktop; and the same commit built and
# weighed on the workstation by build-linux.sh. All of that is checked for every plugin before anything is published. What is published can't be changed,
# so a mistake after that is the next version. Safe to run again: what is already out is left alone.
set -euo pipefail

main() {
    [ "$(uname -s)" = Darwin ] || { echo "error: run this on the Mac" >&2; exit 1; }
    [ $# -gt 0 ] && [ -n "${LINUX:-}" ] || { echo "usage: LINUX=<user>@<workstation> scripts/publish.sh <plugin>..." >&2; exit 2; }
    PATH="$PATH:/opt/local/bin:/opt/homebrew/bin:/usr/local/bin"
    gh auth status >/dev/null 2>&1 || { echo "error: gh isn't logged in: gh auth login" >&2; exit 1; }
    local plugin repo name version product tested release zip sha log="" bad=0 todo=() out name_of others=()
    out=$(mktemp -d)
    trap "rm -rf '$out'" EXIT
    # A plugin's log is in the repo auto-test.sh was started from, whichever that was.
    while IFS= read -r name_of; do
        name_of="$HOME/src/$(printf '%s' "$name_of" | tr '[:upper:] ' '[:lower:]-')"
        git -C "$name_of" fetch -q origin "+refs/heads/test-results:refs/remotes/origin/test-results" 2>/dev/null && others+=("$name_of")
    done < <("$(dirname "$0")/auto-test.sh" --plugins)

    echo "Getting the Linux files from the workstation"
    # One connection for all of them, so a password is asked for once.
    ssh "$LINUX" "cd ~/src && for p in $*; do [ -e \$p-linux/build-linux-release/passed.txt ] || { echo \"\$p: not built and weighed there. Run scripts/build-linux.sh \$p on the workstation\" >&2; exit 1; }; done
        tar -cf - \$(for p in $*; do v=\$(tr -d '[:space:]' < \$p-linux/VERSION); echo \$p-linux/build-linux-release/passed.txt \$p-linux/build-linux-release/deb/\${p}_\${v}_amd64.deb \$p-linux/build-linux-release/\$p-\$v-vst3-linux.tar.gz; done)" > "$out/linux.tar"
    tar -xf "$out/linux.tar" -C "$out"

    for plugin in "$@"; do
        repo="$HOME/src/$plugin"
        wrong() { echo "$plugin: $*"; bad=1; }
        git -C "$repo" fetch -q --prune origin
        tested=$(git -C "$repo" rev-parse "origin/$plugin-next")
        version=$(git -C "$repo" show "$tested:VERSION" | tr -d '[:space:]')
        product=$(git -C "$repo" show "$tested:CMakeLists.txt" | sed -n 's/^set(PRODUCT_NAME "\(.*\)")$/\1/p' | head -n 1)
        if [ "$(gh release view "v$version" -R "thegdyne/$plugin" --json isDraft --jq .isDraft 2>/dev/null)" = false ]; then echo "$plugin: $version is out already"; continue; fi
        release=$(git -C "$repo" rev-parse -q --verify "origin/release-$version") || { wrong "no branch release-$version"; continue; }
        [ "$(git -C "$repo" rev-parse "$release^")" = "$tested" ] || { wrong "release-$version isn't the tested commit and one more"; continue; }
        [ -z "$(git -C "$repo" diff --name-only "$tested" "$release" | grep -v '\.md$' || true)" ] || { wrong "release-$version changes more than words"; continue; }
        git -C "$repo" merge-base --is-ancestor origin/main "$release" || { wrong "main has moved on"; continue; }
        for name_of in ${others[@]+"${others[@]}"}; do
            log=$(git -C "$name_of" show "origin/test-results:$plugin.txt" 2>/dev/null) || continue
            ! grep -q "^==> ALL PASSED: $(git -C "$repo" rev-parse --short=7 "$tested") " <<<"$log" || break
            log=""
        done
        [ -n "$log" ] || { wrong "no test log says ALL PASSED for $(git -C "$repo" rev-parse --short=7 "$tested")"; continue; }
        sha=$(sed -n 's/^PACKAGED: .*, \([0-9a-f]\{64\}\)$/\1/p' <<<"$log" | tail -n 1)
        zip="$HOME/Desktop/$product-$version-macOS.zip"
        [ -f "$zip" ] || { wrong "no $zip"; continue; }
        [ "$(shasum -a 256 "$zip" | cut -d' ' -f1)" = "$sha" ] || { wrong "the zip on the Desktop isn't the one that passed"; continue; }
        name="$out/$plugin-linux/build-linux-release"
        [ "$(cat "$name/passed.txt")" = "$tested" ] || { wrong "the workstation built another commit: run scripts/build-linux.sh $plugin there"; continue; }
        mkdir -p "$out/$plugin"
        cp "$zip" "$out/$plugin/${product// /.}-$version-macOS.zip"
        cp "$name/deb/${plugin}_${version}_amd64.deb" "$name/$plugin-$version-vst3-linux.tar.gz" "$out/$plugin/"
        (cd "$out/$plugin" && shasum -a 256 * > ../sums && mv ../sums SHA256SUMS)
        git -C "$repo" show "$release:CHANGELOG.md" | awk -v head="## $version" '$0 == head { on = 1; next } on && /^## / { exit } on' > "$out/$plugin.notes"
        [ -s "$out/$plugin.notes" ] || { wrong "nothing about $version in its changelog"; continue; }
        printf '%s\n' "$version" "$product" "$release" > "$out/$plugin.what"
        todo+=("$plugin")
        echo "$plugin: $version is ready"
    done
    [ "$bad" = 0 ] || { echo "Nothing has been published."; exit 1; }

    for plugin in ${todo[@]+"${todo[@]}"}; do
        { read -r version; read -r product; read -r release; } < "$out/$plugin.what"
        echo "Publishing $product $version"
        git -C "$HOME/src/$plugin" push -q origin "$release:refs/heads/main"
        # A draft left by a run that was cut short.
        if [ "$(gh release view "v$version" -R "thegdyne/$plugin" --json isDraft --jq .isDraft 2>/dev/null)" = true ]; then
            gh release delete "v$version" -R "thegdyne/$plugin" --yes >/dev/null
        fi
        gh release create "v$version" -R "thegdyne/$plugin" --draft --target "$release" --title "$product $version" --notes-file "$out/$plugin.notes" "$out/$plugin"/* >/dev/null
        [ "$(gh release view "v$version" -R "thegdyne/$plugin" --json assets --jq '.assets | length')" = 4 ] || { echo "error: $plugin's draft hasn't its 4 files. It isn't published; run this again" >&2; exit 1; }
        gh release edit "v$version" -R "thegdyne/$plugin" --draft=false --latest >/dev/null
        echo "PUBLISHED: https://github.com/thegdyne/$plugin/releases/tag/v$version"
    done
    echo "ALL PUBLISHED"
}

main "$@"
