// SPDX-License-Identifier: AGPL-3.0-only
// Glue for the debug-only demo activity: runs the menu on a plain GLSurfaceView so
// the UI can be tried on a phone without the game. All natives are called on the
// GL thread (the Java side uses GLSurfaceView.queueEvent for input).
#include "demo/demo_jni.hpp"

#include <GLES3/gl3.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>

#include "ai/ai_host.hpp"
#include "demo/demo_modules.hpp"
#include "lumen/client.hpp"
#include "lumen/events.hpp"
#include "lumen/log.hpp"
#include "lumen/modules/zoom.hpp"
#include "lumen/ui/menu_module.hpp"
#include "render/zoom_pass.hpp"
#include "ui/hud_view.hpp"
#include "ui/imgui_platform.hpp"
#include "ui/menu_view.hpp"

namespace lumen::demo {

namespace {

constexpr const char* kTag = "demo";

struct DemoState {
  std::unique_ptr<ui::ImGuiPlatform> platform;  // recreated with every new GL context
  std::unique_ptr<ui::MenuView> view;           // survives pause / resume
  std::unique_ptr<render::ZoomPass> zoomPass;   // recreated with every new GL context
  std::unique_ptr<AiHost> ai;                   // assistant: transport, key store, dialogs
  std::filesystem::path dataDir;
  int width = 0;
  int height = 0;
  float density = 1.f;
  std::uint64_t frame = 0;
};

DemoState g;

jboolean demoInit(JNIEnv* env, jclass, jstring dataDir) {
  if (g.dataDir.empty()) {
    if (!dataDir) return JNI_FALSE;
    const char* chars = env->GetStringUTFChars(dataDir, nullptr);
    if (!chars) return JNI_FALSE;
    g.dataDir = std::string(chars);
    env->ReleaseStringUTFChars(dataDir, chars);
  }
  if (!Client::exists()) Client::create(g.dataDir);
  Client& client = Client::instance();

  if (!g.view) {
    registerDemoModules(client.modules);
    ui::MenuModule* menu = ui::ensureMenuModule(client.modules);
    g.view = std::make_unique<ui::MenuView>(client.modules, *menu);

    ui::MenuView* view = g.view.get();
    client.config.registerSection(
        {"menu_state", [view] { return view->state().toJson(); },
         [view](const json::Value& v) { view->state().fromJson(v); }});
    view->setStateChangedCallback([&client] { client.config.markDirty(); });
    // The assistant registers its settings section, so it must exist before the profile is read.
    g.ai = std::make_unique<AiHost>(client, g.dataDir);
    g.view->setAi(g.ai->ui());
    g.view->setTextInput(&g.ai->textInput());
    const LoadResult r = client.config.init();
    LUMEN_LOGI(kTag, "profile '%s': status %d, applied %d, ignored %d", client.config.activeProfile().c_str(),
               static_cast<int>(r.status), r.applied, r.ignored);
    g.view->state().setOpen(true);  // the demo starts with the menu open
  }

  // Every new GL context needs fresh ImGui device objects.
  g.platform = std::make_unique<ui::ImGuiPlatform>();
  if (!g.platform->init()) {
    g.platform.reset();
    return JNI_FALSE;
  }
  g.zoomPass = std::make_unique<render::ZoomPass>();
  if (!g.zoomPass->init()) g.zoomPass.reset();  // no zoom, everything else still works (the reason is in the log)
  return JNI_TRUE;
}

void demoResize(JNIEnv*, jclass, jint width, jint height, jfloat density) {
  g.width = width;
  g.height = height;
  g.density = density;
}

// Stand-in for the game picture: a grid, a crosshair and a bar that sweeps across, so zooming
// and the frame rate can be seen. Drawn with scissored clears (no shaders needed).
void drawTestPattern(int width, int height, std::uint64_t frame) {
  const int cell = std::max(8, std::min(width, height) / 12);
  glEnable(GL_SCISSOR_TEST);
  for (int cy = 0; cy * cell < height; ++cy) {
    for (int cx = 0; cx * cell < width; ++cx) {
      const bool odd = ((cx + cy) & 1) != 0;
      glScissor(cx * cell, cy * cell, cell, cell);
      glClearColor(odd ? 0.36f : 0.43f, odd ? 0.52f : 0.60f, odd ? 0.75f : 0.82f, 1.f);
      glClear(GL_COLOR_BUFFER_BIT);
    }
  }
  const int line = std::max(2, cell / 8);
  glScissor(width / 2 - line / 2, 0, line, height);  // crosshair
  glClearColor(1.f, 1.f, 1.f, 1.f);
  glClear(GL_COLOR_BUFFER_BIT);
  glScissor(0, height / 2 - line / 2, width, line);
  glClear(GL_COLOR_BUFFER_BIT);
  const int sweepX = static_cast<int>((frame * 6) % static_cast<std::uint64_t>(std::max(width, 1)));
  glScissor(sweepX, 0, cell / 2, height);  // moving bar
  glClearColor(0.93f, 0.33f, 0.31f, 1.f);
  glClear(GL_COLOR_BUFFER_BIT);
  glDisable(GL_SCISSOR_TEST);
}

void demoFrame(JNIEnv*, jclass, jfloat dt) {
  glViewport(0, 0, g.width, g.height);
  glClearColor(0.43f, 0.60f, 0.82f, 1.f);
  glClear(GL_COLOR_BUFFER_BIT);
  if (!g.platform || !g.view || g.width <= 0 || g.height <= 0 || !Client::exists()) return;
  Client& client = Client::instance();

  TickEvent tick;
  tick.dt = dt;
  tick.frame = ++g.frame;
  client.bus.dispatch(tick);  // drives the config autosave, the FPS counter and the zoom animation

  drawTestPattern(g.width, g.height, g.frame);
  if (g.zoomPass) {
    if (const auto* zoom = dynamic_cast<const ZoomModule*>(client.modules.find("zoom")); zoom && zoom->zooming())
      g.zoomPass->apply(g.width, g.height, zoom->sourceRect());  // magnifies the picture; the menu and HUD stay sharp
  }

  if (g.ai) g.ai->pump();  // answers and finished dialogs arrive on this thread
  g.platform->newFrame(g.width, g.height, dt);
  ui::drawHud(client.modules, g.width, g.height, g.density);  // before the menu: the menu covers it
  ui::FrameInfo info;
  info.width = g.width;
  info.height = g.height;
  info.density = g.density;
  info.dt = dt;
  g.view->frame(info, "demo");
  g.platform->render();
}

void demoTouch(JNIEnv*, jclass, jint action, jfloat x, jfloat y) {
  if (!g.platform) return;
  TouchEvent e;
  e.pointerId = 0;
  e.x = x;
  e.y = y;
  switch (action) {
    case 0: e.action = TouchEvent::Action::Down; break;
    case 1: e.action = TouchEvent::Action::Move; break;
    case 2: e.action = TouchEvent::Action::Up; break;
    default: e.action = TouchEvent::Action::Cancel; break;
  }
  g.platform->touch(e);
}

void demoKey(JNIEnv*, jclass, jint keyCode, jboolean down) {
  if (!Client::exists()) return;
  KeyEvent e;
  e.key = keyCode;  // Android AKEYCODE values are the client's key codes
  e.down = down == JNI_TRUE;
  Client::instance().bus.dispatch(e);
}

void demoFlush(JNIEnv*, jclass) {
  if (Client::exists()) Client::instance().config.flush();
}

void demoShutdown(JNIEnv*, jclass) {
  if (Client::exists()) Client::instance().config.flush();
  g.zoomPass.reset();
  g.platform.reset();
  g.view.reset();  // before the Client: it holds subscriptions and config callbacks
  g.ai.reset();
  Client::shutdown();
}

const JNINativeMethod kMethods[] = {
    {"init", "(Ljava/lang/String;)Z", reinterpret_cast<void*>(demoInit)},
    {"resize", "(IIF)V", reinterpret_cast<void*>(demoResize)},
    {"frame", "(F)V", reinterpret_cast<void*>(demoFrame)},
    {"touch", "(IFF)V", reinterpret_cast<void*>(demoTouch)},
    {"key", "(IZ)V", reinterpret_cast<void*>(demoKey)},
    {"flush", "()V", reinterpret_cast<void*>(demoFlush)},
    {"shutdown", "()V", reinterpret_cast<void*>(demoShutdown)},
};

}  // namespace

void registerNatives(JNIEnv* env) {
  jclass cls = env->FindClass("org/lumen/client/demo/DemoBridge");
  if (!cls) {
    env->ExceptionClear();  // release builds do not contain the demo
    return;
  }
  const jint count = static_cast<jint>(sizeof(kMethods) / sizeof(kMethods[0]));
  if (env->RegisterNatives(cls, kMethods, count) != JNI_OK) {
    env->ExceptionClear();
    LUMEN_LOGE(kTag, "RegisterNatives failed for DemoBridge");
  }
  env->DeleteLocalRef(cls);
}

}  // namespace lumen::demo
