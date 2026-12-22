#include "store.hpp"

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>

namespace op {

using nlohmann::json;
namespace fs = std::filesystem;

namespace {

json read_json(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return json::object();
  json j = json::parse(f, nullptr, /*allow_exceptions=*/false);
  return j.is_object() ? j : json::object();
}

void write_json(const fs::path& p, const json& j) {
  std::error_code ec;
  fs::create_directories(p.parent_path(), ec);
  fs::path tmp = p;
  tmp += ".tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    f << j.dump(2);
    if (!f) return;
  }
  fs::rename(tmp, p, ec);  // replace in one step, so a crash never leaves half a file
}

template <class T>
void get(const json& j, const char* key, T& out) {
  auto it = j.find(key);
  if (it == j.end()) return;
  try {
    out = it->get<T>();
  } catch (const json::exception&) {
    // wrong type in a hand-edited file: keep the default
  }
}

}  // namespace

Store::Store(fs::path dir) : dir_(std::move(dir)) {}

void Store::load() {
  settings = Settings{};
  json s = read_json(dir_ / "settings.json");
  get(s, "library_dirs", settings.library_dirs);
  get(s, "favorites", settings.favorites);
  get(s, "recent", settings.recent);
  get(s, "shader", settings.shader);
  get(s, "cores_dir", settings.cores_dir);
  get(s, "volume", settings.volume);
  get(s, "fullscreen", settings.fullscreen);
  get(s, "vsync", settings.vsync);
  get(s, "welcome_seen", settings.welcome_seen);
  get(s, "aspect", settings.aspect);
  get(s, "audio_device", settings.audio_device);
  get(s, "ps2_mode", settings.ps2_mode);
  get(s, "pcsx2_path", settings.pcsx2_path);
  get(s, "rpcs3_path", settings.rpcs3_path);
  get(s, "cemu_path", settings.cemu_path);
  get(s, "xemu_path", settings.xemu_path);
  get(s, "xenia_path", settings.xenia_path);
  get(s, "ps2_threads", settings.ps2_threads);
  get(s, "auto_download", settings.auto_download);
  get(s, "auto_perf", settings.auto_perf);
  get(s, "ps2_gpu", settings.ps2_gpu);
  get(s, "ps2_cheats", settings.ps2_cheats);
  get(s, "check_updates", settings.check_updates);
  get(s, "discord", settings.discord);
  if (auto in = s.find("input"); in != s.end() && in->is_object()) {
    InputConfig& c = settings.input;
    get(*in, "deadzone", c.deadzone);
    get(*in, "analog_dpad", c.analog_dpad);
    get(*in, "rumble", c.rumble);
    if (auto pl = in->find("players"); pl != in->end() && pl->is_array()) {
      for (size_t i = 0; i < pl->size() && i < c.players.size(); ++i) {
        for (const char* kind : {"key", "pad"}) {
          std::vector<std::string> v;
          get((*pl)[i], kind, v);
          auto& arr = std::string(kind) == "key" ? c.players[i].key : c.players[i].pad;
          if (v.size() == arr.size())
            for (size_t k = 0; k < arr.size(); ++k) arr[k] = parse_binding(v[k]);
        }
      }
    }
    c.deadzone = std::clamp(c.deadzone, 0.2f, 0.8f);
  }
  if (settings.aspect != "orijinal" && settings.aspect != "4:3" && settings.aspect != "doldur") settings.aspect = "orijinal";
  if (settings.ps2_mode != "icinde" && settings.ps2_mode != "pcsx2") settings.ps2_mode = "icinde";
  settings.ps2_threads = std::clamp(settings.ps2_threads, 1, 8);
  settings.volume = std::clamp(settings.volume, 0, 100);
  if (settings.shader != "sharp" && settings.shader != "smooth" && settings.shader != "crt") settings.shader = "sharp";
  if (settings.recent.size() > kMaxRecent) settings.recent.resize(kMaxRecent);

  stats.clear();
  json st = read_json(dir_ / "stats.json");
  for (auto& [path, v] : st.items()) {
    if (!v.is_object()) continue;
    PlayStats p;
    get(v, "secs", p.secs);
    get(v, "last", p.last);
    stats[path] = p;
  }
}

void Store::save() const {
  json s = {{"library_dirs", settings.library_dirs}, {"favorites", settings.favorites}, {"recent", settings.recent},
            {"shader", settings.shader}, {"cores_dir", settings.cores_dir}, {"volume", settings.volume},
            {"fullscreen", settings.fullscreen}, {"vsync", settings.vsync}, {"welcome_seen", settings.welcome_seen},
            {"aspect", settings.aspect}, {"audio_device", settings.audio_device}, {"ps2_mode", settings.ps2_mode},
            {"pcsx2_path", settings.pcsx2_path}, {"rpcs3_path", settings.rpcs3_path}, {"cemu_path", settings.cemu_path}, {"xemu_path", settings.xemu_path}, {"xenia_path", settings.xenia_path}, {"ps2_threads", settings.ps2_threads},
            {"auto_download", settings.auto_download}, {"auto_perf", settings.auto_perf}, {"ps2_gpu", settings.ps2_gpu}, {"ps2_cheats", settings.ps2_cheats},
            {"check_updates", settings.check_updates}, {"discord", settings.discord}};
  json players = json::array();
  for (const auto& p : settings.input.players) {
    json key = json::array(), pad = json::array();
    for (const auto& b : p.key) key.push_back(to_string(b));
    for (const auto& b : p.pad) pad.push_back(to_string(b));
    players.push_back({{"key", key}, {"pad", pad}});
  }
  s["input"] = {{"deadzone", settings.input.deadzone}, {"analog_dpad", settings.input.analog_dpad},
                {"rumble", settings.input.rumble}, {"players", players}};
  write_json(dir_ / "settings.json", s);
  json st = json::object();
  for (const auto& [path, p] : stats) st[path] = {{"secs", p.secs}, {"last", p.last}};
  write_json(dir_ / "stats.json", st);
}

bool Store::is_favorite(const std::string& path) const {
  return std::ranges::find(settings.favorites, path) != settings.favorites.end();
}

void Store::toggle_favorite(const std::string& path) {
  auto& f = settings.favorites;
  if (auto it = std::ranges::find(f, path); it != f.end()) {
    f.erase(it);
  } else {
    f.push_back(path);
  }
}

void Store::remember(const std::string& path) {
  auto& r = settings.recent;
  std::erase(r, path);
  r.insert(r.begin(), path);
  if (r.size() > kMaxRecent) r.resize(kMaxRecent);
}

void Store::add_play_time(const std::string& path, int64_t secs, int64_t now) {
  auto& p = stats[path];
  p.secs += std::max<int64_t>(0, secs);
  p.last = now;
}

}  // namespace op
