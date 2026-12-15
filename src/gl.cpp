#include "gl.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <fstream>
#include <sstream>

#include "utf8.hpp"

namespace op::gl {
namespace {

// GL entry points beyond OpenGL 1.1 (what opengl32.dll exports on Windows), loaded at run time.
// OpenGL ES 3.0 (Android) exports them all directly.
#if defined(__ANDROID__)
#define GLFN(type, name, gl) auto name = &gl;
#else
#define GLFN(type, name, gl) type name;
#endif
GLFN(PFNGLCREATESHADERPROC, CreateShader, glCreateShader)
GLFN(PFNGLSHADERSOURCEPROC, ShaderSource, glShaderSource)
GLFN(PFNGLCOMPILESHADERPROC, CompileShader, glCompileShader)
GLFN(PFNGLGETSHADERIVPROC, GetShaderiv, glGetShaderiv)
GLFN(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog, glGetShaderInfoLog)
GLFN(PFNGLCREATEPROGRAMPROC, CreateProgram, glCreateProgram)
GLFN(PFNGLATTACHSHADERPROC, AttachShader, glAttachShader)
GLFN(PFNGLLINKPROGRAMPROC, LinkProgram, glLinkProgram)
GLFN(PFNGLGETPROGRAMIVPROC, GetProgramiv, glGetProgramiv)
GLFN(PFNGLGETPROGRAMINFOLOGPROC, GetProgramInfoLog, glGetProgramInfoLog)
GLFN(PFNGLDELETESHADERPROC, DeleteShader, glDeleteShader)
GLFN(PFNGLDELETEPROGRAMPROC, DeleteProgram, glDeleteProgram)
GLFN(PFNGLUSEPROGRAMPROC, UseProgram, glUseProgram)
GLFN(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation, glGetUniformLocation)
GLFN(PFNGLUNIFORM1IPROC, Uniform1i, glUniform1i)
GLFN(PFNGLUNIFORM1FPROC, Uniform1f, glUniform1f)
GLFN(PFNGLUNIFORM2FPROC, Uniform2f, glUniform2f)
GLFN(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays, glGenVertexArrays)
GLFN(PFNGLBINDVERTEXARRAYPROC, BindVertexArray, glBindVertexArray)
GLFN(PFNGLDELETEVERTEXARRAYSPROC, DeleteVertexArrays, glDeleteVertexArrays)
GLFN(PFNGLACTIVETEXTUREPROC, ActiveTexture, glActiveTexture)
#undef GLFN

#if !defined(__ANDROID__)
template <class F>
bool load(F& fn, const char* name) {
  fn = reinterpret_cast<F>(SDL_GL_GetProcAddress(name));
  return fn != nullptr;
}
#endif

/** Shaders are written for desktop GLSL 3.30; OpenGL ES 3.0 needs "#version 300 es" and a float precision. */
std::string for_this_gl(std::string src) {
#if defined(__ANDROID__)
  if (auto at = src.find("#version 330 core"); at != std::string::npos)
    src.replace(at, 17, "#version 300 es\nprecision highp float;");
#endif
  return src;
}

// A triangle that covers the viewport, built from gl_VertexID (no vertex buffer needed).
constexpr const char* kVertex = R"(#version 330 core
out vec2 vUV;
void main() {
  vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
  vUV = vec2(p.x, 1.0 - p.y);  // texture row 0 is the top of the picture
  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
})";

constexpr const char* kPassthrough = R"(#version 330 core
in vec2 vUV;
out vec4 color;
uniform sampler2D uTex;
void main() { color = vec4(texture(uTex, vUV).rgb, 1.0); })";

unsigned compile(unsigned type, const std::string& src, std::string& log) {
  unsigned s = CreateShader(type);
  const char* p = src.c_str();
  ShaderSource(s, 1, &p, nullptr);
  CompileShader(s);
  int ok = 0;
  GetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char buf[2048];
    GetShaderInfoLog(s, sizeof buf, nullptr, buf);
    log += buf;
    DeleteShader(s);
    return 0;
  }
  return s;
}

unsigned link(const std::string& frag, std::string& log) {
  unsigned vs = compile(GL_VERTEX_SHADER, for_this_gl(kVertex), log);
  unsigned fs = compile(GL_FRAGMENT_SHADER, for_this_gl(frag), log);
  if (!vs || !fs) {
    if (vs) DeleteShader(vs);
    if (fs) DeleteShader(fs);
    return 0;
  }
  unsigned p = CreateProgram();
  AttachShader(p, vs);
  AttachShader(p, fs);
  LinkProgram(p);
  DeleteShader(vs);
  DeleteShader(fs);
  int ok = 0;
  GetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok) {
    char buf[2048];
    GetProgramInfoLog(p, sizeof buf, nullptr, buf);
    log += buf;
    DeleteProgram(p);
    return 0;
  }
  return p;
}

}  // namespace

bool load_functions() {
#if defined(__ANDROID__)
  return true;
#else
  return load(CreateShader, "glCreateShader") && load(ShaderSource, "glShaderSource") &&
         load(CompileShader, "glCompileShader") && load(GetShaderiv, "glGetShaderiv") &&
         load(GetShaderInfoLog, "glGetShaderInfoLog") && load(CreateProgram, "glCreateProgram") &&
         load(AttachShader, "glAttachShader") && load(LinkProgram, "glLinkProgram") &&
         load(GetProgramiv, "glGetProgramiv") && load(GetProgramInfoLog, "glGetProgramInfoLog") &&
         load(DeleteShader, "glDeleteShader") && load(DeleteProgram, "glDeleteProgram") &&
         load(UseProgram, "glUseProgram") && load(GetUniformLocation, "glGetUniformLocation") &&
         load(Uniform1i, "glUniform1i") && load(Uniform1f, "glUniform1f") && load(Uniform2f, "glUniform2f") &&
         load(GenVertexArrays, "glGenVertexArrays") && load(BindVertexArray, "glBindVertexArray") &&
         load(DeleteVertexArrays, "glDeleteVertexArrays") && load(ActiveTexture, "glActiveTexture");
#endif
}

Shader::~Shader() {
  if (prog_) DeleteProgram(prog_);
}

bool Shader::load(const std::filesystem::path& dir, const std::string& name, std::string& log) {
  size_t size = 0;
  void* data = SDL_LoadFile(path_to_utf8(dir / path_from_utf8(name + ".frag")).c_str(), &size);  // APK assets too
  std::string text = data ? std::string(static_cast<const char*>(data), size) : std::string();
  SDL_free(data);
  unsigned p = data ? link(text, log) : 0;
  bool ok = p != 0;
  if (!p) {
    if (!data) log += "missing shader file " + name + ".frag; ";
    p = link(kPassthrough, log);
  }
  if (prog_) DeleteProgram(prog_);
  prog_ = p;
  u_tex_ = GetUniformLocation(p, "uTex");
  u_src_ = GetUniformLocation(p, "uSrcSize");
  u_out_ = GetUniformLocation(p, "uOutSize");
  u_time_ = GetUniformLocation(p, "uTime");
  return ok;
}

void Shader::use(int src_w, int src_h, int out_w, int out_h, float time) const {
  UseProgram(prog_);
  Uniform1i(u_tex_, 0);
  Uniform2f(u_src_, static_cast<float>(src_w), static_cast<float>(src_h));
  Uniform2f(u_out_, static_cast<float>(out_w), static_cast<float>(out_h));
  Uniform1f(u_time_, time);
}

GameTexture::~GameTexture() {
  if (tex_) glDeleteTextures(1, &tex_);
  if (vao_) DeleteVertexArrays(1, &vao_);
}

void GameTexture::upload(const std::vector<uint8_t>& rgba, int w, int h) {
  if (w <= 0 || h <= 0 || rgba.size() < static_cast<size_t>(w) * h * 4) return;
  if (!tex_) {
    glGenTextures(1, &tex_);
    GenVertexArrays(1, &vao_);
  }
  ActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, tex_);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  if (w != w_ || h != h_) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    w_ = w;
    h_ = h;
  } else {
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
  }
}

void GameTexture::draw(const Shader& sh, int x, int y, int w, int h, float time) const {
  if (!tex_ || w <= 0 || h <= 0) return;
  glViewport(x, y, w, h);
  glDisable(GL_BLEND);
  sh.use(w_, h_, w, h, time);
  ActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, tex_);
  BindVertexArray(vao_);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  BindVertexArray(0);
  UseProgram(0);
}

std::vector<uint8_t> read_pixels(int w, int h) {
  std::vector<uint8_t> px(static_cast<size_t>(w) * h * 4), flipped(px.size());
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
  size_t row = static_cast<size_t>(w) * 4;
  for (int y = 0; y < h; ++y) std::copy_n(px.data() + (h - 1 - y) * row, row, flipped.data() + y * row);
  return flipped;
}

unsigned make_texture(const uint8_t* rgba, int w, int h) {
  unsigned t = 0;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  return t;
}

}  // namespace op::gl
