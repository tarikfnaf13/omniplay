#include "library.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <filesystem>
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

bool game_from_path(const std::string& path, Game& out) {
  fs::path p = path_from_utf8(path);
  const SystemInfo* sys = system_for_extension(path_to_utf8(p.extension()));
  if (!sys) return false;
  out = {path, clean_title(path_to_utf8(p.stem())), std::string(sys->code)};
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
