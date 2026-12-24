#!/usr/bin/env bash
# For Claude's workspace (Ubuntu, as root), not for a plugin's machine: a copy of Ubuntu's next release in $LAB, with the
# WebKitGTK that Fedora has now (2.54). It draws far more for each change than 2.52, so a panel is measured in it.
set -euo pipefail
LAB="${LAB:-/opt/webkit-254}" SUITE="${SUITE:-tenacious}" FROM=http://archive.ubuntu.com/ubuntu
apt-get install -y -q debootstrap xvfb xauth >/dev/null
[ -e "/usr/share/debootstrap/scripts/$SUITE" ] || ln -s gutsy "/usr/share/debootstrap/scripts/$SUITE"
[ -d "$LAB/etc/apt" ] || debootstrap --variant=minbase --components=main,universe "$SUITE" "$LAB" "$FROM"
printf 'deb %s %s main universe\ndeb %s %s-proposed main universe\n' "$FROM" "$SUITE" "$FROM" "$SUITE" > "$LAB/etc/apt/sources.list"
printf 'Package: *\nPin: release a=%s-proposed\nPin-Priority: 100\n' "$SUITE" > "$LAB/etc/apt/preferences.d/proposed"
printf '#!/bin/sh\nexit 101\n' > "$LAB/usr/sbin/policy-rc.d"; chmod +x "$LAB/usr/sbin/policy-rc.d"
mkdir -p "$LAB/src"
for at in proc dev sys; do mountpoint -q "$LAB/$at" || mount --bind "/$at" "$LAB/$at"; done
chroot "$LAB" apt-get update -q >/dev/null
DEBIAN_FRONTEND=noninteractive chroot "$LAB" apt-get install -y -q --no-install-recommends -t "$SUITE-proposed" \
    libwebkit2gtk-4.1-0 gir1.2-webkit2-4.1 python3-gi xvfb xauth procps fonts-dejavu-core >/dev/null
echo "ready: tools/panel-lab/run.sh <plugin repo>"
