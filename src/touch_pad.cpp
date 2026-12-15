#include "touch_pad.hpp"

#include <algorithm>
#include <cmath>

#include "input_map.hpp"

namespace op {

std::vector<TouchButton> touch_layout(float w, float h) {
  const float u = std::min(w, h) / 100.0f;  // 1% of the short side
  const float pad_r = 17 * u, face_r = 6.2f * u, gap = 9.5f * u;
  const float by = h - pad_r - 8 * u;                       // shared baseline of the d-pad and face buttons
  const float lx = pad_r + 9 * u, rx = w - pad_r - 9 * u;   // centres of the two clusters
  return {
      {kTouchDpad, "", lx, by, pad_r, false},
      {kA, "A", rx + gap, by, face_r, false},
      {kB, "B", rx, by + gap, face_r, false},
      {kY, "Y", rx - gap, by, face_r, false},
      {kX, "X", rx, by - gap, face_r, false},
      {kL, "L", 11 * u, 9 * u, 8 * u, true},
      {kR, "R", w - 11 * u, 9 * u, 8 * u, true},
      {kSelect, "SELECT", w / 2 - 11 * u, h - 6 * u, 8 * u, true},
      {kStart, "START", w / 2 + 11 * u, h - 6 * u, 8 * u, true},
      {kTouchPause, "II", w / 2, 6 * u, 5 * u, true},
  };
}

uint16_t touch_mask(const std::vector<TouchButton>& layout, const std::vector<Finger>& fingers, bool* pause) {
  uint16_t mask = 0;
  if (pause) *pause = false;
  for (const Finger& f : fingers) {
    for (const TouchButton& b : layout) {
      float dx = f.x - b.x, dy = f.y - b.y;
      if (b.id == kTouchDpad) {
        float d = std::hypot(dx, dy);
        if (d > b.r * 1.25f || d < b.r * 0.18f) continue;  // centre dead spot, generous outer edge
        float a = std::atan2(dy, dx);                     // 0 = right, +pi/2 = down
        const float slice = 3.14159265f / 8;              // 8 directions of 45 degrees
        int sector = static_cast<int>(std::floor((a + slice) / (2 * slice))) & 7;
        static const uint16_t dirs[8] = {
            1u << kRight, (1u << kRight) | (1u << kDown), 1u << kDown, (1u << kDown) | (1u << kLeft),
            1u << kLeft,  (1u << kLeft) | (1u << kUp),    1u << kUp,   (1u << kUp) | (1u << kRight)};
        mask |= dirs[sector];
        break;
      }
      bool hit = b.pill ? std::abs(dx) <= b.r * 1.15f && std::abs(dy) <= b.r * 0.7f
                        : dx * dx + dy * dy <= (b.r * 1.3f) * (b.r * 1.3f);
      if (!hit) continue;
      if (b.id == kTouchPause) {
        if (pause) *pause = true;
      } else {
        mask |= static_cast<uint16_t>(1u << b.id);
      }
      break;  // one button per finger
    }
  }
  return mask;
}

}  // namespace op
