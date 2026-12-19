#include "retro_core.hpp"

#include <SDL3/SDL.h>
#include <libretro.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>

#include "utf8.hpp"

namespace fs = std::filesystem;

namespace op {

struct RetroCore::Api {
  void (*init)();
  void (*deinit)();
  unsigned (*api_version)();
  void (*get_system_info)(retro_system_info*);
  void (*get_system_av_info)(retro_system_av_info*);
  void (*set_environment)(retro_environment_t);
  void (*set_video_refresh)(retro_video_refresh_t);
  void (*set_audio_sample)(retro_audio_sample_t);
  void (*set_audio_sample_batch)(retro_audio_sample_batch_t);
  void (*set_input_poll)(retro_input_poll_t);
  void (*set_input_state)(retro_input_state_t);
  void (*set_controller_port_device)(unsigned, unsigned);
  void (*reset)();
  void (*run)();
  size_t (*serialize_size)();
  bool (*serialize)(void*, size_t);
  bool (*unserialize)(const void*, size_t);
  bool (*load_game)(const retro_game_info*);
  void (*unload_game)();
  void* (*get_memory_data)(unsigned);
  size_t (*get_memory_size)(unsigned);
  void (*cheat_reset)();             // optional
  void (*cheat_set)(unsigned, bool, const char*);
};

namespace {

RetroCore* g_active = nullptr;  // libretro callbacks carry no user pointer

// A core kept loaded after its game closed (set_keep_loaded): reused by the next load_core of the same file.
struct Kept {
  fs::path path;
  SDL_SharedObject* lib = nullptr;
  RetroCore::Api* api = nullptr;
};
Kept g_kept;

bool cb_rumble(unsigned port, enum retro_rumble_effect effect, uint16_t strength) {
  if (g_active) g_active->set_rumble(port, static_cast<unsigned>(effect), strength);
  return true;
}

bool cb_env(unsigned cmd, void* data) { return g_active && g_active->env(cmd, data); }
void cb_video(const void* data, unsigned w, unsigned h, size_t pitch) {
  if (g_active) g_active->video(data, w, h, pitch);
}
void cb_sample(int16_t l, int16_t r) {
  int16_t s[2] = {l, r};
  if (g_active) g_active->audio_batch(s, 1);
}
size_t cb_batch(const int16_t* data, size_t frames) { return g_active ? g_active->audio_batch(data, frames) : frames; }
void cb_poll() {}
uintptr_t cb_hw_framebuffer() { return g_active ? g_active->hw_framebuffer() : 0; }
retro_proc_address_t cb_hw_proc(const char* name) {
  return g_active ? reinterpret_cast<retro_proc_address_t>(g_active->hw_proc(name)) : nullptr;
}
int16_t cb_input(unsigned port, unsigned device, unsigned index, unsigned id) {
  return g_active ? g_active->input(port, device, index, id) : 0;
}

void cb_log(enum retro_log_level level, const char* fmt, ...) {
  if (level < RETRO_LOG_WARN) return;
  char buf[1024];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  SDL_Log("core: %s", buf);
}

bool read_file(const fs::path& p, std::vector<uint8_t>& out) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), {});
  return true;
}

bool write_file(const fs::path& p, const void* data, size_t size) {
  std::error_code ec;
  fs::create_directories(p.parent_path(), ec);
  std::ofstream f(p, std::ios::binary | std::ios::trunc);
  f.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
  return static_cast<bool>(f);
}

}  // namespace

RetroCore::~RetroCore() { unload(); }

void RetroCore::set_dirs(fs::path system_dir, fs::path save_dir) {
  system_dir_ = std::move(system_dir);
  save_dir_ = std::move(save_dir);
  system_dir_s_ = path_to_utf8(system_dir_);
  save_dir_s_ = path_to_utf8(save_dir_);
  std::error_code ec;
  fs::create_directories(system_dir_, ec);
  fs::create_directories(save_dir_, ec);
}

template <class F>
bool RetroCore::sym(F& fn, const char* name) {
  fn = reinterpret_cast<F>(SDL_LoadFunction(lib_, name));
  return fn != nullptr;
}

bool RetroCore::load_core(const fs::path& lib, std::string& error) {
  unload();
  lib_path_ = lib;
  if (g_kept.lib && g_kept.path == lib) {  // still initialised from last time: only reconnect the callbacks
    lib_ = g_kept.lib;
    api_ = g_kept.api;
    g_kept = {};
    g_active = this;
    api_->set_environment(cb_env);
    api_->set_video_refresh(cb_video);
    api_->set_audio_sample(cb_sample);
    api_->set_audio_sample_batch(cb_batch);
    api_->set_input_poll(cb_poll);
    api_->set_input_state(cb_input);
    inited_ = true;
    return true;
  }
  lib_ = SDL_LoadObject(path_to_utf8(lib).c_str());
  if (!lib_) {
    error = "Çekirdek yüklenemedi: " + path_to_utf8(lib.filename()) + " (" + SDL_GetError() + ")";
    return false;
  }
  api_ = new Api{};
  Api& a = *api_;
  bool ok = sym(a.init, "retro_init") && sym(a.deinit, "retro_deinit") && sym(a.api_version, "retro_api_version") &&
            sym(a.get_system_info, "retro_get_system_info") && sym(a.get_system_av_info, "retro_get_system_av_info") &&
            sym(a.set_environment, "retro_set_environment") && sym(a.set_video_refresh, "retro_set_video_refresh") &&
            sym(a.set_audio_sample, "retro_set_audio_sample") &&
            sym(a.set_audio_sample_batch, "retro_set_audio_sample_batch") &&
            sym(a.set_input_poll, "retro_set_input_poll") && sym(a.set_input_state, "retro_set_input_state") &&
            sym(a.set_controller_port_device, "retro_set_controller_port_device") && sym(a.reset, "retro_reset") &&
            sym(a.run, "retro_run") && sym(a.serialize_size, "retro_serialize_size") &&
            sym(a.serialize, "retro_serialize") && sym(a.unserialize, "retro_unserialize") &&
            sym(a.load_game, "retro_load_game") && sym(a.unload_game, "retro_unload_game") &&
            sym(a.get_memory_data, "retro_get_memory_data") && sym(a.get_memory_size, "retro_get_memory_size");
  if (!ok || a.api_version() != RETRO_API_VERSION) {
    error = "Geçersiz libretro çekirdeği: " + path_to_utf8(lib.filename());
    unload();
    return false;
  }
  a.cheat_reset = reinterpret_cast<void (*)()>(SDL_LoadFunction(lib_, "retro_cheat_reset"));
  a.cheat_set = reinterpret_cast<void (*)(unsigned, bool, const char*)>(SDL_LoadFunction(lib_, "retro_cheat_set"));
  retro_system_info info{};
  a.get_system_info(&info);
  name_ = std::string(info.library_name ? info.library_name : "?") + " " + (info.library_version ? info.library_version : "");
  g_active = this;
  a.set_environment(cb_env);
  a.set_video_refresh(cb_video);
  a.set_audio_sample(cb_sample);
  a.set_audio_sample_batch(cb_batch);
  a.set_input_poll(cb_poll);
  a.set_input_state(cb_input);
  a.init();
  inited_ = true;
  return true;
}

bool RetroCore::load_game(const std::string& path, std::string& error, std::vector<uint8_t>* data) {
  if (!api_) {
    error = "Önce çekirdek yüklenmeli";
    return false;
  }
  retro_system_info info{};
  api_->get_system_info(&info);
  retro_game_info game{};
  game_path_ = path;
  std::string native = path;  // libretro paths are UTF-8 on every platform
  game.path = native.c_str();
  std::string patched_path;
  if (data && info.need_fullpath) {  // the core reads the file itself: hand it a patched copy
    fs::path tmp = save_dir_.parent_path() / "temp" / path_from_utf8(path).filename();
    if (!write_file(tmp, data->data(), data->size())) {
      error = "Yamalı dosya yazılamadı";
      return false;
    }
    patched_path = path_to_utf8(tmp);
    game.path = patched_path.c_str();
  } else if (data) {
    rom_ = std::move(*data);
    game.data = rom_.data();
    game.size = rom_.size();
  } else if (!info.need_fullpath) {
    if (!read_file(path_from_utf8(path), rom_)) {
      error = "Oyun dosyası okunamadı";
      return false;
    }
    game.data = rom_.data();
    game.size = rom_.size();
  }
  if (!api_->load_game(&game)) {
    error = "Çekirdek bu oyunu açamadı (" + name_ + ")";
    return false;
  }
  game_loaded_ = true;
  retro_system_av_info av{};
  api_->get_system_av_info(&av);
  fps_ = av.timing.fps > 1 ? av.timing.fps : 60;
  sample_rate_ = av.timing.sample_rate > 1000 ? av.timing.sample_rate : 44100;
  aspect_ = av.geometry.aspect_ratio;
  width_ = av.geometry.base_width;
  height_ = av.geometry.base_height;
  max_w_ = std::max(av.geometry.max_width, av.geometry.base_width);
  max_h_ = std::max(av.geometry.max_height, av.geometry.base_height);
  if (hw_active_) {  // the core asked for a GPU context while loading: make its framebuffer, then let it set up
    if (!hw_host_.create || !hw_host_.create(max_w_, max_h_, hw_depth_, hw_stencil_)) {
      error = "Ekran kartı çizimi başlatılamadı (" + name_ + ")";
      api_->unload_game();
      hw_active_ = false;
      return false;
    }
    if (hw_reset_) hw_reset_();
  }
  api_->set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
  api_->set_controller_port_device(1, RETRO_DEVICE_JOYPAD);
  std::vector<uint8_t> sram;
  void* mem = api_->get_memory_data(RETRO_MEMORY_SAVE_RAM);
  size_t size = api_->get_memory_size(RETRO_MEMORY_SAVE_RAM);
  if (mem && size && read_file(sram_path(), sram) && sram.size() == size) std::memcpy(mem, sram.data(), size);
  return true;
}

fs::path RetroCore::sram_path() const {
  return save_dir_ / (path_from_utf8(game_path_).stem().u8string() + u8".srm");
}

void RetroCore::write_sram() {
  if (!game_loaded_) return;
  void* mem = api_->get_memory_data(RETRO_MEMORY_SAVE_RAM);
  size_t size = api_->get_memory_size(RETRO_MEMORY_SAVE_RAM);
  if (mem && size) write_file(sram_path(), mem, size);
}

void RetroCore::run() {
  if (!game_loaded_) return;
  g_active = this;
  api_->run();
}

void RetroCore::unload() {
  if (api_) {
    g_active = this;
    if (game_loaded_) {
      write_sram();
      if (hw_active_ && hw_destroy_) hw_destroy_();  // like RetroArch: the GPU context goes before the game
      api_->unload_game();
    }
    if (hw_active_ && hw_host_.destroy) hw_host_.destroy();
    if (keep_loaded_ && inited_) {
      if (g_kept.lib && g_kept.lib != lib_) {  // only one kept core: release the older one
        g_kept.api->deinit();
        SDL_UnloadObject(g_kept.lib);
        delete g_kept.api;
      }
      g_kept = {lib_path_, lib_, api_};
      lib_ = nullptr;
      api_ = nullptr;
    } else if (inited_) {
      api_->deinit();
    }
  }
  game_loaded_ = inited_ = false;
  delete api_;
  api_ = nullptr;
  if (lib_) SDL_UnloadObject(lib_);
  lib_ = nullptr;
  if (g_active == this) g_active = nullptr;
  rom_.clear();
  vars_.clear();
  frame_.clear();
  audio_.clear();
  rumble_ = {};
  width_ = height_ = max_w_ = max_h_ = 0;
  fmt_ = PixelFormat::RGB1555;
  hw_active_ = false;
  hw_reset_ = hw_destroy_ = nullptr;
  ptr_down_ = false;
}

void RetroCore::reset() {
  if (game_loaded_) api_->reset();
}

bool RetroCore::apply_cheats(const std::vector<Cheat>& cheats) {
  if (!game_loaded_ || !api_->cheat_reset || !api_->cheat_set) return false;
  api_->cheat_reset();
  unsigned i = 0;
  for (const auto& c : cheats)
    if (c.enabled && !c.code.empty()) api_->cheat_set(i++, true, c.code.c_str());
  return true;
}

void RetroCore::set_rumble(unsigned port, unsigned effect, uint16_t strength) {
  if (port < 2 && effect < 2) rumble_[port][effect] = strength;
}

float RetroCore::aspect() const {
  if (aspect_ > 0.1f) return aspect_;
  return height_ ? static_cast<float>(width_) / static_cast<float>(height_) : 4.0f / 3.0f;
}

void RetroCore::set_buttons(unsigned port, uint16_t mask) {
  if (port < buttons_.size()) buttons_[port] = mask;
}

void RetroCore::set_analog(unsigned port, unsigned index, unsigned id, int16_t value) {
  if (port < 2 && index < 2 && id < 2) analog_[port][index][id] = value;
}

bool RetroCore::save_state(const fs::path& p) {
  if (!game_loaded_) return false;
  size_t size = api_->serialize_size();
  if (!size) return false;
  std::vector<uint8_t> buf(size);
  return api_->serialize(buf.data(), size) && write_file(p, buf.data(), size);
}

bool RetroCore::load_state(const fs::path& p) {
  if (!game_loaded_) return false;
  std::vector<uint8_t> buf;
  return read_file(p, buf) && !buf.empty() && api_->unserialize(buf.data(), buf.size());
}

void RetroCore::video(const void* data, unsigned w, unsigned h, size_t pitch) {
  if (data == RETRO_HW_FRAME_BUFFER_VALID) {  // drawn on the GPU into our framebuffer: only the size travels
    if (hw_active_) {
      width_ = w;
      height_ = h;
      ++serial_;
    }
    return;
  }
  if (!data) return;  // duplicate frame: keep the last picture
  frame_565_ = keep_565_ && fmt_ == PixelFormat::RGB565;
  if (frame_565_) {
    frame_.resize(static_cast<size_t>(w) * h * 2);
    for (unsigned y = 0; y < h; ++y)
      std::memcpy(frame_.data() + static_cast<size_t>(y) * w * 2, static_cast<const uint8_t*>(data) + y * pitch, w * 2);
  } else {
    to_rgba(data, w, h, pitch, fmt_, frame_);
  }
  width_ = w;
  height_ = h;
  ++serial_;
}

size_t RetroCore::audio_batch(const int16_t* data, size_t frames) {
  audio_.insert(audio_.end(), data, data + frames * 2);
  return frames;
}

int16_t RetroCore::input(unsigned port, unsigned device, unsigned index, unsigned id) const {
  if (port >= 2) return 0;
  switch (device & RETRO_DEVICE_MASK) {
    case RETRO_DEVICE_JOYPAD:
      if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return static_cast<int16_t>(buttons_[port]);
      return id < 16 ? static_cast<int16_t>((buttons_[port] >> id) & 1) : 0;
    case RETRO_DEVICE_ANALOG:
      return (index < 2 && id < 2) ? analog_[port][index][id] : 0;
    case RETRO_DEVICE_POINTER:
      if (port != 0 || index != 0) return 0;
      switch (id) {
        case RETRO_DEVICE_ID_POINTER_X: return ptr_x_;
        case RETRO_DEVICE_ID_POINTER_Y: return ptr_y_;
        case RETRO_DEVICE_ID_POINTER_PRESSED: return ptr_down_ ? 1 : 0;
        case RETRO_DEVICE_ID_POINTER_COUNT: return ptr_down_ ? 1 : 0;
        default: return 0;
      }
    default:
      return 0;
  }
}

bool RetroCore::env(unsigned cmd, void* data) {
  switch (cmd) {
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
      *static_cast<bool*>(data) = true;
      return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
      auto f = *static_cast<const retro_pixel_format*>(data);
      if (f > RETRO_PIXEL_FORMAT_RGB565) return false;
      fmt_ = static_cast<PixelFormat>(f);
      return true;
    }
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
      *static_cast<const char**>(data) = system_dir_s_.c_str();
      return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
      *static_cast<const char**>(data) = save_dir_s_.c_str();
      return true;
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
      static_cast<retro_log_callback*>(data)->log = cb_log;
      return true;
    case RETRO_ENVIRONMENT_SET_VARIABLES: {
      // "key" = "Description; first|second|...": the first value is the default.
      for (auto* v = static_cast<const retro_variable*>(data); v && v->key; ++v) {
        std::string_view val = v->value ? v->value : "";
        auto semi = val.find("; ");
        std::string_view opts = semi == std::string_view::npos ? val : val.substr(semi + 2);
        auto ov = overrides_.find(v->key);
        vars_.try_emplace(v->key, ov != overrides_.end() ? ov->second : std::string(opts.substr(0, opts.find('|'))));
      }
      vars_dirty_ = true;
      return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
      auto* v = static_cast<retro_variable*>(data);
      auto it = v && v->key ? vars_.find(v->key) : vars_.end();
      if (it == vars_.end()) return false;
      v->value = it->second.c_str();
      return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
      *static_cast<bool*>(data) = vars_dirty_;
      vars_dirty_ = false;
      return true;
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
      *static_cast<unsigned*>(data) = 0;  // cores then use the simple SET_VARIABLES list
      return true;
    case RETRO_ENVIRONMENT_SET_GEOMETRY: {
      auto* g = static_cast<const retro_game_geometry*>(data);
      aspect_ = g->aspect_ratio;
      return true;
    }
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: {
      auto* av = static_cast<const retro_system_av_info*>(data);
      fps_ = av->timing.fps > 1 ? av->timing.fps : fps_;
      sample_rate_ = av->timing.sample_rate > 1000 ? av->timing.sample_rate : sample_rate_;
      aspect_ = av->geometry.aspect_ratio;
      return true;
    }
    case RETRO_ENVIRONMENT_SET_MESSAGE: {
      auto* m = static_cast<const retro_message*>(data);
      if (m && m->msg) messages_.emplace_back(m->msg);
      return true;
    }
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
      return true;
    case RETRO_ENVIRONMENT_GET_LANGUAGE:
      *static_cast<unsigned*>(data) = RETRO_LANGUAGE_TURKISH;
      return true;
    case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE:
      *static_cast<int*>(data) = 3;
      return true;
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
    case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
    case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
    case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
    case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL:
    case RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO:
    case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS:
      return true;
    case RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE:
      static_cast<retro_rumble_interface*>(data)->set_rumble_state = cb_rumble;
      return true;
    case RETRO_ENVIRONMENT_GET_FASTFORWARDING:
      *static_cast<bool*>(data) = false;
      return true;
    case RETRO_ENVIRONMENT_SET_HW_RENDER: {
      auto* cb = static_cast<retro_hw_render_callback*>(data);
      if (!hw_host_.accepts || !hw_host_.accepts(cb->context_type, cb->version_major, cb->version_minor)) return false;
      cb->get_current_framebuffer = cb_hw_framebuffer;
      cb->get_proc_address = cb_hw_proc;
      hw_active_ = true;
      hw_bottom_left_ = cb->bottom_left_origin;
      hw_depth_ = cb->depth;
      hw_stencil_ = cb->stencil;
      hw_reset_ = cb->context_reset;
      hw_destroy_ = cb->context_destroy;
      return true;
    }
    case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER:
      if (!hw_host_.preferred) return false;
      *static_cast<unsigned*>(data) = hw_host_.preferred;
      return true;
    case RETRO_ENVIRONMENT_GET_INPUT_DEVICE_CAPABILITIES:
      *static_cast<uint64_t*>(data) =
          (1u << RETRO_DEVICE_JOYPAD) | (1u << RETRO_DEVICE_ANALOG) | (1u << RETRO_DEVICE_POINTER);
      return true;
    default:
      return false;
  }
}

}  // namespace op
