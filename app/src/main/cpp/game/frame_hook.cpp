// SPDX-License-Identifier: AGPL-3.0-only
#include "game/frame_hook.hpp"

#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>

#include "imgui.h"
#include "lumen/client.hpp"
#include "lumen/hook/got_hook.hpp"
#include "lumen/log.hpp"
#include "lumen/modules/fps_hud.hpp"
#include "lumen/modules/zoom.hpp"
#include "render/zoom_pass.hpp"
#include "ui/hud_view.hpp"
#include "ui/imgui_platform.hpp"

namespace lumen::game {

namespace {

using EglSwap = EGLBoolean (*)(EGLDisplay, EGLSurface);
constexpr const char* kTag = "frame";

struct State {
  hook::GotHook hook;
  FrameHookConfig config;
  EglSwap real = nullptr;
  std::unique_ptr<ui::ImGuiPlatform> imgui;
  std::unique_ptr<render::ZoomPass> zoom;
  EGLContext context = EGL_NO_CONTEXT;
  bool disabled = false;
  bool clientReady = false;
  std::chrono::steady_clock::time_point start{}, last{};
  bool haveLast = false;
  std::uint64_t tick = 0;
  std::atomic<std::uint64_t> frames{0};
  std::atomic<bool> active{false};
  std::mutex textMutex;
  std::string statusText = "not installed";
  std::string glText;
};

// Never destroyed: at process exit there is no GL context, and deleting GL objects without one
// (or, worse, in someone else's context) would hurt the game.
State& state() {
  static State* s = new State;
  return *s;
}

void setStatus(State& s, const std::string& text) {
  std::lock_guard<std::mutex> lock(s.textMutex);
  s.statusText = text;
}

// ImGui draws into whatever framebuffer is bound; the frame to present is in the default one.
struct FramebufferGuard {
  GLint previous = 0;
  FramebufferGuard() {
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
  }
  ~FramebufferGuard() { glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previous)); }
};

bool ensureClient(State& s) {
  if (s.clientReady) return true;
  if (Client::create(s.config.dataDir)) {
    Client& client = Client::instance();
    auto* fps = client.modules.emplace<FpsHudModule>();
    auto* zoom = client.modules.emplace<ZoomModule>();
    const LoadResult r = client.config.init();
    LUMEN_LOGI(kTag, "profile '%s' (status %d, applied %d, ignored %d)", client.config.activeProfile().c_str(), static_cast<int>(r.status), r.applied, r.ignored);
    if (r.status != LoadStatus::Ok) {  // first run (or an unreadable profile): useful defaults
      fps->setEnabled(true);
      zoom->setEnabled(true);
    }
  }
  s.clientReady = Client::exists();
  return s.clientReady;
}

// New GL context (first frame, or the game recreated it): everything made in the old one is gone.
bool initForContext(State& s, EGLContext context) {
  // Objects of a dead context must not be deleted in the new one: leak them on purpose.
  if (s.imgui) (void)s.imgui.release();
  if (s.zoom) (void)s.zoom.release();
  s.context = context;
  s.active = false;

  const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
  const char* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
  s.glText = std::string(renderer ? renderer : "?") + " | " + (version ? version : "?");
  if (!version || std::string(version).find("OpenGL ES 3") == std::string::npos) {
    setStatus(s, "overlay off: needs OpenGL ES 3 (" + s.glText + ")");
    return false;
  }
  if (!ensureClient(s)) {
    setStatus(s, "overlay off: client did not start");
    return false;
  }
  auto imgui = std::make_unique<ui::ImGuiPlatform>();
  if (!imgui->init()) {
    (void)imgui.release();  // half initialised in a context we do not own: leave it
    setStatus(s, "overlay off: ImGui did not start (" + s.glText + ")");
    return false;
  }
  s.imgui = std::move(imgui);
  auto zoom = std::make_unique<render::ZoomPass>();
  if (!zoom->init()) LUMEN_LOGW(kTag, "zoom pass unavailable");  // the HUD still works
  s.zoom = std::move(zoom);
  s.start = std::chrono::steady_clock::now();
  s.haveLast = false;
  s.active = true;
  setStatus(s, "overlay running (" + s.glText + ")");
  LUMEN_LOGI(kTag, "overlay ready: %s", s.glText.c_str());
  return true;
}

void drawStatusLine(State& s, int width, int height, float density) {
  const float elapsed = std::chrono::duration<float>(std::chrono::steady_clock::now() - s.start).count();
  if (!s.config.showStatus || elapsed > s.config.statusSeconds) return;
  char line[256];
  std::snprintf(line, sizeof line, "Lumen %s | hook ok | %s | %dx%d", s.config.versionText.c_str(), s.glText.c_str(), width, height);
  ImDrawList* dl = ImGui::GetBackgroundDrawList();
  ImFont* font = ImGui::GetFont();
  const float px = 12.f * density;
  const ImVec2 size = font->CalcTextSizeA(px, 1e9f, 0.f, line);
  const float pad = 5.f * density;
  const ImVec2 min(10.f * density, static_cast<float>(height) - size.y - 2.f * pad - 10.f * density);
  dl->AddRectFilled(min, ImVec2(min.x + size.x + 2.f * pad, min.y + size.y + 2.f * pad), IM_COL32(0, 0, 0, 150), 5.f * density);
  dl->AddText(font, px, ImVec2(min.x + pad, min.y + pad), IM_COL32(255, 255, 255, 235), line);
}

void overlayFrame(State& s, EGLDisplay display, EGLSurface surface) {
  const EGLContext context = eglGetCurrentContext();
  if (context == EGL_NO_CONTEXT) return;  // not a rendering thread
  if (context != s.context && !initForContext(s, context)) {
    // could not start in this context: try again only if the context changes
    return;
  }
  if (!s.active) return;

  EGLint width = 0, height = 0;
  eglQuerySurface(display, surface, EGL_WIDTH, &width);
  eglQuerySurface(display, surface, EGL_HEIGHT, &height);
  if (width <= 0 || height <= 0) return;

  const auto now = std::chrono::steady_clock::now();
  const float dt = s.haveLast ? std::chrono::duration<float>(now - s.last).count() : 1.f / 60.f;
  s.last = now;
  s.haveLast = true;

  Client& client = Client::instance();
  TickEvent tick;
  tick.dt = dt;
  tick.frame = ++s.tick;
  client.bus.dispatch(tick);  // FPS counter, zoom animation, config autosave

  const auto* zoom = dynamic_cast<const ZoomModule*>(client.modules.find("zoom"));
  if (zoom && zoom->zooming() && s.zoom && s.zoom->ready()) s.zoom->apply(width, height, zoom->sourceRect());

  const float density = std::clamp(static_cast<float>(std::min(width, height)) / 360.f, 1.f, 4.f);
  FramebufferGuard fbo;
  s.imgui->newFrame(width, height, dt);
  ui::drawHud(client.modules, width, height, density);
  drawStatusLine(s, width, height, density);
  s.imgui->render();
}

EGLBoolean hookedSwap(EGLDisplay display, EGLSurface surface) {
  State& s = state();
  if (!s.disabled) {
    try {
      overlayFrame(s, display, surface);
    } catch (const std::exception& e) {
      s.disabled = true;
      s.active = false;
      setStatus(s, std::string("overlay off after an error: ") + e.what());
      LUMEN_LOGE(kTag, "overlay switched off: %s", e.what());
    } catch (...) {
      s.disabled = true;
      s.active = false;
      setStatus(s, "overlay off after an unknown error");
    }
  }
  ++s.frames;
  return s.real ? s.real(display, surface) : EGL_FALSE;
}

}  // namespace

bool FrameHook::install(const hook::ModuleInfo& module, const FrameHookConfig& config, std::string* error) {
  State& s = state();
  auto fail = [&](const std::string& why) {
    if (error) *error = why;
    setStatus(s, "hook failed: " + why);
    LUMEN_LOGE(kTag, "hook failed: %s", why.c_str());
    return false;
  };
  if (s.hook.installed()) return fail("already installed");
  s.config = config;
  std::error_code ec;
  std::filesystem::create_directories(config.dataDir, ec);
  s.disabled = false;
  switch (s.hook.install(module, "eglSwapBuffers", reinterpret_cast<void*>(&hookedSwap))) {
    case hook::GotHook::Result::Ok: break;
    case hook::GotHook::Result::AlreadyInstalled: return fail("already installed");
    case hook::GotHook::Result::SymbolNotFound: return fail("the game does not import eglSwapBuffers");
    case hook::GotHook::Result::WriteFailed: return fail("cannot write the import table");
  }
  s.real = reinterpret_cast<EglSwap>(s.hook.original());
  setStatus(s, "hook installed, waiting for the first frame");
  LUMEN_LOGI(kTag, "eglSwapBuffers hooked (%zu slot(s))", s.hook.slotCount());
  return true;
}

void FrameHook::remove() {
  State& s = state();
  s.hook.remove();
  s.real = nullptr;
  s.active = false;
  s.imgui.reset();
  s.zoom.reset();
  s.context = EGL_NO_CONTEXT;
  s.disabled = false;
  s.haveLast = false;
  setStatus(s, "not installed");
}

bool FrameHook::installed() { return state().hook.installed(); }
std::uint64_t FrameHook::frames() { return state().frames.load(); }
bool FrameHook::overlayActive() { return state().active.load(); }
std::string FrameHook::status() {
  State& s = state();
  std::lock_guard<std::mutex> lock(s.textMutex);
  return s.statusText;
}

}  // namespace lumen::game
