#include "systems.hpp"
#include "platform.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace op {
namespace {

// Same colours as OmniPlay desktop (Python) and OmniPlay Mobil, so the three look alike.
constexpr std::array kSystems{
    SystemInfo{"NES", "Nintendo (NES / Famicom)", "Nintendo · 1983", "fceumm", {232, 72, 79}, {74, 13, 28}},
    SystemInfo{"SNES", "Super Nintendo", "Nintendo · 1990", "snes9x", {154, 108, 240}, {36, 18, 79}},
    SystemInfo{"GB", "Game Boy", "Nintendo · 1989", "gambatte", {143, 184, 74}, {29, 48, 11}},
    SystemInfo{"GBC", "Game Boy Color", "Nintendo · 1998", "gambatte", {60, 196, 176}, {12, 50, 56}},
    SystemInfo{"GBA", "Game Boy Advance", "Nintendo · 2001", "mgba", {106, 123, 255}, {23, 21, 87}},
    SystemInfo{"NDS", "Nintendo DS", "Nintendo · 2004", "melondsds", {214, 72, 96}, {56, 14, 26}},
    SystemInfo{"3DS", "Nintendo 3DS", "Nintendo · 2011", "azahar", {226, 58, 66}, {60, 10, 16}},
    SystemInfo{"MD", "Sega Mega Drive / Genesis", "Sega · 1988", "genesis_plus_gx", {106, 116, 140}, {13, 16, 25}},
    SystemInfo{"SMS", "Sega Master System", "Sega · 1985", "genesis_plus_gx", {224, 80, 74}, {51, 12, 14}},
    SystemInfo{"GG", "Sega Game Gear", "Sega · 1990", "genesis_plus_gx", {79, 96, 220}, {16, 19, 54}},
    SystemInfo{"PCE", "PC Engine / TurboGrafx-16", "NEC · 1987", "mednafen_pce_fast", {240, 154, 58}, {64, 26, 5}},
    SystemInfo{"PS1", "PlayStation", "Sony · 1994", "mednafen_psx", {135, 148, 178}, {22, 27, 41}},
    SystemInfo{"PS2", "PlayStation 2", "Sony · 2000", "pcsx2", {60, 110, 230}, {10, 20, 60}},
    SystemInfo{"PSP", "PlayStation Portable", "Sony · 2004", "ppsspp", {96, 110, 150}, {16, 20, 36}},
    // No libretro core exists for PS3: games open in RPCS3 (Ayarlar > PS3), like PS2 can with PCSX2.
    SystemInfo{"PS3", "PlayStation 3", "Sony · 2006", "rpcs3", {44, 62, 110}, {8, 12, 26}},
    SystemInfo{"N64", "Nintendo 64", "Nintendo · 1996", "mupen64plus_next", {72, 170, 96}, {14, 44, 24}},
    SystemInfo{"GC", "Nintendo GameCube", "Nintendo · 2001", "dolphin", {130, 100, 220}, {30, 20, 70}},
    SystemInfo{"WII", "Nintendo Wii", "Nintendo · 2006", "dolphin", {120, 190, 230}, {16, 50, 74}},
    // Like PS3: no libretro core, the game opens in the player's own emulator (Ayarlar > Dış emülatörler).
    SystemInfo{"WIIU", "Nintendo Wii U", "Nintendo · 2012", "cemu", {64, 170, 220}, {8, 40, 70}},
    SystemInfo{"DC", "Sega Dreamcast", "Sega · 1998", "flycast", {240, 130, 60}, {70, 30, 8}},
    SystemInfo{"SAT", "Sega Saturn", "Sega · 1994", "mednafen_saturn", {90, 120, 190}, {16, 24, 56}},
    SystemInfo{"SCD", "Sega CD / Mega-CD", "Sega · 1991", "genesis_plus_gx", {110, 130, 160}, {18, 24, 38}},
    SystemInfo{"32X", "Sega 32X", "Sega · 1994", "picodrive", {200, 70, 90}, {50, 12, 24}},
    SystemInfo{"A2600", "Atari 2600", "Atari · 1977", "stella", {220, 140, 70}, {64, 34, 10}},
    SystemInfo{"A7800", "Atari 7800", "Atari · 1986", "prosystem", {200, 110, 90}, {56, 26, 18}},
    SystemInfo{"LYNX", "Atari Lynx", "Atari · 1989", "handy", {230, 170, 70}, {70, 46, 10}},
    SystemInfo{"JAG", "Atari Jaguar", "Atari · 1993", "virtualjaguar", {210, 80, 80}, {60, 16, 16}},
    SystemInfo{"NEO", "Neo Geo", "SNK · 1990", "fbneo", {230, 190, 70}, {66, 52, 12}},
    SystemInfo{"NGP", "Neo Geo Pocket", "SNK · 1998", "mednafen_ngp", {120, 200, 190}, {16, 56, 52}},
    SystemInfo{"WS", "WonderSwan", "Bandai · 1999", "mednafen_wswan", {150, 150, 230}, {30, 30, 74}},
    SystemInfo{"VB", "Virtual Boy", "Nintendo · 1995", "mednafen_vb", {230, 60, 60}, {64, 8, 8}},
    SystemInfo{"3DO", "3DO", "Panasonic · 1993", "opera", {190, 190, 200}, {40, 40, 50}},
    SystemInfo{"MSX", "MSX", "Microsoft · 1983", "bluemsx", {100, 170, 140}, {16, 50, 36}},
    SystemInfo{"COL", "ColecoVision", "Coleco · 1982", "bluemsx", {230, 120, 110}, {66, 24, 20}},
    SystemInfo{"VEC", "Vectrex", "GCE · 1982", "vecx", {170, 170, 120}, {44, 44, 22}},
    SystemInfo{"DOS", "MS-DOS", "PC · 1981", "dosbox_pure", {110, 110, 120}, {22, 22, 28}},
    SystemInfo{"XBOX", "Xbox", "Microsoft · 2001", "xemu", {110, 200, 90}, {20, 56, 16}},
    SystemInfo{"X360", "Xbox 360", "Microsoft · 2005", "xenia", {120, 210, 110}, {18, 60, 20}},
};

struct ExtEntry {
  std::string_view ext, code;
};
constexpr std::array kExtensions{
    ExtEntry{".nes", "NES"}, ExtEntry{".fds", "NES"}, ExtEntry{".unf", "NES"},
    ExtEntry{".sfc", "SNES"}, ExtEntry{".smc", "SNES"},
    ExtEntry{".gb", "GB"}, ExtEntry{".gbc", "GBC"}, ExtEntry{".gba", "GBA"},
    ExtEntry{".md", "MD"}, ExtEntry{".gen", "MD"}, ExtEntry{".smd", "MD"},
    ExtEntry{".sms", "SMS"}, ExtEntry{".sg", "SMS"}, ExtEntry{".gg", "GG"},
    ExtEntry{".pce", "PCE"},
    ExtEntry{".cue", "PS1"}, ExtEntry{".chd", "PS1"}, ExtEntry{".pbp", "PS1"}, ExtEntry{".m3u", "PS1"},
    ExtEntry{".iso", "PS2"},
    ExtEntry{".nds", "NDS"},
    ExtEntry{".3ds", "3DS"}, ExtEntry{".cci", "3DS"}, ExtEntry{".cxi", "3DS"}, ExtEntry{".3dsx", "3DS"},
    ExtEntry{".cso", "PSP"},
    ExtEntry{".n64", "N64"}, ExtEntry{".z64", "N64"}, ExtEntry{".v64", "N64"},
    ExtEntry{".gcm", "GC"}, ExtEntry{".rvz", "GC"}, ExtEntry{".gcz", "GC"},
    ExtEntry{".wbfs", "WII"}, ExtEntry{".wad", "WII"},
    ExtEntry{".wux", "WIIU"}, ExtEntry{".wud", "WIIU"}, ExtEntry{".wua", "WIIU"}, ExtEntry{".rpx", "WIIU"},
    ExtEntry{".gdi", "DC"}, ExtEntry{".cdi", "DC"},
    ExtEntry{".32x", "32X"},
    ExtEntry{".a26", "A2600"}, ExtEntry{".a78", "A7800"}, ExtEntry{".lnx", "LYNX"}, ExtEntry{".j64", "JAG"}, ExtEntry{".jag", "JAG"},
    ExtEntry{".neo", "NEO"}, ExtEntry{".ngp", "NGP"}, ExtEntry{".ngc", "NGP"},
    ExtEntry{".ws", "WS"}, ExtEntry{".wsc", "WS"}, ExtEntry{".vb", "VB"},
    ExtEntry{".mx1", "MSX"}, ExtEntry{".mx2", "MSX"}, ExtEntry{".col", "COL"}, ExtEntry{".vec", "VEC"},
    ExtEntry{".dosz", "DOS"}, ExtEntry{".xiso", "XBOX"}, ExtEntry{".xex", "X360"},
    // .iso and .pbp are shared (PS2/PSP/PS3, PS1/PSP): library.cpp reads the file to pick the system.
};

}  // namespace

std::span<const SystemInfo> all_systems() { return kSystems; }

const SystemInfo* system_by_code(std::string_view code) {
  auto it = std::ranges::find(kSystems, code, &SystemInfo::code);
  return it == kSystems.end() ? nullptr : &*it;
}

const SystemInfo* system_for_extension(std::string_view ext) {
  std::string lower(ext);
  std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  auto it = std::ranges::find(kExtensions, std::string_view(lower), &ExtEntry::ext);
  return it == kExtensions.end() ? nullptr : system_by_code(it->code);
}

std::string_view system_file_name(std::string_view name) {
  static constexpr std::array<std::string_view, 18> kFiles{
      "bios_CD_U.bin", "bios_CD_E.bin", "bios_CD_J.bin",                       // Sega CD
      "sega_101.bin", "mpr-17933.bin", "neogeo.zip",                           // Saturn, Neo Geo
      "panafz10.bin", "panafz1.bin", "goldstar.bin",                           // 3DO
      "colecovision.rom", "lynxboot.img", "gba_bios.bin", "7800 BIOS (U).rom",  // ColecoVision, Lynx, GBA, Atari 7800
      "scph1001.bin", "scph5500.bin", "scph5501.bin", "scph5502.bin", "scph7001.bin"};  // PS1
  auto same = [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); };
  for (std::string_view f : kFiles)
    if (std::ranges::equal(f, name, same)) return f;
  return {};
}

bool is_external_system(const SystemInfo& sys) {
  return sys.code == "PS3" || sys.code == "WIIU" || sys.code == "XBOX" || sys.code == "X360";
}

std::string core_file_name(const SystemInfo& sys) {
#if defined(_WIN32)
  return std::string(sys.core) + "_libretro.dll";
#elif defined(OP_IOS)
  // iPhones carry their cores inside the app: the iOS builds of the libretro cores, PCSX ReARMed for PS1.
  std::string core = sys.core == "mednafen_psx" ? "pcsx_rearmed" : std::string(sys.core);
  return core + "_libretro_ios.dylib";
#elif defined(__ANDROID__)
  // Phones run PCSX ReARMed for PS1 (fast on ARM) and Citra for 3DS (Azahar has no Android build on the
  // buildbot); the rest are the desktop cores built for Android.
  std::string core = sys.core == "mednafen_psx" ? "pcsx_rearmed" : sys.core == "azahar" ? "citra" : sys.core == "mupen64plus_next" ? "mupen64plus_next_gles3" :
                     sys.code == "COL" ? "gearcoleco" : std::string(sys.core);  // blueMSX wants a folder of machine files
  return "lib" + core + "_libretro_android.so";
#elif defined(__APPLE__)
  return std::string(sys.core) + "_libretro.dylib";
#else
  return std::string(sys.core) + "_libretro.so";
#endif
}

}  // namespace op
