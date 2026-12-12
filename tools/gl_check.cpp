// SPDX-License-Identifier: AGPL-3.0-only
// Runs the real GL code (zoom pass, FPS HUD, ImGui backend) on a software OpenGL ES 3 context
// (Mesa llvmpipe, off-screen) and checks the pixels. Nothing here needs a phone or the game.
//
//   sudo apt install libegl-dev libgles-dev libegl-mesa0 libgl1-mesa-dri
//   see scripts/run-gl-check.sh      (fetches Dear ImGui and builds this)
//   optional argument: a directory to write PNG-able PPM screenshots to
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "imgui.h"
#include "lumen/event_bus.hpp"
#include "lumen/events.hpp"
#include "lumen/module_manager.hpp"
#include "lumen/modules/fps_hud.hpp"
#include "lumen/modules/zoom.hpp"
#include "render/zoom_pass.hpp"
#include "ui/hud_view.hpp"
#include "ui/imgui_platform.hpp"

using namespace lumen;

static int g_checks = 0, g_failed = 0;
#define CHECK(cond)                                                                \
  do {                                                                             \
    ++g_checks;                                                                    \
    if (!(cond)) {                                                                 \
      ++g_failed;                                                                  \
      std::fprintf(stderr, "  FAIL line %d: %s\n", __LINE__, #cond);               \
    }                                                                              \
  } while (0)

namespace {

constexpr int kW = 256, kH = 256, kCell = 16;

struct Rgb {
  int r, g, b;
};

Rgb pixel(int x, int y) {  // GL coordinates: y = 0 is the bottom row
  unsigned char p[4] = {};
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
  return {p[0], p[1], p[2]};
}

bool near(Rgb a, Rgb b, int tol = 2) {
  auto d = [](int p, int q) { return p > q ? p - q : q - p; };
  return d(a.r, b.r) <= tol && d(a.g, b.g) <= tol && d(a.b, b.b) <= tol;
}

// Every 16x16 cell has its own color, so any shift, flip or wrong scale shows up.
Rgb cellColor(int cx, int cy) { return {cx * 16, cy * 16, 100}; }  // cy counts from the bottom (GL)

void drawCells() {
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glViewport(0, 0, kW, kH);
  glEnable(GL_SCISSOR_TEST);
  for (int cy = 0; cy < kH / kCell; ++cy)
    for (int cx = 0; cx < kW / kCell; ++cx) {
      const Rgb c = cellColor(cx, cy);
      glScissor(cx * kCell, cy * kCell, kCell, kCell);
      glClearColor(c.r / 255.f, c.g / 255.f, c.b / 255.f, 1.f);
      glClear(GL_COLOR_BUFFER_BIT);
    }
  glDisable(GL_SCISSOR_TEST);
}

void saveScreenshot(const std::string& dir, const char* name) {
  if (dir.empty()) return;
  std::vector<unsigned char> px(static_cast<std::size_t>(kW) * kH * 4);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
  const std::string path = dir + "/" + name + ".ppm";
  if (std::FILE* f = std::fopen(path.c_str(), "wb")) {
    std::fprintf(f, "P6\n%d %d\n255\n", kW, kH);
    for (int y = kH - 1; y >= 0; --y)  // top row first
      for (int x = 0; x < kW; ++x) std::fwrite(&px[(static_cast<std::size_t>(y) * kW + x) * 4], 1, 3, f);
    std::fclose(f);
  }
}

void testZoomPass() {
  std::puts("gl: zoom pass");
  render::ZoomPass pass;
  CHECK(!pass.ready());
  CHECK(pass.init() && pass.ready());
  CHECK(glGetError() == GL_NO_ERROR);

  // 4x on the middle: output cell (i, j) must show source cell (6 + i, 6 + j)
  drawCells();
  pass.apply(kW, kH, ZoomRect{0.375f, 0.375f, 0.25f, 0.25f});
  CHECK(glGetError() == GL_NO_ERROR);
  bool middleOk = true;
  for (int j = 0; j < 4; ++j)
    for (int i = 0; i < 4; ++i)
      if (!near(pixel(32 + 64 * i, 32 + 64 * j), cellColor(6 + i, 6 + j))) middleOk = false;
  CHECK(middleOk);

  // top-left corner of the screen (top-left origin): GL rows 192..255, so output (i, j) = source (i, 12 + j)
  drawCells();
  pass.apply(kW, kH, ZoomRect{0.f, 0.f, 0.25f, 0.25f});
  bool cornerOk = true;
  for (int j = 0; j < 4; ++j)
    for (int i = 0; i < 4; ++i)
      if (!near(pixel(32 + 64 * i, 32 + 64 * j), cellColor(i, 12 + j))) cornerOk = false;
  CHECK(cornerOk);

  // bottom-right: output (i, j) = source (12 + i, j)
  drawCells();
  pass.apply(kW, kH, ZoomRect{0.75f, 0.75f, 0.25f, 0.25f});
  bool brOk = true;
  for (int j = 0; j < 4; ++j)
    for (int i = 0; i < 4; ++i)
      if (!near(pixel(32 + 64 * i, 32 + 64 * j), cellColor(12 + i, j))) brOk = false;
  CHECK(brOk);

  // 2x: output cell (i, j) of size 32 = source cell (4 + i, 4 + j) of size 16 stretched twice
  drawCells();
  pass.apply(kW, kH, ZoomRect{0.25f, 0.25f, 0.5f, 0.5f});
  bool twoOk = true;
  for (int j = 0; j < 8; ++j)
    for (int i = 0; i < 8; ++i)
      if (!near(pixel(16 + 32 * i, 16 + 32 * j), cellColor(4 + i, 4 + j))) twoOk = false;
  CHECK(twoOk);

  // zoom off: the frame is not touched (and nothing is read or drawn)
  drawCells();
  pass.apply(kW, kH, ZoomRect{});
  CHECK(near(pixel(40, 40), cellColor(2, 2)) && near(pixel(200, 120), cellColor(12, 7)));

  // the game's GL state must come back exactly
  GLuint tex = 0, otherTex = 0, fbo = 0, prog = 0;
  glGenTextures(1, &tex);
  glGenTextures(1, &otherTex);
  glGenFramebuffers(1, &fbo);
  prog = glCreateProgram();
  glActiveTexture(GL_TEXTURE2);
  glBindTexture(GL_TEXTURE_2D, tex);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, otherTex);
  glActiveTexture(GL_TEXTURE2);  // the game's selection must survive
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glUseProgram(0);
  glViewport(3, 5, 77, 55);
  glEnable(GL_SCISSOR_TEST);
  glScissor(1, 2, 30, 40);
  glEnable(GL_BLEND);
  glEnable(GL_DEPTH_TEST);
  glEnable(GL_CULL_FACE);
  glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_FALSE);
  drawCells();                // (resets some state itself, set it again below)
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glViewport(3, 5, 77, 55);
  glEnable(GL_SCISSOR_TEST);
  glScissor(1, 2, 30, 40);
  glEnable(GL_BLEND);
  glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_FALSE);
  glDisable(GL_STENCIL_TEST);
  pass.apply(kW, kH, ZoomRect{0.375f, 0.375f, 0.25f, 0.25f});
  GLint v[4], iv = 0;
  GLboolean mask[4];
  glGetIntegerv(GL_VIEWPORT, v);
  CHECK(v[0] == 3 && v[1] == 5 && v[2] == 77 && v[3] == 55);
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &iv);
  CHECK(iv == static_cast<GLint>(fbo));
  glGetIntegerv(GL_ACTIVE_TEXTURE, &iv);
  CHECK(iv == GL_TEXTURE2);
  glGetIntegerv(GL_TEXTURE_BINDING_2D, &iv);
  CHECK(iv == static_cast<GLint>(tex));
  glActiveTexture(GL_TEXTURE0);
  glGetIntegerv(GL_TEXTURE_BINDING_2D, &iv);
  CHECK(iv == static_cast<GLint>(otherTex));
  glActiveTexture(GL_TEXTURE2);
  glGetIntegerv(GL_CURRENT_PROGRAM, &iv);
  CHECK(iv == 0);
  CHECK(glIsEnabled(GL_SCISSOR_TEST) && glIsEnabled(GL_BLEND) && glIsEnabled(GL_DEPTH_TEST) && glIsEnabled(GL_CULL_FACE));
  CHECK(!glIsEnabled(GL_STENCIL_TEST));
  GLint sc[4];
  glGetIntegerv(GL_SCISSOR_BOX, sc);
  CHECK(sc[0] == 1 && sc[1] == 2 && sc[2] == 30 && sc[3] == 40);
  glGetBooleanv(GL_COLOR_WRITEMASK, mask);
  CHECK(mask[0] && !mask[1] && mask[2] && !mask[3]);
  CHECK(glGetError() == GL_NO_ERROR);
  // the picture went to the real framebuffer even though another one was bound
  glDisable(GL_SCISSOR_TEST);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glDisable(GL_BLEND);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glActiveTexture(GL_TEXTURE0);
  glDeleteTextures(1, &tex);
  glDeleteTextures(1, &otherTex);
  glDeleteFramebuffers(1, &fbo);
  glDeleteProgram(prog);

  // a different frame size reallocates the copy texture without errors
  drawCells();
  pass.apply(128, 128, ZoomRect{0.25f, 0.25f, 0.5f, 0.5f});
  CHECK(glGetError() == GL_NO_ERROR);
  pass.apply(kW, kH, ZoomRect{0.375f, 0.375f, 0.25f, 0.25f});
  CHECK(glGetError() == GL_NO_ERROR);

  pass.shutdown();
  CHECK(!pass.ready());
  pass.apply(kW, kH, ZoomRect{0.375f, 0.375f, 0.25f, 0.25f});  // after shutdown: harmless
  CHECK(pass.init() && pass.ready());
}

void testHud(const std::string& shots) {
  std::puts("gl: fps hud and zoom together (ImGui on the software context)");
  EventBus bus;
  ModuleManager mm(bus);
  auto* fps = mm.emplace<FpsHudModule>();
  auto* zoom = mm.emplace<ZoomModule>();
  fps->setEnabled(true);
  zoom->setEnabled(true);
  for (int i = 0; i < 60; ++i) {
    TickEvent t;
    t.dt = 1.f / 60.f;
    bus.dispatch(t);
  }
  CHECK(fps->text() == "60 FPS");

  ui::ImGuiPlatform platform;
  CHECK(platform.init());
  render::ZoomPass pass;
  CHECK(pass.init());

  auto frame = [&](bool zoomed) {
    drawCells();
    if (zoomed) pass.apply(kW, kH, zoom->sourceRect());
    platform.newFrame(kW, kH, 1.f / 60.f);
    ui::drawHud(mm, kW, kH, 1.5f);
    platform.render();
  };

  // a point inside the HUD box (padding above the text, clear of the rounded corner)
  const int probeX = 30, probeY = kH - 1 - 22;
  const Rgb under = cellColor(probeX / kCell, probeY / kCell);
  frame(false);
  saveScreenshot(shots, "hud_plain");
  // The HUD box sits at (18, 18) px from the top-left; its text is white, the box a darkened copy of the picture.
  Rgb box = pixel(probeX, probeY);
  CHECK(box.g < under.g * 0.7 && box.g > under.g * 0.4 && box.b < under.b * 0.8);  // a darkened copy of the picture
  bool white = false;
  for (int y = kH - 1 - 60; y < kH - 1 - 18 && !white; ++y)
    for (int x = 18; x < 140; ++x) {
      const Rgb p = pixel(x, y);
      if (p.r > 220 && p.g > 220 && p.b > 220) {
        white = true;
        break;
      }
    }
  CHECK(white);                                              // the text itself
  CHECK(near(pixel(200, 60), cellColor(12, 3)));             // the rest of the picture is untouched

  fps->findSetting("background")->setBool(false);
  frame(false);
  CHECK(near(pixel(probeX, probeY), under, 2));             // no box: the picture shows through

  fps->setEnabled(false);
  frame(false);
  bool untouched = true;
  for (int y = kH - 1 - 60; y < kH - 1 - 18; y += 3)
    for (int x = 18; x < 140; x += 3) {
      const Rgb p = pixel(x, y);
      const Rgb c = cellColor(x / kCell, y / kCell);
      if (!near(p, c, 2)) untouched = false;
    }
  CHECK(untouched);                                          // module off: nothing is drawn

  // zoomed picture with the HUD on top: the picture is magnified, the HUD stays small and sharp
  fps->setEnabled(true);
  fps->findSetting("background")->setBool(true);
  KeyEvent down;
  down.key = *keyFromName("c");
  down.down = true;
  bus.dispatch(down);
  for (int i = 0; i < 300; ++i) {
    TickEvent t;
    t.dt = 1.f / 60.f;
    bus.dispatch(t);
  }
  CHECK(zoom->factor() == 4.f);
  frame(true);
  saveScreenshot(shots, "hud_zoom4x");
  bool middleOk = true;
  for (int j = 0; j < 4; ++j)
    for (int i = 0; i < 4; ++i) {
      if (j == 3 && i < 2) continue;  // the HUD box covers the top-left output cell
      if (!near(pixel(32 + 64 * i, 32 + 64 * j), cellColor(6 + i, 6 + j))) middleOk = false;
    }
  CHECK(middleOk);
  bool hudWhite = false;
  for (int y = kH - 1 - 60; y < kH - 1 - 18 && !hudWhite; ++y)
    for (int x = 18; x < 140; ++x) {
      const Rgb p = pixel(x, y);
      if (p.r > 220 && p.g > 220 && p.b > 220) {
        hudWhite = true;
        break;
      }
    }
  CHECK(hudWhite);
  CHECK(glGetError() == GL_NO_ERROR);
}

}  // namespace

int main(int argc, char** argv) {
  const std::string shots = argc > 1 ? argv[1] : "";
  auto getPlatformDisplay = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
  EGLDisplay display = getPlatformDisplay ? getPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr)
                                          : eglGetDisplay(EGL_DEFAULT_DISPLAY);
  EGLint major = 0, minor = 0;
  if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor)) {
    std::fprintf(stderr, "no EGL display (install libegl-mesa0 and libgl1-mesa-dri)\n");
    return 2;
  }
  eglBindAPI(EGL_OPENGL_ES_API);
  const EGLint configAttribs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                                  EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
  EGLConfig config = nullptr;
  EGLint count = 0;
  if (!eglChooseConfig(display, configAttribs, &config, 1, &count) || count < 1) {
    std::fprintf(stderr, "no suitable EGL config\n");
    return 2;
  }
  const EGLint surfaceAttribs[] = {EGL_WIDTH, kW, EGL_HEIGHT, kH, EGL_NONE};
  EGLSurface surface = eglCreatePbufferSurface(display, config, surfaceAttribs);
  const EGLint contextAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttribs);
  if (surface == EGL_NO_SURFACE || context == EGL_NO_CONTEXT || !eglMakeCurrent(display, surface, surface, context)) {
    std::fprintf(stderr, "cannot create an OpenGL ES 3 context\n");
    return 2;
  }
  std::printf("GL: %s | %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)),
              reinterpret_cast<const char*>(glGetString(GL_VERSION)));

  testZoomPass();
  testHud(shots);

  eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroyContext(display, context);
  eglDestroySurface(display, surface);
  eglTerminate(display);
  std::printf("\n%d checks, %d failed\n", g_checks, g_failed);
  return g_failed == 0 ? 0 : 1;
}
