#include "systems.hpp"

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

bool is_external_system(const SystemInfo& sys) { return sys.code == "PS3"; }

std::string core_file_name(const SystemInfo& sys) {
#if defined(_WIN32)
  return std::string(sys.core) + "_libretro.dll";
#elif defined(__ANDROID__)
  // Phones run PCSX ReARMed for PS1 (fast on ARM) and Citra for 3DS (Azahar has no Android build on the
  // buildbot); the rest are the desktop cores built for Android.
  std::string core = sys.core == "mednafen_psx" ? "pcsx_rearmed" : sys.core == "azahar" ? "citra" : std::string(sys.core);
  return "lib" + core + "_libretro_android.so";
#elif defined(__APPLE__)
  return std::string(sys.core) + "_libretro.dylib";
#else
  return std::string(sys.core) + "_libretro.so";
#endif
}

}  // namespace op
