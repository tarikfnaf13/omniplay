// OpenGL 3.3 core (desktop) / OpenGL ES 3.0 (Android): the few entry points OmniPlay uses, the game texture and
// the GLSL post-processing shaders (sharp pixels, smooth, CRT).
#pragma once
#if defined(__ANDROID__)
#include <GLES3/gl3.h>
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

/** A compiled post-processing shader: shared full-screen vertex stage + one fragment file. */
class Shader {
 public:
  ~Shader();
  /** Builds from assets/shaders/<name>.frag; falls back to a plain pass-through when the file is missing or broken. */
  bool load(const std::filesystem::path& dir, const std::string& name, std::string& log);
  void use(int src_w, int src_h, int out_w, int out_h, float time) const;
  unsigned program() const { return prog_; }

 private:
  unsigned prog_ = 0;
  int u_tex_ = -1, u_src_ = -1, u_out_ = -1, u_time_ = -1;
};

/** The game picture: an RGBA8 texture that is resized only when the core changes resolution. */
class GameTexture {
 public:
  ~GameTexture();
  void upload(const std::vector<uint8_t>& rgba, int w, int h);
  /** Draws the picture into the window rect (x, y from the bottom-left, GL convention) with a shader. */
  void draw(const Shader& sh, int x, int y, int w, int h, float time) const;
  int width() const { return w_; }
  int height() const { return h_; }

 private:
  unsigned tex_ = 0, vao_ = 0;
  int w_ = 0, h_ = 0;
};

/** Reads the current back buffer (bottom-up) as top-down RGBA8. */
std::vector<uint8_t> read_pixels(int w, int h);

/** Uploads RGBA8 pixels to a new linear-filtered texture; returns its name (0 on failure). */
unsigned make_texture(const uint8_t* rgba, int w, int h);

}  // namespace op::gl
