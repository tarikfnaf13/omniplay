// The OmniPlay window: main menu (system carousel + list + detail), settings, and the running game.
#pragma once
#include <SDL3/SDL.h>

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "cheats.hpp"
#include "discord.hpp"
#include "gl.hpp"
#include "input_map.hpp"
#include "library.hpp"
#include "menu_model.hpp"
#include "retro_core.hpp"
#include "send_server.hpp"
#include "store.hpp"

struct ImFont;

namespace op {

/** Command-line options; the screenshot ones drive automated run-and-observe checks. */
struct Options {
  std::string open;                  // game to start right away
  std::filesystem::path data_dir;    // overrides the per-user data folder
  std::filesystem::path shot;        // save a PNG after `frames` frames, then quit
  int frames = 30;
  int width = 1280, height = 720;
  std::string view;                  // carousel card to select: "recent", "favorites" or a system code
  int select = -1;                   // game row to highlight
  std::string screen;                // "settings" or "pause" for screenshots
  bool fullscreen = false;
  std::string shader;                // overrides the saved picture filter for this run
  bool touch = false;                // show the on-screen pad on a desktop (testing the phone layout)
  bool pad = false;                  // show the controller hints (screenshots)
  std::string query;                 // search text, for screenshots of the search
};

Options parse_options(int argc, char** argv);

class App {
 public:
  explicit App(Options opt);
  ~App();
  int run();

 private:
  // set-up
  bool init();
  void build_fonts(float scale);
  void load_shader();
  // menu actions
  void rescan();
  void set_view(size_t i);
  void step_view(int d);
  void move_selection(int d);
  std::vector<Game> games() const;
  void toggle_favorite_selected();
  void add_library_dir(const std::string& dir);
  // game
  bool start_game(const std::string& path);
  void stop_game();
  void run_game_frames(double dt);
  void update_game_input();
  std::filesystem::path state_path() const;
  std::filesystem::path find_core(const std::string& file) const;
  // events
  void handle_event(const SDL_Event& e);
  void handle_menu_key(SDL_Keycode key);
  void handle_menu_button(SDL_GamepadButton b);
  void update_held_navigation(double dt);
  // drawing (ui.cpp)
  void draw_frame(double t);
  void draw_menu(double t);
  void draw_card(float x, float y, float w, float h, const View& v, bool selected, float fade);
  void draw_detail(float x, float y, float w, float h, const Game* g);
  void draw_hints(float y, float h, bool in_game);
  void draw_settings();
  void draw_pause();
  void draw_toasts(double t);
  void draw_welcome();
  void pick_folder();
  // screens.cpp: controller mapping, cheats, downloads, updates
  void draw_controller();
  void draw_cheats();
  void draw_download();
  bool capture_binding(const SDL_Event& e);
  void start_download(const std::string& core_file, const std::string& then_open);
  void poll_download();
  void check_updates_async();
  void update_presence();  // Discord Rich Presence: the running game, or browsing the library
  void install_update();
  void open_audio();
  void apply_rumble();
  uint16_t touch_buttons();
  void draw_touch();
  void open_send();
  void draw_send();
  int prepare_ps2_bios();
  bool start_ps2_external(const std::string& path);
  bool start_rpcs3(const std::string& path);
  bool start_external(const SystemInfo& sys, const std::string& path);
  void start_system_download(const std::string& pack, const std::string& then_open);
  void start_rpcs3_download(const std::string& then_open);
  void start_emulator_download(const std::string& system_code, const std::string& then_open);
  void draw_rpcs3_help();
  void setup_hw_render();
  void update_pointer();
  void check_performance(double dt);
  void toast(std::string text, double secs = 2.5);

  Options opt_;
  SDL_Window* window_ = nullptr;
  SDL_GLContext gl_ = nullptr;
  std::filesystem::path base_dir_, assets_dir_, data_dir_;
  Store store_;
  std::vector<Game> library_;

  // menu state
  View view_;
  int sel_ = 0;
  int scroll_ = 0;
  std::string query_;
  float carousel_pos_ = 0;
  float ui_scale_ = 1;
  /** Deletes a game in the app's own games folder, with the tracks a .cue sheet names. Saves are kept. */
  void delete_game(const std::string& path);
  std::string delete_asked_;  // the game whose delete button was pressed once
  bool settings_open_ = false;
  bool welcome_ = false;
  bool quit_ = false;
  struct Toast {
    std::string text;
    double until;
  };
  std::vector<Toast> toasts_;
  double now_ = 0;
  // held direction repeat (keyboard + gamepad) for the game list
  int held_dir_ = 0;
  double held_time_ = 0, repeat_at_ = 0;

  // fonts and images
  ImFont* f_ui_ = nullptr;      // Chakra Petch 18
  ImFont* f_small_ = nullptr;   // Chakra Petch SemiBold 15
  ImFont* f_title_ = nullptr;   // Russo One 26
  ImFont* f_big_ = nullptr;     // Russo One 56 (card codes, cover initials)
  unsigned logo_mark_ = 0, logo_word_ = 0;
  int mark_w_ = 0, mark_h_ = 0, word_w_ = 0, word_h_ = 0;
  float fonts_scale_ = 0;

  // game state
  RetroCore core_;
  bool in_game_ = false, paused_ = false;
  std::string game_path_;
  double game_started_ = 0, frame_acc_ = 0;
  // Automatic performance: how long the core takes per frame, measured over a few seconds.
  std::string game_system_;
  std::string game_title_;
  std::unique_ptr<discord::Presence> presence_;  // null when off or on mobile
  double perf_run_time_ = 0, perf_window_ = 0;
  int perf_frames_ = 0, perf_level_ = 0;
  SDL_AudioStream* audio_ = nullptr;
  std::unique_ptr<gl::GameTexture> tex_;
  std::unique_ptr<gl::Shader> shader_;
  std::unique_ptr<gl::Framebuffer> hw_fb_;  // where GPU-rendering cores (PSP, 3DS) draw
  int gl_major_ = 0, gl_minor_ = 0;          // the window context's version (ES on Android)
  float game_x_ = 0, game_y_ = 0, game_w_ = 0, game_h_ = 0;  // last game picture rect, window pixels, top-left
  uint64_t shown_serial_ = 0;
  std::vector<SDL_Gamepad*> pads_;
  // folders picked in the (asynchronous) folder dialog, added on the main thread
  std::mutex dialog_mu_;
  std::vector<std::string> picked_dirs_;
  char cores_buf_[512] = {};
  char pcsx2_buf_[512] = {};
  char rpcs3_buf_[512] = {};
  char cemu_buf_[512] = {}, xemu_buf_[512] = {}, xenia_buf_[512] = {};
  bool rpcs3_help_ = false;  // shows how to install the PS3 system software in RPCS3

  std::string pending_ips_;  // an .ips dropped just before its ROM

  // cheats of the running game
  std::vector<Cheat> cheats_;
  std::string cheat_source_;
  bool cheats_open_ = false;
  char cheat_desc_[128] = {}, cheat_code_[512] = {};

  // controller mapping screen
  bool controller_open_ = false;
  int ctrl_player_ = 0;
  struct Waiting {
    int player, id;
    bool pad;
    double since;
  };
  std::optional<Waiting> waiting_;
  uint16_t rumble_sent_[2][2] = {};

  // core download (one at a time, on a worker thread)
  struct Download {
    std::string file, then_open, error;
    std::atomic<float> progress{0};
    std::atomic<bool> done{false};
    bool ok = false;
    std::thread worker;
  };
  std::unique_ptr<Download> download_;

  // update check (GitHub releases of tarikfnaf13/omniplay; only 1.x+ releases are native builds)
  std::thread update_worker_;
  std::mutex update_mu_;
  std::string update_version_, update_url_;
  // 0 idle, 1 checking, 2 up to date, 3 update found, 4 could not check (network). F10 re-checks when nothing is known.
  std::atomic<int> update_state_{0};
  bool update_manual_ = false;  // the user pressed F10: tell them how the check ended

  SDL_Process* external_ = nullptr;  // PCSX2 running a PS2 game in its own window

  bool touch_ = false;               // on-screen pad (phones)
  std::vector<SDL_JoystickID> remote_pads_;  // TV remotes that report themselves as gamepads (not players)
  bool pad_active_ = false;          // a controller button was pressed since the last touch
  uint16_t touch_mask_ = 0;          // buttons the fingers press right now (drawn highlighted)
  uint16_t tap_mask_ = 0;            // buttons hit by taps shorter than a frame
  double tap_until_ = 0;
  bool text_input_ = false;          // phones: soft keyboard open for the search box
  std::vector<std::vector<uint8_t>> font_data_;  // TTF bytes the ImGui atlas points at

  // "Telefondan oyun gönder" (home-network upload page) and TV mode
  SendServer send_;
  bool send_open_ = false;
  bool tv_ = false;                  // Android TV: remote control, bigger text, no touch pad
};

}  // namespace op
