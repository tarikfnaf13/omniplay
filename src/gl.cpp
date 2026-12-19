#include "gl.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <regex>

#include "utf8.hpp"

namespace op::gl {
namespace {

// GL entry points beyond OpenGL 1.1 (what opengl32.dll exports on Windows), loaded at run time.
// OpenGL ES 2.0 (Android) exports them all directly.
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
GLFN(PFNGLBINDATTRIBLOCATIONPROC, BindAttribLocation, glBindAttribLocation)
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
GLFN(PFNGLGENBUFFERSPROC, GenBuffers, glGenBuffers)
GLFN(PFNGLBINDBUFFERPROC, BindBuffer, glBindBuffer)
GLFN(PFNGLBUFFERDATAPROC, BufferData, glBufferData)
GLFN(PFNGLDELETEBUFFERSPROC, DeleteBuffers, glDeleteBuffers)
GLFN(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer, glVertexAttribPointer)
GLFN(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray, glEnableVertexAttribArray)
GLFN(PFNGLACTIVETEXTUREPROC, ActiveTexture, glActiveTexture)
GLFN(PFNGLUNIFORM3FPROC, Uniform3f, glUniform3f)
// Framebuffers for GPU-rendering cores
GLFN(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers, glGenFramebuffers)
GLFN(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer, glBindFramebuffer)
GLFN(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D, glFramebufferTexture2D)
GLFN(PFNGLGENRENDERBUFFERSPROC, GenRenderbuffers, glGenRenderbuffers)
GLFN(PFNGLBINDRENDERBUFFERPROC, BindRenderbuffer, glBindRenderbuffer)
GLFN(PFNGLRENDERBUFFERSTORAGEPROC, RenderbufferStorage, glRenderbufferStorage)
GLFN(PFNGLFRAMEBUFFERRENDERBUFFERPROC, FramebufferRenderbuffer, glFramebufferRenderbuffer)
GLFN(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus, glCheckFramebufferStatus)
GLFN(PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers, glDeleteFramebuffers)
GLFN(PFNGLDELETERENDERBUFFERSPROC, DeleteRenderbuffers, glDeleteRenderbuffers)
#undef GLFN
#if !defined(__ANDROID__)
PFNGLBINDSAMPLERPROC BindSampler;  // GL 3.3: only reset after GPU-rendering cores
// Desktop core profiles need a vertex array object; OpenGL ES 2.0 has none.
PFNGLGENVERTEXARRAYSPROC GenVertexArrays;
PFNGLBINDVERTEXARRAYPROC BindVertexArray;
PFNGLDELETEVERTEXARRAYSPROC DeleteVertexArrays;

template <class F>
bool load(F& fn, const char* name) {
  fn = reinterpret_cast<F>(SDL_GL_GetProcAddress(name));
  return fn != nullptr;
}
#endif

/** Shaders are written for desktop GLSL 3.30. OpenGL ES 2.0 (every Android device, including 32-bit TV sticks
    with a Mali-450) needs GLSL ES 1.00: attribute/varying, texture2D and gl_FragColor. */
std::string for_this_gl(std::string src, bool vertex) {
#if defined(__ANDROID__)
  src = std::regex_replace(src, std::regex(R"(#version 330 core)"),
                           "#version 100\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif");
  src = std::regex_replace(src, std::regex(R"((^|\n)\s*in )"), vertex ? "$1attribute " : "$1varying ");
  if (vertex) src = std::regex_replace(src, std::regex(R"((^|\n)\s*out )"), "$1varying ");
  else src = std::regex_replace(src, std::regex(R"((^|\n)\s*out vec4 color;)"), "$1");
  src = std::regex_replace(src, std::regex(R"(\bcolor\s*=)"), "gl_FragColor =");
  src = std::regex_replace(src, std::regex(R"(\btexture\()"), "texture2D(");
#endif
  return src;
}

// One triangle that covers the viewport: corners (0,0) (2,0) (0,2), the visible part is 0..1.
constexpr const char* kVertex = R"(#version 330 core
in vec2 aPos;
out vec2 vUV;
uniform vec3 uUV;  // xy: used part of the texture, z: 1 when rows run bottom-up (GPU-rendered cores)
void main() {
  // CPU pictures have texture row 0 at the top; a GPU frame has it at the bottom.
  vUV = vec2(aPos.x, mix(1.0 - aPos.y, aPos.y, uUV.z)) * uUV.xy;
  gl_Position = vec4(aPos * 2.0 - 1.0, 0.0, 1.0);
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
  unsigned vs = compile(GL_VERTEX_SHADER, for_this_gl(kVertex, true), log);
  unsigned fs = compile(GL_FRAGMENT_SHADER, for_this_gl(frag, false), log);
  if (!vs || !fs) {
    if (vs) DeleteShader(vs);
    if (fs) DeleteShader(fs);
    return 0;
  }
  unsigned p = CreateProgram();
  AttachShader(p, vs);
  AttachShader(p, fs);
  BindAttribLocation(p, 0, "aPos");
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
         load(AttachShader, "glAttachShader") && load(BindAttribLocation, "glBindAttribLocation") &&
         load(LinkProgram, "glLinkProgram") && load(GetProgramiv, "glGetProgramiv") &&
         load(GetProgramInfoLog, "glGetProgramInfoLog") && load(DeleteShader, "glDeleteShader") &&
         load(DeleteProgram, "glDeleteProgram") && load(UseProgram, "glUseProgram") &&
         load(GetUniformLocation, "glGetUniformLocation") && load(Uniform1i, "glUniform1i") &&
         load(Uniform1f, "glUniform1f") && load(Uniform2f, "glUniform2f") && load(GenBuffers, "glGenBuffers") &&
         load(BindBuffer, "glBindBuffer") && load(BufferData, "glBufferData") && load(DeleteBuffers, "glDeleteBuffers") &&
         load(VertexAttribPointer, "glVertexAttribPointer") && load(EnableVertexAttribArray, "glEnableVertexAttribArray") &&
         load(GenVertexArrays, "glGenVertexArrays") && load(BindVertexArray, "glBindVertexArray") &&
         load(DeleteVertexArrays, "glDeleteVertexArrays") && load(ActiveTexture, "glActiveTexture") &&
         load(Uniform3f, "glUniform3f") && load(GenFramebuffers, "glGenFramebuffers") &&
         load(BindFramebuffer, "glBindFramebuffer") && load(FramebufferTexture2D, "glFramebufferTexture2D") &&
         load(GenRenderbuffers, "glGenRenderbuffers") && load(BindRenderbuffer, "glBindRenderbuffer") &&
         load(RenderbufferStorage, "glRenderbufferStorage") && load(FramebufferRenderbuffer, "glFramebufferRenderbuffer") &&
         load(CheckFramebufferStatus, "glCheckFramebufferStatus") && load(DeleteFramebuffers, "glDeleteFramebuffers") &&
         load(DeleteRenderbuffers, "glDeleteRenderbuffers") && load(BindSampler, "glBindSampler");
#endif
}

bool high_precision() {
#if defined(__ANDROID__)
  // Mali-400/450 class GPUs have only 16-bit floats in fragment shaders: too coarse for the sharp and CRT maths.
  GLint range[2] = {0, 0}, precision = 0;
  glGetShaderPrecisionFormat(GL_FRAGMENT_SHADER, GL_HIGH_FLOAT, range, &precision);
  return precision > 0;
#else
  return true;
#endif
}

Shader::~Shader() {
  if (prog_) DeleteProgram(prog_);
}

bool Shader::load(const std::filesystem::path& dir, const std::string& name, std::string& log) {
  // Without high precision the picture is drawn plainly; the texture filter gives the sharp or smooth look.
  bool plain = !high_precision() && name != "smooth";
  size_t size = 0;
  void* data = plain ? nullptr : SDL_LoadFile(path_to_utf8(dir / path_from_utf8(name + ".frag")).c_str(), &size);
  std::string text = data ? std::string(static_cast<const char*>(data), size) : std::string();
  SDL_free(data);
  unsigned p = data ? link(text, log) : 0;
  bool ok = p != 0 || plain;
  if (!p) {
    if (!data && !plain) log += "missing shader file " + name + ".frag; ";
    p = link(kPassthrough, log);
  }
  if (prog_) DeleteProgram(prog_);
  prog_ = p;
  nearest_ = plain;
  u_tex_ = GetUniformLocation(p, "uTex");
  u_src_ = GetUniformLocation(p, "uSrcSize");
  u_out_ = GetUniformLocation(p, "uOutSize");
  u_time_ = GetUniformLocation(p, "uTime");
  u_uv_ = GetUniformLocation(p, "uUV");
  return ok;
}

void Shader::use(int src_w, int src_h, int out_w, int out_h, float time, const float* uv) const {
  static const float kWhole[3] = {1, 1, 0};
  if (!uv) uv = kWhole;
  UseProgram(prog_);
  Uniform1i(u_tex_, 0);
  Uniform2f(u_src_, static_cast<float>(src_w), static_cast<float>(src_h));
  Uniform2f(u_out_, static_cast<float>(out_w), static_cast<float>(out_h));
  Uniform1f(u_time_, time);
  Uniform3f(u_uv_, uv[0], uv[1], uv[2]);
}

GameTexture::~GameTexture() {
  if (tex_) glDeleteTextures(1, &tex_);
  if (vbo_) DeleteBuffers(1, &vbo_);
#if !defined(__ANDROID__)
  if (vao_) DeleteVertexArrays(1, &vao_);
#endif
}

void GameTexture::ensure_quad() {
  if (vbo_) return;
  static const float tri[6] = {0, 0, 2, 0, 0, 2};
  GenBuffers(1, &vbo_);
  BindBuffer(GL_ARRAY_BUFFER, vbo_);
  BufferData(GL_ARRAY_BUFFER, sizeof tri, tri, GL_STATIC_DRAW);
#if !defined(__ANDROID__)
  GenVertexArrays(1, &vao_);
  BindVertexArray(vao_);
  EnableVertexAttribArray(0);
  VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
  BindVertexArray(0);
#endif
  BindBuffer(GL_ARRAY_BUFFER, 0);
}

void GameTexture::show_external(unsigned tex, int tex_w, int tex_h, int w, int h, bool bottom_up) {
  ensure_quad();
  ext_tex_ = tex;
  ext_tex_w_ = tex_w;
  ext_tex_h_ = tex_h;
  ext_w_ = w;
  ext_h_ = h;
  ext_bottom_up_ = bottom_up;
}

void GameTexture::upload(const std::vector<uint8_t>& px, int w, int h, bool rgb565) {
  const size_t bpp = rgb565 ? 2 : 4;
  if (w <= 0 || h <= 0 || px.size() < static_cast<size_t>(w) * h * bpp) return;
  ext_tex_ = 0;
  ensure_quad();
  if (!tex_) glGenTextures(1, &tex_);
  ActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, tex_);
  glPixelStorei(GL_UNPACK_ALIGNMENT, rgb565 ? 2 : 4);
  const GLenum format = rgb565 ? GL_RGB : GL_RGBA, type = rgb565 ? GL_UNSIGNED_SHORT_5_6_5 : GL_UNSIGNED_BYTE;
  if (w != w_ || h != h_ || rgb565 != rgb565_) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
#if defined(__ANDROID__)
    const GLint internal = static_cast<GLint>(format);  // OpenGL ES 2.0: internal format must equal the data format
#else
    const GLint internal = rgb565 ? GL_RGB565 : GL_RGBA8;
#endif
    glTexImage2D(GL_TEXTURE_2D, 0, internal, w, h, 0, format, type, px.data());
    w_ = w;
    h_ = h;
    rgb565_ = rgb565;
  } else {
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, format, type, px.data());
  }
}

void GameTexture::draw(const Shader& sh, int x, int y, int w, int h, float time) const {
  const unsigned tex = ext_tex_ ? ext_tex_ : tex_;
  if (!tex || w <= 0 || h <= 0) return;
  glViewport(x, y, w, h);
  glDisable(GL_BLEND);
  if (ext_tex_) {
    const float uv[3] = {static_cast<float>(ext_w_) / static_cast<float>(ext_tex_w_),
                         static_cast<float>(ext_h_) / static_cast<float>(ext_tex_h_), ext_bottom_up_ ? 1.0f : 0.0f};
    sh.use(ext_tex_w_, ext_tex_h_, w, h, time, uv);
  } else {
    sh.use(w_, h_, w, h, time);
  }
  ActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, tex);
  const GLint filter = sh.nearest() ? GL_NEAREST : GL_LINEAR;
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
#if defined(__ANDROID__)
  BindBuffer(GL_ARRAY_BUFFER, vbo_);
  EnableVertexAttribArray(0);
  VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  BindBuffer(GL_ARRAY_BUFFER, 0);
#else
  BindVertexArray(vao_);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  BindVertexArray(0);
#endif
  UseProgram(0);
}

bool Framebuffer::create(int w, int h, bool depth, bool stencil) {
  destroy();
  if (w <= 0 || h <= 0) return false;
  glGenTextures(1, &tex_);
  glBindTexture(GL_TEXTURE_2D, tex_);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
#if defined(__ANDROID__)
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
#else
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
#endif
  glBindTexture(GL_TEXTURE_2D, 0);
  GenFramebuffers(1, &fbo_);
  BindFramebuffer(GL_FRAMEBUFFER, fbo_);
  FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex_, 0);
  if (depth || stencil) {
    GenRenderbuffers(1, &rb_);
    BindRenderbuffer(GL_RENDERBUFFER, rb_);
#if defined(__ANDROID__)
    RenderbufferStorage(GL_RENDERBUFFER, stencil ? GL_DEPTH24_STENCIL8_OES : GL_DEPTH_COMPONENT16, w, h);
    FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rb_);
    if (stencil) FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rb_);
#else
    RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rb_);
#endif
    BindRenderbuffer(GL_RENDERBUFFER, 0);
  }
  bool ok = CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  BindFramebuffer(GL_FRAMEBUFFER, 0);
  w_ = w;
  h_ = h;
  if (!ok) destroy();
  return ok;
}

void Framebuffer::destroy() {
  if (fbo_) DeleteFramebuffers(1, &fbo_);
  if (rb_) DeleteRenderbuffers(1, &rb_);
  if (tex_) glDeleteTextures(1, &tex_);
  fbo_ = rb_ = tex_ = 0;
  w_ = h_ = 0;
}

void* proc_address(const char* name) { return reinterpret_cast<void*>(SDL_GL_GetProcAddress(name)); }

void reset_state_after_core(int window_w, int window_h) {
  BindFramebuffer(GL_FRAMEBUFFER, 0);
  glViewport(0, 0, window_w, window_h);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_STENCIL_TEST);
  glDisable(GL_CULL_FACE);
  glDisable(GL_SCISSOR_TEST);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glDepthMask(GL_TRUE);
  glFrontFace(GL_CCW);
  UseProgram(0);
  BindBuffer(GL_ARRAY_BUFFER, 0);
  glStencilMask(0xFFFFFFFF);
#if !defined(__ANDROID__)
  BindVertexArray(0);
  glDisable(GL_FRAMEBUFFER_SRGB);
  glDisable(GL_RASTERIZER_DISCARD);
  glDisable(GL_PRIMITIVE_RESTART);
  glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
  glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
  if (BindSampler) BindSampler(0, 0);  // a sampler object left on unit 0 overrides our texture filtering
#endif
  ActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, 0);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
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
#if defined(__ANDROID__)
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
#else
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
#endif
  return t;
}

}  // namespace op::gl
