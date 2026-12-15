// Cheat codes (Pro Action Replay, Game Genie...): OmniPlay's own per-game JSON list, plus one-time import
// from RetroArch .cht files and Mesen 2's cheat database.
#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace op {

struct Cheat {
  std::string desc;
  std::string code;  // several codes joined with '+'
  bool enabled = false;
  bool operator==(const Cheat&) const = default;
};

/** Reads a RetroArch .cht file (cheats = N, cheatI_desc / cheatI_code / cheatI_enable). */
std::vector<Cheat> parse_cht(std::string_view text);

/** Reads Mesen 2's per-game cheat JSON ({"Cheats":[{"Description","Codes","Enabled"}]}). */
std::vector<Cheat> parse_mesen(std::string_view json_text);

/** The cheats for a game: `<dir>/<stem>.json` if it exists, otherwise imported from `.cht` files in `dir`
    whose name starts like the game and from Mesen's file. `source` says where they came from. */
std::vector<Cheat> load_cheats(const std::filesystem::path& dir, const std::filesystem::path& mesen_dir,
                               const std::string& game_stem, std::string& source);

void save_cheats(const std::filesystem::path& dir, const std::string& game_stem, const std::vector<Cheat>& cheats);

}  // namespace op
