#include "app.hpp"

#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>
#include <libretro.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <map>

#include "image.hpp"

#include "patch.hpp"
#include "platform.hpp"
#include "touch_pad.hpp"
#include "systems.hpp"
#include "utf8.hpp"
#include "zip.hpp"

namespace fs = std::filesystem;

namespace op {

Options parse_options(int argc, char** argv) {
  Options o;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--open") o.open = next();
    else if (a == "--data") o.data_dir = path_from_utf8(next());
    else if (a == "--shot") o.shot = path_from_utf8(next());
    else if (a == "--frames") o.frames = std::max(1, std::atoi(next().c_str()));
    else if (a == "--view") o.view = next();
    else if (a == "--select") o.select = std::atoi(next().c_str());
    else if (a == "--screen") o.screen = next();
    else if (a == "--fullscreen") o.fullscreen = true;
    else if (a == "--shader") o.shader = next();
    else if (a == "--touch") o.touch = true;
    else if (a == "--pad") o.pad = true;
    else if (a == "--query") o.query = next();
    else if (a == "--size") {
      std::string s = next();
      if (auto x = s.find('x'); x != std::string::npos) {
        o.width = std::max(320, std::atoi(s.substr(0, x).c_str()));
        o.height = std::max(240, std::atoi(s.substr(x + 1).c_str()));
      }
    } else if (!a.starts_with("--")) {
      o.open = a;  // a game dropped onto the .exe
    }
  }
  return o;
}

App::App(Options opt) : opt_(std::move(opt)), store_({}) {}

App::~App() {
  stop_game();
  if (download_ && download_->worker.joinable()) download_->worker.join();
  if (update_worker_.joinable()) update_worker_.join();
  if (external_) SDL_DestroyProcess(external_);
  for (auto* p : pads_) SDL_CloseGamepad(p);
  tex_.reset();
  shader_.reset();
  if (ImGui::GetCurrentContext()) {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
  }
  if (gl_) SDL_GL_DestroyContext(gl_);
  if (window_) SDL_DestroyWindow(window_);
  SDL_Quit();
}

namespace {
/** Mesen 2 keeps its cheat database in Documents\Mesen2\Cheats: imported the first time a game opens. */
fs::path mesen_cheats_dir() {
  const char* docs = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
  return docs ? path_from_utf8(docs) / "Mesen2" / "Cheats" : fs::path();
}

unsigned texture_from_png(const fs::path& p, int& w, int& h) {
  Image img = load_png(p);
  if (!img) return 0;
  w = img.w;
  h = img.h;
  return gl::make_texture(img.rgba.data(), img.w, img.h);
}
}  // namespace

bool App::init() {
  SDL_SetAppMetadata("OmniPlay", OMNIPLAY_VERSION, "com.tarikfnaf13.omniplay");
  if (platform::kMobile) {
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");  // games are wide
  }
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "OmniPlay", SDL_GetError(), nullptr);
    return false;
  }
  base_dir_ = path_from_utf8(SDL_GetBasePath() ? SDL_GetBasePath() : "");
#if defined(OP_IOS)
  assets_dir_ = base_dir_ / "assets";  // iOS: assets are in the app bundle
#else
  assets_dir_ = platform::kMobile ? fs::path("assets") : base_dir_ / "assets";  // Android: relative = inside the APK
#endif
  std::error_code ec;
  if (!opt_.data_dir.empty()) {
    data_dir_ = opt_.data_dir;
#if defined(__ANDROID__)
  } else if (const char* internal = SDL_GetAndroidInternalStoragePath()) {
    data_dir_ = path_from_utf8(internal);  // the app's files folder; MainActivity copies picked games into games/
#elif defined(OP_IOS)
  } else if (const char* docs = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS)) {
    data_dir_ = path_from_utf8(docs);  // visible in the Files app (file sharing): games go into Documents/games
#endif
  } else if (fs::is_directory(base_dir_ / "saves", ec)) {
    // Installed layout (also OmniPlay 0.x): settings, saves, states, cheats, BIOS and cores live next to the program,
    // in the same files the Python edition used, so updating keeps everything.
    data_dir_ = base_dir_;
  } else {
    char* pref = SDL_GetPrefPath("OmniPlay", "OmniPlay Native");
    data_dir_ = path_from_utf8(pref ? pref : ".");
    SDL_free(pref);
  }
  store_ = Store(data_dir_);
  store_.load();
  // OmniPlay 0.x kept its recent games in recent.json: take them over once.
  if (store_.settings.recent.empty() && fs::exists(data_dir_ / "recent.json", ec)) {
    std::ifstream f(data_dir_ / "recent.json", std::ios::binary);
    auto j = nlohmann::json::parse(f, nullptr, false);
    if (j.is_array())
      for (const auto& r : j)
        if (r.is_object() && r.contains("path") && r["path"].is_string()) store_.settings.recent.push_back(r["path"]);
  }
  if (!opt_.shader.empty()) store_.settings.shader = opt_.shader;

  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, platform::kMobile ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
#if defined(__APPLE__)
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);  // macOS gives 3.3+ core only this way
#endif
  SDL_WindowFlags flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE;
  if (store_.settings.fullscreen || opt_.fullscreen || platform::kMobile) flags |= SDL_WINDOW_FULLSCREEN;
  if (!opt_.shot.empty()) flags |= SDL_WINDOW_HIDDEN;
  window_ = SDL_CreateWindow("OmniPlay", opt_.width, opt_.height, flags);
  if (!window_) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "OmniPlay", SDL_GetError(), nullptr);
    return false;
  }
  SDL_SetWindowMinimumSize(window_, 640, 400);
  if (Image icon = load_png(assets_dir_ / "icon.png")) {
    if (SDL_Surface* s = SDL_CreateSurfaceFrom(icon.w, icon.h, SDL_PIXELFORMAT_RGBA32, icon.rgba.data(), icon.w * 4)) {
      SDL_SetWindowIcon(window_, s);
      SDL_DestroySurface(s);
    }
  }
  // The newest context the driver gives: GPU-rendering cores ask for OpenGL 3.3-4.6 (PSP, 3DS) or GLES 3.
  // OmniPlay itself only needs OpenGL 3.3 / GLES 2.0, so old GPUs (Mali-450 TV sticks) still start.
#if defined(OP_IOS)
  static const int kVersions[][2] = {{3, 0}, {2, 0}};
#elif defined(__ANDROID__)
  static const int kVersions[][2] = {{3, 2}, {3, 0}, {2, 0}};
#elif defined(__APPLE__)
  static const int kVersions[][2] = {{4, 1}, {3, 3}};
#else
  static const int kVersions[][2] = {{4, 6}, {4, 3}, {3, 3}};
#endif
  for (const auto& v : kVersions) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, v[0]);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, v[1]);
    if ((gl_ = SDL_GL_CreateContext(window_))) {
      gl_major_ = v[0];
      gl_minor_ = v[1];
      break;
    }
  }
  if (!gl_ || !gl::load_functions()) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "OmniPlay",
                             platform::kMobile ? "OpenGL ES 2.0 başlatılamadı." : "OpenGL 3.3 başlatılamadı. Ekran kartı sürücünü güncellemeyi dene.", window_);
    return false;
  }
  SDL_GL_MakeCurrent(window_, gl_);
  SDL_GL_SetSwapInterval(store_.settings.vsync && opt_.shot.empty() ? 1 : 0);
  SDL_Log("OpenGL%s %d.%d context", platform::kMobile ? " ES" : "", gl_major_, gl_minor_);
  setup_hw_render();

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  ImGui_ImplSDL3_InitForOpenGL(window_, gl_);
  ImGui_ImplOpenGL3_Init(platform::kMobile ? "#version 100" : "#version 330 core");

  ImGuiStyle& st = ImGui::GetStyle();
  st.WindowRounding = st.FrameRounding = st.GrabRounding = st.PopupRounding = st.ChildRounding = 6;
  st.WindowBorderSize = 1;
  st.FramePadding = {10, 7};
  st.ItemSpacing = {10, 8};
  st.WindowPadding = {20, 18};
  ImVec4* c = st.Colors;
  c[ImGuiCol_WindowBg] = {0.075f, 0.082f, 0.114f, 0.98f};
  c[ImGuiCol_PopupBg] = {0.075f, 0.082f, 0.114f, 0.99f};
  c[ImGuiCol_Border] = {1.f, 1.f, 1.f, 0.12f};
  c[ImGuiCol_FrameBg] = {0.055f, 0.063f, 0.086f, 1.f};
  c[ImGuiCol_FrameBgHovered] = {0.11f, 0.12f, 0.16f, 1.f};
  c[ImGuiCol_FrameBgActive] = {0.14f, 0.155f, 0.2f, 1.f};
  c[ImGuiCol_Button] = {0.13f, 0.14f, 0.18f, 1.f};
  c[ImGuiCol_ButtonHovered] = {0.2f, 0.215f, 0.27f, 1.f};
  c[ImGuiCol_ButtonActive] = {0.31f, 0.45f, 1.f, 1.f};
  c[ImGuiCol_Header] = {0.16f, 0.17f, 0.22f, 0.9f};
  c[ImGuiCol_HeaderHovered] = {0.2f, 0.215f, 0.27f, 0.95f};
  c[ImGuiCol_HeaderActive] = {0.31f, 0.45f, 1.f, 1.f};
  c[ImGuiCol_CheckMark] = {0.56f, 0.82f, 1.f, 1.f};
  c[ImGuiCol_SliderGrab] = {0.56f, 0.82f, 1.f, 1.f};
  c[ImGuiCol_SliderGrabActive] = {1.f, 1.f, 1.f, 1.f};
  c[ImGuiCol_Separator] = {1.f, 1.f, 1.f, 0.10f};
  c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = {0.055f, 0.063f, 0.086f, 1.f};
  c[ImGuiCol_Text] = {0.93f, 0.94f, 0.96f, 1.f};
  c[ImGuiCol_TextDisabled] = {0.58f, 0.6f, 0.66f, 1.f};
  c[ImGuiCol_NavHighlight] = {0.56f, 0.82f, 1.f, 1.f};

  logo_mark_ = texture_from_png(assets_dir_ / "logo-mark.png", mark_w_, mark_h_);
  logo_word_ = texture_from_png(assets_dir_ / "logo-word.png", word_w_, word_h_);
  tex_ = std::make_unique<gl::GameTexture>();
  load_shader();

  if (platform::kMobile) {  // games picked on the phone are copied here (MainActivity.kt)
    std::string games = path_to_utf8(data_dir_ / "games");
    fs::create_directories(data_dir_ / "games", ec);
    auto& dirs = store_.settings.library_dirs;
    if (std::ranges::find(dirs, games) == dirs.end()) dirs.insert(dirs.begin(), games);
  }
  tv_ = SDL_IsTV() || opt_.screen == "tv";
  touch_ = (platform::kMobile && !tv_) || opt_.touch;
  pad_active_ = opt_.pad;
  rescan();
  welcome_ = !store_.settings.welcome_seen && opt_.shot.empty();
  if (!opt_.view.empty()) {
    auto views = carousel_views(library_);
    for (size_t i = 0; i < views.size(); ++i) {
      const View& v = views[i];
      bool hit = (opt_.view == "recent" && v.tab == Tab::Recent) || (opt_.view == "favorites" && v.tab == Tab::Favorites) ||
                 (v.tab == Tab::All && v.sys == opt_.view);
      if (hit) set_view(i), carousel_pos_ = static_cast<float>(i);
    }
  }
  // Start on the last played game, so OYNA continues where the player left off.
  if (!store_.settings.recent.empty()) {
    auto list = games();
    auto it = std::ranges::find(list, store_.settings.recent.front(), &Game::path);
    if (it != list.end()) sel_ = static_cast<int>(it - list.begin());
  }
  if (opt_.select >= 0) sel_ = opt_.select;
  if (opt_.screen == "settings") settings_open_ = true;
  if (opt_.screen == "controller") controller_open_ = true;
  if (opt_.screen == "welcome") welcome_ = true;
  if (opt_.screen == "send") open_send();
  query_ = opt_.query;
  if (!opt_.open.empty()) start_game(opt_.open);
  if (store_.settings.check_updates && opt_.shot.empty()) check_updates_async();
  if (!platform::kMobile && store_.settings.discord && opt_.shot.empty()) presence_ = std::make_unique<discord::Presence>();
  update_presence();
  return true;
}

void App::build_fonts(float scale) {
  ImGuiIO& io = ImGui::GetIO();
  io.Fonts->Clear();
  // Latin-1, Latin Extended-A (ğ ş ı İ), dashes/ellipsis, arrows.
  static const ImWchar ranges[] = {0x0020, 0x00FF, 0x0100, 0x017F, 0x2010, 0x2027, 0x2190, 0x2193, 0};
  ImFontConfig cfg;
  cfg.OversampleH = 2;
  font_data_.clear();
  auto add = [&](const char* file, float size) -> ImFont* {
    size_t n = 0;
    void* data = SDL_LoadFile(path_to_utf8(assets_dir_ / "fonts" / file).c_str(), &n);  // APK assets on Android
    if (!data) return io.Fonts->AddFontDefault();
    font_data_.emplace_back(static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + n);
    SDL_free(data);
    ImFontConfig c = cfg;
    c.FontDataOwnedByAtlas = false;  // the bytes stay in font_data_
    ImFont* f = io.Fonts->AddFontFromMemoryTTF(font_data_.back().data(), static_cast<int>(n), size * scale, &c, ranges);
    return f ? f : io.Fonts->AddFontDefault();
  };
  f_ui_ = add("ChakraPetch-Regular.ttf", 19);
  f_small_ = add("ChakraPetch-SemiBold.ttf", 15);
  f_title_ = add("RussoOne-Regular.ttf", 26);
  f_big_ = add("RussoOne-Regular.ttf", 58);
  io.FontDefault = f_ui_;
  ImGui_ImplOpenGL3_DestroyFontsTexture();
  ImGui_ImplOpenGL3_CreateFontsTexture();
  fonts_scale_ = scale;
}

void App::load_shader() {
  shader_ = std::make_unique<gl::Shader>();
  std::string log;
  if (!shader_->load(assets_dir_ / "shaders", store_.settings.shader, log)) SDL_Log("shader: %s", log.c_str());
}

void App::rescan() {
  // BIOS files sent from a phone or picked in the file picker arrive with the games: put them where the cores look.
  std::error_code ec;
  std::vector<fs::path> bios;
  for (const auto& e : fs::directory_iterator(data_dir_ / "games", ec))
    if (!system_file_name(path_to_utf8(e.path().filename())).empty()) bios.push_back(e.path());
  for (const auto& p : bios) {
    std::string name(system_file_name(path_to_utf8(p.filename())));
    fs::create_directories(data_dir_ / "system", ec);
    fs::rename(p, data_dir_ / "system" / name, ec);
    toast(ec ? "BIOS taşınamadı: " + name : "BIOS eklendi: " + name, 4);
  }
  library_ = scan_library(store_.settings.library_dirs);
  auto views = carousel_views(library_);
  carousel_pos_ = static_cast<float>(view_index(views, view_));
}

void App::delete_game(const std::string& path) {
  const fs::path file = path_from_utf8(path), dir = data_dir_ / "games";
  delete_asked_.clear();
  if (file.parent_path() != dir) return;
  std::vector<fs::path> files;
  if (fold_tr(path_to_utf8(file.extension())) == ".cue") {
    std::ifstream cue(file);
    for (std::string line; std::getline(cue, line);) {  // FILE "track 1.bin" BINARY
      auto a = line.find('"'), b = line.rfind('"');
      if (line.find("FILE") != std::string::npos && a != std::string::npos && b > a)
        files.push_back(dir / path_from_utf8(line.substr(a + 1, b - a - 1)).filename());
    }
  }
  files.push_back(file);
  std::error_code ec;
  for (const auto& f : files) fs::remove(f, ec);
  std::erase(store_.settings.recent, path);
  store_.save();
  rescan();
  sel_ = 0;
  toast(ec ? "Silinemedi" : "Oyun silindi", 2.5);
}

std::vector<Game> App::games() const { return visible_games(library_, store_, view_, query_); }

void App::set_view(size_t i) {
  auto views = carousel_views(library_);
  view_ = views[i % views.size()];
  sel_ = 0;
}

void App::step_view(int d) {
  auto views = carousel_views(library_);
  int n = static_cast<int>(views.size());
  int i = static_cast<int>(view_index(views, view_));
  set_view(static_cast<size_t>(((i + d) % n + n) % n));
}

void App::move_selection(int d) {
  int n = static_cast<int>(games().size());
  if (n) sel_ = std::clamp(sel_ + d, 0, n - 1);
}

void App::toggle_favorite_selected() {
  auto list = games();
  if (list.empty()) return;
  const Game& g = list[std::clamp(sel_, 0, static_cast<int>(list.size()) - 1)];
  store_.toggle_favorite(g.path);
  store_.save();
  toast(store_.is_favorite(g.path) ? "Favorilere eklendi" : "Favorilerden çıkarıldı", 1.5);
}

void App::add_library_dir(const std::string& dir) {
  auto& d = store_.settings.library_dirs;
  if (std::ranges::find(d, dir) == d.end()) d.push_back(dir);
  store_.save();
  rescan();
  toast("Kütüphane: " + std::to_string(library_.size()) + " oyun");
}

void App::toast(std::string text, double secs) { toasts_.push_back({std::move(text), now_ + secs}); }

// ---------------------------------------------------------------- game

fs::path App::find_core(const std::string& file) const {
  std::vector<fs::path> dirs;
  if (!store_.settings.cores_dir.empty()) dirs.push_back(path_from_utf8(store_.settings.cores_dir));
  if (const char* env = SDL_getenv("OMNIPLAY_CORES")) dirs.emplace_back(path_from_utf8(env));
  dirs.push_back(base_dir_ / "cores");
#if defined(OP_IOS)
  dirs.insert(dirs.begin(), base_dir_ / "Frameworks");  // iOS: the cores are bundled (signed) inside the app
#endif
  dirs.push_back(data_dir_ / "cores");
  if (const char* local = SDL_getenv("LOCALAPPDATA"))  // OmniPlay (Python) installs its downloaded cores here
    dirs.push_back(path_from_utf8(local) / "Programs" / "OmniPlay" / "cores");
  dirs.push_back(base_dir_ / ".." / ".." / ".." / ".." / "OmniPlay" / "cores");  // development checkout
#if defined(__linux__) && !defined(__ANDROID__)
  // Cores installed by the distribution (Debian/Ubuntu libretro-* packages) or by RetroArch.
  dirs.emplace_back("/usr/lib/x86_64-linux-gnu/libretro");
  dirs.emplace_back("/usr/lib/libretro");
  if (const char* home = SDL_getenv("HOME")) dirs.push_back(path_from_utf8(home) / ".config" / "retroarch" / "cores");
#endif
  for (const auto& d : dirs) {
    std::error_code ec;
    if (fs::exists(d / file, ec)) return d / file;
  }
  return {};
}

bool App::start_game(const std::string& path) {
  fs::path fpath = path_from_utf8(path);
  if (fold_tr(path_to_utf8(fpath.extension())) == ".ips") {
    pending_ips_ = path;
    toast("Yama seçildi: " + path_to_utf8(fpath.filename()) + " — şimdi oyunu bırak", 5);
    return false;
  }
  Game g;
  if (!game_from_path(path, g)) {
    toast("Bu dosya türü desteklenmiyor");
    return false;
  }
  std::error_code ec;
  if (!fs::exists(fpath, ec)) {
    toast("Oyun dosyası bulunamadı");
    return false;
  }
  stop_game();
  if constexpr (platform::kMobile) {  // no core for these runs on a phone, and nothing can be fetched for them
    const SystemInfo* s = system_by_code(g.system);
    if (g.system == "PS2" || is_external_system(*s) || find_core(core_file_name(*s)).empty()) {
      toast(std::string(s->full) + " bu cihazda çalışmıyor, bilgisayardaki OmniPlay'de açabilirsin", 6);
      return false;
    }
  }
  if (g.system == "PS2" && store_.settings.ps2_mode == "pcsx2") return start_ps2_external(path);
  const SystemInfo* sys = system_by_code(g.system);
  if (is_external_system(*sys)) return sys->code == "PS3" ? start_rpcs3(path) : start_external(*sys, path);
  if (g.system == "PSP" && !fs::exists(data_dir_ / "system" / "PPSSPP" / "ppge_atlas.zim", ec)) {
    // PPSSPP needs its font / firmware pack (from the libretro buildbot) in system/PPSSPP.
    if constexpr (platform::kMobile) {
      size_t size = 0;
      void* data = SDL_LoadFile("system/PPSSPP.zip", &size);  // packed into the APK
      std::vector<uint8_t> zip(static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + (data ? size : 0));
      SDL_free(data);
      std::string err;
      if (zip.empty() || !unzip_all(zip, data_dir_ / "system", err)) {
        toast("PSP dosyaları açılamadı " + err, 6);
        return false;
      }
    } else {
      start_system_download("PPSSPP.zip", path);  // opens the game when the files have arrived
      return false;
    }
  }
  std::string file = core_file_name(*sys);
  fs::path core = find_core(file);
  if (core.empty()) {
    if (store_.settings.auto_download) {
      start_download(file, path);  // opens the game when the core has arrived
    } else {
      toast("Çekirdek yok: " + file + " — Ayarlar > ÇEKİRDEKLER", 5);
    }
    return false;
  }
  core_.set_dirs(data_dir_ / "system", data_dir_ / "saves");
  std::map<std::string, std::string> overrides;
  if (g.system == "PS2") {
    if (!prepare_ps2_bios()) {
      toast("PS2 BIOS yok: kendi BIOS dosyanı " + path_to_utf8(data_dir_ / "system" / "pcsx2" / "bios") + " klasörüne koy", 8);
      return false;
    }
    std::string bios;
    for (const auto& e : fs::directory_iterator(data_dir_ / "system" / "pcsx2" / "bios", ec))
      if (fold_tr(path_to_utf8(e.path().extension())) == ".bin" && bios.empty()) bios = path_to_utf8(e.path().filename());
    overrides = {{"pcsx2_renderer", "Software (SW)"}, {"pcsx2_bios", bios},
                 {"pcsx2_sw_renderer_threads", std::to_string(store_.settings.ps2_threads)}};
    // The GPU renderer (PCSX2's OpenGL, wants OpenGL 4.3) is opt-in ("ps2_gpu"): it garbles some games, e.g. Captain
    // Tsubasa (grey menus, black or flashing matches). Default is the software renderer.
    const bool gpu = store_.settings.ps2_gpu && gl_major_ * 10 + gl_minor_ >= 43;
    if (gpu) overrides["pcsx2_renderer"] = "OpenGL";
    // .pnach cheat files (system/pcsx2/cheats/<CRC>.pnach) are only read when the user turns this on.
    if (store_.settings.ps2_cheats) overrides["pcsx2_enable_cheats"] = "enabled";
    if (store_.settings.auto_perf) {
      // Weak CPUs (school PCs) stall on the software renderer: give it more threads, and run VU1 on its own thread
      // when there are cores to spare.
      const int cpus = SDL_GetNumLogicalCPUCores();
      if (!gpu) overrides["pcsx2_sw_renderer_threads"] = std::to_string(std::clamp(cpus - 2, 1, 8));
      if (cpus >= 4) overrides["pcsx2_mtvu"] = "enabled";
      overrides["pcsx2_upscale_multiplier"] = "1x (Native)";
    }
    toast("PS2 yükleniyor… ilk açılış birkaç saniye sürebilir", 5);
  }
  if (g.system == "PS1") {
    bool bios = false;
    for (const auto& e : fs::directory_iterator(data_dir_ / "system", ec))
      bios |= fold_tr(path_to_utf8(e.path().filename())).starts_with("scph");
    if (!bios) toast("PS1 BIOS yok: kendi BIOS dosyanı (örn. scph5501.bin) system klasörüne koy", 8);
  }
  // IPS: one dropped just before, or one with the same name next to the ROM (not for disc images).
  std::vector<uint8_t> patched;
  bool use_patch = false;
  fs::path ips = !pending_ips_.empty() ? path_from_utf8(pending_ips_) : fs::path(fpath).replace_extension(".ips");
  pending_ips_.clear();
  if (g.system != "PS1" && g.system != "PS2" && fs::exists(ips, ec)) {
    std::ifstream rf(fpath, std::ios::binary), pf(ips, std::ios::binary);
    patched.assign(std::istreambuf_iterator<char>(rf), {});
    std::vector<uint8_t> patch((std::istreambuf_iterator<char>(pf)), {});
    try {
      int n = apply_ips(patched, patch);
      use_patch = true;
      toast("Yama uygulandı: " + path_to_utf8(ips.filename()) + " (" + std::to_string(n) + " kayıt)", 5);
    } catch (const std::exception& ex) {
      toast(std::string("Yama uygulanamadı: ") + ex.what(), 6);
    }
  }
  core_.set_overrides(overrides);
  core_.set_keep_loaded(g.system == "PS2");
  core_.set_keep_565(platform::kMobile);  // TV sticks and phones: upload 16-bit pictures as they are
  std::string err;
  if (!core_.load_core(core, err) || !core_.load_game(path, err, use_patch ? &patched : nullptr)) {
    core_.unload();
    // These consoles need their own BIOS file, which the core only reports in its log.
    for (std::string_view c : {"COL", "NEO", "SAT", "SCD", "3DO"})
      if (g.system == c) err += ". Bu konsol kendi BIOS dosyanı ister: oyun gibi ekleyebilirsin";
    toast(err, 7);
    return false;
  }
  open_audio();
  in_game_ = true;
  paused_ = false;
  game_path_ = path;
  game_title_ = g.title;
  game_started_ = now_;
  frame_acc_ = 0;
  game_system_ = g.system;
  update_presence();
  perf_run_time_ = perf_window_ = 0;
  perf_frames_ = perf_level_ = 0;
  shown_serial_ = 0;
  cheats_ = load_cheats(data_dir_ / "cheats", mesen_cheats_dir(), path_to_utf8(fpath.stem()), cheat_source_);
  if (std::ranges::any_of(cheats_, &Cheat::enabled)) core_.apply_cheats(cheats_);
  store_.remember(path);
  store_.save();
  SDL_SetWindowTitle(window_, ("OmniPlay — " + g.title).c_str());
  return true;
}

void App::open_audio() {
  if (audio_) SDL_DestroyAudioStream(audio_);
  audio_ = nullptr;
  SDL_AudioDeviceID dev = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
  if (!store_.settings.audio_device.empty()) {
    int n = 0;
    if (SDL_AudioDeviceID* ids = SDL_GetAudioPlaybackDevices(&n)) {
      for (int i = 0; i < n; ++i)
        if (const char* name = SDL_GetAudioDeviceName(ids[i]); name && store_.settings.audio_device == name) dev = ids[i];
      SDL_free(ids);
    }
  }
  SDL_AudioSpec spec{SDL_AUDIO_S16, 2, static_cast<int>(std::lround(core_.sample_rate()))};
  audio_ = SDL_OpenAudioDeviceStream(dev, &spec, nullptr, nullptr);
  if (audio_) {
    SDL_SetAudioStreamGain(audio_, store_.settings.volume / 100.0f);
    SDL_ResumeAudioStreamDevice(audio_);
  }
}

void App::stop_game() {
  if (!in_game_) return;
  store_.add_play_time(game_path_, static_cast<int64_t>(now_ - game_started_), static_cast<int64_t>(std::time(nullptr)));
  store_.save();
  core_.unload();
  for (auto* p : pads_) SDL_RumbleGamepad(p, 0, 0, 0);
  if (audio_) SDL_DestroyAudioStream(audio_);
  audio_ = nullptr;
  in_game_ = paused_ = cheats_open_ = false;
  cheats_.clear();
  if (window_) SDL_SetWindowTitle(window_, "OmniPlay");
  update_presence();
}

void App::update_presence() {
  if (!presence_) return;
  discord::Activity a;
  if (in_game_) {
    const SystemInfo* sys = system_by_code(game_system_);
    a.details = game_title_;
    a.state = sys ? sys->full : game_system_;
    a.start = static_cast<int64_t>(std::time(nullptr));
  } else {
    a.details = "Oyun seçiyor";
    a.state = std::to_string(library_.size()) + " oyunluk kütüphane";
  }
  presence_->set(a);
}

fs::path App::state_path() const {
  return data_dir_ / "states" / (path_from_utf8(game_path_).stem().u8string() + u8".state");
}

void App::setup_hw_render() {
  RetroCore::HwHost h;
  const bool es = platform::kMobile;
  const int have = gl_major_ * 10 + gl_minor_;
  h.accepts = [es, have](unsigned type, unsigned major, unsigned minor) {
    const int want = static_cast<int>(major * 10 + minor);
    if (es) {
      if (type == RETRO_HW_CONTEXT_OPENGLES2) return have >= 20;
      if (type == RETRO_HW_CONTEXT_OPENGLES3) return have >= 30;
      if (type == RETRO_HW_CONTEXT_OPENGLES_VERSION) return want <= have;
      return false;
    }
    // Only core-profile GL: legacy (compatibility) GL would need a different window context.
    return type == RETRO_HW_CONTEXT_OPENGL_CORE && want <= have;
  };
  h.preferred = es ? (have >= 30 ? RETRO_HW_CONTEXT_OPENGLES3 : RETRO_HW_CONTEXT_OPENGLES2) : RETRO_HW_CONTEXT_OPENGL_CORE;
  h.framebuffer = [this] { return static_cast<uintptr_t>(hw_fb_ ? hw_fb_->fbo() : 0); };
  h.proc = [](const char* name) { return gl::proc_address(name); };
  h.create = [this](unsigned w, unsigned hh, bool depth, bool stencil) {
    if (!hw_fb_) hw_fb_ = std::make_unique<gl::Framebuffer>();
    // Cores report the size at their highest resolution setting (3DS: 7200x4800); they draw at the default one.
    const unsigned cap = 4096;
    return hw_fb_->create(static_cast<int>(std::min(w, cap)), static_cast<int>(std::min(hh, cap)), depth, stencil);
  };
  h.destroy = [this] {
    if (hw_fb_) hw_fb_->destroy();
  };
  core_.set_hw_host(std::move(h));
}

void App::check_performance(double dt) {
  // Every few seconds: share of each frame's time budget the core used. Above ~92% the game cannot keep full
  // speed, so step to a lighter setting (live options only; ones marked "Restart" by the core are set at start).
  struct Step {
    const char* key;
    const char* value;
  };
  static const Step kPs2[] = {{"pcsx2_ee_cycle_skip", "Mild Underclock"},
                              {"pcsx2_ee_cycle_rate", "75% (Underclock)"},
                              {"pcsx2_blending_accuracy", "Minimum"},
                              {"pcsx2_ee_cycle_skip", "Moderate Underclock"},
                              {"pcsx2_ee_cycle_rate", "60% (Underclock)"}};
  perf_window_ += dt;
  if (perf_window_ < 4.0) return;
  const double budget = perf_frames_ / std::max(1.0, core_.fps());
  const double load = budget > 0 ? perf_run_time_ / budget : 0;
  perf_run_time_ = perf_window_ = 0;
  perf_frames_ = 0;
  if (!store_.settings.auto_perf || game_system_ != "PS2" || load < 0.92) return;
  constexpr int kSteps = static_cast<int>(std::size(kPs2));
  if (perf_level_ >= kSteps) return;
  const Step& s = kPs2[perf_level_++];
  core_.set_variable(s.key, s.value);
  SDL_Log("auto performance: load %.0f%% -> %s = %s", load * 100, s.key, s.value);
  toast("Oyun yavaş: performans için ayar hafifletildi (" + std::to_string(perf_level_) + "/" + std::to_string(kSteps) + ")", 3);
}

void App::update_pointer() {
  // Mouse (and, on phones, a finger: SDL turns touches into mouse events) on the game picture -> libretro pointer.
  float mx = 0, my = 0;
  SDL_MouseButtonFlags b = SDL_GetMouseState(&mx, &my);
  int w = 0, h = 0, pw = 0, ph = 0;
  SDL_GetWindowSize(window_, &w, &h);
  SDL_GetWindowSizeInPixels(window_, &pw, &ph);
  const float px = mx * (w ? static_cast<float>(pw) / static_cast<float>(w) : 1.0f);
  const float py = my * (h ? static_cast<float>(ph) / static_cast<float>(h) : 1.0f);
  const bool inside = game_w_ > 0 && px >= game_x_ && px < game_x_ + game_w_ && py >= game_y_ && py < game_y_ + game_h_;
  auto axis = [](float t) { return static_cast<int16_t>(std::clamp(t * 2.0f - 1.0f, -1.0f, 1.0f) * 32767.0f); };
  core_.set_pointer(inside ? axis((px - game_x_) / game_w_) : -32768, inside ? axis((py - game_y_) / game_h_) : -32768,
                    inside && (b & SDL_BUTTON_LMASK) && !paused_);
}

void App::update_game_input() {
  update_pointer();
  int nkeys = 0;
  const bool* keys = SDL_GetKeyboardState(&nkeys);
  for (int port = 0; port < 2; ++port) {
    PadState ps;
    PadState* pp = nullptr;
    if (port < static_cast<int>(pads_.size())) {
      SDL_Gamepad* p = pads_[port];
      for (int b = 0; b < static_cast<int>(ps.buttons.size()); ++b) ps.buttons[b] = SDL_GetGamepadButton(p, static_cast<SDL_GamepadButton>(b));
      for (int a = 0; a < static_cast<int>(ps.axes.size()); ++a) ps.axes[a] = SDL_GetGamepadAxis(p, static_cast<SDL_GamepadAxis>(a));
      pp = &ps;
      core_.set_analog(port, 0, 0, ps.axes[SDL_GAMEPAD_AXIS_LEFTX]);
      core_.set_analog(port, 0, 1, ps.axes[SDL_GAMEPAD_AXIS_LEFTY]);
      core_.set_analog(port, 1, 0, ps.axes[SDL_GAMEPAD_AXIS_RIGHTX]);
      core_.set_analog(port, 1, 1, ps.axes[SDL_GAMEPAD_AXIS_RIGHTY]);
    }
    uint16_t mask = joypad_mask(store_.settings.input, port, keys, nkeys, pp);
    if (port == 0 && touch_ && !pad_active_ && !paused_) mask |= touch_buttons();
    core_.set_buttons(port, mask);
  }
}

uint16_t App::touch_buttons() {
  // Fingers on the on-screen pad (phones), or the left mouse button when testing with --touch on a desktop.
  ImVec2 d = ImGui::GetIO().DisplaySize;
  std::vector<Finger> fingers;
  int ndev = 0;
  if (SDL_TouchID* devs = SDL_GetTouchDevices(&ndev)) {
    for (int i = 0; i < ndev; ++i) {
      int nf = 0;
      if (SDL_Finger** f = SDL_GetTouchFingers(devs[i], &nf)) {
        for (int k = 0; k < nf; ++k) fingers.push_back({f[k]->x * d.x, f[k]->y * d.y});
        SDL_free(f);
      }
    }
    SDL_free(devs);
  }
  float mx = 0, my = 0;
  if (!platform::kMobile && (SDL_GetMouseState(&mx, &my) & SDL_BUTTON_LMASK)) fingers.push_back({mx, my});
  bool pause = false;
  uint16_t mask = touch_mask(touch_layout(d.x, d.y), fingers, &pause);
  if (pause) paused_ = true;
  if (now_ < tap_until_) mask |= tap_mask_;
  else tap_mask_ = 0;
  touch_mask_ = mask;
  return mask;
}

void App::apply_rumble() {
  for (size_t port = 0; port < pads_.size() && port < 2; ++port) {
    uint16_t s = store_.settings.input.rumble && in_game_ && !paused_ ? core_.rumble_strong(static_cast<unsigned>(port)) : 0;
    uint16_t w = store_.settings.input.rumble && in_game_ && !paused_ ? core_.rumble_weak(static_cast<unsigned>(port)) : 0;
    if (s != rumble_sent_[port][0] || w != rumble_sent_[port][1] || s || w) {
      SDL_RumbleGamepad(pads_[port], s, w, s || w ? 200 : 0);  // refreshed every frame while active
      rumble_sent_[port][0] = s;
      rumble_sent_[port][1] = w;
    }
  }
}

void App::run_game_frames(double dt) {
  if (paused_ || !core_.loaded()) return;
  const bool* k = SDL_GetKeyboardState(nullptr);
  bool fast = k[SDL_SCANCODE_TAB];
  double frame_dt = 1.0 / core_.fps();
  frame_acc_ += dt * (fast ? 4.0 : 1.0);
  // Keep the sound buffer between ~40 and ~120 ms: run a little faster or slower instead of crackling.
  double queued = audio_ ? SDL_GetAudioStreamQueued(audio_) / (4.0 * core_.sample_rate()) : 0.08;
  if (!fast && queued > 0.12) frame_acc_ -= frame_dt * 0.25;
  if (!fast && queued < 0.04) frame_acc_ += frame_dt * 0.25;
  int ran = 0;
  while (frame_acc_ >= frame_dt && ran < (fast ? 8 : 3)) {
    const uint64_t t0 = SDL_GetPerformanceCounter();
    core_.run();
    perf_run_time_ += static_cast<double>(SDL_GetPerformanceCounter() - t0) / static_cast<double>(SDL_GetPerformanceFrequency());
    ++perf_frames_;
    frame_acc_ -= frame_dt;
    ++ran;
    auto& a = core_.audio();
    if (audio_ && !fast && !a.empty()) SDL_PutAudioStreamData(audio_, a.data(), static_cast<int>(a.size() * sizeof(int16_t)));
    a.clear();
  }
  if (frame_acc_ > 0.25) frame_acc_ = 0;  // after a stall (window drag) do not try to catch up
  if (!fast) check_performance(dt);
  if (core_.hw_rendered()) {
    // The core drew with OpenGL into hw_fb_ and may have left any state behind.
    int pw = 0, ph = 0;
    SDL_GetWindowSizeInPixels(window_, &pw, &ph);
    gl::reset_state_after_core(pw, ph);
    if (core_.frame_serial() != shown_serial_ && hw_fb_) {
      tex_->show_external(hw_fb_->texture(), hw_fb_->width(), hw_fb_->height(), static_cast<int>(core_.width()),
                          static_cast<int>(core_.height()), core_.hw_bottom_left());
      shown_serial_ = core_.frame_serial();
    }
  } else if (core_.frame_serial() != shown_serial_) {
    tex_->upload(core_.frame(), static_cast<int>(core_.width()), static_cast<int>(core_.height()), core_.frame_is_565());
    shown_serial_ = core_.frame_serial();
  }
  for (auto& m : core_.messages()) toast(m, 3);
  core_.messages().clear();
}

// ---------------------------------------------------------------- events

void App::handle_menu_key(SDL_Keycode key) {
  switch (key) {
    case SDLK_UP: move_selection(-1); break;
    case SDLK_DOWN: move_selection(1); break;
    case SDLK_PAGEUP: move_selection(-8); break;
    case SDLK_PAGEDOWN: move_selection(8); break;
    case SDLK_HOME: sel_ = 0; break;
    case SDLK_END: move_selection(1 << 20); break;
    case SDLK_LEFT: step_view(-1); break;
    case SDLK_RIGHT:
    case SDLK_TAB: step_view(1); break;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
    case SDLK_SELECT: {  // TV remote OK
      auto list = games();
      if (list.empty() && tv_) {
        open_send();
        break;
      }
      if (!list.empty()) start_game(list[std::clamp(sel_, 0, static_cast<int>(list.size()) - 1)].path);
      break;
    }
    case SDLK_F2: toggle_favorite_selected(); break;
    case SDLK_F3: settings_open_ = true; break;
    case SDLK_F5: rescan(); toast("Kütüphane yenilendi: " + std::to_string(library_.size()) + " oyun"); break;
    case SDLK_F10: install_update(); break;
    case SDLK_ESCAPE:
      if (!query_.empty()) query_.clear(), sel_ = 0;
      else quit_ = true;
      break;
    case SDLK_BACKSPACE:
      while (!query_.empty() && (static_cast<unsigned char>(query_.back()) & 0xC0) == 0x80) query_.pop_back();
      if (!query_.empty()) query_.pop_back();
      sel_ = 0;
      break;
    default: break;
  }
}

void App::handle_menu_button(SDL_GamepadButton b) {
  switch (b) {
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: step_view(-1); break;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: step_view(1); break;
    case SDL_GAMEPAD_BUTTON_SOUTH: handle_menu_key(SDLK_RETURN); break;
    case SDL_GAMEPAD_BUTTON_NORTH: toggle_favorite_selected(); break;
    case SDL_GAMEPAD_BUTTON_START: settings_open_ = true; break;
    case SDL_GAMEPAD_BUTTON_EAST: query_.clear(), sel_ = 0; break;
    default: break;
  }
}

void App::update_held_navigation(double dt) {
  // Up/down on the first pad (d-pad or left stick) moves through the list, repeating while held.
  int dir = 0;
  if (!pads_.empty()) {
    SDL_Gamepad* p = pads_[0];
    int16_t ly = SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFTY);
    if (SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_DPAD_UP) || ly < -20000) dir = -1;
    if (SDL_GetGamepadButton(p, SDL_GAMEPAD_BUTTON_DPAD_DOWN) || ly > 20000) dir = 1;
  }
  if (dir != held_dir_) {
    held_dir_ = dir;
    held_time_ = 0;
    repeat_at_ = 0.38;
    if (dir) move_selection(dir);
    return;
  }
  if (!dir) return;
  held_time_ += dt;
  if (held_time_ >= repeat_at_) {
    move_selection(dir);
    repeat_at_ += held_time_ > 1.5 ? 0.04 : 0.09;
  }
}

void App::handle_event(const SDL_Event& e) {
  if (waiting_ && capture_binding(e)) return;  // the controller screen is waiting for a key or button
  ImGui_ImplSDL3_ProcessEvent(&e);
  switch (e.type) {
    case SDL_EVENT_QUIT: quit_ = true; return;
    case SDL_EVENT_GAMEPAD_ADDED:
      if (SDL_Gamepad* p = SDL_OpenGamepad(e.gdevice.which)) {
        std::string name = fold_tr(SDL_GetGamepadName(p) ? SDL_GetGamepadName(p) : "");
        SDL_Log("gamepad: %s", name.c_str());
        // TV boxes report their power keypad and voice-search button as gamepads: not players.
        if (name.find("keypad") != std::string::npos || name.find("virtual") != std::string::npos ||
            name.find("search") != std::string::npos) {
          SDL_CloseGamepad(p);
          return;
        }
        // The TV remote stays usable as a pad, but a real controller is always player 1.
        bool remote = name.find(" rc") != std::string::npos || name.find("remote") != std::string::npos ||
                      name.find("receiver") != std::string::npos;  // e.g. "mstar smart tv ir receiver"
        if (remote) {
          pads_.push_back(p);
          remote_pads_.push_back(SDL_GetGamepadID(p));
        }
        else pads_.insert(std::ranges::find_if(pads_, [](SDL_Gamepad* q) {
          std::string n = fold_tr(SDL_GetGamepadName(q) ? SDL_GetGamepadName(q) : "");
          return n.find(" rc") != std::string::npos || n.find("remote") != std::string::npos;
        }), p);
      }
      return;
    case SDL_EVENT_FINGER_DOWN:
      pad_active_ = false;  // touching the screen brings the on-screen pad back
      if (in_game_ && touch_ && !paused_) {
        // A quick tap can start and end between two frames: hold what it hit for a few frames.
        ImVec2 d = ImGui::GetIO().DisplaySize;
        bool pause = false;
        tap_mask_ |= touch_mask(touch_layout(d.x, d.y), {{e.tfinger.x * d.x, e.tfinger.y * d.y}}, &pause);
        tap_until_ = now_ + 0.1;
        if (pause) paused_ = true;
      }
      break;
    case SDL_EVENT_GAMEPAD_REMOVED:
      std::erase(remote_pads_, e.gdevice.which);
      std::erase_if(pads_, [&](SDL_Gamepad* p) {
        if (SDL_GetGamepadID(p) != e.gdevice.which) return false;
        SDL_CloseGamepad(p);
        return true;
      });
      return;
    case SDL_EVENT_DROP_FILE: {
      std::string p = e.drop.data ? e.drop.data : "";
      std::error_code ec;
      if (fs::is_directory(path_from_utf8(p), ec)) add_library_dir(p);
      else start_game(p);
      return;
    }
    default: break;
  }
  bool key = e.type == SDL_EVENT_KEY_DOWN;
  bool pad = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
  // A real controller is in use: hide the on-screen pad and show controller hints. The TV remote, which also arrives as
  // a gamepad, and the keyboard or mouse bring the other hints back.
  if (pad) pad_active_ = std::ranges::find(remote_pads_, e.gbutton.which) == remote_pads_.end();
  else if ((key && (!platform::kMobile || tv_)) || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) pad_active_ = false;
  if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) {
    bool down = e.type == SDL_EVENT_KEY_DOWN;
    if (e.key.key == SDLK_SELECT) ImGui::GetIO().AddKeyEvent(ImGuiKey_Space, down);  // TV remote OK presses the focused button
  }
  if (welcome_) {  // any key, button or touch closes the welcome card (and does nothing else)
    if (key || pad || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
      welcome_ = false;
      store_.settings.welcome_seen = true;
      store_.save();
    }
    return;
  }
  if (key && e.key.key == SDLK_MENU && !in_game_) {
    settings_open_ = !settings_open_;
    return;
  }
  if (key && e.key.key == SDLK_AC_BACK && tv_ && !in_game_ && !settings_open_ && !controller_open_ && !cheats_open_ &&
      !send_open_ && query_.empty()) {
    settings_open_ = true;  // TV: back on the home screen opens the menu (it has "Çık")
    return;
  }
  if (key && e.key.key == SDLK_AC_BACK) {  // Android back: close the top window, pause the game, clear the search
    SDL_Event esc = e;
    esc.key.key = SDLK_ESCAPE;
    esc.key.scancode = SDL_SCANCODE_ESCAPE;
    if (!in_game_ && !settings_open_ && !controller_open_ && !cheats_open_ && !send_open_ && query_.empty()) return;  // stay in the menu
    handle_event(esc);
    return;
  }
  if (key && e.key.key == SDLK_F11) {
    bool fs_on = SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN;
    SDL_SetWindowFullscreen(window_, !fs_on);
    return;
  }
  if (settings_open_ || controller_open_ || cheats_open_ || send_open_) {
    if ((key && e.key.key == SDLK_ESCAPE) || (pad && e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST)) {
      if (send_open_) send_open_ = false, send_.stop();
      else if (controller_open_) controller_open_ = false;  // topmost window first
      else if (cheats_open_) cheats_open_ = false;
      else settings_open_ = false;
    }
    return;  // everything else goes to ImGui
  }
  if (in_game_) {
    bool guide = pad && (e.gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE ||
                         (e.gbutton.button == SDL_GAMEPAD_BUTTON_START &&
                          SDL_GetGamepadButton(SDL_GetGamepadFromID(e.gbutton.which), SDL_GAMEPAD_BUTTON_BACK)));
    if ((key && e.key.key == SDLK_ESCAPE) || guide || (paused_ && pad && e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST)) {
      paused_ = !paused_;
      return;
    }
    if (key && !e.key.repeat) {
      if (e.key.key == SDLK_F6) {
        cheats_open_ = paused_ = true;
      } else if (e.key.key == SDLK_F2) {
        toast(core_.save_state(state_path()) ? "Kaydedildi (F4 ile yükle)" : "Kaydedilemedi", 1.5);
      } else if (e.key.key == SDLK_F4) {
        toast(core_.load_state(state_path()) ? "Kayıt yüklendi" : "Kayıt yok", 1.5);
      }
    }
    return;
  }
  if (key) handle_menu_key(e.key.key);
  if (pad && e.gbutton.button != SDL_GAMEPAD_BUTTON_DPAD_UP && e.gbutton.button != SDL_GAMEPAD_BUTTON_DPAD_DOWN)
    handle_menu_button(static_cast<SDL_GamepadButton>(e.gbutton.button));
  if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX) {
    static int last = 0;  // a stick flick left/right moves one card
    int now = e.gaxis.value < -24000 ? -1 : e.gaxis.value > 24000 ? 1 : 0;
    if (now && now != last) step_view(now);
    last = now;
  }
  if (e.type == SDL_EVENT_TEXT_INPUT && !(SDL_GetModState() & SDL_KMOD_CTRL)) {
    query_ += e.text.text;
    sel_ = 0;
  }
}

// ---------------------------------------------------------------- loop

int App::run() {
  if (!init()) return 1;
  if (!platform::kMobile) SDL_StartTextInput(window_);  // phones: only when the search box is tapped (soft keyboard)
  uint64_t freq = SDL_GetPerformanceFrequency(), prev = SDL_GetPerformanceCounter();
  int frame = 0;
  while (!quit_) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) handle_event(e);
    uint64_t t = SDL_GetPerformanceCounter();
    double dt = std::min(0.1, static_cast<double>(t - prev) / static_cast<double>(freq));
    if (!opt_.shot.empty()) dt = 1.0 / 60;  // screenshots: deterministic animation
    prev = t;
    now_ += dt;

    // ImGui navigation only while a settings or pause window is open; the menu has its own controls.
    ImGuiIO& io = ImGui::GetIO();
    bool overlay = settings_open_ || controller_open_ || cheats_open_ || send_open_ || (in_game_ && paused_);
    io.ConfigFlags = overlay ? (ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad) : 0;
    poll_download();
    if (update_manual_ && update_state_ >= 2) {  // F10 asked for a check: say how it ended
      update_manual_ = false;
      if (update_state_ == 3) toast("Yeni sürüm " + update_version_ + " bulundu: indirmek için tekrar F10", 5);
      else if (update_state_ == 2) toast(std::string("OmniPlay güncel (") + OMNIPLAY_VERSION + ")", 3);
      else toast("Sürüm denetlenemedi: internet bağlantısını kontrol et", 4);
    }
    if (int n = platform::take_imported()) {
      rescan();
      toast(std::to_string(n) + " dosya eklendi", 2.5);
    }
    if (platform::take_picker_missing()) open_send();  // no document picker on this TV: send from a phone instead
    if (int n = send_.take_new()) {
      rescan();
      toast(std::to_string(n) + " dosya geldi", 2.5);
    }
    if (external_) {  // PCSX2 closed: back to the menu
      int code = 0;
      if (SDL_WaitProcess(external_, false, &code)) {
        SDL_DestroyProcess(external_);
        external_ = nullptr;
        SDL_RestoreWindow(window_);
        SDL_RaiseWindow(window_);
      }
    }
    if (in_game_) {
      update_game_input();
      run_game_frames(dt);
    } else if (!overlay && !welcome_) {
      update_held_navigation(dt);
    }
    apply_rumble();

    int w = 0, h = 0, pw = 0, ph = 0;
    SDL_GetWindowSize(window_, &w, &h);
    SDL_GetWindowSizeInPixels(window_, &pw, &ph);
    float scale = std::clamp(std::min(h / 720.0f, w / 1280.0f), 0.62f, 3.0f) * (static_cast<float>(pw) / std::max(1, w));
    if (tv_) scale *= 1.12f;  // read from the sofa
    ui_scale_ = scale / (static_cast<float>(pw) / std::max(1, w));
    if (std::abs(scale - fonts_scale_) > 0.06f) build_fonts(scale);
    io.FontGlobalScale = 1.0f / (static_cast<float>(pw) / std::max(1, w));

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    draw_frame(now_);
    ImGui::Render();

    glViewport(0, 0, pw, ph);
    glClearColor(0.016f, 0.024f, 0.1f, 1);
    if (in_game_) glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    if (in_game_ && tex_->width()) {
      // Fit the picture with the core's aspect ratio, centred.
      const std::string& mode = store_.settings.aspect;
      float aspect = mode == "4:3" ? 4.0f / 3.0f : mode == "doldur" ? static_cast<float>(pw) / ph : core_.aspect();
      int gw = pw, gh = static_cast<int>(pw / aspect);
      if (gh > ph) gh = ph, gw = static_cast<int>(ph * aspect);
      tex_->draw(*shader_, (pw - gw) / 2, (ph - gh) / 2, gw, gh, static_cast<float>(now_));
      game_x_ = static_cast<float>((pw - gw) / 2);  // centred, so the same from the top as from the bottom
      game_y_ = static_cast<float>(ph - gh - (ph - gh) / 2);
      game_w_ = static_cast<float>(gw);
      game_h_ = static_cast<float>(gh);
      glViewport(0, 0, pw, ph);
    }
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

    if (in_game_ && frame == opt_.frames - 5) {  // screenshots of the in-game menus
      if (opt_.screen == "pause") paused_ = true;
      if (opt_.screen == "cheats") paused_ = cheats_open_ = true;
    }
    if (!opt_.shot.empty() && ++frame >= opt_.frames) {
      auto px = gl::read_pixels(pw, ph);
      if (!save_png(opt_.shot, px.data(), pw, ph)) SDL_Log("could not write %s", path_to_utf8(opt_.shot).c_str());
      quit_ = true;
    }
    SDL_GL_SwapWindow(window_);
  }
  SDL_StopTextInput(window_);
  stop_game();
  store_.save();
  return 0;
}

}  // namespace op
