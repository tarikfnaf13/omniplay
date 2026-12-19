// Game library: scanning folders, readable titles and the small text helpers the menu shows.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace op {

struct SystemInfo;

struct Game {
  std::string path;    // UTF-8
  std::string title;   // cleaned from the file name
  std::string system;  // system code, e.g. "SNES"
};

/** Readable title from a file name stem: drops [dump tags] and a leading disc serial ("SLUS-012.34"). */
std::string clean_title(std::string_view stem);

/** Two letters for a generated cover: first letters of the first two words, else the first two letters. UTF-8 aware. */
std::string initials(std::string_view title);

/** "" (never), "<1 dk", "25 dk", "1 sa 05 dk". */
std::string fmt_playtime(int64_t secs);

/** "—" (never), "bugün", "dün", "N gün önce" or "dd.mm.yyyy", relative to now (both unix seconds, local days). */
std::string fmt_ago(int64_t when, int64_t now);

/** Every supported game under the folders (recursive), sorted by title; duplicates (same path) appear once. */
std::vector<Game> scan_library(const std::vector<std::string>& dirs);

/** The game for a single file, if its extension is supported. */
bool game_from_path(const std::string& path, Game& out);

/** The system of a game file. Shared extensions are told apart by content: .iso (PS2 / PSP / PS3 by the
    ISO 9660 system identifier), .pbp (PS1 classic or PSP by PARAM.SFO CATEGORY), .cso (PSP only with
    the "CISO" magic), and PS3 folders (PS3_GAME/USRDIR/EBOOT.BIN). `title`, when given, gets the
    game's title (from PARAM.SFO when there is one, else from the file name). nullptr when unsupported. */
const SystemInfo* system_for_file(const std::string& path, std::string* title = nullptr);

/** A string value from a PSP/PS3 PARAM.SFO blob ("" when missing). */
std::string sfo_value(const std::string& sfo, std::string_view key);

/** Case-insensitive (ASCII + Turkish letters) substring match used by the search box. */
bool title_matches(std::string_view title, std::string_view query);

/** "major.minor.patch" → comparable number; extra text is ignored ("v0.2.0-beta" → 0.2.0). */
uint64_t version_number(std::string_view v);

}  // namespace op
