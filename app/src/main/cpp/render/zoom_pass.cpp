// SPDX-License-Identifier: AGPL-3.0-only
#include "render/zoom_pass.hpp"

#include <GLES3/gl3.h>

#include "lumen/log.hpp"

namespace lumen::render {

namespace {

constexpr const char* kTag = "zoom";

// One quad from gl_VertexID (no buffers, no attributes). uRect = (u0, v0, u1, v1) of the part of the
// texture to show; the texture was copied from the framebuffer, so row 0 is the bottom of the screen.
const char* const kVertexShader = R"(#version 300 es
uniform vec4 uRect;
out vec2 vUv;
void main() {
  vec2 p = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
  vUv = mix(uRect.xy, uRect.zw, p);
  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

const char* const kFragmentShader = R"(#version 300 es
precision mediump float;
uniform sampler2D uTex;
in vec2 vUv;
out vec4 outColor;
void main() {
  outColor = vec4(texture(uTex, vUv).rgb, 1.0);
}
)";

GLuint compile(GLenum type, const char* source) {
  GLuint shader = glCreateShader(type);
  if (!shader) return 0;
  glShaderSource(shader, 1, &source, nullptr);
  glCompileShader(shader);
  GLint ok = GL_FALSE;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[512] = {};
    glGetShaderInfoLog(shader, sizeof log - 1, nullptr, log);
    LUMEN_LOGE(kTag, "shader compile failed: %s", log);
    glDeleteShader(shader);
    return 0;
  }
  return shader;
}

// The frame belongs to the game: whatever we change must be put back exactly.
struct GlStateGuard {
  GLint program = 0, activeTexture = 0, texture = 0, sampler = 0, vao = 0, readFbo = 0, drawFbo = 0;
  GLint viewport[4] = {};
  GLboolean colorMask[4] = {};
  GLboolean scissor, blend, depth, cull, stencil;

  GlStateGuard() {
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture);
    glActiveTexture(GL_TEXTURE0);  // we only use unit 0; the game's own selection comes back in the destructor
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    glGetIntegerv(GL_SAMPLER_BINDING, &sampler);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFbo);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFbo);
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetBooleanv(GL_COLOR_WRITEMASK, colorMask);
    scissor = glIsEnabled(GL_SCISSOR_TEST);
    blend = glIsEnabled(GL_BLEND);
    depth = glIsEnabled(GL_DEPTH_TEST);
    cull = glIsEnabled(GL_CULL_FACE);
    stencil = glIsEnabled(GL_STENCIL_TEST);
  }

  ~GlStateGuard() {
    auto set = [](GLenum cap, GLboolean on) {
      if (on) glEnable(cap);
      else glDisable(cap);
    };
    set(GL_SCISSOR_TEST, scissor);
    set(GL_BLEND, blend);
    set(GL_DEPTH_TEST, depth);
    set(GL_CULL_FACE, cull);
    set(GL_STENCIL_TEST, stencil);
    glColorMask(colorMask[0], colorMask[1], colorMask[2], colorMask[3]);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(readFbo));
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(drawFbo));
    glBindVertexArray(static_cast<GLuint>(vao));
    glBindSampler(0, static_cast<GLuint>(sampler));
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(texture));
    glUseProgram(static_cast<GLuint>(program));
    glActiveTexture(static_cast<GLenum>(activeTexture));
  }
};

}  // namespace

bool ZoomPass::init() {
  if (program_) return true;
  GLuint vs = compile(GL_VERTEX_SHADER, kVertexShader);
  GLuint fs = compile(GL_FRAGMENT_SHADER, kFragmentShader);
  if (!vs || !fs) {
    if (vs) glDeleteShader(vs);
    if (fs) glDeleteShader(fs);
    return false;
  }
  GLuint program = glCreateProgram();
  glAttachShader(program, vs);
  glAttachShader(program, fs);
  glLinkProgram(program);
  glDeleteShader(vs);
  glDeleteShader(fs);
  GLint ok = GL_FALSE;
  glGetProgramiv(program, GL_LINK_STATUS, &ok);
  if (!ok) {
    char log[512] = {};
    glGetProgramInfoLog(program, sizeof log - 1, nullptr, log);
    LUMEN_LOGE(kTag, "program link failed: %s", log);
    glDeleteProgram(program);
    return false;
  }
  program_ = program;
  rectLocation_ = glGetUniformLocation(program_, "uRect");
  textureLocation_ = glGetUniformLocation(program_, "uTex");
  errorLogged_ = false;
  return true;
}

void ZoomPass::shutdown() {
  if (texture_) glDeleteTextures(1, &texture_);
  if (program_) glDeleteProgram(program_);
  texture_ = 0;
  program_ = 0;
  textureWidth_ = textureHeight_ = 0;
}

void ZoomPass::apply(int width, int height, const ZoomRect& source) {
  if (!program_ || width <= 0 || height <= 0 || source.w >= 0.999f || source.h >= 0.999f) return;

  GlStateGuard guard;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);  // the picture being presented
  glBindSampler(0, 0);

  if (!texture_) glGenTextures(1, &texture_);
  glBindTexture(GL_TEXTURE_2D, texture_);
  if (textureWidth_ != width || textureHeight_ != height) {
    // RGB works with both RGB and RGBA framebuffers (a texture may have fewer components than the source).
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, width, height, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    textureWidth_ = width;
    textureHeight_ = height;
  }
  glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, width, height);

  glDisable(GL_SCISSOR_TEST);
  glDisable(GL_BLEND);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);
  glDisable(GL_STENCIL_TEST);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glViewport(0, 0, width, height);
  glBindVertexArray(0);
  glUseProgram(program_);
  glUniform1i(textureLocation_, 0);
  // top-left origin rectangle -> texture coordinates (row 0 of the texture is the bottom of the screen)
  glUniform4f(rectLocation_, source.x, 1.f - (source.y + source.h), source.x + source.w, 1.f - source.y);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

  if (!errorLogged_) {
    const GLenum error = glGetError();
    if (error != GL_NO_ERROR) {
      errorLogged_ = true;  // once is enough; the log must not fill up at 60 lines per second
      LUMEN_LOGE(kTag, "GL error 0x%x while zooming", static_cast<unsigned>(error));
    }
  }
}

}  // namespace lumen::render
