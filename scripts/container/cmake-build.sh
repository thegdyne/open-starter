#!/usr/bin/env bash
# Inside the build container only (scripts/run-in-container.sh runs it): configure and build.
#
#   scripts/container/cmake-build.sh <build dir> <Release|Debug> <target>...
#
# Link-time optimisation is off unless PLUGIN_LTO=ON (scripts/release.sh sets it).
#
# JUCE opens WebKit and GTK by their development file names, which exist only with the -dev
# packages; for the build the JUCE file uses the runtime names (.so.0), and it is put back
# afterwards so the submodule stays clean (docs/LINUX.md).
#
# JUCE also has the panel never use the graphics card. The build has it read
# PLUGIN_PANEL_GPU when the panel opens: 0 on demand, 1 always, anything else or unset never.
set -euo pipefail
cd "$(dirname "$0")/../.."
DIR="$1" TYPE="$2"
shift 2
WEB=JUCE/modules/juce_gui_extra/native/juce_WebBrowserComponent_linux.cpp
cp "$WEB" build-linux/.web.orig
trap 'cp build-linux/.web.orig "$WEB"; rm -f build-linux/.web.orig' EXIT
sed -i 's/"libgtk-3\.so"/"libgtk-3.so.0"/; s/"libglib-2\.0\.so"/"libglib-2.0.so.0"/; s/"libwebkit2gtk-4\.1\.so"/"libwebkit2gtk-4.1.so.0"/; s/"libjavascriptcoregtk-4\.1\.so"/"libjavascriptcoregtk-4.1.so.0"/; s/"libsoup-3\.0\.so"/"libsoup-3.0.so.0"/' "$WEB"
grep -q '"libwebkit2gtk-4.1.so.0"' "$WEB"
sed -i 's/^\( *\)webkitHadwareAccelerationPolicyNeverFlag);/\1[] { const char* v = std::getenv ("PLUGIN_PANEL_GPU"); return v != nullptr \&\& (v[0] == 0x30 || v[0] == 0x31) \&\& v[1] == 0 ? v[0] - 0x30 : webkitHadwareAccelerationPolicyNeverFlag; }());/' "$WEB"
grep -q 'PLUGIN_PANEL_GPU' "$WEB"
# What JUCE sends the panel through a pipe is cut short when a signal comes half way, and nothing after it is understood: the panel dies. All of it is sent.
perl -0pi -e 's/if \(bytesWritten != -1 \|\| errno != EINTR\)\s*break;\s*if \(bytesWritten >= 0\)\s*\{(\s*data \+= bytesWritten;\s*numBytes -= \(size_t\) bytesWritten;)\s*\}/if (bytesWritten == -1) { if (errno == EINTR) continue; break; }$1 if (numBytes == 0) break;/' "$WEB"
grep -q 'if (numBytes == 0) break;' "$WEB"
CC=clang CXX=clang++ cmake -B "$DIR" -G Ninja -DCMAKE_BUILD_TYPE="$TYPE" -DPLUGIN_LTO="${PLUGIN_LTO:-OFF}" -DPLUGIN_DEBUG_LOG=OFF \
    -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache . > /dev/null
cmake --build "$DIR" --target "$@"
