# OmniPlay for iOS: status and scope

**Milestone 1 (done, in CI):** `omniplay_core` (library scanning, system table, libretro host, settings, patches, cheats) and SDL3 compile for the iOS simulator (`ios-core` job in `.github/workflows/build.yml`).

**Goal (decided):** every console OmniPlay supports that can run on an iPhone. Not every system can:

| Works on iOS (interpreter / software cores, bundled in the app) | Cannot run on a stock iPhone |
|---|---|
| NES, SNES, Game Boy / Color / Advance, Mega Drive / Master System / Game Gear, PC Engine, PS1 (interpreter core), Atari 2600 / 7800 / Lynx, Neo Geo Pocket, WonderSwan, Virtual Boy, MSX, ColecoVision, Vectrex, 3DO (slow), Neo Geo | PS2, PSP, PS3, N64 (needs a dynamic recompiler for full speed), GameCube / Wii, Dreamcast, Saturn, 3DS, Wii U, Xbox / Xbox 360, MS-DOS at full speed |

Reasons: iOS forbids downloaded code (cores cannot be fetched from the buildbot and loaded; they must be built for iOS and bundled) and forbids JIT without special entitlements. The heavy systems stay on Windows, Linux, macOS and Android.

**Status (2026-12-23)**
- Done: the whole app compiles and links for the iOS simulator in CI (`ios-core` job): OpenGL ES path shared with Android, bundled-core loading from `<app>/Frameworks`, games folder in Documents (Files app), `ios/Info.plist.in`, `tools/ios-cores.sh` (fetches the iOS builds of 16 cores for a device build).
- Not verified: the app has not been started on a simulator or an iPhone (no Mac available here), so the screen, touch overlay and a loaded core are untested.

**Next steps**
1. Run it on the simulator/iPhone and fix what shows (window/GL context, touch overlay, audio).
2. Device build: `bash tools/ios-cores.sh`, sign with an Apple developer account (or AltStore), install.
3. A GitHub Actions artifact with the unsigned simulator `.app`, then a signed IPA when an Apple account exists.