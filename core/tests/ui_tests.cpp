// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the menu logic (no rendering). Called from core_tests.cpp.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "demo/demo_modules.hpp"
#include "lumen/log.hpp"
#include "lumen/module.hpp"
#include "lumen/module_manager.hpp"
#include "lumen/ui/anim.hpp"
#include "lumen/ui/color_math.hpp"
#include "lumen/ui/layout.hpp"
#include "lumen/ui/measure.hpp"
#include "lumen/ui/menu_module.hpp"
#include "lumen/ui/menu_state.hpp"
#include "lumen/ui/scroll.hpp"
#include "lumen/ui/theme.hpp"

using namespace lumen;
using namespace lumen::ui;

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

static bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

// ------------------------------------------------------------------ anim ----

static void testAnim() {
  std::puts("ui: anim");
  CHECK(easeOutCubic(0.f) == 0.f && easeOutCubic(1.f) == 1.f && easeOutCubic(-3.f) == 0.f && easeOutCubic(9.f) == 1.f);
  CHECK(near(easeInOutCubic(0.5f), 0.5f) && easeInOutCubic(0.f) == 0.f && easeInOutCubic(1.f) == 1.f);
  float prev = 0.f;
  for (int i = 1; i <= 100; ++i) {
    const float v = easeOutCubic(static_cast<float>(i) / 100.f);
    CHECK(v >= prev);
    prev = v;
  }
  CHECK(clamp01(-1.f) == 0.f && clamp01(2.f) == 1.f && lerp(2.f, 4.f, 0.5f) == 3.f);

  // frame-rate independence: one second of smoothing gives the same result at any fps
  auto run = [](float dt) {
    float v = 0.f;
    for (float t = 0.f; t < 1.f - 1e-4f; t += dt) v = approach(v, 1.f, 8.f, dt);
    return v;
  };
  CHECK(near(run(1.f / 30.f), run(1.f / 60.f), 0.01f) && near(run(1.f / 144.f), run(1.f / 60.f), 0.01f));
  float v = 0.f;
  for (int i = 0; i < 600; ++i) v = approach(v, 1.f, 8.f, 1.f / 60.f);
  CHECK(v == 1.f);                                  // settles exactly
  CHECK(approach(0.3f, 1.f, 8.f, 0.f) == 0.3f);     // dt = 0: no change

  CHECK(hashId("") == 2166136261u && hashId("a") == 0xE40C292Cu && hashId("abc") != hashId("abd"));

  Animator a;
  const auto id = hashId("knob");
  CHECK(a.animate(id, 1.f, 10.f, 0.016f) == 1.f);   // new channel starts at its target
  CHECK(a.animateFrom(hashId("slide"), 0.f, 1.f, 10.f, 0.016f) < 0.5f);
  const float stepped = a.animate(id, 0.f, 10.f, 0.016f);
  CHECK(stepped < 1.f && stepped > 0.5f);
  a.setSpeed(2.f);
  CHECK(a.animate(id, 0.f, 10.f, 0.016f) < stepped - 0.05f);  // faster
  a.setEnabled(false);
  CHECK(a.animate(id, 1.f, 10.f, 0.016f) == 1.f && a.animateFrom(hashId("new"), 0.f, 1.f, 1.f, 0.f) == 1.f);
  a.setEnabled(true);

  a.beginFrame();
  a.animate(id, 1.f, 10.f, 0.016f);
  a.endFrame();                                      // only `knob` was touched
  CHECK(a.size() == 1 && a.has(id) && !a.has(hashId("slide")));
}

// ----------------------------------------------------------- colors/theme ----

static void testColorsAndTheme() {
  std::puts("ui: color math / theme");
  float r, g, b;
  hsvToRgb(Hsv{0.f, 1.f, 1.f}, r, g, b);
  CHECK(near(r, 1.f) && near(g, 0.f) && near(b, 0.f));
  hsvToRgb(Hsv{1.f / 3.f, 1.f, 1.f}, r, g, b);
  CHECK(near(r, 0.f) && near(g, 1.f) && near(b, 0.f));
  hsvToRgb(Hsv{1.f, 1.f, 1.f}, r, g, b);  // hue 1.0 wraps to red
  CHECK(near(r, 1.f) && near(g, 0.f));
  hsvToRgb(Hsv{-0.25f, 1.f, 1.f}, r, g, b);  // negative hue wraps too
  CHECK(near(r, 0.5f) && near(g, 0.f) && near(b, 1.f));  // -0.25 wraps to 0.75 (violet)
  Hsv blue = rgbToHsv(0.f, 0.f, 1.f);
  CHECK(near(blue.h, 2.f / 3.f) && near(blue.s, 1.f) && near(blue.v, 1.f));
  Hsv gray = rgbToHsv(0.5f, 0.5f, 0.5f);
  CHECK(gray.s == 0.f && gray.h == 0.f && near(gray.v, 0.5f));
  CHECK(rgbToHsv(0.f, 0.f, 0.f).s == 0.f);

  int mismatches = 0;
  for (int ri = 0; ri < 256; ri += 17)
    for (int gi = 0; gi < 256; gi += 17)
      for (int bi = 0; bi < 256; bi += 17) {
        const Color c = Color::rgba(static_cast<std::uint8_t>(ri), static_cast<std::uint8_t>(gi),
                                    static_cast<std::uint8_t>(bi), 200);
        const Color back = colorFromHsv(hsvFromColor(c), 200);
        if (!(back == c)) ++mismatches;
      }
  CHECK(mismatches == 0);  // 8-bit colors survive the HSV round trip exactly

  const Color black = Color::rgba(0, 0, 0), white = Color::rgba(255, 255, 255);
  CHECK(mix(black, white, 0.f) == black && mix(black, white, 1.f) == white);
  CHECK(mix(black, white, 0.5f) == Color::rgba(128, 128, 128) && mix(black, white, 7.f) == white);
  CHECK(withAlpha(white, 0.5f).a == 128 && withAlpha(white, 0.f).a == 0 && withAlpha(white, 3.f).a == 255);
  CHECK(near(contrastRatio(black, white), 21.f, 0.05f) && near(contrastRatio(white, white), 1.f));

  const Color accent = Color::rgba(79, 107, 237);
  Theme t = lightTheme(accent, 0.8f);
  CHECK(t.background.a == 204 && t.surface.a == 255 && t.accent == accent);
  CHECK(contrastRatio(t.text, Color::rgba(255, 255, 255)) >= 7.f);      // body text
  CHECK(contrastRatio(t.textDim, Color::rgba(255, 255, 255)) >= 4.5f);  // secondary text
  CHECK(contrastRatio(t.textOnAccent, t.accent) >= 3.f);                // text on accent
  Theme pale = lightTheme(Color::rgba(255, 224, 102, 40));              // yellow, translucent input
  CHECK(pale.accent.a == 255 && contrastRatio(pale.textOnAccent, pale.accent) >= 3.f);
  CHECK(pale.textOnAccent == pale.text);                                // switched to dark text
  CHECK(lightTheme(accent, 0.1f).background.a == 128 && lightTheme(accent, 5.f).background.a == 255);
}

// ---------------------------------------------------------------- layout ----

static void testLayout() {
  std::puts("ui: layout");
  struct Case { float w, h, density; float il, it, ir, ib; };
  const Case cases[] = {
      {1080, 2400, 2.75f, 0, 0, 0, 0},     {2400, 1080, 2.75f, 0, 0, 0, 0},
      {720, 1280, 2.0f, 0, 0, 0, 0},       {1280, 720, 2.0f, 0, 0, 0, 0},
      {480, 800, 1.5f, 0, 0, 0, 0},        {800, 480, 1.5f, 0, 0, 0, 0},
      {1440, 3120, 3.5f, 0, 0, 0, 0},      {3120, 1440, 3.5f, 0, 0, 0, 0},
      {2560, 1600, 2.0f, 0, 0, 0, 0},      {1600, 2560, 2.0f, 0, 0, 0, 0},
      {2400, 1080, 2.75f, 120, 0, 0, 0},   {1080, 2400, 2.75f, 0, 110, 0, 60},
      {2400, 1080, 4.0f, 0, 0, 0, 0},      {1920, 1080, 2.625f, 90, 0, 90, 0},
  };
  for (const Case& c : cases) {
    LayoutInput in;
    in.displayW = c.w; in.displayH = c.h; in.density = c.density;
    in.insetLeft = c.il; in.insetTop = c.it; in.insetRight = c.ir; in.insetBottom = c.ib;
    const Layout l = computeLayout(in);
    const Rect usable{c.il, c.it, c.w - c.il - c.ir, c.h - c.it - c.ib};
    CHECK(l.valid && l.landscape == (usable.w > usable.h) && l.tabsVertical == l.landscape);
    CHECK(l.panel.inside(usable));
    CHECK(l.header.inside(l.panel) && l.tabs.inside(l.panel) && l.content.inside(l.panel));
    CHECK(l.header.bottom() <= l.tabs.y + 0.01f);
    if (l.tabsVertical) CHECK(l.tabs.right() <= l.content.x + 0.01f);
    else CHECK(l.tabs.bottom() <= l.content.y + 0.01f);
    CHECK(l.content.h >= l.dp(120.f) && l.content.w >= l.dp(180.f));
    CHECK(l.panel.w <= l.dp(l.landscape ? 760.f : 480.f) + 0.5f);  // tablets do not stretch the panel
    CHECK(near(l.panel.x - usable.x, usable.right() - l.panel.right(), 0.5f));  // centered horizontally
  }

  LayoutInput in;
  in.displayW = 1080; in.displayH = 2400; in.density = 2.75f; in.userScale = 10.f;
  CHECK(near(computeLayout(in).scale, 5.5f));  // userScale clamped to 2x
  in.userScale = 0.f;
  CHECK(near(computeLayout(in).scale, 2.75f * 0.5f));
  in.density = 0.f;
  CHECK(!computeLayout(in).valid);
  CHECK(!computeLayout(LayoutInput{}).valid);
  LayoutInput tiny;
  tiny.displayW = 8; tiny.displayH = 8; tiny.density = 1.f;
  CHECK(!computeLayout(tiny).valid);

  const Rect r{10, 20, 30, 40};
  CHECK(r.contains(10, 20) && r.contains(39.9f, 59.9f) && !r.contains(40, 20) && !r.contains(9.9f, 30));
  CHECK(r.inset(5).w == 20 && r.inset(5).x == 15 && r.inside(Rect{0, 0, 100, 100}) && !r.inside(Rect{0, 0, 20, 20}));
}

// ---------------------------------------------------------------- scroll ----

static void testScroll() {
  std::puts("ui: kinetic scroll");
  KineticScroll s;
  s.setBounds(1000.f, 400.f);
  CHECK(s.maxOffset() == 600.f && s.offset() == 0.f && !s.moving());

  s.beginDrag();
  s.drag(-100.f, 0.016f);  // finger moves up => content scrolls down
  CHECK(s.offset() == 100.f && s.dragging());
  s.drag(30.f, 0.016f);
  CHECK(s.offset() == 70.f);
  s.scrollTo(2000.f);
  CHECK(s.offset() == 600.f);  // clamped
  s.scrollTo(-5.f);
  CHECK(s.offset() == 0.f);

  // rubber band: pulling past the top gets harder the further you go
  KineticScroll rb;
  rb.setBounds(1000.f, 400.f);
  rb.beginDrag();
  rb.drag(100.f, 0.016f);
  const float first = rb.offset();
  rb.drag(100.f, 0.016f);
  const float second = rb.offset() - first;
  CHECK(first < 0.f && first > -100.f);                // resisted
  CHECK(-second < -first && second < 0.f);             // and increasingly so
  rb.endDrag();
  for (int i = 0; i < 120; ++i) rb.update(1.f / 60.f);
  CHECK(rb.offset() == 0.f && !rb.moving());           // springs back

  // fling: keeps moving after release, slows down, stays inside bounds, then stops
  KineticScroll f;
  f.setBounds(5000.f, 400.f);
  f.beginDrag();
  for (int i = 0; i < 10; ++i) f.drag(-20.f, 1.f / 60.f);
  const float atRelease = f.offset();
  f.endDrag();
  CHECK(f.velocity() > 500.f);
  float previous = atRelease;
  bool monotonic = true;
  for (int i = 0; i < 600; ++i) {
    f.update(1.f / 60.f);
    if (f.offset() < previous - 1e-3f) monotonic = false;
    previous = f.offset();
  }
  CHECK(monotonic && f.offset() > atRelease + 200.f && f.velocity() == 0.f && !f.moving());
  CHECK(f.offset() >= 0.f && f.offset() <= f.maxOffset());

  // a slow release does not fling; a finger held still does not fling either
  KineticScroll slow;
  slow.setBounds(5000.f, 400.f);
  slow.beginDrag();
  slow.drag(-1.f, 1.f / 60.f);
  slow.endDrag();
  CHECK(slow.velocity() == 0.f);
  KineticScroll held;
  held.setBounds(5000.f, 400.f);
  held.beginDrag();
  for (int i = 0; i < 5; ++i) held.drag(-30.f, 1.f / 60.f);
  for (int i = 0; i < 20; ++i) held.drag(0.f, 1.f / 60.f);
  held.endDrag();
  CHECK(held.velocity() == 0.f);

  // flinging into the end stops at the end, never beyond
  KineticScroll edge;
  edge.setBounds(600.f, 400.f);  // max 200
  edge.beginDrag();
  for (int i = 0; i < 8; ++i) edge.drag(-40.f, 1.f / 60.f);
  edge.endDrag();
  float worst = 0.f;
  for (int i = 0; i < 300; ++i) {
    edge.update(1.f / 60.f);
    worst = std::fmax(worst, edge.offset() - edge.maxOffset());
  }
  CHECK(edge.offset() == 200.f && worst < 60.f);

  // touching the screen stops a running fling
  KineticScroll stop;
  stop.setBounds(5000.f, 400.f);
  stop.beginDrag();
  for (int i = 0; i < 10; ++i) stop.drag(-30.f, 1.f / 60.f);
  stop.endDrag();
  stop.update(1.f / 60.f);
  stop.beginDrag();
  CHECK(stop.velocity() == 0.f);

  // content shorter than the view: nothing to scroll
  KineticScroll none;
  none.setBounds(100.f, 400.f);
  none.beginDrag();
  none.drag(-50.f, 0.016f);
  none.endDrag();
  for (int i = 0; i < 120; ++i) none.update(1.f / 60.f);
  CHECK(none.maxOffset() == 0.f && none.offset() == 0.f);
}

// --------------------------------------------------------------- measure ----

static void testMeasure() {
  std::puts("ui: measure");
  EventBus bus;
  ModuleManager mm(bus);
  Module* m = mm.emplace<Module>("demo", "Demo", Category::Hud);
  CHECK(settingsBlockHeightDp(*m, "") == 0.f);  // no settings: no block
  m->addBool("flag", "Flag", false);
  m->addInt("amount", "Amount", 5, 0, 10);
  Setting& scale = m->addFloat("scale", "Scale", 1.f, 0.f, 2.f);
  m->addChoice("mode", "Mode", {"a", "b", "c"});
  m->addColor("color", "Color", Color::rgba(1, 2, 3));
  m->addKey("key", "Key");
  m->addFloat("hidden", "Hidden", 0.f, 0.f, 1.f).hidden();
  bool show = false;
  m->addBool("conditional", "Conditional", false).showIf([&] { return show; });

  CHECK(visibleSettings(*m).size() == 6);
  // 44 + 60 + 60 + 44 + 44 + 44 = 296, five gaps of 6 = 30, padding 2 * 8 = 16
  CHECK(settingsBlockHeightDp(*m, "") == 342.f);
  CHECK(settingsBlockHeightDp(*m, "demo.mode") == 342.f + 3 * kOptionDp);
  CHECK(settingsBlockHeightDp(*m, "demo.color") == 342.f + kColorPopupDp);
  CHECK(settingsBlockHeightDp(*m, "demo.flag") == 342.f);  // popups only matter for choice / color
  CHECK(settingsBlockHeightDp(*m, "other.mode") == 342.f);
  show = true;
  CHECK(visibleSettings(*m).size() == 7 && settingsBlockHeightDp(*m, "") == 342.f + kRowGapDp + kRowBoolDp);
  CHECK(settingPath(*m, scale) == "demo.scale");

  CHECK(valueDecimals(1) == 0 && valueDecimals(5) == 0 && valueDecimals(0.5) == 1 && valueDecimals(0.1) == 1);
  CHECK(valueDecimals(0.05) == 2 && valueDecimals(0.01) == 2 && valueDecimals(0.001) == 3);
  Setting a = Setting::makeInt("a", "A", 250, 0, 500);
  Setting f1 = Setting::makeFloat("f", "F", 6.f, 0.f, 10.f, 0.1f);
  Setting f2 = Setting::makeFloat("g", "G", 1.234f, 0.f, 10.f, 0.01f);
  CHECK(formatValue(a) == "250" && formatValue(f1) == "6.0" && formatValue(f2) == "1.23");
  CHECK(formatValue(Setting::makeBool("b", "B", true)) == "true");
  CHECK(formatValue(Setting::makeKey("k", "K", 35)) == "G");
}

// ------------------------------------------------------------ menu state ----

static void testMenuState() {
  std::puts("ui: menu state");
  CHECK(tabCategory(0) == Category::Hud && tabCategory(5) == Category::Menu);
  CHECK(tabCategory(-4) == Category::Hud && tabCategory(99) == Category::Menu);

  MenuState st;
  st.popupPath = "x.y";
  st.listeningPath = "x.k";
  st.setOpen(true);
  CHECK(st.open && st.popupPath == "x.y");  // opening keeps nothing special...
  st.setOpen(false);
  CHECK(!st.open && st.popupPath.empty() && st.listeningPath.empty());  // ...closing resets editors
  st.aiOpen = true;
  st.setOpen(false);
  CHECK(!st.aiOpen);  // the assistant window closes with the menu
  st.aiOpen = true;
  st.selectTab(2);
  CHECK(!st.aiOpen && st.tab == 2);  // picking a tab leaves the assistant

  st.setOpen(true);
  for (int i = 0; i < 60; ++i) st.update(1.f / 60.f);
  CHECK(st.openAnim >= 0.99f);
  st.setOpen(false);
  for (int i = 0; i < 90; ++i) st.update(1.f / 60.f);
  CHECK(st.openAnim == 0.f);
  const float before = st.openAnim;
  st.setOpen(true);
  st.update(1.f / 60.f, 2.f);
  const float fast = st.openAnim;
  st.openAnim = before;
  st.update(1.f / 60.f, 1.f);
  CHECK(fast > st.openAnim);  // speed multiplier

  st.togglePopup("a.b");
  CHECK(st.popupOpen("a.b") && !st.popupOpen("a.c") && !st.popupOpen(""));
  st.togglePopup("a.b");
  CHECK(!st.popupOpen("a.b"));
  st.togglePopup("a.b");
  st.togglePopup("a.c");
  CHECK(st.popupOpen("a.c") && !st.popupOpen("a.b"));  // one editor at a time
  st.beginListening("a.k");
  st.selectTab(4);
  CHECK(st.tab == 4 && st.popupPath.empty() && st.listeningPath.empty());
  st.selectTab(77);
  CHECK(st.tab == 5);
  st.selectTab(-1);
  CHECK(st.tab == 0);

  st.setExpanded("fps", true);
  st.setExpanded("zoom", true);
  st.setExpanded("fps", false);
  CHECK(!st.isExpanded("fps") && st.isExpanded("zoom"));

  // key capture
  EventBus bus;
  ModuleManager mm(bus);
  Module* m = mm.emplace<Module>("zoom", "Zoom", Category::Utility);
  Setting& key = m->addKey("key", "Key", 35);
  m->addBool("flag", "Flag", false);

  KeyEvent idle{.key = 40, .down = true};
  CHECK(!st.handleKey(idle, mm) && !idle.cancelled);  // not listening: untouched

  CHECK(st.beginListening("zoom.key") && st.listening());
  KeyEvent up{.key = 40, .down = false};
  CHECK(!st.handleKey(up, mm) && st.listening());      // key-up is ignored
  KeyEvent rep{.key = 40, .down = true, .repeat = true};
  CHECK(!st.handleKey(rep, mm) && st.listening() && key.asKey() == 35);  // auto-repeat is ignored
  KeyEvent press{.key = 41, .down = true};
  CHECK(st.handleKey(press, mm) && press.cancelled && key.asKey() == 41 && !st.listening());
  KeyEvent after{.key = 42, .down = true};
  CHECK(!st.handleKey(after, mm) && key.asKey() == 41);  // capture ended

  st.beginListening("zoom.key");
  KeyEvent esc{.key = 111, .down = true};
  CHECK(st.handleKey(esc, mm) && esc.cancelled && key.asKey() == 41 && !st.listening());  // Esc keeps the binding
  st.beginListening("zoom.key");
  KeyEvent back{.key = 4, .down = true};
  CHECK(st.handleKey(back, mm) && key.asKey() == 41);                                     // Android Back too
  st.beginListening("zoom.key");
  KeyEvent del{.key = 67, .down = true};
  CHECK(st.handleKey(del, mm) && key.asKey() == kNoKey);                                  // Backspace unbinds
  st.beginListening("zoom.key");
  KeyEvent wheel{.key = kWheelUp, .down = true};
  CHECK(st.handleKey(wheel, mm) && key.asKey() == kWheelUp);                              // wheel can be bound
  st.beginListening("zoom.key");
  CHECK(!st.beginListening("zoom.key") && !st.listening());                               // tapping again cancels
  st.beginListening("zoom.missing");
  KeyEvent ghost{.key = 50, .down = true};
  CHECK(!st.handleKey(ghost, mm) && !st.listening() && !ghost.cancelled);                 // stale path is dropped
  st.beginListening("zoom.flag");
  CHECK(!st.handleKey(ghost, mm) && !st.listening());                                     // not a key setting
  CHECK(!st.beginListening(""));

  // persistence
  MenuState a;
  a.tab = 3;
  a.expanded = {"fps", "zoom"};
  a.launcherX = 0.9f;
  a.launcherY = 0.25f;
  MenuState b;
  b.fromJson(*json::Value::parse(a.toJson().dump(2)));
  CHECK(b.tab == 3 && b.expanded == a.expanded && near(b.launcherX, 0.9f) && near(b.launcherY, 0.25f));
  MenuState hostile;
  hostile.fromJson(*json::Value::parse(
      R"({"tab":99,"expanded":[1,null,"ok",{"a":1},""],"launcher":{"x":5,"y":-1}})"));
  CHECK(hostile.tab == 5 && hostile.expanded == std::set<std::string>{"ok"});
  CHECK(hostile.launcherX == 1.f && hostile.launcherY == 0.f);
  hostile.fromJson(*json::Value::parse(R"({"tab":-3})"));
  CHECK(hostile.tab == 0 && hostile.expanded.empty() && near(hostile.launcherX, 0.04f));
  hostile.fromJson(json::Value());  // missing section: defaults
  CHECK(hostile.tab == 0 && near(hostile.launcherY, 0.35f));
  json::Value many = json::Value::object();
  json::Value list = json::Value::array();
  for (int i = 0; i < 500; ++i) list.push("m" + std::to_string(i));
  many["expanded"] = list;
  hostile.fromJson(many);
  CHECK(hostile.expanded.size() == 128);
  json::Value longId = json::Value::object();
  json::Value one = json::Value::array();
  one.push(std::string(65, 'x'));
  longId["expanded"] = one;
  hostile.fromJson(longId);
  CHECK(hostile.expanded.empty());
}

static void testMenuModule() {
  std::puts("ui: menu module");
  EventBus bus;
  ModuleManager mm(bus);
  MenuModule* menu = ensureMenuModule(mm);
  CHECK(menu && ensureMenuModule(mm) == menu && mm.all().size() == 1);
  CHECK(menu->category() == Category::Menu && menu->id() == "menu");
  CHECK(menu->accent->asColor() == Color::rgba(79, 107, 237) && menu->animations->asBool());
  CHECK(menu->scale->asFloat() == 1.0f && menu->userScale() == 1.0f);
  CHECK(menu->speed->isVisible());
  menu->animations->setBool(false);
  CHECK(!menu->speed->isVisible());  // showIf hides the speed slider
  menu->accent->setColor(Color::rgba(255, 0, 0));
  CHECK(menu->theme().accent == Color::rgba(255, 0, 0));
  menu->opacity->setFloat(0.6f);
  CHECK(menu->theme().background.a == 153);
  CHECK(menu->scale->setFloat(9.f) && menu->scale->asFloat() == 1.6f);  // clamped
  menu->fromJson(json::Value());
  CHECK(menu->enabled());  // enabled by default
  CHECK(std::string(categoryShortName(Category::Animations)) == "Anim");
  CHECK(std::string(categoryName(Category::Menu)) == "Menu");
  CHECK(std::string(categoryShortName(Category::Cosmetics)) == "Skins");
}

static int g_loggedErrors = 0;
static void countingSink(LogLevel level, const char*, const char*) {
  if (level == LogLevel::Error) ++g_loggedErrors;
}

static void testDemoModules() {
  std::puts("ui: demo module schema");
  g_loggedErrors = 0;
  setLogSink(countingSink);
  EventBus bus;
  ModuleManager mm(bus);
  demo::registerDemoModules(mm);
  ensureMenuModule(mm);
  setLogSink(nullptr);
  CHECK(g_loggedErrors == 0);  // no invalid or duplicate ids were silently repaired
  CHECK(mm.all().size() == 14);  // 13 demo modules + the menu itself

  for (int tab = 0; tab < kTabCount; ++tab) CHECK(!mm.byCategory(tabCategory(tab)).empty());  // no empty tab

  for (Module* m : mm.all()) {
    CHECK(isValidId(m->id()) && !m->name().empty());
    for (const auto& st : m->settings()) {
      CHECK(isValidId(st->id()) && !st->label().empty() && st->isDefault());
      if (st->type() == SettingType::Int) CHECK(st->asInt() >= st->minimum() && st->asInt() <= st->maximum());
      if (st->type() == SettingType::Float) CHECK(st->asFloat() >= st->minimum() && st->asFloat() <= st->maximum());
    }
    if (m->id() != "menu") CHECK(settingsBlockHeightDp(*m, "") > 0.f);
    EventBus bus2;
    ModuleManager mm2(bus2);
    Module* copy = mm2.emplace<Module>(m->id(), m->name(), m->category());
    (void)copy;  // structure only; the JSON round trip below uses the real instance
    const json::Value saved = m->toJson();
    Module::LoadStats stats = m->fromJson(*json::Value::parse(saved.dump()));
    CHECK(stats.ignored == 0 && m->toJson() == saved);
  }

  // requirements from the feature list
  Setting* radius = mm.findSetting("block_overlay.radius");
  CHECK(radius && radius->minimum() == 1 && radius->maximum() == 6);   // 1..6 blocks
  Setting* sky = mm.findSetting("custom_sky.preset");
  CHECK(sky && sky->options().size() >= 5 + 1 && sky->options().size() <= 7 + 1);  // 5-7 presets + custom PNG
  CHECK(sky && sky->options().back() == "Custom PNG");
  CHECK(mm.findSetting("zoom.key") && mm.findSetting("zoom.key")->asKey() == *keyFromName("c"));
  CHECK(mm.find("fps") && mm.find("cps") && mm.find("ping") && mm.find("armor_hud"));
  CHECK(mm.find("fast_inventory") && mm.find("target_esp") && mm.find("china_hat"));
  CHECK(mm.find("world_particles") && mm.find("waifu_model") && mm.find("cosmetics"));

  // conditional rows
  Setting* smooth = mm.findSetting("zoom.smooth");
  Setting* smoothness = mm.findSetting("zoom.smoothness");
  CHECK(smooth && smoothness && smoothness->isVisible());
  smooth->setBool(false);
  CHECK(!smoothness->isVisible());
  Setting* png = mm.findSetting("custom_sky.png");
  CHECK(png && !png->isVisible());
  sky->setChoiceByName("Custom PNG");
  CHECK(png->isVisible());

  // what the AI assistant would do: clamp, enable, report errors
  radius->setInt(3);
  PlanResult plan = mm.plan({{"block_overlay.radius", 99}, {"zoom.level", 6.5}, {"fps.enabled", true},
                             {"china_hat.nope", 1}});
  CHECK(plan.changeSet.changes.size() == 3 && plan.errors.size() == 1);
  CHECK(plan.changeSet.changes[0].before.asInt() == 3 && plan.changeSet.changes[0].after.asInt() == 6);  // clamped
  CHECK(mm.apply(plan.changeSet) && mm.find("fps")->enabled() && radius->asInt() == 6);
  mm.revert(plan.changeSet);
  CHECK(!mm.find("fps")->enabled() && radius->asInt() == 3 && mm.findSetting("zoom.level")->asFloat() == 4.0f);
  // a value that is already in place is reported as unchanged, not as a change
  PlanResult same = mm.plan({{"block_overlay.radius", 3}});
  CHECK(same.changeSet.empty() && same.unchanged == 1 && same.errors.empty());
}

void runUiTests(int& checks, int& failed) {
  g_checks = &checks;
  g_failed = &failed;
  testAnim();
  testColorsAndTheme();
  testLayout();
  testScroll();
  testMeasure();
  testMenuState();
  testMenuModule();
  testDemoModules();
}
