#!/bin/bash
# Builds the Android APK on Windows (Git Bash) with the SDK, NDK r28c, JDK 17 under AppData\Local\Android,
# and the CMake (3.24+) and Ninja found on PATH.
# The build runs in a copy at C:\Users\<user>\op-native: the NDK tools fail on paths with non-ASCII letters.
# Usage: bash android/win-build.sh [debug|release]
set -euo pipefail
KIND="${1:-debug}"; SRC="$(cd "$(dirname "$0")/.." && pwd)"; WORK="$HOME/op-native"; L="$(cygpath -m "$LOCALAPPDATA")/Android"
mkdir -p "$WORK"
MSYS2_ARG_CONV_EXCL='*' robocopy "$(cygpath -w "$SRC")" "$(cygpath -w "$WORK")" /MIR /NFL /NDL /NJH /NJS /NP /XD build .cxx .gradle .git test-ekran .kotlin /XF local.properties '*.apk' 'wsl-build.*' >/dev/null || [ $? -lt 8 ]
export JAVA_HOME="$L/jdk17" ANDROID_HOME="$L/Sdk" ANDROID_NDK_HOME="$L/Sdk/ndk/28.2.13676358"
CMAKE="$(where.exe cmake | head -1 | tr -d '\r')"; CMAKE_ROOT_DIR="$(cygpath -m "$(dirname "$(dirname "$(cygpath -u "$CMAKE")")")")"
export OMNIPLAY_CMAKE_VERSION="$("$CMAKE" --version | head -1 | awk '{print $3}')"
cd "$WORK/android"
printf 'sdk.dir=%s\ncmake.dir=%s\n' "${ANDROID_HOME/:/\\:}" "${CMAKE_ROOT_DIR/:/\\:}" > local.properties
[ -f keystore.properties ] && sed -i -E 's#=/mnt/([a-z])/#=\1:/#' keystore.properties
./gradlew.bat --no-daemon -q "assemble${KIND^}"
cp app/build/outputs/apk/"$KIND"/*.apk "$SRC/android/OmniPlay-Native-$KIND.apk"
ls -la "$SRC/android/OmniPlay-Native-$KIND.apk"
