"""Downloads the libretro cores OmniPlay bundles in the Android app (libretro buildbot, nightly) into
app/cores/<abi>/lib<core>_libretro_android.so, the folder Gradle packages as native libraries.
Run: python fetch-cores.py   (re-run to update; existing files are replaced)"""
import io
import sys
import urllib.request
import zipfile
from pathlib import Path

ABIS = ["arm64-v8a", "armeabi-v7a", "x86_64"]
# core -> ABIs it is bundled for. PSP stays off x86_64 (emulators only) to keep the APK small; the 3DS core
# (Citra) exists for 64-bit ARM only and needs OpenGL ES 3.2.
CORES = {c: ABIS for c in ["fceumm", "snes9x", "gambatte", "mgba", "genesis_plus_gx", "mednafen_pce_fast", "pcsx_rearmed",
                           "melondsds"]}
# The consoles added in OmniPlay 1.2.5. The heavy ones (GameCube / Wii, Dreamcast, Saturn) are 64-bit ARM only: 32-bit TV
# sticks are far too slow for them, and it keeps the APK small.
ARM = ["arm64-v8a", "armeabi-v7a"]
CORES.update({c: ABIS for c in ["picodrive", "stella", "prosystem", "handy", "mednafen_ngp", "mednafen_wswan", "mednafen_vb",
                                "opera", "gearcoleco", "vecx"]})
CORES.update({c: ARM for c in ["mupen64plus_next_gles3", "virtualjaguar", "fbneo", "dosbox_pure"]})
CORES.update({c: ["arm64-v8a"] for c in ["dolphin", "flycast", "mednafen_saturn"]})
CORES["ppsspp"] = ["arm64-v8a", "armeabi-v7a"]
CORES["citra"] = ["arm64-v8a"]
# PPSSPP's font / firmware pack, unpacked by the app into its system folder on the first PSP game.
SYSTEM_PACKS = {"PPSSPP.zip": "https://buildbot.libretro.com/assets/system/PPSSPP.zip"}
FILES = Path(__file__).resolve().parent / "app" / "core-files" / "system"
URL = "https://buildbot.libretro.com/nightly/android/latest/{abi}/{core}_libretro_android.so.zip"
OUT = Path(__file__).resolve().parent / "app" / "cores"

for abi in ABIS:
    (OUT / abi).mkdir(parents=True, exist_ok=True)
    for core in [c for c, abis in CORES.items() if abi in abis]:
        name = f"{core}_libretro_android.so"
        blob = urllib.request.urlopen(URL.format(abi=abi, core=core), timeout=300).read()
        data = zipfile.ZipFile(io.BytesIO(blob)).read(name)
        (OUT / abi / ("lib" + name)).write_bytes(data)  # jniLibs need the "lib" prefix
        print(f"{abi:10} {name:40} {len(data) / 1048576:6.1f} MB")
FILES.mkdir(parents=True, exist_ok=True)
for name, url in SYSTEM_PACKS.items():
    blob = urllib.request.urlopen(url, timeout=300).read()
    (FILES / name).write_bytes(blob)
    print(f"system     {name:40} {len(blob) / 1048576:6.1f} MB")
sys.exit(0)
