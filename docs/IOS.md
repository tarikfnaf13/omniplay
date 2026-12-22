# OmniPlay for iOS: status and scope

**Milestone 1 (done, in CI):** `omniplay_core` (library scanning, system table, libretro host, settings, patches, cheats) and SDL3 compile for the iOS simulator (`ios-core` job in `.github/workflows/build.yml`).

**Goal (decided):** every console OmniPlay supports that can run on an iPhone. Not every system can:

| Works on iOS (interpreter / software cores, bundled in the app) | Cannot run on a stock iPhone |
|---|---|
| NES, SNES, Game Boy / Color / Advance, Mega Drive / Master System / Game Gear, PC Engine, PS1 (interpreter core), Atari 2600 / 7800 / Lynx, Neo Geo Pocket, WonderSwan, Virtual Boy, MSX, ColecoVision, Vectrex, 3DO (slow), Neo Geo | PS2, PSP, PS3, N64 (needs a dynamic recompiler for full speed), GameCube / Wii, Dreamcast, Saturn, 3DS, Wii U, Xbox / Xbox 360, MS-DOS at full speed |

Reasons: iOS forbids downloaded code (cores cannot be fetched from the buildbot and loaded; they must be built for iOS and bundled) and forbids JIT without special entitlements. The heavy systems stay on Windows, Linux, macOS and Android.

**Next steps**
1. iOS platform layer: `platform.hpp` flags, document picker for games, downloads through NSURLSession (no libcurl), shared touch overlay.
2. Build the listed cores as static libraries for iOS in CI and link them in (libretro cores built with the iOS toolchain).
3. App target (Xcode project from CMake), unsigned simulator build in CI, signed device build with the owner's Apple developer account or AltStore.
