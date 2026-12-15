// PNG loading (wallpaper, logo) and writing (screenshots) through stb_image.
#pragma once
#include <cstdint>
#include <filesystem>
#include <vector>

namespace op {

struct Image {
  int w = 0, h = 0;
  std::vector<uint8_t> rgba;
  explicit operator bool() const { return w > 0 && h > 0; }
};

Image load_png(const std::filesystem::path& p);
bool save_png(const std::filesystem::path& p, const uint8_t* rgba, int w, int h);

}  // namespace op
