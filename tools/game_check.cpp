// SPDX-License-Identifier: AGPL-3.0-only
// End-to-end check of the in-game path on a software OpenGL ES 3 context. This program plays the
// game: it draws a frame and presents it with eglSwapBuffers, which it imports from libEGL exactly
// as libminecraftpe.so does. The real FrameHook is installed on that import by name; then we look
// at the pixels. Only the Android parts (bionic, the real game) are missing from this test.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>

#include <unistd.h>

#include "game/frame_hook.hpp"
#include "lumen/client.hpp"
#include "lumen/events.hpp"
#include "lumen/hook/got_hook.hpp"
#include "lumen/hook/rtti.hpp"
#include "lumen/input.hpp"
#include "lumen/modules/fps_hud.hpp"
#include "lumen/modules/zoom.hpp"

using namespace lumen;
using game::FrameHook;

static int g_checks = 0, g_failed = 0;
#define CHECK(cond)                                                    \
  do {                                                                 \
    ++g_checks;                                                        \
    if (!(cond)) {                                                     \
      ++g_failed;                                                      \
      std::fprintf(stderr, "  FAIL line %d: %s\n", __LINE__, #cond);   \
    }                                                                  \
  } while (0)

namespace {

constexpr int kW = 256, kH = 256, kCell = 16;
EGLDisplay g_display = EGL_NO_DISPLAY;
EGLSurface g_surface = EGL_NO_SURFACE;

struct Rgb {
  int r, g, b;
};

Rgb pixel(int x, int y) {
  unsigned char p[4] = {};
  GLint fbo = 0;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
  glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(fbo));
  return {p[0], p[1], p[2]};
}
bool near(Rgb a, Rgb b, int tol = 3) {
  auto d = [](int p, int q) { return p > q ? p - q : q - p; };
  return d(a.r, b.r) <= tol && d(a.g, b.g) <= tol && d(a.b, b.b) <= tol;
}
Rgb cellColor(int cx, int cy) { return {cx * 16, cy * 16, 100}; }

// "the game": draw a frame into the default framebuffer
void drawGameFrame() {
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

// the call the hook must catch: a plain import of eglSwapBuffers made from this program's own code
[[gnu::noinline]] EGLBoolean presentFrame() { return eglSwapBuffers(g_display, g_surface); }

bool anyWhite(int x0, int y0, int x1, int y1) {
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) {
      const Rgb p = pixel(x, y);
      if (p.r > 220 && p.g > 220 && p.b > 220) return true;
    }
  return false;
}

// The HUD sits top-left, the status line bottom-left (GL rows count from the bottom).
bool hudVisible() { return anyWhite(18, kH - 70, 150, kH - 18); }
bool statusVisible() { return anyWhite(10, 5, kW - 10, 40); }

void frames(int n, int sleepMs = 16) {
  for (int i = 0; i < n; ++i) {
    drawGameFrame();
    CHECK(presentFrame() == EGL_TRUE);  // the game's own frame must always get presented
    if (sleepMs) std::this_thread::sleep_for(std::chrono::milliseconds(sleepMs));
  }
}

void run() {
  const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("lumen_game_check_" + std::to_string(::getpid()));
  std::filesystem::remove_all(dir);

  std::puts("game: before the hook the program is untouched");
  frames(2, 0);
  CHECK(near(pixel(30, kH - 30), cellColor(1, 14)) && !hudVisible() && !statusVisible());
  CHECK(!FrameHook::installed() && FrameHook::frames() == 0);
  EGLBoolean baselineOther = EGL_TRUE;  // what EGL itself says to a thread that has no context
  std::thread baselineThread([&] { baselineOther = presentFrame(); });
  baselineThread.join();

  std::puts("game: hook install by name on the program's own import table");
  auto main = hook::findMainModule();
  CHECK(main.has_value());
  if (!main) return;
  game::FrameHookConfig cfg;
  cfg.dataDir = dir / "lumen";
  cfg.versionText = "test";
  std::string error;
  CHECK(FrameHook::install(*main, cfg, &error) && error.empty());
  CHECK(FrameHook::installed() && !FrameHook::overlayActive());
  std::string again;
  CHECK(!FrameHook::install(*main, cfg, &again) && again == "already installed");

  std::puts("game: first frames start the overlay (client, ImGui, first-run defaults)");
  frames(1, 0);
  CHECK(FrameHook::frames() == 1 && FrameHook::overlayActive());
  CHECK(FrameHook::status().find("overlay running") != std::string::npos);
  CHECK(Client::exists());
  auto* fps = dynamic_cast<FpsHudModule*>(Client::instance().modules.find("fps"));
  auto* zoom = dynamic_cast<ZoomModule*>(Client::instance().modules.find("zoom"));
  CHECK(fps && zoom && fps->enabled() && zoom->enabled());  // first run: both on
  frames(75);                                               // a bit over a second of real time
  CHECK(fps && fps->fps() > 0 && fps->text().find("FPS") != std::string::npos && fps->text() != "-- FPS");
  CHECK(hudVisible());                                       // the FPS box and its text
  CHECK(statusVisible());                                    // the status line
  CHECK(near(pixel(200, 120), cellColor(12, 7)));            // the rest of the game's picture is untouched
  std::printf("  (measured %s through the hook)\n", fps ? fps->text().c_str() : "?");

  std::puts("game: the game's own GL state survives (its framebuffer stays bound, the overlay still lands on screen)");
  GLuint gameFbo = 0, gameTex = 0;
  glGenFramebuffers(1, &gameFbo);
  glGenTextures(1, &gameTex);
  glBindTexture(GL_TEXTURE_2D, gameTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
  glBindFramebuffer(GL_FRAMEBUFFER, gameFbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gameTex, 0);
  drawGameFrame();                               // the "game" draws to the screen...
  glBindFramebuffer(GL_FRAMEBUFFER, gameFbo);    // ...but leaves its own framebuffer bound at swap time
  CHECK(presentFrame() == EGL_TRUE);
  GLint bound = 0;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &bound);
  CHECK(bound == static_cast<GLint>(gameFbo));
  CHECK(hudVisible());
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &gameFbo);
  glDeleteTextures(1, &gameTex);
  CHECK(glGetError() == GL_NO_ERROR);

  std::puts("game: zoom through the same path (key event -> tick -> zoom pass)");
  Client::instance().modules.findSetting("zoom.smooth")->setBool(false);
  KeyEvent down;
  down.key = *keyFromName("c");
  down.down = true;
  Client::instance().bus.dispatch(down);
  frames(3, 0);
  CHECK(zoom->factor() == 4.f);
  bool magnified = true;  // output cell (i, j) = source cell (6 + i, 6 + j), as in the zoom pass test
  for (int j = 0; j < 4; ++j)
    for (int i = 0; i < 4; ++i) {
      if (j == 3 && i < 2) continue;  // the FPS box covers the top-left output cell
      if (!near(pixel(32 + 64 * i, 32 + 64 * j), cellColor(6 + i, 6 + j))) magnified = false;
    }
  CHECK(magnified);
  CHECK(hudVisible());  // the HUD is drawn after the zoom: it stays small and sharp
  KeyEvent up = down;
  up.down = false;
  up.cancelled = false;  // the zoom module marked the press as handled; a fresh event for the release
  Client::instance().bus.dispatch(up);
  frames(3, 0);
  CHECK(zoom->factor() == 1.f && near(pixel(200, 120), cellColor(12, 7)));

  std::puts("game: a new GL context (the game recreated it) restarts the overlay without touching the old objects");
  EGLContext first = eglGetCurrentContext();
  EGLConfig config = nullptr;
  EGLint n = 0;
  const EGLint ca[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
  eglChooseConfig(g_display, ca, &config, 1, &n);
  const EGLint ctxAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  EGLContext second = eglCreateContext(g_display, config, EGL_NO_CONTEXT, ctxAttribs);
  CHECK(second != EGL_NO_CONTEXT && eglMakeCurrent(g_display, g_surface, g_surface, second));
  const std::uint64_t before = FrameHook::frames();
  frames(2, 0);
  CHECK(FrameHook::frames() == before + 2 && FrameHook::overlayActive() && hudVisible());
  CHECK(glGetError() == GL_NO_ERROR);
  eglMakeCurrent(g_display, g_surface, g_surface, first);
  eglDestroyContext(g_display, second);

  std::puts("game: a thread without a GL context is left alone (same result as without the hook)");
  EGLBoolean otherResult = EGL_TRUE;
  const std::uint64_t beforeOther = FrameHook::frames();
  std::thread other([&] { otherResult = presentFrame(); });  // no current context on this thread
  other.join();
  CHECK(otherResult == baselineOther);                         // the hook only forwards: EGL decides, as before
  CHECK(FrameHook::frames() == beforeOther + 1 && FrameHook::overlayActive());

  std::puts("game: removing the hook gives the program its import back");
  FrameHook::remove();
  CHECK(!FrameHook::installed());
  const std::uint64_t frozen = FrameHook::frames();
  drawGameFrame();
  CHECK(presentFrame() == EGL_TRUE && FrameHook::frames() == frozen);
  CHECK(!hudVisible() && !statusVisible());

  std::puts("game: refusals");
  game::FrameHookConfig c2;
  c2.dataDir = dir / "lumen2";
  if (auto lib = hook::findModule("libstdc++")) {
    std::string why;
    CHECK(!FrameHook::install(*lib, c2, &why) && why.find("eglSwapBuffers") != std::string::npos);  // that library does not import it
    CHECK(!FrameHook::installed());
  }
  std::filesystem::remove_all(dir);
}

}  // namespace

int main() {
  auto getPlatformDisplay = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
  g_display = getPlatformDisplay ? getPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr) : eglGetDisplay(EGL_DEFAULT_DISPLAY);
  EGLint major = 0, minor = 0;
  if (g_display == EGL_NO_DISPLAY || !eglInitialize(g_display, &major, &minor)) {
    std::fprintf(stderr, "no EGL display (install libegl-mesa0 and libgl1-mesa-dri)\n");
    return 2;
  }
  eglBindAPI(EGL_OPENGL_ES_API);
  const EGLint configAttribs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
  EGLConfig config = nullptr;
  EGLint count = 0;
  if (!eglChooseConfig(g_display, configAttribs, &config, 1, &count) || count < 1) return 2;
  const EGLint surfaceAttribs[] = {EGL_WIDTH, kW, EGL_HEIGHT, kH, EGL_NONE};
  g_surface = eglCreatePbufferSurface(g_display, config, surfaceAttribs);
  const EGLint contextAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  EGLContext context = eglCreateContext(g_display, config, EGL_NO_CONTEXT, contextAttribs);
  if (g_surface == EGL_NO_SURFACE || context == EGL_NO_CONTEXT || !eglMakeCurrent(g_display, g_surface, g_surface, context)) return 2;
  std::printf("GL: %s | %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)), reinterpret_cast<const char*>(glGetString(GL_VERSION)));
  run();
  std::printf("\n%d checks, %d failed\n", g_checks, g_failed);
  return g_failed == 0 ? 0 : 1;
}
