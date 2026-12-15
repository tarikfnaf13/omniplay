#!/bin/bash
# Builds and tests the Linux version (Ubuntu/Debian; also used from WSL on Windows):
#   bash tools/linux-build.sh            -> build/unix/bin/OmniPlayNative + tests
#   bash tools/linux-build.sh package    -> also dist/OmniPlay-<version>-linux-x86_64.tar.gz
set -euo pipefail
SRC="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${OMNIPLAY_WORK:-$SRC}"
if [ "$WORK" != "$SRC" ]; then  # WSL: build from a Linux copy, much faster than /mnt/c
  command -v rsync >/dev/null || apt-get install -y rsync >/dev/null
  rsync -a --delete --exclude build/ --exclude android/ --exclude installer/Output/ "$SRC/" "$WORK/"
fi
if command -v apt-get >/dev/null && [ "$(id -u)" = 0 ]; then
  apt-get update -q >/dev/null
  apt-get install -y -q build-essential ninja-build pkg-config libgl1-mesa-dev libegl1-mesa-dev libx11-dev libxext-dev \
    libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxtst-dev libwayland-dev libxkbcommon-dev wayland-protocols \
    libasound2-dev libpulse-dev libdbus-1-dev libudev-dev libcurl4-openssl-dev >/dev/null
fi
cd "$WORK"
cmake --preset unix-release >/dev/null
cmake --build --preset unix-release
# The real-core test boots FCEUmm: fetch the Linux build once (libretro buildbot).
if [ ! -f build/unix/cores/fceumm_libretro.so ]; then
  mkdir -p build/unix/cores
  python3 -c "import io,urllib.request,zipfile; z=zipfile.ZipFile(io.BytesIO(urllib.request.urlopen('https://buildbot.libretro.com/nightly/linux/x86_64/latest/fceumm_libretro.so.zip').read())); open('build/unix/cores/fceumm_libretro.so','wb').write(z.read('fceumm_libretro.so'))"
fi
OMNIPLAY_CORES="$PWD/build/unix/cores" ./build/unix/bin/omniplay_tests
if [ "${1:-}" = package ]; then
  VER=$(grep -oP 'project\(OmniPlayNative VERSION \K[0-9.]+' CMakeLists.txt)
  OUT="$WORK/dist/OmniPlay"
  rm -rf "$WORK/dist" && mkdir -p "$OUT"/{saves,states,cheats,system,cores}
  cp build/unix/bin/OmniPlayNative "$OUT/omniplay"
  cp -L build/unix/bin/libSDL3.so.0 "$OUT/"
  cp -r build/unix/bin/assets LICENSE "$OUT/"
  cp tools/omniplay.desktop "$OUT/"
  (cd "$WORK/dist" && tar czf "OmniPlay-$VER-linux-x86_64.tar.gz" OmniPlay)
  ls -la "$WORK/dist"
  if [ "$WORK" != "$SRC" ]; then
    mkdir -p "$SRC/dist" && cp "$WORK/dist/"*.tar.gz "$SRC/dist/"
  fi
fi
