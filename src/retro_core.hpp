// libretro host: loads a core library, feeds it a game and input, and collects its picture and sound.
// Window-independent (no OpenGL here), so the tests can boot a real core headless.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "cheats.hpp"
#include "pixels.hpp"

struct SDL_SharedObject;

namespace op {

class RetroCore {
 public:
  struct Api;  // libretro entry points (defined in retro_core.cpp)

  RetroCore() = default;
  ~RetroCore();
  RetroCore(const RetroCore&) = delete;
  RetroCore& operator=(const RetroCore&) = delete;

  /** Folders handed to the core: BIOS files (system) and battery saves. */
  void set_dirs(std::filesystem::path system_dir, std::filesystem::path save_dir);

  /** Loads the core library and calls retro_init. Only one core can be loaded at a time. */
  bool load_core(const std::filesystem::path& lib, std::string& error);
  /** Loads a game file (UTF-8 path). Battery save is read from the save folder when present.
      `data`, when given, replaces the file contents (an IPS-patched ROM); the file on disk is not touched. */
  bool load_game(const std::string& path, std::string& error, std::vector<uint8_t>* data = nullptr);
  /** Runs one emulated frame. */
  void run();
  /** Writes the battery save, unloads the game and the core. Safe to call twice. */
  void unload();
  /** Restarts the running game (like the console's reset button). */
  void reset();

  /** Changes a core option while the game runs (the core picks it up on its next GET_VARIABLE_UPDATE). */
  void set_variable(const std::string& key, const std::string& value) {
    vars_[key] = value;
    vars_dirty_ = true;
  }
  /** Current value of a core option ("" when the core has none by that name). */
  std::string variable(const std::string& key) const {
    auto it = vars_.find(key);
    return it == vars_.end() ? "" : it->second;
  }

  /** Core option values that win over the core's defaults (e.g. the PS2 software renderer). Set before load_game. */
  void set_overrides(std::map<std::string, std::string> o) { overrides_ = std::move(o); }
  /** Some cores (PCSX2) cannot be shut down and started again in one process: keep the library loaded and reuse it. */
  void set_keep_loaded(bool keep) { keep_loaded_ = keep; }
  /** Sends the enabled cheats to the core (replacing the previous set). Returns false when the core has no cheat support. */
  bool apply_cheats(const std::vector<Cheat>& cheats);
  /** Rumble strength the core asks for on a port (0..65535, strong and weak motor). */
  uint16_t rumble_strong(unsigned port) const { return port < 2 ? rumble_[port][0] : 0; }
  uint16_t rumble_weak(unsigned port) const { return port < 2 ? rumble_[port][1] : 0; }
  void set_rumble(unsigned port, unsigned effect, uint16_t strength);

  bool loaded() const { return game_loaded_; }

  // Picture of the last frame as RGBA8 (width*height*4), or tightly packed RGB565 (width*height*2) when
  // `frame_is_565`; `frame_serial` grows with every new picture.
  const std::vector<uint8_t>& frame() const { return frame_; }
  bool frame_is_565() const { return frame_565_; }
  /** Keep RGB565 pictures as they are (no RGBA conversion): weak GPUs upload half the bytes. */
  void set_keep_565(bool keep) { keep_565_ = keep; }
  unsigned width() const { return width_; }
  unsigned height() const { return height_; }
  uint64_t frame_serial() const { return serial_; }
  /** Display aspect ratio (width / height) the core asks for. */
  float aspect() const;
  double fps() const { return fps_; }
  double sample_rate() const { return sample_rate_; }

  /** Interleaved stereo int16 samples produced since the last call; the caller empties it. */
  std::vector<int16_t>& audio() { return audio_; }

  /** Joypad buttons for a port as a RETRO_DEVICE_ID_JOYPAD_* bitmask. */
  void set_buttons(unsigned port, uint16_t mask);
  /** Analog stick value (index 0 left / 1 right, id 0 x / 1 y), -32768..32767. */
  void set_analog(unsigned port, unsigned index, unsigned id, int16_t value);
  /** Touch / mouse on the game picture (DS touch screen): -32767..32767 across the picture, like libretro's pointer. */
  void set_pointer(int16_t x, int16_t y, bool pressed) {
    ptr_x_ = x;
    ptr_y_ = y;
    ptr_down_ = pressed;
  }

  /** GPU-rendering cores (PSP, 3DS) draw with OpenGL into a framebuffer the app owns. The app hands these in
      before load_game; without them such cores refuse to start. RetroCore itself stays free of OpenGL. */
  struct HwHost {
    std::function<bool(unsigned type, unsigned major, unsigned minor)> accepts;  // retro_hw_context_type + version
    unsigned preferred = 0;                                                       // for GET_PREFERRED_HW_RENDER
    std::function<uintptr_t()> framebuffer;                                       // the FBO the core draws into
    std::function<void*(const char*)> proc;                                       // GL function lookup
    std::function<bool(unsigned w, unsigned h, bool depth, bool stencil)> create;  // after the game loaded
    std::function<void()> destroy;
  };
  void set_hw_host(HwHost h) { hw_host_ = std::move(h); }
  /** The last frame was drawn on the GPU into the app's framebuffer (frame() is then empty). */
  bool hw_rendered() const { return hw_active_; }
  /** GPU frames have their first row at the bottom (OpenGL convention) unless the core says otherwise. */
  bool hw_bottom_left() const { return hw_bottom_left_; }
  uintptr_t hw_framebuffer() const { return hw_host_.framebuffer ? hw_host_.framebuffer() : 0; }
  void* hw_proc(const char* name) const { return hw_host_.proc ? hw_host_.proc(name) : nullptr; }
  /** Largest picture the core may produce (the GPU framebuffer is made this big). */
  unsigned max_width() const { return max_w_; }
  unsigned max_height() const { return max_h_; }

  bool save_state(const std::filesystem::path& p);
  bool load_state(const std::filesystem::path& p);
  void write_sram();

  const std::string& name() const { return name_; }
  /** On-screen messages the core asked to show (RETRO_ENVIRONMENT_SET_MESSAGE); the caller empties it. */
  std::vector<std::string>& messages() { return messages_; }

  // libretro callbacks (static trampolines forward to the one active instance)
  bool env(unsigned cmd, void* data);
  void video(const void* data, unsigned w, unsigned h, size_t pitch);
  size_t audio_batch(const int16_t* data, size_t frames);
  int16_t input(unsigned port, unsigned device, unsigned index, unsigned id) const;

 private:
  template <class F>
  bool sym(F& fn, const char* name);
  std::filesystem::path sram_path() const;

  SDL_SharedObject* lib_ = nullptr;
  bool inited_ = false, game_loaded_ = false;
  std::filesystem::path system_dir_, save_dir_;
  std::string system_dir_s_, save_dir_s_, game_path_;
  std::string name_;
  std::vector<uint8_t> rom_;
  std::vector<uint8_t> frame_;
  std::vector<int16_t> audio_;
  std::vector<std::string> messages_;
  std::map<std::string, std::string> vars_, overrides_;
  bool keep_loaded_ = false, keep_565_ = false, frame_565_ = false;
  std::filesystem::path lib_path_;
  std::array<std::array<uint16_t, 2>, 2> rumble_{};
  bool vars_dirty_ = false;
  PixelFormat fmt_ = PixelFormat::RGB1555;
  unsigned width_ = 0, height_ = 0;
  uint64_t serial_ = 0;
  float aspect_ = 0;
  double fps_ = 60, sample_rate_ = 44100;
  std::array<uint16_t, 2> buttons_{};
  std::array<std::array<std::array<int16_t, 2>, 2>, 2> analog_{};
  int16_t ptr_x_ = 0, ptr_y_ = 0;
  bool ptr_down_ = false;
  HwHost hw_host_;
  bool hw_active_ = false, hw_bottom_left_ = true, hw_depth_ = false, hw_stencil_ = false;
  void (*hw_reset_)() = nullptr;
  void (*hw_destroy_)() = nullptr;
  unsigned max_w_ = 0, max_h_ = 0;

  Api* api_ = nullptr;
};

}  // namespace op
