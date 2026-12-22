#include "library.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <regex>
#include <system_error>
#include <unordered_set>

#include "systems.hpp"
#include "utf8.hpp"

namespace fs = std::filesystem;

namespace op {

std::string clean_title(std::string_view stem) {
  static const std::regex tags(R"(\s*\[[^\]]*\])");
  static const std::regex serial(R"(^[A-Z]{4}[_-]\d{3}\.?\d{2}\.?\s*)");
  std::string t = std::regex_replace(std::string(stem), tags, "");
  t = std::regex_replace(t, serial, "");
  auto first = t.find_first_not_of(" \t");
  auto last = t.find_last_not_of(" \t");
  t = first == std::string::npos ? "" : t.substr(first, last - first + 1);
  return t.empty() ? std::string(stem) : t;
}

std::string initials(std::string_view title) {
  std::vector<std::u32string> words;
  std::u32string cur;
  for (char32_t c : utf8_decode(title)) {
    if (c == U' ' || c == U'-' || c == U'_' || c == U'.' || c == U':') {
      if (!cur.empty()) words.push_back(cur), cur.clear();
    } else {
      cur.push_back(c);
    }
  }
  if (!cur.empty()) words.push_back(cur);
  std::erase_if(words, [](const std::u32string& w) { return !is_alnum32(w[0]); });
  std::u32string out;
  if (words.size() >= 2) {
    out = {words[0][0], words[1][0]};
  } else if (!words.empty()) {
    out = words[0].substr(0, 2);
  } else {
    return "?";
  }
  for (auto& c : out) c = upper_tr(c);
  return utf8_encode(out);
}

std::string fmt_playtime(int64_t secs) {
  if (secs <= 0) return "";
  if (secs < 60) return "<1 dk";
  int64_t m = secs / 60, h = m / 60;
  m %= 60;
  if (!h) return std::to_string(m) + " dk";
  return std::to_string(h) + " sa " + (m < 10 ? "0" : "") + std::to_string(m) + " dk";
}

namespace {
int64_t local_day(int64_t t) {
  std::time_t tt = static_cast<std::time_t>(t);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &tt);
#else
  localtime_r(&tt, &tm);
#endif
  tm.tm_hour = 12, tm.tm_min = tm.tm_sec = 0;  // noon: immune to DST shifts
  return static_cast<int64_t>(std::mktime(&tm)) / 86400;
}
}  // namespace

std::string fmt_ago(int64_t when, int64_t now) {
  if (when <= 0) return "—";
  int64_t days = local_day(now) - local_day(when);
  if (days <= 0) return "bugün";
  if (days == 1) return "dün";
  if (days < 30) return std::to_string(days) + " gün önce";
  std::time_t tt = static_cast<std::time_t>(when);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &tt);
#else
  localtime_r(&tt, &tm);
#endif
  char buf[16];
  std::strftime(buf, sizeof buf, "%d.%m.%Y", &tm);
  return buf;
}

namespace {

/** `n` bytes at `offset` of a file (shorter or empty when the file ends or cannot be read). */
std::string read_at(const fs::path& p, uint64_t offset, size_t n) {
  std::ifstream f(p, std::ios::binary);
  if (!f.seekg(static_cast<std::streamoff>(offset))) return {};
  std::string buf(n, '\0');
  f.read(buf.data(), static_cast<std::streamsize>(n));
  buf.resize(static_cast<size_t>(f.gcount()));
  return buf;
}

uint32_t le32(const std::string& s, size_t at) {
  if (at + 4 > s.size()) return 0;
  return static_cast<uint8_t>(s[at]) | static_cast<uint8_t>(s[at + 1]) << 8 | static_cast<uint8_t>(s[at + 2]) << 16 |
         static_cast<uint32_t>(static_cast<uint8_t>(s[at + 3])) << 24;
}

}  // namespace

std::string sfo_value(const std::string& sfo, std::string_view key) {
  // PARAM.SFO: "\0PSF", version, key table offset, data table offset, entry count, then 16-byte entries.
  if (sfo.size() < 20 || sfo.compare(0, 4, std::string("\0PSF", 4)) != 0) return {};
  uint32_t keys = le32(sfo, 8), data = le32(sfo, 12), count = le32(sfo, 16);
  for (uint32_t i = 0; i < count && 20 + i * 16 + 16 <= sfo.size(); ++i) {
    size_t e = 20 + i * 16;
    uint32_t key_off = static_cast<uint8_t>(sfo[e]) | static_cast<uint8_t>(sfo[e + 1]) << 8;
    size_t k = keys + key_off;
    if (k >= sfo.size() || std::string_view(sfo.c_str() + k) != key) continue;
    uint32_t len = le32(sfo, e + 4), off = le32(sfo, e + 12);
    if (data + off + len > sfo.size()) return {};
    std::string v = sfo.substr(data + off, len);
    return v.substr(0, v.find('\0'));
  }
  return {};
}

const SystemInfo* system_for_file(const std::string& path, std::string* title) {
  fs::path p = path_from_utf8(path);
  std::string ext = fold_tr(path_to_utf8(p.extension()));
  // PS3 games are folders: <Game>/PS3_GAME/USRDIR/EBOOT.BIN (RPCS3 opens the EBOOT).
  if (ext == ".bin" && fold_tr(path_to_utf8(p.filename())) == "eboot.bin" &&
      fold_tr(path_to_utf8(p.parent_path().filename())) == "usrdir" &&
      fold_tr(path_to_utf8(p.parent_path().parent_path().filename())) == "ps3_game") {
    if (title) {
      fs::path game = p.parent_path().parent_path();
      *title = sfo_value(read_at(game / "PARAM.SFO", 0, 64 * 1024), "TITLE");
      if (title->empty()) *title = clean_title(path_to_utf8(game.parent_path().filename()));
    }
    return system_by_code("PS3");
  }
  const SystemInfo* sys = system_for_extension(ext);
  if (!sys) return nullptr;
  if (ext == ".iso") {  // ISO 9660 primary volume descriptor: the system identifier names the console
    std::string pvd = read_at(p, 0x8000, 40);
    if (pvd.size() == 40 && pvd.compare(1, 5, "CD001") == 0) {
      if (pvd.compare(8, 8, "PSP GAME") == 0) sys = system_by_code("PSP");
      else if (pvd.compare(8, 9, "PS3VOLUME") == 0) sys = system_by_code("PS3");
    }
    // GameCube / Wii discs are not ISO 9660: the console magic sits in the disc header. Xbox: "MICROSOFT*XBOX*MEDIA" at 0x10000.
    std::string head = read_at(p, 0, 0x20);
    if (head.size() == 0x20) {
      auto be32 = [&](size_t o) {
        return (uint32_t(uint8_t(head[o])) << 24) | (uint32_t(uint8_t(head[o + 1])) << 16) | (uint32_t(uint8_t(head[o + 2])) << 8) | uint8_t(head[o + 3]);
      };
      if (be32(0x1C) == 0xC2339F3Du) sys = system_by_code("GC");
      else if (be32(0x18) == 0x5D1C9EA3u) sys = system_by_code("WII");
    }
    if (read_at(p, 0x10000, 20) == "MICROSOFT*XBOX*MEDIA") sys = system_by_code("XBOX");
    if (read_at(p, 0, 8) == std::string("\x01ZZZZZ\x01", 7) ) sys = system_by_code("3DO");
  } else if (ext == ".cue") {  // PS1 by default; Saturn and Sega CD name themselves in the first sector of the data track
    std::string cue = read_at(p, 0, 4096);
    size_t q1 = cue.find('"');
    size_t q2 = q1 == std::string::npos ? q1 : cue.find('"', q1 + 1);
    if (q2 != std::string::npos) {
      std::string first = read_at(p.parent_path() / path_from_utf8(cue.substr(q1 + 1, q2 - q1 - 1)), 0, 0x40);
      if (first.find("SEGA SEGASATURN") != std::string::npos) sys = system_by_code("SAT");
      else if (first.find("SEGADISCSYSTEM") != std::string::npos || first.find("SEGA MEGA DRIVE") != std::string::npos) sys = system_by_code("SCD");
    }
  } else if (ext == ".cso") {  // compressed PSP ISO; other programs use .cso for compiled shaders
    if (read_at(p, 0, 4) != "CISO") return nullptr;
  } else if (ext == ".pbp") {  // PSP package: PS1 classics carry CATEGORY "ME", PSP games anything else
    std::string head = read_at(p, 0, 40);
    if (head.size() == 40 && head.compare(0, 4, std::string("\0PBP", 4)) == 0) {
      uint32_t sfo_at = le32(head, 8), sfo_end = le32(head, 12);
      std::string sfo = sfo_end > sfo_at ? read_at(p, sfo_at, std::min<uint32_t>(sfo_end - sfo_at, 64 * 1024)) : "";
      std::string category = sfo_value(sfo, "CATEGORY");
      if (!category.empty() && category != "ME") sys = system_by_code("PSP");
      if (title) *title = sfo_value(sfo, "TITLE");
    }
  }
  if (title && title->empty()) *title = clean_title(path_to_utf8(p.stem()));
  return sys;
}

bool game_from_path(const std::string& path, Game& out) {
  std::string title;
  const SystemInfo* sys = system_for_file(path, &title);
  if (!sys) return false;
  out = {path, title, std::string(sys->code)};
  return true;
}

std::vector<Game> scan_library(const std::vector<std::string>& dirs) {
  std::vector<Game> games;
  std::unordered_set<std::string> seen;
  for (const auto& d : dirs) {
    std::error_code ec;
    fs::path root = path_from_utf8(d);
    if (!fs::is_directory(root, ec)) continue;
    for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
      if (ec) break;
      if (!it->is_regular_file(ec)) continue;
      Game g;
      std::string p = path_to_utf8(it->path());
      if (!game_from_path(p, g)) continue;
      std::string key = fold_tr(p);
      if (!seen.insert(key).second) continue;
      games.push_back(std::move(g));
    }
  }
  std::ranges::sort(games, [](const Game& a, const Game& b) { return fold_tr(a.title) < fold_tr(b.title); });
  return games;
}

bool title_matches(std::string_view title, std::string_view query) {
  std::string q = fold_tr(query);
  auto first = q.find_first_not_of(' ');
  if (first == std::string::npos) return true;
  q = q.substr(first, q.find_last_not_of(' ') - first + 1);
  return fold_tr(title).find(q) != std::string::npos;
}

uint64_t version_number(std::string_view v) {
  uint64_t parts[3] = {0, 0, 0};
  size_t i = 0, k = 0;
  while (i < v.size() && !std::isdigit(static_cast<unsigned char>(v[i]))) ++i;
  for (; i < v.size() && k < 3; ++i) {
    char c = v[i];
    if (std::isdigit(static_cast<unsigned char>(c))) {
      parts[k] = parts[k] * 10 + static_cast<uint64_t>(c - '0');
    } else if (c == '.') {
      ++k;
    } else {
      break;
    }
  }
  return parts[0] * 1'000'000'000ULL + parts[1] * 1'000'000ULL + parts[2];
}

}  // namespace op
