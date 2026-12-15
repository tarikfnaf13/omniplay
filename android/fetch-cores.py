"""Downloads the libretro cores OmniPlay bundles in the Android app (libretro buildbot, nightly) into
app/cores/<abi>/lib<core>_libretro_android.so, the folder Gradle packages as native libraries.
Run: python fetch-cores.py   (re-run to update; existing files are replaced)"""
import io
import sys
import urllib.request
import zipfile
from pathlib import Path

CORES = ["fceumm", "snes9x", "gambatte", "mgba", "genesis_plus_gx", "mednafen_pce_fast", "pcsx_rearmed"]
ABIS = ["arm64-v8a", "armeabi-v7a", "x86_64"]
URL = "https://buildbot.libretro.com/nightly/android/latest/{abi}/{core}_libretro_android.so.zip"
OUT = Path(__file__).resolve().parent / "app" / "cores"

for abi in ABIS:
    (OUT / abi).mkdir(parents=True, exist_ok=True)
    for core in CORES:
        name = f"{core}_libretro_android.so"
        blob = urllib.request.urlopen(URL.format(abi=abi, core=core), timeout=300).read()
        data = zipfile.ZipFile(io.BytesIO(blob)).read(name)
        (OUT / abi / ("lib" + name)).write_bytes(data)  # jniLibs need the "lib" prefix
        print(f"{abi:10} {name:40} {len(data) / 1048576:6.1f} MB")
sys.exit(0)
