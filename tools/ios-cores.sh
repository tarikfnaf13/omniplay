#!/usr/bin/env bash
# Fetches the iOS builds of the libretro cores that make sense on an iPhone into ios-cores/ (they are bundled into the app: iOS cannot download code).
# Needs curl and unzip. The cores are device (arm64) builds: use them for a signed device build, not for the simulator.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p ios-cores
base=https://buildbot.libretro.com/nightly/apple/ios-arm64/latest
for core in fceumm snes9x gambatte mgba genesis_plus_gx mednafen_pce_fast pcsx_rearmed stella prosystem handy mednafen_ngp mednafen_wswan mednafen_vb bluemsx vecx fbneo; do
  if curl -fsSL -o "/tmp/$core.zip" "$base/${core}_libretro_ios.dylib.zip"; then unzip -o -q "/tmp/$core.zip" -d ios-cores; echo "ok   $core"; else echo "skip $core (not on the buildbot)"; fi
done
ls -1 ios-cores