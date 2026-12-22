// Settings, favourites, recent games and play statistics, kept as JSON files in the user's data folder.
#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "input_map.hpp"

namespace op {

struct Settings {
  std::vector<std::string> library_dirs;
  std::vector<std::string> favorites;
  std::vector<std::string> recent;   // newest first
  std::string shader = "sharp";      // sharp | smooth | crt
  std::string cores_dir;             // extra folder searched for libretro cores
  int volume = 100;                  // 0..100
  bool fullscreen = false;
  bool vsync = true;
  bool welcome_seen = false;
  std::string aspect = "orijinal";   // orijinal | 4:3 | doldur
  std::string audio_device;          // empty = system default
  std::string ps2_mode = "icinde";   // icinde (PS2 core, software renderer) | pcsx2 (external emulator)
  std::string pcsx2_path;            // pcsx2-qt.exe for the external mode
  std::string cemu_path, xemu_path, xenia_path;  // Wii U / Xbox / Xbox 360: opened in the player's own emulator
  std::string rpcs3_path;            // rpcs3.exe: PS3 games always open there (no libretro core)
  int ps2_threads = 2;               // software renderer threads (1..8)
  bool auto_download = true;         // fetch a missing core from the libretro buildbot
  bool auto_perf = true;             // PS2: lighter settings (threads, VU1 thread) when the machine allows
  bool ps2_gpu = false;              // PS2: draw on the GPU (OpenGL). Faster, but garbles some games (Captain Tsubasa), so off by default
  bool ps2_cheats = false;           // PS2: read .pnach cheat files from system/pcsx2/cheats (off by default)
  bool check_updates = true;
  bool discord = true;              // show the game on the Discord profile (Rich Presence)
  InputConfig input = default_input();
};

struct PlayStats {
  int64_t secs = 0;  // total play time
  int64_t last = 0;  // unix time of the last session
};

/** Loads and saves settings.json and stats.json under one folder. Broken files fall back to defaults. */
class Store {
 public:
  explicit Store(std::filesystem::path dir);

  Settings settings;
  std::map<std::string, PlayStats> stats;

  void load();
  void save() const;

  bool is_favorite(const std::string& path) const;
  void toggle_favorite(const std::string& path);
  /** Moves the game to the front of the recent list (kept at 30 entries). */
  void remember(const std::string& path);
  /** Adds a finished session to the play statistics. */
  void add_play_time(const std::string& path, int64_t secs, int64_t now);

  const std::filesystem::path& dir() const { return dir_; }

  static constexpr size_t kMaxRecent = 30;

 private:
  std::filesystem::path dir_;
};

}  // namespace op
