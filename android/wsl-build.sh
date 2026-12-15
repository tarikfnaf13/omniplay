#!/bin/bash
# Builds the Android APK inside WSL (Ubuntu): Google's servers are reachable from there, and the Linux
# Android SDK + NDK r28c (from the MuZeMuLaToR buildozer setup) are reused. Usage (from Windows):
#   wsl -u root -- bash /mnt/c/.../OmniPlay-Native/android/wsl-build.sh [debug|release]
set -euo pipefail
KIND="${1:-debug}"
SRC="$(cd "$(dirname "$0")/.." && pwd)"
WORK=/root/omniplay-native            # build from a Linux copy: much faster than /mnt/c
command -v ninja >/dev/null || apt-get install -y ninja-build >/dev/null
command -v rsync >/dev/null || apt-get install -y rsync >/dev/null
rsync -a --delete --exclude build/ --exclude android/app/build/ --exclude android/.gradle/ --exclude android/app/.cxx/ \
      --exclude android/local.properties "$SRC/" "$WORK/"
export ANDROID_HOME=/root/.buildozer/android/platform/android-sdk
export ANDROID_NDK_HOME=/root/.buildozer/android/platform/android-ndk-r28c
export OMNIPLAY_CMAKE_VERSION="$(cmake --version | head -1 | awk '{print $3}')"
cd "$WORK/android"
printf 'sdk.dir=%s\ncmake.dir=%s\n' "$ANDROID_HOME" "$(dirname "$(dirname "$(command -v cmake)")")" > local.properties
sed -i 's/\r$//' gradlew
chmod +x gradlew
TASK="assemble${KIND^}"
./gradlew --no-daemon -q "$TASK"
APK=$(ls app/build/outputs/apk/"$KIND"/*.apk | head -1)
cp "$APK" "$SRC/android/OmniPlay-Native-$KIND.apk"
ls -la "$SRC/android/OmniPlay-Native-$KIND.apk"
