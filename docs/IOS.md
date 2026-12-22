# OmniPlay for iOS: status

**Milestone 1 (in CI):** `omniplay_core` (library scanning, system table, libretro host, settings, patches, cheats) and SDL3 compile for the iOS simulator
(`ios-core` job in `.github/workflows/build.yml`).

**What iOS does not allow, and what it means for the design**
- No downloaded code: libretro cores cannot be fetched from the buildbot and loaded at run time like on the other platforms. Cores have to be built
  for iOS and bundled inside the app (static libraries or signed frameworks).
- No JIT: only interpreter and software-rendering cores are realistic (NES, SNES, Game Boy family, Mega Drive, PC Engine, PS1 with a recompiler-free core...).
  PS2, GameCube/Wii, 3DS, PS3 and later systems will not run on a stock iPhone.
- Signing: a development build needs an Apple developer account; AltStore/sideloading works without the App Store.

**Next:** an iOS platform layer (`platform.hpp` flags, file picker, download through NSURLSession instead of libcurl, touch overlay is shared with Android),
then a static build of a first set of cores.
