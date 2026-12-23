#!/usr/bin/env bash
#
# Builds the macOS release zip on this Mac, Apple Silicon and Intel, as .github/workflows/build_and_test.yml does, and
# checks what is in it. The build leaves that same version installed. It publishes nothing.
#
# Usage: scripts/package-mac.sh [folder to put it in: the Desktop]

set -euo pipefail

main() {
    [ "$(uname -s)" = "Darwin" ] || { echo "error: this script only runs on macOS" >&2; exit 1; }
    PATH="$PATH:/opt/local/bin:/opt/homebrew/bin:/usr/local/bin"
    cd "$(dirname "$0")/.."
    source scripts/identity.sh
    local version to zip out build=Builds/package kind binary
    version=$(tr -d '[:space:]' < VERSION)
    to="${1:-$HOME/Desktop}"
    zip="$to/$PRODUCT_NAME-$version-macOS.zip"
    ! grep -q "debugLog = true" source/capsules/*/Capsule.h || { echo "error: the debug log is on" >&2; exit 1; }
    grep -q "^VERSION=\"$version\"" scripts/install-mac.sh || { echo "error: scripts/install-mac.sh has another version" >&2; exit 1; }

    cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64"
    cmake --build "$build" --target Pamplejuce_AU Pamplejuce_VST3 Pamplejuce_Standalone
    out="$build/Pamplejuce_artefacts/Release"
    rm -rf "$build/zip" "$zip"
    mkdir -p "$build/zip"
    for kind in "AU/$PRODUCT_NAME.component" "VST3/$PRODUCT_NAME.vst3" "Standalone/$PRODUCT_NAME.app"; do
        mkdir -p "$build/zip/$(dirname "$kind")"
        ditto "$out/$kind" "$build/zip/$kind"
        codesign --force --deep --sign - "$build/zip/$kind"
        codesign --verify --deep "$build/zip/$kind"
        binary="$build/zip/$kind/Contents/MacOS/$PRODUCT_NAME"
        case "$(lipo -archs "$binary")" in "x86_64 arm64" | "arm64 x86_64") ;; *) false ;; esac || { echo "error: $kind isn't for both kinds of Mac" >&2; exit 1; }
    done
    (cd "$build/zip" && zip -qry "$zip" .)
    echo "PACKAGED: $zip, $(du -h "$zip" | cut -f1), $(shasum -a 256 "$zip" | cut -d' ' -f1)"
}

main "$@"
