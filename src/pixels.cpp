#include "pixels.hpp"

namespace op {

void to_rgba(const void* src, unsigned width, unsigned height, size_t pitch, PixelFormat fmt,
             std::vector<uint8_t>& out) {
  out.resize(static_cast<size_t>(width) * height * 4);
  uint8_t* d = out.data();
  const auto* base = static_cast<const uint8_t*>(src);
  for (unsigned y = 0; y < height; ++y) {
    const uint8_t* row = base + y * pitch;
    switch (fmt) {
      case PixelFormat::XRGB8888: {
        const auto* p = reinterpret_cast<const uint32_t*>(row);
        for (unsigned x = 0; x < width; ++x) {
          uint32_t v = p[x];  // the top byte is padding, never alpha
          *d++ = static_cast<uint8_t>(v >> 16);
          *d++ = static_cast<uint8_t>(v >> 8);
          *d++ = static_cast<uint8_t>(v);
          *d++ = 255;
        }
        break;
      }
      case PixelFormat::RGB565: {
        const auto* p = reinterpret_cast<const uint16_t*>(row);
        for (unsigned x = 0; x < width; ++x) {
          uint16_t v = p[x];
          uint8_t r = (v >> 11) & 0x1F, g = (v >> 5) & 0x3F, b = v & 0x1F;
          *d++ = static_cast<uint8_t>((r << 3) | (r >> 2));
          *d++ = static_cast<uint8_t>((g << 2) | (g >> 4));
          *d++ = static_cast<uint8_t>((b << 3) | (b >> 2));
          *d++ = 255;
        }
        break;
      }
      case PixelFormat::RGB1555: {
        const auto* p = reinterpret_cast<const uint16_t*>(row);
        for (unsigned x = 0; x < width; ++x) {
          uint16_t v = p[x];
          uint8_t r = (v >> 10) & 0x1F, g = (v >> 5) & 0x1F, b = v & 0x1F;
          *d++ = static_cast<uint8_t>((r << 3) | (r >> 2));
          *d++ = static_cast<uint8_t>((g << 3) | (g >> 2));
          *d++ = static_cast<uint8_t>((b << 3) | (b >> 2));
          *d++ = 255;
        }
        break;
      }
    }
  }
}

}  // namespace op
