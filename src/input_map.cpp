#include "input_map.hpp"

#include <SDL3/SDL.h>

#include <charconv>

namespace op {

InputConfig default_input() {
  InputConfig c;
  auto key = [](SDL_Scancode s) { return Binding{Binding::Key, s, 0}; };
  auto btn = [](SDL_GamepadButton b) { return Binding{Binding::Button, b, 0}; };
  auto axis = [](SDL_GamepadAxis a, int d) { return Binding{Binding::Axis, a, d}; };
  auto& k = c.players[0].key;
  k[kUp] = key(SDL_SCANCODE_UP), k[kDown] = key(SDL_SCANCODE_DOWN), k[kLeft] = key(SDL_SCANCODE_LEFT);
  k[kRight] = key(SDL_SCANCODE_RIGHT), k[kB] = key(SDL_SCANCODE_Z), k[kA] = key(SDL_SCANCODE_X);
  k[kY] = key(SDL_SCANCODE_A), k[kX] = key(SDL_SCANCODE_S), k[kL] = key(SDL_SCANCODE_Q), k[kR] = key(SDL_SCANCODE_W);
  k[kL2] = key(SDL_SCANCODE_E), k[kR2] = key(SDL_SCANCODE_R), k[kStart] = key(SDL_SCANCODE_RETURN);
  k[kSelect] = key(SDL_SCANCODE_RSHIFT);
  for (auto& p : c.players) {
    auto& m = p.pad;  // by position, like an SNES pad: bottom face button = B, right = A, left = Y, top = X
    m[kUp] = btn(SDL_GAMEPAD_BUTTON_DPAD_UP), m[kDown] = btn(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    m[kLeft] = btn(SDL_GAMEPAD_BUTTON_DPAD_LEFT), m[kRight] = btn(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    m[kB] = btn(SDL_GAMEPAD_BUTTON_SOUTH), m[kA] = btn(SDL_GAMEPAD_BUTTON_EAST);
    m[kY] = btn(SDL_GAMEPAD_BUTTON_WEST), m[kX] = btn(SDL_GAMEPAD_BUTTON_NORTH);
    m[kL] = btn(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER), m[kR] = btn(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    m[kL2] = axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 1), m[kR2] = axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 1);
    m[kSelect] = btn(SDL_GAMEPAD_BUTTON_BACK), m[kStart] = btn(SDL_GAMEPAD_BUTTON_START);
    m[kL3] = btn(SDL_GAMEPAD_BUTTON_LEFT_STICK), m[kR3] = btn(SDL_GAMEPAD_BUTTON_RIGHT_STICK);
  }
  return c;
}

uint16_t joypad_mask(const InputConfig& cfg, int player, const bool* keys, int key_count, const PadState* pad) {
  if (player < 0 || player > 1) return 0;
  const PlayerMap& m = cfg.players[player];
  const int limit = static_cast<int>(cfg.deadzone * 32767);
  auto held = [&](const Binding& b) {
    switch (b.kind) {
      case Binding::Key: return keys && b.code >= 0 && b.code < key_count && keys[b.code];
      case Binding::Button: return pad && b.code >= 0 && b.code < 26 && pad->buttons[b.code];
      case Binding::Axis:
        return pad && b.code >= 0 && b.code < 6 && (b.dir > 0 ? pad->axes[b.code] > limit : pad->axes[b.code] < -limit);
      default: return false;
    }
  };
  uint16_t mask = 0;
  for (int id = 0; id < kRetroButtons; ++id)
    if (held(m.key[id]) || held(m.pad[id])) mask |= static_cast<uint16_t>(1u << id);
  if (pad && cfg.analog_dpad) {
    int16_t x = pad->axes[SDL_GAMEPAD_AXIS_LEFTX], y = pad->axes[SDL_GAMEPAD_AXIS_LEFTY];
    if (x < -limit) mask |= 1u << kLeft;
    if (x > limit) mask |= 1u << kRight;
    if (y < -limit) mask |= 1u << kUp;
    if (y > limit) mask |= 1u << kDown;
  }
  return mask;
}

std::string to_string(const Binding& b) {
  switch (b.kind) {
    case Binding::Key: return "key:" + std::to_string(b.code);
    case Binding::Button: return "btn:" + std::to_string(b.code);
    case Binding::Axis: return "axis:" + std::to_string(b.code) + (b.dir > 0 ? ":+" : ":-");
    default: return "";
  }
}

Binding parse_binding(std::string_view s) {
  auto num = [](std::string_view t, int& out) {
    auto r = std::from_chars(t.data(), t.data() + t.size(), out);
    return r.ec == std::errc() && r.ptr == t.data() + t.size();
  };
  Binding b;
  int v = 0;
  if (s.starts_with("key:") && num(s.substr(4), v) && v > 0 && v < SDL_SCANCODE_COUNT) return {Binding::Key, v, 0};
  if (s.starts_with("btn:") && num(s.substr(4), v) && v >= 0 && v < 26) return {Binding::Button, v, 0};
  if (s.starts_with("axis:") && s.size() >= 8) {
    std::string_view rest = s.substr(5);
    auto colon = rest.find(':');
    if (colon != std::string_view::npos && num(rest.substr(0, colon), v) && v >= 0 && v < 6) {
      std::string_view d = rest.substr(colon + 1);
      if (d == "+" || d == "-") return {Binding::Axis, v, d == "+" ? 1 : -1};
    }
  }
  return b;
}

std::string binding_label(const Binding& b) {
  switch (b.kind) {
    case Binding::Key: {
      const char* n = SDL_GetScancodeName(static_cast<SDL_Scancode>(b.code));
      return n && *n ? n : "Tuş " + std::to_string(b.code);
    }
    case Binding::Button: {
      static const char* names[] = {"A", "B", "X", "Y", "Back", "Home", "Start", "LS", "RS", "LB", "RB",
                                    "D-pad ↑", "D-pad ↓", "D-pad ←", "D-pad →", "Misc", "Pedal 1", "Pedal 2",
                                    "Pedal 3", "Pedal 4", "Touchpad"};
      return b.code >= 0 && b.code < 21 ? names[b.code] : "Buton " + std::to_string(b.code);
    }
    case Binding::Axis: {
      switch (b.code) {
        case 0: return b.dir > 0 ? "Sol çubuk →" : "Sol çubuk ←";
        case 1: return b.dir > 0 ? "Sol çubuk ↓" : "Sol çubuk ↑";
        case 2: return b.dir > 0 ? "Sağ çubuk →" : "Sağ çubuk ←";
        case 3: return b.dir > 0 ? "Sağ çubuk ↓" : "Sağ çubuk ↑";
        case 4: return "LT";
        case 5: return "RT";
        default: return "Eksen";
      }
    }
    default: return "—";
  }
}

const char* retro_button_name(int id) {
  static const char* names[] = {"B", "Y", "Select", "Start", "↑", "↓", "←", "→", "A", "X", "L", "R", "L2", "R2", "L3", "R3"};
  return id >= 0 && id < kRetroButtons ? names[id] : "?";
}

}  // namespace op
