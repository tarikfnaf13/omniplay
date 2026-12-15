// Converts libretro frame buffers (0RGB1555, XRGB8888, RGB565) to tightly packed RGBA8 for OpenGL upload.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace op {

enum class PixelFormat { RGB1555 = 0, XRGB8888 = 1, RGB565 = 2 };

/** Converts one frame; `pitch` is the source row length in bytes. `out` is resized to width*height*4. */
void to_rgba(const void* src, unsigned width, unsigned height, size_t pitch, PixelFormat fmt,
             std::vector<uint8_t>& out);

}  // namespace op
