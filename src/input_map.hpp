// Button mapping for two players: each libretro joypad button can be bound to a keyboard key and to a
// gamepad button or axis direction. Pure logic (the app reads SDL state into PadState), so it is unit-tested.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace op {

/** RETRO_DEVICE_ID_JOYPAD_* order. */
enum RetroId { kB, kY, kSelect, kStart, kUp, kDown, kLeft, kRight, kA, kX, kL, kR, kL2, kR2, kL3, kR3, kRetroButtons };

struct Binding {
  enum Kind { None, Key, Button, Axis } kind = None;
  int code = 0;  // SDL_Scancode, SDL_GamepadButton or SDL_GamepadAxis
  int dir = 0;   // axis direction: +1 / -1
  bool operator==(const Binding&) const = default;
};

struct PlayerMap {
  std::array<Binding, kRetroButtons> key{};
  std::array<Binding, kRetroButtons> pad{};
};

struct InputConfig {
  std::array<PlayerMap, 2> players{};
  float deadzone = 0.5f;    // stick/trigger travel needed to count as a press (0.2 .. 0.8)
  bool analog_dpad = true;  // left stick also works as the d-pad
  bool rumble = true;
};

/** Gamepad state read once per frame (SDL_GAMEPAD_BUTTON_COUNT = 26, SDL_GAMEPAD_AXIS_COUNT = 6). */
struct PadState {
  std::array<bool, 26> buttons{};
  std::array<int16_t, 6> axes{};
};

InputConfig default_input();

/** Joypad bitmask for one player from the keyboard (SDL_GetKeyboardState array) and an optional pad. */
uint16_t joypad_mask(const InputConfig& cfg, int player, const bool* keys, int key_count, const PadState* pad);

/** "key:29", "btn:0", "axis:4:+", "" ↔ Binding. Unknown text gives an empty binding. */
std::string to_string(const Binding& b);
Binding parse_binding(std::string_view s);

/** Human-readable name: "Z", "Enter", "A", "LB", "Sol çubuk ←", "LT", "—". */
std::string binding_label(const Binding& b);
/** Name of a joypad button as the player sees it: "B", "Y", "Select", "↑"... */
const char* retro_button_name(int id);

}  // namespace op
