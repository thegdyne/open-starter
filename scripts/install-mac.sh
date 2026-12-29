#!/usr/bin/env bash
# Installs a release of the plugin on this Mac. It needs no copy of the repo:
#
#   curl -fsSL https://raw.githubusercontent.com/<REPO>/main/scripts/install-mac.sh | bash
#
# It downloads the macOS zip from GitHub Releases, copies the AU and the VST3 into
# ~/Library/Audio/Plug-Ins, and checks the AU with auval. For another version, end the line with
# `bash -s -- 1.0.1`.
#
# The build is unsigned. curl does not mark its downloads as quarantined, so macOS lets the
# plug-ins load; the quarantine flag is cleared anyway, in case the files came another way.
set -euo pipefail

# The GitHub repo that publishes this plugin's releases, as owner/name, and what CMakeLists.txt and
# VERSION say, written out because the script runs on its own. Set VERSION for each release.
REPO="thegdyne/roostin-vampires"
PRODUCT_NAME="Roostin Vampires"
VERSION="0.1.0"
AU_CODES="aumf RsVp Rmlb"   # type, plugin, manufacturer

main() {
    local name="$PRODUCT_NAME" version="${1:-$VERSION}" dest="$HOME/Library/Audio/Plug-Ins" au vst3
    # GitHub Releases turns the spaces in an asset's name into dots.
    local url="https://github.com/${REPO}/releases/download/v${version}/${name// /.}-${version}-macOS.zip"
    [[ "$REPO" != "OWNER/REPO" ]] || { echo "Set REPO in scripts/install-mac.sh to the repo that publishes releases" >&2; exit 1; }
    [[ "$(uname -s)" == "Darwin" ]] || { echo "This installs the Mac version only" >&2; exit 1; }
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT

    echo "Downloading $url"
    curl -fL --progress-bar -o "$tmp/release.zip" "$url"
    curl -fsSL -o "$tmp/SHA256SUMS" "${url%/*}/SHA256SUMS"
    want=$(awk -v f="${url##*/}" '$2 == f || $2 == "*"f {print $1}' "$tmp/SHA256SUMS")
    have=$(shasum -a 256 "$tmp/release.zip" | awk '{print $1}')
    [[ -n "$want" && "$want" == "$have" ]] || { echo "Checksum mismatch: the download is not the released file. Nothing was installed." >&2; exit 1; }
    echo "Checksum OK"
    unzip -q "$tmp/release.zip" -d "$tmp/release"
    au=$(find "$tmp/release" -type d -name "$name.component" -print -quit)
    vst3=$(find "$tmp/release" -type d -name "$name.vst3" -print -quit)
    [[ -n "$au" && -n "$vst3" ]] || { echo "The zip has no $name.component or $name.vst3" >&2; exit 1; }

    mkdir -p "$dest/Components" "$dest/VST3"
    rm -rf "$dest/Components/$name.component" "$dest/VST3/$name.vst3"
    ditto "$au" "$dest/Components/$name.component"
    ditto "$vst3" "$dest/VST3/$name.vst3"
    xattr -dr com.apple.quarantine "$dest/Components/$name.component" "$dest/VST3/$name.vst3" 2>/dev/null || true
    echo "Installed in $dest/Components and $dest/VST3"

    # Make macOS rescan Audio Units, then validate.
    killall -9 AudioComponentRegistrar 2>/dev/null || true
    auval -v $AU_CODES
    echo "Done. Quit and reopen your DAW."
}

main "$@"
