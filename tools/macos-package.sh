#!/bin/bash
# Packages build/unix/bin/OmniPlay.app (after `cmake --build --preset unix-release` on a Mac) into
# dist/OmniPlay-<version>-macos-<arch>.zip, with the app icon made from assets/icon.png.
# The app is not signed by Apple: the first time, right-click OmniPlay → Open.
set -euo pipefail
ARCH="${1:-$(uname -m)}"
cd "$(dirname "$0")/.."
VER=$(sed -n 's/^project(OmniPlayNative VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
APP=build/unix/bin/OmniPlay.app
ICONSET=build/unix/omniplay.iconset
mkdir -p "$ICONSET"
for s in 16 32 128 256 512; do
  sips -z $s $s assets/icon.png --out "$ICONSET/icon_${s}x${s}.png" >/dev/null
  sips -z $((s * 2)) $((s * 2)) assets/icon.png --out "$ICONSET/icon_${s}x${s}@2x.png" >/dev/null
done
iconutil -c icns "$ICONSET" -o "$APP/Contents/Resources/omniplay.icns"
codesign --force --deep --sign - "$APP"   # ad-hoc signature: required to run on Apple Silicon
mkdir -p dist
ditto -c -k --keepParent "$APP" "dist/OmniPlay-$VER-macos-$ARCH.zip"
ls -la dist
