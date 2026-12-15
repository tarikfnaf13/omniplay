// OpenGL 3.3 core (desktop) / OpenGL ES 2.0+ (Android, down to 32-bit TV sticks): the few entry points OmniPlay uses, the game texture and
// the GLSL post-processing shaders (sharp pixels, smooth, CRT).
#pragma once
#if defined(__ANDROID__)
#include <GLES2/gl2.h>
#else
#include <SDL3/SDL_opengl.h>
#endif

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace op::gl {

/** Loads the GL functions through SDL. Call once after the context is current. */
bool load_functions();

/** False on GPUs with only 16-bit fragment floats (Mali-400/450): the sharp and CRT filters fall back to plain drawing. */
bool high_precision();

/** A compiled post-processing shader: shared full-screen vertex stage + one fragment file. */
class Shader {
 public:
  ~Shader();
  /** Builds from assets/shaders/<name>.frag; falls back to a plain pass-through when the file is missing or broken. */
  bool load(const std::filesystem::path& dir, const std::string& name, std::string& log);
  void use(int src_w, int src_h, int out_w, int out_h, float time) const;
  unsigned program() const { return prog_; }
  /** Draw with nearest-pixel sampling (the sharp look on GPUs that cannot run the sharp shader). */
  bool nearest() const { return nearest_; }

 private:
  unsigned prog_ = 0;
  int u_tex_ = -1, u_src_ = -1, u_out_ = -1, u_time_ = -1;
  bool nearest_ = false;
};

/** The game picture: an RGBA8 (or RGB565) texture that is recreated only when the size or format changes. */
class GameTexture {
 public:
  ~GameTexture();
  /** `rgb565`: the pixels are tightly packed RGB565 instead of RGBA8. */
  void upload(const std::vector<uint8_t>& px, int w, int h, bool rgb565 = false);
  /** Draws the picture into the window rect (x, y from the bottom-left, GL convention) with a shader. */
  void draw(const Shader& sh, int x, int y, int w, int h, float time) const;
  int width() const { return w_; }
  int height() const { return h_; }

 private:
  unsigned tex_ = 0, vao_ = 0, vbo_ = 0;
  int w_ = 0, h_ = 0;
  bool rgb565_ = false;
};

/** Reads the current back buffer (bottom-up) as top-down RGBA8. */
std::vector<uint8_t> read_pixels(int w, int h);

/** Uploads RGBA8 pixels to a new linear-filtered texture; returns its name (0 on failure). */
unsigned make_texture(const uint8_t* rgba, int w, int h);

}  // namespace op::gl
