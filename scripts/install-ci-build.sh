#!/usr/bin/env bash
#
# Install a CI build of the plugin on this Mac and validate the AU.
#
# Usage:
#   scripts/install-ci-build.sh             newest green build of main
#   scripts/install-ci-build.sh 12          newest green build of PR #12
#   scripts/install-ci-build.sh my-branch   newest green build of a branch
#   scripts/install-ci-build.sh 47899336180 a specific workflow run id
#
# Safe to re-run: every run downloads into a fresh temp dir and replaces any
# previous install of the same plugin. Exits non-zero if anything fails,
# including auval.
#
# Needs: macOS, the GitHub CLI (gh) signed in. Set CI_REPO=owner/name to use
# another copy of the repo.

set -euo pipefail

# The GitHub repo whose CI builds to install, as owner/name. Set it when the plugin has its
# own repo.
REPO="${CI_REPO:-thegdyne/roostin-vampires}"
[ "$REPO" != "OWNER/REPO" ] || { echo "Set REPO in scripts/install-ci-build.sh (or CI_REPO=owner/name)" >&2; exit 1; }
WORKFLOW="build_and_test.yml"
ARTIFACT_SUFFIX="-macOS.zip"
AU_DIR="$HOME/Library/Audio/Plug-Ins/Components"
VST3_DIR="$HOME/Library/Audio/Plug-Ins/VST3"
PLISTBUDDY=/usr/libexec/PlistBuddy

usage() {
    cat <<'USAGE'
Usage: install-ci-build.sh [PR number | branch | run id]
  (none)        newest green build of main
  12            newest green build of PR #12
  my-branch     newest green build of a branch
  47899336180   a specific workflow run id
USAGE
}

say() { printf '==> %s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }

[ "$(uname -s)" = "Darwin" ] || die "this script installs AU/VST3 plugins and only runs on macOS"
command -v gh >/dev/null 2>&1 || die "the GitHub CLI is missing: brew install gh, then gh auth login"
for cmd in unzip ditto xattr auval; do
    command -v "$cmd" >/dev/null 2>&1 || die "'$cmd' not found"
done
[ -x "$PLISTBUDDY" ] || die "$PLISTBUDDY not found"
gh auth status >/dev/null 2>&1 || die "gh is not signed in: run 'gh auth login'"

# Count unexpired macOS zip artifacts on a run (docs-only runs have none).
artifact_count() {
    gh api "repos/$REPO/actions/runs/$1/artifacts" \
        --jq "[.artifacts[] | select(.expired == false and (.name | endswith(\"$ARTIFACT_SUFFIX\")))] | length"
}

# Newest successful run on a branch that actually produced a macOS build.
newest_run_on_branch() {
    local branch="$1" ids id
    ids=$(gh api -X GET "repos/$REPO/actions/workflows/$WORKFLOW/runs" \
        -f branch="$branch" -f status=success -f per_page=30 \
        --jq '.workflow_runs[].id')
    for id in $ids; do
        if [ "$(artifact_count "$id")" -gt 0 ]; then
            echo "$id"
            return 0
        fi
    done
    return 1
}

main() {
# ---- Pick the run ---------------------------------------------------------

target="${1:-main}"
case "$target" in
    -h|--help)
        usage
        return 0
        ;;
esac

if [[ "$target" =~ ^[0-9]+$ ]] && [ "$target" -ge 100000 ]; then
    run_id="$target"
    [ "$(artifact_count "$run_id")" -gt 0 ] || die "run $run_id has no macOS build (still running, failed, docs-only, or expired)"
else
    if [[ "$target" =~ ^#?[0-9]+$ ]]; then
        pr="${target#\#}"
        branch=$(gh api "repos/$REPO/pulls/$pr" --jq '.head.ref') || die "PR #$pr not found in $REPO"
        say "PR #$pr is branch '$branch'"
    else
        branch="$target"
    fi
    run_id=$(newest_run_on_branch "$branch") || die "no successful build with a macOS artifact on '$branch' (docs-only changes don't build)"
fi

gh api "repos/$REPO/actions/runs/$run_id" \
    --jq '"==> Run \(.id): \(.head_branch) @ \(.head_sha[0:7]), \(.event), \(.created_at)\n    \(.display_title)\n    \(.html_url)"'

# ---- Download and unpack --------------------------------------------------

work=$(mktemp -d "${TMPDIR:-/tmp}/plugin-ci.XXXXXX")
keep_work=1
cleanup() {
    if [ "$keep_work" -eq 0 ]; then rm -rf "$work"; else echo "Files kept in $work" >&2; fi
}
trap cleanup EXIT

say "Downloading into $work"
gh run download "$run_id" --repo "$REPO" --pattern "*$ARTIFACT_SUFFIX" --dir "$work/download"

# The artifact unpacks to a folder named like the zip, holding the zip itself.
mkdir -p "$work/unpacked"
found_zip=0
while IFS= read -r -d '' zip; do
    unzip -oq "$zip" -d "$work/unpacked"
    found_zip=1
done < <(find "$work/download" -type f -name '*.zip' -print0)
[ "$found_zip" -eq 1 ] || die "the artifact held no zip file"

find_one() { # $1 = bundle extension
    local hits
    hits=$(find "$work/unpacked" -maxdepth 4 -type d -name "*.$1" -prune -print)
    [ -n "$hits" ] || return 1
    [ "$(printf '%s\n' "$hits" | wc -l)" -eq 1 ] || die "more than one .$1 in the build: $hits"
    printf '%s\n' "$hits"
}

au_src=$(find_one component) || die "no .component in the build"
vst3_src=$(find_one vst3) || vst3_src=""

# ---- Install --------------------------------------------------------------

install_bundle() { # $1 = source bundle, $2 = destination folder
    local dest
    dest="$2/$(basename "$1")"
    mkdir -p "$2"
    rm -rf "$dest"
    ditto "$1" "$dest"
    xattr -dr com.apple.quarantine "$dest" 2>/dev/null || true
    say "Installed $dest"
}

install_bundle "$au_src" "$AU_DIR"
if [ -n "$vst3_src" ]; then
    install_bundle "$vst3_src" "$VST3_DIR"
else
    say "No VST3 in this build, skipped"
fi

# ---- Validate the AU ------------------------------------------------------

plist="$AU_DIR/$(basename "$au_src")/Contents/Info.plist"
au_type=$("$PLISTBUDDY" -c "Print :AudioComponents:0:type" "$plist")
au_subtype=$("$PLISTBUDDY" -c "Print :AudioComponents:0:subtype" "$plist")
au_manu=$("$PLISTBUDDY" -c "Print :AudioComponents:0:manufacturer" "$plist")
say "AU codes: $au_type $au_subtype $au_manu"

# Make macOS rescan the plugin folders.
killall -9 AudioComponentRegistrar 2>/dev/null || true
registered=0
for i in 1 2 3 4 5 6 7 8 9 10; do
    # No pipe here: with pipefail, "auval -a | grep -q" fails whenever grep
    # matches early and auval dies of SIGPIPE on a long plugin list.
    au_list=$(auval -a 2>/dev/null || true)
    if [[ "$au_list" == *"$au_type $au_subtype $au_manu"* ]]; then
        registered=1
        break
    fi
    say "Waiting for the AU to register ($i)"
    sleep 2
done
[ "$registered" -eq 1 ] || die "the AU did not register"

say "Running auval"
log="$work/auval.log"
if auval -strict -v "$au_type" "$au_subtype" "$au_manu" >"$log" 2>&1 && grep -q "AU VALIDATION SUCCEEDED" "$log"; then
    tail -n 3 "$log"
    keep_work=0
    say "PASS: $(basename "$au_src") from run $run_id is installed and validated. Restart Logic (or rescan in Plug-in Manager) to pick it up."
else
    tail -n 40 "$log"
    die "auval FAILED. Full log: $log"
fi
}

# Everything runs from here, so piping the script into bash is safe.
main "$@"
