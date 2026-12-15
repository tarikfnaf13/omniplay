#include "image.hpp"

#include <SDL3/SDL.h>

#include <fstream>

#include "utf8.hpp"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace op {

Image load_png(const std::filesystem::path& p) {
  Image img;
  size_t size = 0;
  void* bytes = SDL_LoadFile(path_to_utf8(p).c_str(), &size);  // also reads from the APK's assets on Android
  if (!bytes) return img;
  int n = 0;
  unsigned char* px = stbi_load_from_memory(static_cast<unsigned char*>(bytes), static_cast<int>(size), &img.w, &img.h, &n, 4);
  SDL_free(bytes);
  if (!px) return Image{};
  img.rgba.assign(px, px + static_cast<size_t>(img.w) * img.h * 4);
  stbi_image_free(px);
  return img;
}

bool save_png(const std::filesystem::path& p, const uint8_t* rgba, int w, int h) {
  int len = 0;
  unsigned char* png = stbi_write_png_to_mem(rgba, w * 4, w, h, 4, &len);
  if (!png) return false;
  std::ofstream f(p, std::ios::binary | std::ios::trunc);
  f.write(reinterpret_cast<const char*>(png), len);
  STBIW_FREE(png);
  return static_cast<bool>(f);
}

}  // namespace op
