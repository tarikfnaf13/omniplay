// Supported systems: short code, names shown in the carousel, the libretro core and the card colours.
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace op {

struct Rgb {
  uint8_t r, g, b;
};

struct SystemInfo {
  std::string_view code;   // "SNES"
  std::string_view full;   // "Super Nintendo"
  std::string_view maker;  // "Nintendo · 1990"
  std::string_view core;   // core file name without the platform suffix: "snes9x"
  Rgb c1, c2;              // card gradient, light to dark
};

/** Every system in carousel order. */
std::span<const SystemInfo> all_systems();

/** The system with this code ("NES"), or nullptr. */
const SystemInfo* system_by_code(std::string_view code);

/** The system for a file extension such as ".sfc" (any case), or nullptr when unsupported. */
const SystemInfo* system_for_extension(std::string_view ext);

/** The exact name a core expects for a console system file (BIOS) the player owns, whatever the case of `name`
    ("NEOGEO.ZIP" -> "neogeo.zip"); "" for any other file. */
std::string_view system_file_name(std::string_view name);

/** True for systems that open in another program instead of a libretro core (PS3 -> RPCS3, Wii U -> Cemu, Xbox -> xemu, Xbox 360 -> Xenia). */
bool is_external_system(const SystemInfo& sys);

/** Core library file name for this platform: "snes9x_libretro.dll" / "libsnes9x_libretro_android.so". */
std::string core_file_name(const SystemInfo& sys);

}  // namespace op
