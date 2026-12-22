// Secondary screens and background jobs: controller mapping, cheats, core downloads, updates, PS2 helpers.
#include <imgui.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>

#include "app.hpp"
#include "net.hpp"
#include "platform.hpp"
#include "systems.hpp"
#include "utf8.hpp"

namespace fs = std::filesystem;

namespace op {

// ---------------------------------------------------------------- controller mapping

bool App::capture_binding(const SDL_Event& e) {
  Waiting w = *waiting_;
  Binding b;
  if (e.type == SDL_EVENT_KEY_DOWN) {
    if (e.key.scancode == SDL_SCANCODE_ESCAPE) {
      waiting_.reset();
      return true;
    }
    if (e.key.scancode == SDL_SCANCODE_BACKSPACE || e.key.scancode == SDL_SCANCODE_DELETE) {
      b = {};  // clear the binding
    } else if (!w.pad) {
      b = {Binding::Key, e.key.scancode, 0};
    } else {
      return true;
    }
  } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && w.pad) {
    b = {Binding::Button, e.gbutton.button, 0};
  } else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && w.pad && std::abs(e.gaxis.value) > 24000) {
    bool trigger = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
    if (trigger && e.gaxis.value < 0) return true;
    b = {Binding::Axis, e.gaxis.axis, e.gaxis.value > 0 ? 1 : -1};
  } else {
    return e.type == SDL_EVENT_KEY_UP || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP || e.type == SDL_EVENT_TEXT_INPUT;
  }
  PlayerMap& m = store_.settings.input.players[w.player];
  (w.pad ? m.pad : m.key)[w.id] = b;
  store_.save();
  waiting_.reset();
  return true;
}

void App::draw_controller() {
  ImGuiIO& io = ImGui::GetIO();
  const float S = ui_scale_;
  ImGui::SetNextWindowPos({io.DisplaySize.x / 2, io.DisplaySize.y / 2}, ImGuiCond_Always, {0.5f, 0.5f});
  ImGui::SetNextWindowSize({std::min(720 * S, io.DisplaySize.x - 40), std::min(640 * S, io.DisplaySize.y - 40)});
  ImGui::PushFont(f_ui_);
  if (!ImGui::Begin("Kontroller", &controller_open_, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
    ImGui::End();
    ImGui::PopFont();
    return;
  }
  if (waiting_ && now_ - waiting_->since > 6) waiting_.reset();
  for (int p = 0; p < 2; ++p) {
    if (p) ImGui::SameLine();
    std::string label = "Oyuncu " + std::to_string(p + 1);
    if (ImGui::RadioButton(label.c_str(), ctrl_player_ == p)) ctrl_player_ = p;
  }
  ImGui::SameLine(0, 30 * S);
  if (ctrl_player_ < static_cast<int>(pads_.size()))
    ImGui::TextDisabled("Kol: %s", SDL_GetGamepadName(pads_[ctrl_player_]) ? SDL_GetGamepadName(pads_[ctrl_player_]) : "?");
  else
    ImGui::TextDisabled("Bu oyuncu için kol takılı değil");
  ImGui::TextDisabled("Bir kutuya tıkla, sonra tuşa ya da kol tuşuna bas. Backspace siler, ESC vazgeçer.");

  InputConfig& cfg = store_.settings.input;
  PlayerMap& m = cfg.players[ctrl_player_];
  static const int order[] = {kUp, kDown, kLeft, kRight, kB, kA, kY, kX, kL, kR, kL2, kR2, kSelect, kStart, kL3, kR3};
  if (ImGui::BeginTable("map", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp, {0, 360 * S})) {
    ImGui::TableSetupColumn("Tuş", ImGuiTableColumnFlags_WidthFixed, 110 * S);
    ImGui::TableSetupColumn("Klavye");
    ImGui::TableSetupColumn("Kol");
    ImGui::TableHeadersRow();
    for (int id : order) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(retro_button_name(id));
      for (int pad = 0; pad < 2; ++pad) {
        ImGui::TableNextColumn();
        bool here = waiting_ && waiting_->player == ctrl_player_ && waiting_->id == id && waiting_->pad == pad;
        std::string text = here ? (pad ? "Kol tuşuna bas…" : "Klavyede bas…") : binding_label(pad ? m.pad[id] : m.key[id]);
        ImGui::PushID(id * 2 + pad);
        if (ImGui::Button(text.c_str(), {-1, 0})) waiting_ = Waiting{ctrl_player_, id, pad != 0, now_};
        ImGui::PopID();
      }
    }
    ImGui::EndTable();
  }
  bool changed = false;
  ImGui::SetNextItemWidth(260 * S);
  changed |= ImGui::SliderFloat("Çubuk / tetik ölü bölgesi", &cfg.deadzone, 0.2f, 0.8f, "%.1f");
  changed |= ImGui::Checkbox("Sol çubuk D-pad gibi çalışsın", &cfg.analog_dpad);
  ImGui::SameLine();
  changed |= ImGui::Checkbox("Titreşim", &cfg.rumble);
  if (ImGui::Button("Bu oyuncu için varsayılana dön")) {
    cfg.players[ctrl_player_] = default_input().players[ctrl_player_];
    changed = true;
  }
  ImGui::SameLine();
  if (ImGui::Button("Kapat")) controller_open_ = false;
  if (changed) store_.save();
  ImGui::End();
  ImGui::PopFont();
}

// ---------------------------------------------------------------- cheats

void App::draw_cheats() {
  ImGuiIO& io = ImGui::GetIO();
  const float S = ui_scale_;
  ImGui::SetNextWindowPos({io.DisplaySize.x / 2, io.DisplaySize.y / 2}, ImGuiCond_Always, {0.5f, 0.5f});
  ImGui::SetNextWindowSize({std::min(760 * S, io.DisplaySize.x - 40), std::min(560 * S, io.DisplaySize.y - 40)});
  ImGui::PushFont(f_ui_);
  if (!ImGui::Begin("Hileler", &cheats_open_, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
    ImGui::End();
    ImGui::PopFont();
    return;
  }
  std::string stem = path_to_utf8(path_from_utf8(game_path_).stem());
  ImGui::TextDisabled("%s%s", cheat_source_.empty() ? "Kaynak: yok" : ("Kaynak: " + cheat_source_).c_str(),
                      "   ·   Pro Action Replay / Game Genie kodları; birden fazla kod '+' ile");
  bool changed = false;
  int remove = -1;
  if (ImGui::BeginTable("cheats", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp, {0, 300 * S})) {
    ImGui::TableSetupColumn("Açık", ImGuiTableColumnFlags_WidthFixed, 50 * S);
    ImGui::TableSetupColumn("Açıklama");
    ImGui::TableSetupColumn("Kod");
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 60 * S);
    ImGui::TableHeadersRow();
    for (int i = 0; i < static_cast<int>(cheats_.size()); ++i) {
      Cheat& c = cheats_[i];
      ImGui::PushID(i);
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      changed |= ImGui::Checkbox("##on", &c.enabled);
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(c.desc.c_str());
      ImGui::TableNextColumn();
      ImGui::TextDisabled("%s", c.code.c_str());
      ImGui::TableNextColumn();
      if (ImGui::SmallButton("Sil")) remove = i;
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  if (remove >= 0) {
    cheats_.erase(cheats_.begin() + remove);
    changed = true;
  }
  ImGui::SeparatorText("YENİ HİLE");
  ImGui::SetNextItemWidth(240 * S);
  ImGui::InputTextWithHint("##desc", "Açıklama (örn. Sonsuz can)", cheat_desc_, sizeof cheat_desc_);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(-90 * S);
  ImGui::InputTextWithHint("##code", "Kod (örn. 7E0DBE:09)", cheat_code_, sizeof cheat_code_);
  ImGui::SameLine();
  if (ImGui::Button("Ekle", {-1, 0}) && cheat_code_[0]) {
    cheats_.push_back({cheat_desc_[0] ? cheat_desc_ : "Hile " + std::to_string(cheats_.size() + 1), cheat_code_, true});
    cheat_desc_[0] = cheat_code_[0] = 0;
    changed = true;
  }
  if (changed) {
    save_cheats(data_dir_ / "cheats", stem, cheats_);
    cheat_source_ = "kayıtlı";
    if (!core_.apply_cheats(cheats_)) toast("Bu çekirdek hile desteklemiyor", 3);
  }
  ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
  ImGui::TextWrapped("RetroArch .cht dosyalarını OmniPlay'in cheats klasörüne koyabilirsin (oyunla aynı adla başlasın).");
  ImGui::PopStyleColor();
  if (ImGui::Button("Kapat")) cheats_open_ = false;
  ImGui::End();
  ImGui::PopFont();
}

// ---------------------------------------------------------------- core download

void App::start_download(const std::string& core_file, const std::string& then_open) {
  if (download_ && !download_->done) {
    toast("Başka bir indirme sürüyor", 2);
    return;
  }
  if (download_ && download_->worker.joinable()) download_->worker.join();
  download_ = std::make_unique<Download>();
  download_->file = core_file;
  download_->then_open = then_open;
  fs::path dest = data_dir_ / "cores";
  Download* d = download_.get();
  d->worker = std::thread([d, dest] {
    d->ok = download_core(d->file, dest, d->error, &d->progress);
    d->done = true;
  });
  toast("Bu sistem ilk kez açılıyor: çekirdek indiriliyor (" + core_file + ")", 4);
}

void App::start_system_download(const std::string& pack, const std::string& then_open) {
  if (download_ && !download_->done) {
    toast("Başka bir indirme sürüyor", 2);
    return;
  }
  if (download_ && download_->worker.joinable()) download_->worker.join();
  download_ = std::make_unique<Download>();
  download_->file = "__system__" + pack;
  download_->then_open = then_open;
  fs::path dest = data_dir_ / "system";
  Download* d = download_.get();
  d->worker = std::thread([d, dest, pack] {
    d->ok = download_system_files(pack, dest, d->error, &d->progress);
    d->done = true;
  });
  toast("İlk PSP oyunu: PPSSPP'nin yazı tipi ve sistem dosyaları indiriliyor (10 MB)", 5);
}

void App::start_rpcs3_download(const std::string& then_open) {
  if (download_ && !download_->done) {
    toast("Başka bir indirme sürüyor", 2);
    return;
  }
  if (download_ && download_->worker.joinable()) download_->worker.join();
  download_ = std::make_unique<Download>();
  download_->file = "__rpcs3__";
  download_->then_open = then_open;
  fs::path dest = data_dir_ / "tools" / "rpcs3";
  Download* d = download_.get();
  d->worker = std::thread([d, dest] {
    fs::path exe;
    d->ok = download_rpcs3(dest, exe, d->error, &d->progress);
    if (d->ok) d->error = path_to_utf8(exe);  // carries the program path back to the main thread
    d->done = true;
  });
  toast("İlk PS3 oyunu: PS3 emülatörü RPCS3 indiriliyor (35 MB, rpcs3.net)", 5);
}

void App::start_emulator_download(const std::string& system_code, const std::string& then_open) {
  if (download_ && !download_->done) {
    toast("Başka bir indirme sürüyor", 2);
    return;
  }
  if (download_ && download_->worker.joinable()) download_->worker.join();
  download_ = std::make_unique<Download>();
  download_->file = "__emu__" + system_code;
  download_->then_open = then_open;
  fs::path dest = data_dir_ / "tools" / ("emu-" + system_code);
  Download* d = download_.get();
  d->worker = std::thread([d, dest, system_code] {
    fs::path exe;
    d->ok = download_emulator(system_code, dest, exe, d->error, &d->progress);
    if (d->ok) d->error = path_to_utf8(exe);
    d->done = true;
  });
  const char* what = system_code == "WIIU" ? "Wii U emülatörü Cemu" : system_code == "XBOX" ? "Xbox emülatörü xemu" : "Xbox 360 emülatörü Xenia";
  toast(std::string("İlk oyun: ") + what + " indiriliyor (resmî GitHub sürümü)", 5);
}

void App::poll_download() {
  if (!download_ || !download_->done) return;
  if (download_->worker.joinable()) download_->worker.join();
  auto d = std::move(download_);
  if (d->file == "__rpcs3__") {
    if (!d->ok) {
      toast("RPCS3 indirilemedi: " + d->error, 6);
      return;
    }
    store_.settings.rpcs3_path = d->error;
    store_.save();
    toast("RPCS3 hazır", 2);
    if (!d->then_open.empty()) start_game(d->then_open);
    return;
  }
  if (d->file.starts_with("__emu__")) {
    std::string code = d->file.substr(7);
    if (!d->ok) {
      toast("Emülatör indirilemedi: " + d->error, 6);
      return;
    }
    (code == "WIIU" ? store_.settings.cemu_path : code == "XBOX" ? store_.settings.xemu_path : store_.settings.xenia_path) = d->error;
    store_.save();
    toast("Emülatör hazır", 2);
    if (!d->then_open.empty()) start_game(d->then_open);
    return;
  }
  if (d->file.starts_with("__system__")) {
    if (!d->ok) {
      toast("Sistem dosyaları indirilemedi: " + d->error, 6);
      return;
    }
    toast("Sistem dosyaları hazır", 2);
    if (!d->then_open.empty()) start_game(d->then_open);
    return;
  }
  if (d->file == "__update__") {
    if (!d->ok) {
      toast("Güncelleme indirilemedi: " + d->error, 6);
      return;
    }
    // The installer replaces this program: start it and close.
    std::string setup = path_to_utf8(data_dir_ / "temp" / "OmniPlay-Setup.exe");
    // /RELAUNCH=1: the installer starts OmniPlay again when it is done (silent installs skip the "launch" page).
    const char* args[] = {setup.c_str(), "/SILENT", "/NORESTART", "/RELAUNCH=1", nullptr};
    if (SDL_Process* p = SDL_CreateProcess(args, false)) {
      SDL_DestroyProcess(p);
      quit_ = true;
    } else {
      toast(std::string("Kurulum başlatılamadı: ") + SDL_GetError(), 6);
    }
    return;
  }
  if (!d->ok) {
    toast("Çekirdek indirilemedi: " + d->error, 6);
    return;
  }
  toast("Çekirdek hazır: " + d->file, 2);
  if (!d->then_open.empty()) start_game(d->then_open);
}

void App::draw_download() {
  if (!download_ || download_->done) return;
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  const float S = ui_scale_, fu = f_ui_->FontSize * ImGui::GetIO().FontGlobalScale;
  ImVec2 d = ImGui::GetIO().DisplaySize;
  float w = 420 * S;
  ImVec2 a{(d.x - w) / 2, 18 * S}, b{a.x + w, a.y + 64 * S};
  dl->AddRectFilled(a, b, IM_COL32(10, 15, 51, 245), 8 * S);
  dl->AddRect(a, b, IM_COL32(79, 116, 255, 255), 8 * S);
  std::string t = download_->file == "__update__" ? "Güncelleme indiriliyor…" : "Çekirdek indiriliyor: " + download_->file;
  dl->AddText(f_ui_, fu, {a.x + 16 * S, a.y + 10 * S}, IM_COL32(240, 244, 255, 255), t.c_str());
  float p = std::clamp(download_->progress.load(), 0.f, 1.f);
  ImVec2 ba{a.x + 16 * S, b.y - 20 * S}, bb{b.x - 16 * S, b.y - 12 * S};
  dl->AddRectFilled(ba, bb, IM_COL32(30, 38, 80, 255), 4 * S);
  dl->AddRectFilled(ba, {ba.x + (bb.x - ba.x) * p, bb.y}, IM_COL32(143, 208, 255, 255), 4 * S);
}

// ---------------------------------------------------------------- updates

void App::check_updates_async() {
  if (update_state_ == 1) return;
  if (update_worker_.joinable()) update_worker_.join();  // a finished earlier check
  update_state_ = 1;
  update_worker_ = std::thread([this] {
    // The connection to GitHub fails now and then (proxies, DPI tools): try three times before giving up.
    nlohmann::json j;
    for (int attempt = 0; attempt < 3 && !j.is_object(); ++attempt) {
      if (attempt) SDL_Delay(1500);
      std::vector<uint8_t> body;
      std::string err;
      if (http_get("https://api.github.com/repos/tarikfnaf13/omniplay/releases/latest", body, err))
        j = nlohmann::json::parse(body.begin(), body.end(), nullptr, false);
    }
    if (!j.is_object()) {
      update_state_ = 4;
      return;
    }
    std::string tag = j.value("tag_name", std::string{});
    // 0.x releases are the Python edition; the native edition starts at 1.0.
    if (version_number(tag) < version_number("1.0.0") || version_number(tag) <= version_number(OMNIPLAY_VERSION)) {
      update_state_ = 2;
      return;
    }
    for (const auto& a : j.value("assets", nlohmann::json::array())) {
      std::string name = a.value("name", std::string{});
      if (name.find("Setup") != std::string::npos && name.ends_with(".exe")) {
        std::lock_guard lock(update_mu_);
        update_version_ = tag[0] == 'v' || tag[0] == 'V' ? tag.substr(1) : tag;
        update_url_ = a.value("browser_download_url", std::string{});
        update_state_ = 3;
        return;
      }
    }
    update_state_ = 2;  // a newer tag without a Windows installer (yet)
  });
}

void App::install_update() {
  std::string url;
  {
    std::lock_guard lock(update_mu_);
    url = update_url_;
  }
  if (url.empty()) {  // nothing known yet (the startup check failed, or a release came out since): look now
    if (update_state_ != 1) {
      update_manual_ = true;
      check_updates_async();
    }
    toast("Güncelleme aranıyor…", 2);
    return;
  }
  if (download_ && !download_->done) return;
  if (download_ && download_->worker.joinable()) download_->worker.join();
  download_ = std::make_unique<Download>();
  download_->file = "__update__";
  fs::path dest = data_dir_ / "temp" / "OmniPlay-Setup.exe";
  Download* d = download_.get();
  d->worker = std::thread([d, url, dest] {
    std::vector<uint8_t> exe;
    if (http_get(url, exe, d->error, &d->progress)) {
      std::error_code ec;
      fs::create_directories(dest.parent_path(), ec);
      std::ofstream f(dest, std::ios::binary | std::ios::trunc);
      f.write(reinterpret_cast<const char*>(exe.data()), static_cast<std::streamsize>(exe.size()));
      d->ok = static_cast<bool>(f);
      if (!d->ok) d->error = "Dosya yazılamadı";
    }
    d->done = true;
  });
}

// ---------------------------------------------------------------- PS2

int App::prepare_ps2_bios() {
  fs::path dir = data_dir_ / "system" / "pcsx2" / "bios";
  std::error_code ec;
  fs::create_directories(dir, ec);
  auto count = [&] {
    int n = 0;
    for (const auto& e : fs::directory_iterator(dir, ec)) n += fold_tr(path_to_utf8(e.path().extension())) == ".bin";
    return n;
  };
  if (count() == 0) {  // first time: copy the user's own dumps from PCSX2's folder
    if (const char* docs = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS)) {
      fs::path pcsx2 = path_from_utf8(docs) / "PCSX2" / "bios";
      for (const auto& e : fs::directory_iterator(pcsx2, ec))
        if (fold_tr(path_to_utf8(e.path().extension())) == ".bin") fs::copy_file(e.path(), dir / e.path().filename(), ec);
    }
  }
  return count();
}

bool App::start_rpcs3(const std::string& path) {
  if constexpr (platform::kMobile) {
    toast("PS3 oyunları sadece bilgisayarda (RPCS3 ile) açılır", 5);
    return false;
  }
  fs::path exe = path_from_utf8(store_.settings.rpcs3_path);
  std::error_code ec;
  if (store_.settings.rpcs3_path.empty() || !fs::is_regular_file(exe, ec)) {
#if defined(_WIN32) || defined(__linux__)
    if (store_.settings.auto_download) {  // first PS3 game: install RPCS3 ourselves, then open the game
      start_rpcs3_download(path);
      return false;
    }
#endif
    toast("RPCS3 bulunamadı: Ayarlar > PS3 bölümünde rpcs3.exe yolunu gir (rpcs3.net)", 7);
    return false;
  }
  // RPCS3 needs the PS3 system software, which only Sony may hand out: until it is installed, open RPCS3's
  // own window so the player installs it there (File > Install Firmware) instead of failing silently.
#if defined(_WIN32)
  fs::path flash = exe.parent_path() / "dev_flash";
#else
  const char* cfg = SDL_getenv("XDG_CONFIG_HOME");
  const char* home = SDL_getenv("HOME");
  fs::path flash = (cfg ? path_from_utf8(cfg) : path_from_utf8(home ? home : ".") / ".config") / "rpcs3" / "dev_flash";
#endif
  if (!fs::exists(flash / "vsh" / "module" / "vsh.self", ec)) {
    std::string exe_only = path_to_utf8(exe);
    const char* gui[] = {exe_only.c_str(), nullptr};
    if (SDL_Process* p = SDL_CreateProcess(gui, false)) SDL_DestroyProcess(p);
    rpcs3_help_ = true;
    return false;
  }
  std::string exe_s = path_to_utf8(exe);
  const char* args[] = {exe_s.c_str(), "--no-gui", path.c_str(), nullptr};  // RPCS3 boots the EBOOT.BIN / .iso directly
  external_ = SDL_CreateProcess(args, false);
  if (!external_) {
    toast(std::string("RPCS3 başlatılamadı: ") + SDL_GetError(), 7);
    return false;
  }
  store_.remember(path);
  store_.save();
  toast("PS3 oyunu RPCS3 ile açılıyor… kapatınca buraya dönersin", 6);
  SDL_MinimizeWindow(window_);
  return true;
}

bool App::start_external(const SystemInfo& sys, const std::string& path) {
  if constexpr (platform::kMobile) {
    toast(std::string(sys.full) + " oyunları sadece bilgisayarda açılır", 5);
    return false;
  }
  // Wii U -> Cemu, Xbox -> xemu, Xbox 360 -> Xenia. None of them can be installed for the player (each has its own firmware
  // and keys), so the player points OmniPlay at the emulator once under Ayarlar > Dış emülatörler.
  std::string* setting = sys.code == "WIIU" ? &store_.settings.cemu_path
                       : sys.code == "XBOX" ? &store_.settings.xemu_path : &store_.settings.xenia_path;
  const char* name = sys.code == "WIIU" ? "Cemu" : sys.code == "XBOX" ? "xemu" : "Xenia";
  fs::path exe = path_from_utf8(*setting);
  std::error_code ec;
  if (setting->empty() || !fs::is_regular_file(exe, ec)) {
#if defined(_WIN32)
    if (store_.settings.auto_download) {  // first game of this console: OmniPlay installs the emulator itself, then opens the game
      start_emulator_download(std::string(sys.code), path);
      return false;
    }
#endif
    toast(std::string(name) + " bulunamadı: Ayarlar > Dış emülatörler bölümünde " + name + " yolunu gir", 7);
    return false;
  }
  std::string exe_s = path_to_utf8(exe);
  std::vector<const char*> args{exe_s.c_str()};
  if (sys.code == "WIIU") { args.push_back("-g"); args.push_back(path.c_str()); args.push_back("-f"); }       // Cemu: -g game, -f fullscreen
  else if (sys.code == "XBOX") { args.push_back("-dvd_path"); args.push_back(path.c_str()); }                 // xemu
  else args.push_back(path.c_str());                                                                           // Xenia: game path
  args.push_back(nullptr);
  external_ = SDL_CreateProcess(args.data(), false);
  if (!external_) {
    toast(std::string(name) + " başlatılamadı: " + SDL_GetError(), 7);
    return false;
  }
  store_.remember(path);
  store_.save();
  toast(std::string(sys.full) + " oyunu " + name + " ile açılıyor… kapatınca buraya dönersin", 6);
  SDL_MinimizeWindow(window_);
  return true;
}

bool App::start_ps2_external(const std::string& path) {
  fs::path exe = path_from_utf8(store_.settings.pcsx2_path);
  std::error_code ec;
  if (store_.settings.pcsx2_path.empty() || !fs::is_regular_file(exe, ec)) {
    toast("PCSX2 bulunamadı: Ayarlar > PS2 bölümünde pcsx2-qt.exe yolunu gir", 7);
    return false;
  }
  std::string exe_s = path_to_utf8(exe);
  const char* args[] = {exe_s.c_str(), "-fullscreen", "-batch", "--", path.c_str(), nullptr};  // pcsx2-qt 2.x options
  external_ = SDL_CreateProcess(args, false);
  if (!external_) {
    toast(std::string("PCSX2 başlatılamadı: ") + SDL_GetError(), 7);
    return false;
  }
  store_.remember(path);
  store_.save();
  toast("PS2 oyunu PCSX2 ile açılıyor… kapatınca buraya dönersin", 6);
  SDL_MinimizeWindow(window_);
  return true;
}

}  // namespace op
