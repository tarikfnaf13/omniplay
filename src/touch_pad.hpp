// On-screen gamepad for phones: where the buttons are and which ones a set of fingers presses. Pure logic
// (fingers in normalised 0..1 window coordinates), drawn by the app and unit-tested.
#pragma once
#include <cstdint>
#include <vector>

namespace op {

struct TouchButton {
  int id;           // RETRO_DEVICE_ID_JOYPAD_*, or kTouchPause / kTouchDpad
  const char* label;
  float x, y, r;    // centre and radius in window pixels (r is the half-width for pills)
  bool pill;        // small rounded rectangle (Select / Start / L / R / pause) instead of a circle
};

constexpr int kTouchPause = 100;
constexpr int kTouchDpad = 101;

/** Button positions for a window size (landscape or portrait). The d-pad is one entry (kTouchDpad). */
std::vector<TouchButton> touch_layout(float w, float h);

struct Finger {
  float x, y;  // window pixels
};

/** Joypad mask pressed by the fingers; `pause` is set when the pause button is touched. Up to two
    d-pad directions at once (diagonals); face buttons are a little larger than they look. */
uint16_t touch_mask(const std::vector<TouchButton>& layout, const std::vector<Finger>& fingers, bool* pause);

}  // namespace op
