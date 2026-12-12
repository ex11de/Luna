// SPDX-License-Identifier: AGPL-3.0-only
// FPS counter, FPS HUD module and Zoom module. Called from core_tests.cpp.
#include <cmath>
#include <cstdio>
#include <limits>

#include "lumen/event_bus.hpp"
#include "lumen/events.hpp"
#include "lumen/fps_counter.hpp"
#include "lumen/input.hpp"
#include "lumen/module_manager.hpp"
#include "lumen/modules/fps_hud.hpp"
#include "lumen/modules/zoom.hpp"

using namespace lumen;

static int* g_checks = nullptr;
static int* g_failed = nullptr;

#define CHECK(cond)                                                              \
  do {                                                                           \
    ++*g_checks;                                                                 \
    if (!(cond)) {                                                               \
      ++*g_failed;                                                               \
      std::fprintf(stderr, "  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);     \
    }                                                                            \
  } while (0)

namespace {

bool near(double a, double b, double eps) { return std::fabs(a - b) <= eps; }

struct Rig {
  EventBus bus;
  ModuleManager mm{bus};
  ZoomModule* zoom = nullptr;
  FpsHudModule* fps = nullptr;
  KeyCode c = *keyFromName("c");

  Rig() {
    zoom = mm.emplace<ZoomModule>();
    fps = mm.emplace<FpsHudModule>();
  }
  void tick(float dt) {
    TickEvent e;
    e.dt = dt;
    bus.dispatch(e);
  }
  void ticks(int n, float dt) {
    for (int i = 0; i < n; ++i) tick(dt);
  }
  KeyEvent key(KeyCode k, bool down, bool repeat = false) {
    KeyEvent e;
    e.key = k;
    e.down = down;
    e.repeat = repeat;
    bus.dispatch(e);
    return e;
  }
  ScrollEvent scroll(float dy) {
    ScrollEvent e;
    e.dy = dy;
    bus.dispatch(e);
    return e;
  }
};

void testFpsCounter() {
  std::puts("modules: fps counter");
  FpsCounter c;
  CHECK(c.fps() == 0 && !c.hasValue() && c.frameMs() == 0.0);
  for (int i = 0; i < 20; ++i) c.addFrame(1.0 / 60.0);  // 0.33 s: no number yet
  CHECK(c.fps() == 0);
  for (int i = 0; i < 20; ++i) c.addFrame(1.0 / 60.0);
  CHECK(c.fps() == 60 && c.hasValue() && near(c.frameMs(), 16.667, 0.05));

  for (double rate : {30.0, 90.0, 120.0, 144.0, 240.0}) {
    FpsCounter r;
    for (int i = 0; i < static_cast<int>(rate * 2); ++i) r.addFrame(1.0 / rate);
    CHECK(r.fps() == static_cast<int>(rate));
  }
  FpsCounter slow;  // one frame per second still reports
  slow.addFrame(1.0);
  CHECK(slow.fps() == 1);

  FpsCounter mixed;  // alternating 10 ms and 30 ms frames: 2 frames per 40 ms = 50 fps
  for (int i = 0; i < 100; ++i) mixed.addFrame(i % 2 ? 0.030 : 0.010);
  CHECK(mixed.fps() == 50 && near(mixed.frameMs(), 20.0, 0.1));

  FpsCounter bad;  // junk values are ignored and change nothing
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  for (int i = 0; i < 60; ++i) bad.addFrame(1.0 / 60.0);
  const int before = bad.fps();
  for (double v : {0.0, -1.0, nan, inf, -inf}) bad.addFrame(v);
  CHECK(before == 60 && bad.fps() == 60);

  FpsCounter paused;  // a pause (app in the background) is not averaged in
  for (int i = 0; i < 31; ++i) paused.addFrame(1.0 / 60.0);  // just over 0.5 s -> 60
  CHECK(paused.fps() == 60);
  paused.addFrame(0.2);
  paused.addFrame(5.0);                                      // the pause: partial measurement dropped
  for (int i = 0; i < 29; ++i) paused.addFrame(1.0 / 144.0);  // 0.2 s so far: nothing new yet
  CHECK(paused.fps() == 60);
  for (int i = 0; i < 50; ++i) paused.addFrame(1.0 / 144.0);
  CHECK(paused.fps() == 144);

  c.reset();
  CHECK(c.fps() == 0 && !c.hasValue());
  FpsCounter weird(-3.0);  // an invalid interval falls back to the default
  for (int i = 0; i < 31; ++i) weird.addFrame(1.0 / 60.0);
  CHECK(weird.fps() == 60);
}

void testFpsHud() {
  std::puts("modules: fps hud");
  Rig r;
  CHECK(r.fps->id() == "fps" && r.fps->category() == Category::Hud && !r.fps->enabled());
  CHECK(r.fps->text() == "-- FPS");
  r.ticks(120, 1.f / 60.f);  // disabled: nothing is measured
  CHECK(r.fps->fps() == 0);

  r.fps->setEnabled(true);
  r.ticks(60, 1.f / 60.f);
  CHECK(r.fps->fps() == 60 && r.fps->text() == "60 FPS");
  r.tick(4.f);  // pause: the value stays
  CHECK(r.fps->text() == "60 FPS");
  r.fps->setEnabled(false);
  r.ticks(60, 1.f / 30.f);
  CHECK(r.fps->text() == "60 FPS");  // frozen while off
  r.fps->setEnabled(true);
  CHECK(r.fps->text() == "-- FPS");  // and never shows an old number after being switched on again
  r.ticks(60, 1.f / 30.f);
  CHECK(r.fps->text() == "30 FPS");

  // settings used by the renderer exist with the expected limits
  CHECK(r.mm.findSetting("fps.scale") && r.mm.findSetting("fps.scale")->asFloat() == 1.0f);
  CHECK(r.mm.findSetting("fps.color") && r.mm.findSetting("fps.background") && r.mm.findSetting("fps.shadow"));
  CHECK(r.mm.setPath("fps.scale", 99) && r.mm.findSetting("fps.scale")->asFloat() == 3.0f);  // clamped
}

void testZoomBasics() {
  std::puts("modules: zoom key, smoothing, rectangle");
  Rig r;
  ZoomModule& z = *r.zoom;
  CHECK(z.id() == "zoom" && !z.enabled() && z.factor() == 1.f && !z.zooming() && !z.active());
  CHECK(z.sourceRect().x == 0.f && z.sourceRect().w == 1.f && z.sourceRect().h == 1.f);
  CHECK(r.mm.findSetting("zoom.key")->asKey() == r.c && r.mm.findSetting("zoom.level")->asFloat() == 4.0f);
  CHECK(r.mm.findSetting("zoom.mode")->choiceName() == "Hold");

  KeyEvent ignored = r.key(r.c, true);  // disabled: no reaction, and the game gets the key
  CHECK(!z.active() && !ignored.cancelled);

  z.setEnabled(true);
  CHECK(!r.key(r.mm.findSetting("zoom.key")->asKey() + 1, true).cancelled);  // other keys pass through
  CHECK(!z.active());
  KeyEvent down = r.key(r.c, true);
  CHECK(z.active() && down.cancelled);
  float last = 1.f;
  bool monotonic = true, overshoot = false;
  for (int i = 0; i < 200; ++i) {
    r.tick(1.f / 60.f);
    if (z.factor() < last - 1e-6f) monotonic = false;
    if (z.factor() > 4.f + 1e-4f) overshoot = true;
    last = z.factor();
  }
  CHECK(monotonic && !overshoot && z.factor() == 4.f && z.zooming());
  const ZoomRect full = z.sourceRect();
  CHECK(near(full.x, 0.375, 1e-6) && near(full.y, 0.375, 1e-6) && near(full.w, 0.25, 1e-6) && near(full.h, 0.25, 1e-6));

  r.key(r.c, true, true);  // auto-repeat keeps it on
  CHECK(z.active());
  KeyEvent up = r.key(r.c, false);
  CHECK(!z.active() && up.cancelled);
  r.ticks(10, 1.f / 60.f);
  CHECK(z.factor() > 1.f && z.factor() < 4.f);  // on its way back, not a jump
  r.ticks(200, 1.f / 60.f);
  CHECK(z.factor() == 1.f && !z.zooming());

  // halfway: the area stays centered and keeps the screen's proportions
  r.key(r.c, true);
  r.mm.findSetting("zoom.level")->setFloat(2.f);
  r.ticks(300, 1.f / 60.f);
  const ZoomRect half = z.sourceRect();
  CHECK(z.factor() == 2.f && near(half.x, 0.25, 1e-6) && near(half.w, 0.5, 1e-6) && near(half.x + half.w / 2, 0.5, 1e-6));
  r.key(r.c, false);
  r.ticks(300, 1.f / 60.f);

  // frame rate must not change how far one second of zooming gets
  float at[3];
  int i = 0;
  for (int fps : {30, 60, 240}) {
    Rig q;
    q.zoom->setEnabled(true);
    q.key(q.c, true);
    q.ticks(fps, 1.f / static_cast<float>(fps));
    at[i++] = q.zoom->factor();
  }
  CHECK(at[0] > 3.9f && at[0] < 4.f && near(at[0], at[1], 1e-3) && near(at[1], at[2], 1e-3));

  // slider "smooth" off: no animation
  Rig n;
  n.zoom->setEnabled(true);
  n.mm.findSetting("zoom.smooth")->setBool(false);
  n.key(n.c, true);
  n.tick(1.f / 60.f);
  CHECK(n.zoom->factor() == 4.f);
  n.key(n.c, false);
  n.tick(1.f / 60.f);
  CHECK(n.zoom->factor() == 1.f);
}

void testZoomEdgeCases() {
  std::puts("modules: zoom modes, cancelled keys, wheel, bad frame times");
  {  // toggle mode
    Rig r;
    r.zoom->setEnabled(true);
    r.mm.findSetting("zoom.mode")->setChoiceByName("Toggle");
    r.key(r.c, true);
    CHECK(r.zoom->active());
    r.key(r.c, false);
    CHECK(r.zoom->active());       // release does nothing
    r.key(r.c, true, true);
    CHECK(r.zoom->active());       // auto-repeat does not toggle back
    r.key(r.c, true);
    CHECK(!r.zoom->active());
  }
  {  // a key taken by someone with a higher priority (for example "press a key to bind") is not used
    Rig r;
    r.zoom->setEnabled(true);
    auto sub = r.bus.subscribe<KeyEvent>([](KeyEvent& e) { e.cancelled = true; }, 1000);
    r.key(r.c, true);
    CHECK(!r.zoom->active());
  }
  {  // unbound: kNoKey must never match
    Rig r;
    r.zoom->setEnabled(true);
    r.mm.findSetting("zoom.key")->setKey(kNoKey);
    CHECK(!r.key(kNoKey, true).cancelled && !r.zoom->active());
  }
  {  // a wheel notch has no release: always a toggle, even in Hold mode
    Rig r;
    r.zoom->setEnabled(true);
    r.mm.findSetting("zoom.key")->setKey(kWheelUp);
    r.key(kWheelUp, true);
    CHECK(r.zoom->active());
    r.key(kWheelUp, true);
    CHECK(!r.zoom->active());
  }
  {  // a mouse button or an on-screen button works like a key
    Rig r;
    r.zoom->setEnabled(true);
    r.mm.findSetting("zoom.key")->setKey(virtualButton(2));
    r.key(virtualButton(2), true);
    CHECK(r.zoom->active());
    r.key(virtualButton(2), false);
    CHECK(!r.zoom->active());
  }
  {  // wheel changes the level only while zooming
    Rig r;
    r.zoom->setEnabled(true);
    Setting* level = r.mm.findSetting("zoom.level");
    ScrollEvent idle = r.scroll(1.f);
    CHECK(!idle.cancelled && level->asFloat() == 4.0f);  // not zooming: the hotbar still scrolls
    r.key(r.c, true);
    ScrollEvent up = r.scroll(1.f);
    CHECK(up.cancelled && near(level->asFloat(), 4.48, 0.01));
    r.scroll(-1.f);
    CHECK(near(level->asFloat(), 4.0, 0.01));
    r.scroll(-100.f);
    CHECK(level->asFloat() == 1.5f);                     // clamped by the setting
    r.scroll(100.f);
    CHECK(level->asFloat() == 10.0f);
    ScrollEvent nan = r.scroll(std::numeric_limits<float>::quiet_NaN());
    CHECK(!nan.cancelled && level->asFloat() == 10.0f);
    ScrollEvent zero = r.scroll(0.f);
    CHECK(!zero.cancelled);
    r.mm.findSetting("zoom.wheel")->setBool(false);
    ScrollEvent off = r.scroll(1.f);
    CHECK(!off.cancelled && level->asFloat() == 10.0f);
    r.mm.findSetting("zoom.wheel")->setBool(true);
    level->setFloat(3.f);
    r.ticks(300, 1.f / 60.f);
    CHECK(r.zoom->factor() == 3.f);                      // the animation follows the new level
  }
  {  // bad and huge frame times
    Rig r;
    r.zoom->setEnabled(true);
    r.key(r.c, true);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    for (float dt : {0.f, -1.f, nan, std::numeric_limits<float>::infinity()}) r.tick(dt);
    CHECK(r.zoom->factor() == 1.f);
    r.tick(100.f);  // a pause: treated as 0.25 s, not as "arrive at once"
    CHECK(r.zoom->factor() > 2.f && r.zoom->factor() < 4.f);
  }
  {  // switching off while zoomed shows the normal picture immediately and forgets the held key
    Rig r;
    r.zoom->setEnabled(true);
    r.key(r.c, true);
    r.ticks(200, 1.f / 60.f);
    CHECK(r.zoom->factor() == 4.f);
    r.zoom->setEnabled(false);
    CHECK(r.zoom->factor() == 1.f && !r.zoom->active() && !r.zoom->zooming());
    r.key(r.c, true);
    r.tick(1.f / 60.f);
    CHECK(r.zoom->factor() == 1.f);
    r.zoom->setEnabled(true);
    r.ticks(10, 1.f / 60.f);
    CHECK(r.zoom->factor() == 1.f);  // not zooming until the key is pressed again
  }
  {  // settings survive a save and load
    Rig a;
    a.zoom->setEnabled(true);
    a.mm.findSetting("zoom.level")->setFloat(6.5f);
    a.mm.findSetting("zoom.mode")->setChoiceByName("Toggle");
    a.mm.findSetting("zoom.key")->setKey(virtualButton(1));
    Rig b;
    b.mm.fromJson(a.mm.toJson());
    CHECK(b.zoom->enabled() && near(b.mm.findSetting("zoom.level")->asFloat(), 6.5, 1e-6));
    CHECK(b.mm.findSetting("zoom.mode")->choiceName() == "Toggle" && b.mm.findSetting("zoom.key")->asKey() == virtualButton(1));
  }
}

}  // namespace

void runModuleTests(int& checks, int& failed) {
  g_checks = &checks;
  g_failed = &failed;
  testFpsCounter();
  testFpsHud();
  testZoomBasics();
  testZoomEdgeCases();
}
