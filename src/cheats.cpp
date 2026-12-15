#include "cheats.hpp"

#include <fstream>
#include <map>
#include <nlohmann/json.hpp>
#include <sstream>

#include "utf8.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace op {
namespace {

std::string trim(std::string_view s) {
  size_t a = s.find_first_not_of(" \t\r\""), b = s.find_last_not_of(" \t\r\"");
  return a == std::string_view::npos ? "" : std::string(s.substr(a, b - a + 1));
}

std::string read_text(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

}  // namespace

std::vector<Cheat> parse_cht(std::string_view text) {
  std::map<std::string, std::string> vals;
  size_t pos = 0;
  while (pos < text.size()) {
    size_t end = text.find('\n', pos);
    std::string_view line = text.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos);
    pos = end == std::string_view::npos ? text.size() : end + 1;
    if (auto eq = line.find('='); eq != std::string_view::npos) vals[trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
  }
  std::vector<Cheat> out;
  int n = 0;
  try {
    n = std::stoi(vals["cheats"].empty() ? "0" : vals["cheats"]);
  } catch (...) {
    n = 0;
  }
  for (int i = 0; i < n && i < 10000; ++i) {
    std::string k = "cheat" + std::to_string(i);
    std::string code = vals[k + "_code"];
    if (code.empty()) continue;
    std::string desc = vals[k + "_desc"];
    std::string en = vals[k + "_enable"];
    out.push_back({desc.empty() ? "Hile " + std::to_string(i + 1) : desc, code, en == "true" || en == "True"});
  }
  return out;
}

std::vector<Cheat> parse_mesen(std::string_view json_text) {
  std::vector<Cheat> out;
  json j = json::parse(json_text, nullptr, false);
  if (!j.is_object() || !j.contains("Cheats") || !j["Cheats"].is_array()) return out;
  for (const auto& c : j["Cheats"]) {
    if (!c.is_object()) continue;
    std::string codes;
    std::istringstream words(c.value("Codes", std::string{}));
    for (std::string w; words >> w;) codes += (codes.empty() ? "" : "+") + w;
    if (!codes.empty()) out.push_back({c.value("Description", std::string("Hile")), codes, c.value("Enabled", false)});
  }
  return out;
}

std::vector<Cheat> load_cheats(const fs::path& dir, const fs::path& mesen_dir, const std::string& stem, std::string& source) {
  std::error_code ec;
  fs::path own = dir / path_from_utf8(stem + ".json");
  if (fs::exists(own, ec)) {
    json j = json::parse(read_text(own), nullptr, false);
    std::vector<Cheat> out;
    if (j.is_array()) {
      for (const auto& c : j)
        if (c.is_object()) out.push_back({c.value("desc", std::string("Hile")), c.value("code", std::string{}), c.value("enabled", false)});
      source = "kayıtlı";
      return out;
    }
  }
  std::vector<Cheat> out;
  source.clear();
  fs::path mesen = mesen_dir / path_from_utf8(stem + ".json");
  if (fs::exists(mesen, ec)) {
    auto m = parse_mesen(read_text(mesen));
    out.insert(out.end(), m.begin(), m.end());
    source = "Mesen 2";
  }
  std::string prefix = fold_tr(stem.substr(0, 20));
  if (fs::is_directory(dir, ec)) {
    for (const auto& e : fs::directory_iterator(dir, ec)) {
      if (fold_tr(path_to_utf8(e.path().extension())) != ".cht") continue;
      if (!fold_tr(path_to_utf8(e.path().stem())).starts_with(prefix)) continue;
      auto c = parse_cht(read_text(e.path()));
      out.insert(out.end(), c.begin(), c.end());
      source += (source.empty() ? "" : " + ") + path_to_utf8(e.path().filename());
    }
  }
  return out;
}

void save_cheats(const fs::path& dir, const std::string& stem, const std::vector<Cheat>& cheats) {
  json j = json::array();
  for (const auto& c : cheats) j.push_back({{"desc", c.desc}, {"code", c.code}, {"enabled", c.enabled}});
  std::error_code ec;
  fs::create_directories(dir, ec);
  std::ofstream(dir / path_from_utf8(stem + ".json"), std::ios::binary | std::ios::trunc) << j.dump(2);
}

}  // namespace op
