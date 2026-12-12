// SPDX-License-Identifier: AGPL-3.0-only
#include "ui/menu_view.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
#include <vector>

#include "imgui.h"
#include "lumen/ai/provider.hpp"
#include "lumen/ui/anim.hpp"
#include "lumen/ui/color_math.hpp"
#include "lumen/ui/layout.hpp"
#include "lumen/ui/measure.hpp"
#include "lumen/ui/theme.hpp"

namespace lumen::ui {

namespace {

constexpr float kTapSlopDp = 8.f;  // finger travel that turns a tap into a scroll

inline ImVec2 V(float x, float y) { return ImVec2(x, y); }

// Thin wrapper over ImDrawList: dp units, global fade, our Color type.
struct Painter {
  ImDrawList* dl = nullptr;
  ImFont* font = nullptr;
  float s = 1.f;      // pixels per dp
  float alpha = 1.f;  // global fade, multiplied into every color

  ImU32 col(Color c, float mul = 1.f) const {
    const float a = std::clamp(static_cast<float>(c.a) / 255.f * alpha * mul, 0.f, 1.f);
    return IM_COL32(c.r, c.g, c.b, static_cast<int>(a * 255.f + 0.5f));
  }
  void fill(const Rect& r, Color c, float radiusDp = 0.f) const {
    dl->AddRectFilled(V(r.x, r.y), V(r.right(), r.bottom()), col(c), radiusDp * s);
  }
  void stroke(const Rect& r, Color c, float radiusDp, float widthDp = 1.f) const {
    dl->AddRect(V(r.x, r.y), V(r.right(), r.bottom()), col(c), radiusDp * s, 0, widthDp * s);
  }
  void disc(float cx, float cy, float radiusPx, Color c, float mul = 1.f) const {
    dl->AddCircleFilled(V(cx, cy), radiusPx, col(c, mul), 28);
  }
  void ring(float cx, float cy, float radiusPx, Color c, float widthPx) const {
    dl->AddCircle(V(cx, cy), radiusPx, col(c), 28, widthPx);
  }
  void line(float x1, float y1, float x2, float y2, Color c, float widthPx) const {
    dl->AddLine(V(x1, y1), V(x2, y2), col(c), widthPx);
  }
  float textWidth(float sizeDp, const std::string& t) const {
    return font->CalcTextSizeA(sizeDp * s, FLT_MAX, 0.f, t.c_str()).x;
  }
  void text(float x, float y, float sizeDp, Color c, const std::string& t) const {
    dl->AddText(font, sizeDp * s, V(x, y), col(c), t.c_str());
  }
  void textLeft(const Rect& r, float padPx, float sizeDp, Color c, const std::string& t) const {
    text(r.x + padPx, r.y + (r.h - sizeDp * s) * 0.5f, sizeDp, c, t);
  }
  void textRight(const Rect& r, float padPx, float sizeDp, Color c, const std::string& t) const {
    text(r.right() - padPx - textWidth(sizeDp, t), r.y + (r.h - sizeDp * s) * 0.5f, sizeDp, c, t);
  }
  void textCenter(const Rect& r, float sizeDp, Color c, const std::string& t) const {
    text(r.x + (r.w - textWidth(sizeDp, t)) * 0.5f, r.y + (r.h - sizeDp * s) * 0.5f, sizeDp, c, t);
  }
};

// Shortens `text` with "..." (cutting on UTF-8 boundaries) until it fits `maxPx`.
std::string fitText(const Painter& p, const std::string& text, float sizeDp, float maxPx) {
  if (maxPx <= 0.f) return std::string();
  if (p.textWidth(sizeDp, text) <= maxPx) return text;
  std::string t = text;
  while (!t.empty()) {
    std::size_t i = t.size() - 1;
    while (i > 0 && (static_cast<unsigned char>(t[i]) & 0xC0) == 0x80) --i;
    t.erase(i);
    const std::string candidate = t + "...";
    if (p.textWidth(sizeDp, candidate) <= maxPx) return candidate;
  }
  return "...";
}

Color white() { return Color::rgba(255, 255, 255); }

}  // namespace

struct MenuView::Impl {
  Impl(ModuleManager& m, MenuModule& c) : modules(m), cfg(c) {
    // Key capture runs before everything else so a bind press never reaches the game.
    keySub = modules.bus().subscribe<KeyEvent>([this](KeyEvent& e) { state.handleKey(e, modules); }, 1000);
  }

  ModuleManager& modules;
  MenuModule& cfg;
  MenuState state;
  Animator anim;
  EventBus::Subscription keySub;
  std::function<void()> onChanged;

  // per frame
  Painter p;
  Theme th;
  Layout lay;
  ImGuiIO* io = nullptr;
  float dt = 0.016f, time = 0.f, s = 1.f;
  bool interactive = false;  // false while the panel fades out
  bool wantsTouch = false;

  // gesture arbitration: scroll vs. widget drags
  std::vector<Rect> zones, nextZones;  // regions (previous / current frame) where a drag belongs to a widget
  bool pressInContent = false, captured = false, scrolling = false, scrolledGesture = false;
  float pressY = 0.f;
  bool launcherMoved = false;
  float launcherTravel = 0.f;
  bool scrimPress = false;  // the current press began outside the panel
  float contentHeight = 0.f;

  // assistant window
  AiUi ai;
  TextInputProvider* input = nullptr;
  std::shared_ptr<bool> alive = std::make_shared<bool>(true);  // lets late dialog results notice the view is gone
  KineticScroll aiScroll;
  bool aiSettingsOpen = false;
  std::size_t aiLastLines = 0;
  bool aiLastBusy = false, aiLastPending = false;
  float aiContentHeight = 0.f;
  std::string toast;
  float toastLeft = 0.f;

  ~Impl() { *alive = false; }

  float dp(float v) const { return v * s; }
  void toastMsg(std::string message) {
    toast = std::move(message);
    toastLeft = 3.f;
  }
  void changed() {
    if (onChanged) onChanged();
  }

  bool tap(const char* id, const Rect& r, bool* held = nullptr) {
    ImGui::SetCursorScreenPos(V(r.x, r.y));
    const bool pressed = ImGui::InvisibleButton(id, V(std::max(r.w, 1.f), std::max(r.h, 1.f)));
    if (held) *held = ImGui::IsItemActive() && !scrolling;
    return pressed && interactive && !scrolledGesture;
  }
  // A region the finger can drag inside (slider, picker). Returns true while it is held.
  bool dragArea(const char* id, const Rect& r) {
    ImGui::SetCursorScreenPos(V(r.x, r.y));
    ImGui::InvisibleButton(id, V(std::max(r.w, 1.f), std::max(r.h, 1.f)));
    nextZones.push_back(r);
    return ImGui::IsItemActive() && interactive;
  }

  void frame(const FrameInfo& fi, const char* status);
  void drawLauncher(const FrameInfo& fi);
  void drawPanel(const char* status);
  void drawHeader(const Layout& L, const char* status);
  void drawTabs(const Layout& L);
  void drawContent(const Layout& L);
  void handleGesture(const Rect& content, KineticScroll& scroll);
  void drawScrollbar(const Rect& content, const KineticScroll& scroll);
  float drawCard(Module& m, const Rect& clip, float y, bool settingsOnly);
  void drawCardHeader(Module& m, const Rect& r, bool hasSettings, float expandT);
  void drawSetting(Setting& st, const Rect& row, const std::string& path);
  void drawBool(Setting& st, const Rect& row, const std::string& path);
  void drawSlider(Setting& st, const Rect& row, const std::string& path);
  void drawChoice(Setting& st, const Rect& row, const std::string& path);
  void drawColor(Setting& st, const Rect& row, const std::string& path);
  void drawColorPopup(Setting& st, const Rect& area);
  void drawKey(Setting& st, const Rect& row, const std::string& path);
  void drawText(Setting& st, const Rect& row, const std::string& path);
  void askText(TextRequest request, std::function<void(const std::string&)> onText);
  bool textButton(const char* id, const Rect& r, const std::string& label, Color color, bool filled);
  void drawAi(const Layout& L);
  void drawAiMessages(const Rect& list);
  void drawAiBar(const Rect& bar);
  void drawAiSettings(const Rect& C);
  void drawToast(const Rect& C);
  void drawSwitch(const Rect& r, float t);
  void drawChevron(float cx, float cy, float t, Color c);
};

// ------------------------------------------------------------- frame flow ----

void MenuView::Impl::frame(const FrameInfo& fi, const char* status) {
  dt = fi.dt > 0.f ? std::min(fi.dt, 0.1f) : 0.016f;
  time += dt;
  io = &ImGui::GetIO();
  th = cfg.theme();

  const bool animOn = cfg.animations->asBool();
  anim.setEnabled(animOn);
  anim.setSpeed(cfg.speed->asFloat());
  anim.beginFrame();
  state.update(dt, animOn ? cfg.speed->asFloat() : 50.f);

  LayoutInput in;
  in.displayW = static_cast<float>(fi.width);
  in.displayH = static_cast<float>(fi.height);
  in.density = fi.density;
  in.userScale = cfg.userScale();
  lay = computeLayout(in);
  s = lay.valid ? lay.scale : std::max(fi.density, 0.5f);
  interactive = state.open;
  wantsTouch = false;
  toastLeft = std::max(0.f, toastLeft - dt);

  ImGui::SetNextWindowPos(V(0.f, 0.f));
  ImGui::SetNextWindowSize(V(static_cast<float>(fi.width), static_cast<float>(fi.height)));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, V(0.f, 0.f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav |
                                 ImGuiWindowFlags_NoScrollWithMouse;
  if (ImGui::Begin("##lumen_menu", nullptr, flags)) {
    p.dl = ImGui::GetWindowDrawList();
    p.font = ImGui::GetFont();
    p.s = s;
    if (!state.open && state.openAnim < 0.02f) drawLauncher(fi);
    if (state.openAnim > 0.002f && lay.valid) drawPanel(status);
  }
  ImGui::End();
  ImGui::PopStyleVar(2);
  anim.endFrame();
}

void MenuView::Impl::drawLauncher(const FrameInfo& fi) {
  const float size = dp(52.f);
  const float w = static_cast<float>(fi.width), h = static_cast<float>(fi.height);
  const float cx = std::clamp(state.launcherX * w, size * 0.5f, w - size * 0.5f);
  const float cy = std::clamp(state.launcherY * h, size * 0.5f, h - size * 0.5f);

  ImGui::SetCursorScreenPos(V(cx - size * 0.5f, cy - size * 0.5f));
  const bool pressed = ImGui::InvisibleButton("##launcher", V(size, size));
  const bool active = ImGui::IsItemActive();
  if (ImGui::IsItemActivated()) {
    launcherMoved = false;
    launcherTravel = 0.f;
  }
  if (active) {
    wantsTouch = true;
    launcherTravel += std::fabs(io->MouseDelta.x) + std::fabs(io->MouseDelta.y);
    if (launcherTravel > dp(kTapSlopDp)) launcherMoved = true;
    if (launcherMoved) {  // drag the button anywhere on screen
      state.launcherX = clamp01(io->MousePos.x / w);
      state.launcherY = clamp01(io->MousePos.y / h);
    }
  }
  if (ImGui::IsItemDeactivated() && launcherMoved) changed();
  if (pressed && !launcherMoved) state.setOpen(true);

  p.alpha = 1.f - state.openAnim;
  const float r = size * 0.5f * (active ? 0.94f : 1.f);
  for (int i = 3; i >= 1; --i) p.disc(cx, cy + dp(2.f), r + dp(static_cast<float>(i) * 2.f), th.shadow, 0.06f);
  p.disc(cx, cy, r, white());
  p.ring(cx, cy, r, th.border, dp(1.f));
  const float cell = dp(8.f), gap = dp(4.f);  // 2x2 grid icon
  for (int ix = 0; ix < 2; ++ix)
    for (int iy = 0; iy < 2; ++iy) {
      const float x = cx - cell - gap * 0.5f + static_cast<float>(ix) * (cell + gap);
      const float y = cy - cell - gap * 0.5f + static_cast<float>(iy) * (cell + gap);
      p.fill(Rect{x, y, cell, cell}, th.accent, 2.5f);
    }
}

void MenuView::Impl::drawPanel(const char* status) {
  const float e = easeOutCubic(state.openAnim);
  p.alpha = e;
  Layout L = lay;
  const float slide = (1.f - e) * dp(16.f);
  L.panel.y += slide;
  L.header.y += slide;
  L.tabs.y += slide;
  L.content.y += slide;

  // Dim layer. A tap that starts AND ends outside the panel closes it. This is deliberately NOT done
  // with full-screen InvisibleButtons: ImGui gives the hover to the first item submitted under the
  // finger, so a scrim submitted before the panel's widgets swallowed every tap (the menu closed no
  // matter where it was touched, and no tab or switch ever received a press).
  p.fill(Rect{0.f, 0.f, io->DisplaySize.x, io->DisplaySize.y}, withAlpha(th.scrim, 0.30f));
  if (interactive) {
    if (ImGui::IsMouseClicked(0)) scrimPress = !L.panel.contains(io->MousePos.x, io->MousePos.y);
    if (ImGui::IsMouseReleased(0)) {
      if (scrimPress && !L.panel.contains(io->MousePos.x, io->MousePos.y)) state.setOpen(false);
      scrimPress = false;
    }
  } else {
    scrimPress = false;
  }
  wantsTouch = true;

  for (int i = 4; i >= 1; --i) {  // soft shadow
    const float g = static_cast<float>(i) * 3.f;
    p.fill(Rect{L.panel.x - dp(g), L.panel.y - dp(g) + dp(4.f), L.panel.w + dp(2.f * g), L.panel.h + dp(2.f * g)},
           withAlpha(th.shadow, 0.035f), th.radius + g);
  }
  p.fill(L.panel, th.background, th.radius);
  p.stroke(L.panel, th.border, th.radius);

  drawHeader(L, status);
  drawTabs(L);
  drawContent(L);
}

void MenuView::Impl::drawHeader(const Layout& L, const char* status) {
  const Rect& H = L.header;
  const float padX = dp(th.padding);
  constexpr float kTitle = 19.f;
  p.textLeft(H, padX, kTitle, th.text, "lumen");

  const std::string st = status ? status : "";
  if (!st.empty()) {
    const float x = H.x + padX + p.textWidth(kTitle, "lumen") + dp(12.f);
    const Rect pill{x, H.y + (H.h - dp(24.f)) * 0.5f, dp(32.f) + p.textWidth(12.f, st), dp(24.f)};
    p.fill(pill, th.surface, 12.f);
    p.stroke(pill, th.border, 12.f);
    p.disc(pill.x + dp(16.f), pill.y + pill.h * 0.5f, dp(3.f), th.success);
    p.text(pill.x + dp(25.f), pill.y + (pill.h - dp(12.f)) * 0.5f, 12.f, th.textDim, st);
  }

  const Rect close{H.right() - dp(48.f), H.y + (H.h - dp(36.f)) * 0.5f, dp(36.f), dp(36.f)};
  bool held = false;
  ImGui::PushID("close");
  if (tap("##x", close, &held)) state.setOpen(false);
  ImGui::PopID();
  if (held) p.fill(close, th.surfaceHover, 18.f);
  const float cx = close.x + close.w * 0.5f, cy = close.y + close.h * 0.5f, d = dp(5.f);
  p.line(cx - d, cy - d, cx + d, cy + d, th.textDim, dp(2.f));
  p.line(cx - d, cy + d, cx + d, cy - d, th.textDim, dp(2.f));

  if (ai.session) {
    const Rect aiBtn{close.x - dp(52.f), H.y + (H.h - dp(30.f)) * 0.5f, dp(44.f), dp(30.f)};
    ImGui::PushID("ai");
    bool aiHeld = false;
    if (tap("##aibtn", aiBtn, &aiHeld)) {
      state.aiOpen = !state.aiOpen;
      aiSettingsOpen = false;
    }
    ImGui::PopID();
    p.fill(aiBtn, state.aiOpen ? th.accent : (aiHeld ? th.surfaceHover : th.surface), 15.f);
    p.textCenter(aiBtn, 12.5f, state.aiOpen ? th.textOnAccent : th.text, "AI");
  }

  p.line(H.x, H.bottom(), H.right(), H.bottom(), th.border, 1.f);
}

void MenuView::Impl::drawTabs(const Layout& L) {
  const Rect& T = L.tabs;
  if (!L.tabsVertical) {
    const float tw = T.w / static_cast<float>(kTabCount);
    for (int i = 0; i < kTabCount; ++i) {
      const Rect r{T.x + static_cast<float>(i) * tw, T.y, tw, T.h};
      ImGui::PushID(i);
      if (tap("##tab", r) && (state.tab != i || state.aiOpen)) {
        state.selectTab(i);
        changed();
      }
      ImGui::PopID();
      const float sel = anim.animate(hashId("tabsel" + std::to_string(i)), state.tab == i ? 1.f : 0.f, 16.f, dt);
      const std::string label = categoryShortName(tabCategory(i));
      p.textCenter(r, 13.f, mix(th.textDim, th.text, sel), fitText(p, label, 13.f, tw - dp(4.f)));
    }
    const float targetX = T.x + (static_cast<float>(state.tab) + 0.5f) * tw;
    const float ix = anim.animate(hashId("tabind"), targetX, 18.f, dt);
    p.fill(Rect{ix - tw * 0.3f, T.bottom() - dp(3.f), tw * 0.6f, dp(3.f)}, th.accent, 1.5f);
    p.line(T.x, T.bottom(), T.right(), T.bottom(), th.border, 1.f);
  } else {
    const float padT = dp(8.f);
    const float rowH = std::min(dp(44.f), (T.h - 2.f * padT) / static_cast<float>(kTabCount));
    const float pillY = anim.animate(hashId("tabpill"), T.y + padT + static_cast<float>(state.tab) * rowH, 18.f, dt);
    p.fill(Rect{T.x + dp(8.f), pillY, T.w - dp(16.f), rowH - dp(4.f)}, th.accentSoft, 10.f);
    for (int i = 0; i < kTabCount; ++i) {
      const Rect r{T.x + dp(8.f), T.y + padT + static_cast<float>(i) * rowH, T.w - dp(16.f), rowH - dp(4.f)};
      ImGui::PushID(i);
      if (tap("##tab", r) && (state.tab != i || state.aiOpen)) {
        state.selectTab(i);
        changed();
      }
      ImGui::PopID();
      const float sel = anim.animate(hashId("tabsel" + std::to_string(i)), state.tab == i ? 1.f : 0.f, 16.f, dt);
      const std::string label = categoryName(tabCategory(i));
      p.textLeft(r, dp(14.f), 14.f, mix(th.textDim, th.text, sel), fitText(p, label, 14.f, r.w - dp(20.f)));
    }
    p.line(T.right(), T.y, T.right(), T.bottom(), th.border, 1.f);
  }
}

// ----------------------------------------------------------------- content ----

void MenuView::Impl::handleGesture(const Rect& C, KineticScroll& sc) {
  const ImVec2 mp = io->MousePos;
  if (interactive && ImGui::IsMouseClicked(0) && C.contains(mp.x, mp.y)) {
    pressInContent = true;
    scrolling = false;
    scrolledGesture = false;
    captured = false;
    for (const Rect& z : zones)
      if (z.contains(mp.x, mp.y)) captured = true;  // the press landed on a slider / picker
    pressY = mp.y;
    sc.beginDrag();  // also stops a running fling
  }
  if (pressInContent && io->MouseDown[0] && !captured) {
    if (!scrolling && std::fabs(mp.y - pressY) > dp(kTapSlopDp)) {
      scrolling = true;
      scrolledGesture = true;  // taps of this gesture are cancelled
    }
    if (scrolling) sc.drag(io->MouseDelta.y, dt);
  }
  if (pressInContent && !io->MouseDown[0]) {
    sc.endDrag();
    pressInContent = false;
    scrolling = false;
  }
  if (!sc.dragging()) sc.update(dt);
}

void MenuView::Impl::drawScrollbar(const Rect& C, const KineticScroll& sc) {
  const float a = anim.animate(hashId("scrollbar"), sc.moving() ? 0.7f : 0.f, 8.f, dt);
  if (a < 0.01f || contentHeight <= C.h + 1.f || sc.maxOffset() <= 0.f) return;
  const float margin = dp(4.f);
  const float thumbH = std::max(dp(24.f), C.h * C.h / contentHeight);
  const float frac = clamp01(sc.offset() / sc.maxOffset());
  const float y = C.y + margin + frac * (C.h - 2.f * margin - thumbH);
  p.fill(Rect{C.right() - dp(6.f), y, dp(3.f), thumbH}, withAlpha(th.textDim, a), 1.5f);
}

void MenuView::Impl::drawContent(const Layout& L) {
  if (state.aiOpen && ai.session) {
    drawAi(L);
    drawToast(L.content);
    return;
  }
  const Rect& C = L.content;
  KineticScroll& sc = state.scroll[state.tab];
  handleGesture(C, sc);

  ImGui::PushClipRect(V(C.x, C.y), V(C.right(), C.bottom()), true);
  nextZones.clear();
  const float top = C.y + dp(10.f) - sc.offset();
  float y = top;
  const Category cat = tabCategory(state.tab);
  const std::vector<Module*> mods = modules.byCategory(cat);
  for (Module* m : mods) y += drawCard(*m, C, y, cat == Category::Menu) + dp(kCardGapDp);
  if (mods.empty()) p.textCenter(C, 14.f, th.textDim, "Nothing here yet");
  contentHeight = (y - top) + dp(10.f) + dp(24.f);
  sc.setBounds(contentHeight, C.h);
  drawScrollbar(C, sc);
  ImGui::PopClipRect();
  zones = nextZones;
  drawToast(C);
}

float MenuView::Impl::drawCard(Module& m, const Rect& C, float y, bool settingsOnly) {
  const float padX = dp(th.padding);
  const float cardX = C.x + padX, cardW = C.w - 2.f * padX;
  const bool hasSettings = !visibleSettings(m).empty();
  const bool expanded = settingsOnly || (hasSettings && state.isExpanded(m.id()));
  const float t = settingsOnly ? 1.f : anim.animate(hashId("exp:" + m.id()), expanded ? 1.f : 0.f, 14.f, dt);
  const float headerH = settingsOnly ? 0.f : dp(kCardHeaderDp);
  const float shownH = hasSettings ? dp(settingsBlockHeightDp(m, state.popupPath)) * t : 0.f;
  const Rect card{cardX, y, cardW, headerH + shownH};
  if (card.bottom() < C.y || card.y > C.bottom()) return card.h;  // fully off-screen

  p.fill(card, th.surface, th.cardRadius);
  ImGui::PushID(m.id().c_str());
  if (!settingsOnly) drawCardHeader(m, Rect{card.x, card.y, card.w, headerH}, hasSettings, t);
  if (shownH > 1.f) {
    ImGui::PushClipRect(V(card.x, card.y + headerH), V(card.right(), card.bottom()), true);
    float ry = card.y + headerH + dp(kCardPadDp);
    for (Setting* st : visibleSettings(m)) {
      const std::string path = settingPath(m, *st);
      const float rh = dp(settingHeightDp(*st, state.popupOpen(path)));
      drawSetting(*st, Rect{card.x + dp(12.f), ry, card.w - dp(24.f), rh}, path);
      ry += rh + dp(kRowGapDp);
    }
    ImGui::PopClipRect();
  }
  ImGui::PopID();
  return card.h;
}

void MenuView::Impl::drawCardHeader(Module& m, const Rect& r, bool hasSettings, float expandT) {
  const Rect tapArea{r.x, r.y, r.w - dp(72.f), r.h};
  bool held = false;
  if (tap("##header", tapArea, &held) && hasSettings) {
    state.setExpanded(m.id(), !state.isExpanded(m.id()));
    changed();
  }
  if (held) p.fill(tapArea, th.surfaceHover, th.cardRadius);

  const float textX = r.x + dp(14.f);
  const float maxText = tapArea.w - dp(14.f) - dp(34.f);
  p.text(textX, r.y + dp(10.f), 15.f, th.text, fitText(p, m.name(), 15.f, maxText));
  if (!m.description().empty())
    p.text(textX, r.y + dp(31.f), 11.5f, th.textDim, fitText(p, m.description(), 11.5f, maxText));
  if (hasSettings) drawChevron(tapArea.right() - dp(20.f), r.y + r.h * 0.5f, expandT, th.textDim);

  const Rect sw{r.right() - dp(14.f) - dp(46.f), r.y + (r.h - dp(26.f)) * 0.5f, dp(46.f), dp(26.f)};
  if (tap("##enabled", Rect{sw.x - dp(8.f), r.y, sw.w + dp(16.f), r.h})) m.setEnabled(!m.enabled());
  drawSwitch(sw, anim.animate(hashId("en:" + m.id()), m.enabled() ? 1.f : 0.f, 18.f, dt));
}

void MenuView::Impl::drawSwitch(const Rect& r, float t) {
  p.fill(r, mix(th.track, th.accent, t), r.h * 0.5f / s);
  const float knob = r.h * 0.5f - dp(3.f);
  const float kx = lerp(r.x + r.h * 0.5f, r.right() - r.h * 0.5f, t);
  const float ky = r.y + r.h * 0.5f;
  p.disc(kx, ky + dp(1.f), knob + dp(1.f), th.shadow, 0.18f);
  p.disc(kx, ky, knob, white());
}

void MenuView::Impl::drawChevron(float cx, float cy, float t, Color c) {
  const float dy = lerp(1.f, -1.f, t) * dp(2.5f);  // pointing down when closed, up when open
  const ImVec2 pts[3] = {V(cx - dp(5.f), cy - dy), V(cx, cy + dy), V(cx + dp(5.f), cy - dy)};
  p.dl->AddPolyline(pts, 3, p.col(c), 0, dp(2.f));
}

// ---------------------------------------------------------------- settings ----

void MenuView::Impl::drawSetting(Setting& st, const Rect& row, const std::string& path) {
  ImGui::PushID(st.id().c_str());
  switch (st.type()) {
    case SettingType::Bool: drawBool(st, row, path); break;
    case SettingType::Int:
    case SettingType::Float: drawSlider(st, row, path); break;
    case SettingType::Choice: drawChoice(st, row, path); break;
    case SettingType::Color: drawColor(st, row, path); break;
    case SettingType::Key: drawKey(st, row, path); break;
    case SettingType::Text: drawText(st, row, path); break;
  }
  ImGui::PopID();
}

void MenuView::Impl::drawBool(Setting& st, const Rect& row, const std::string& path) {
  bool held = false;
  if (tap("##bool", row, &held)) st.setBool(!st.asBool());
  if (held) p.fill(row, th.surfaceHover, 8.f);
  p.textLeft(row, dp(4.f), 14.f, th.text, fitText(p, st.label(), 14.f, row.w - dp(70.f)));
  const Rect sw{row.right() - dp(44.f), row.y + (row.h - dp(24.f)) * 0.5f, dp(40.f), dp(24.f)};
  drawSwitch(sw, anim.animate(hashId("sw:" + path), st.asBool() ? 1.f : 0.f, 18.f, dt));
}

void MenuView::Impl::drawSlider(Setting& st, const Rect& row, const std::string& path) {
  const bool isInt = st.type() == SettingType::Int;
  const double mn = st.minimum(), mx = st.maximum();
  const float cy = row.y + dp(40.f);
  const Rect track{row.x + dp(10.f), cy - dp(3.f), row.w - dp(20.f), dp(6.f)};
  const Rect hit{row.x, row.y + dp(18.f), row.w, dp(42.f)};

  const bool active = dragArea("##slider", hit);
  if (active) {
    const float nt = clamp01((io->MousePos.x - track.x) / std::max(track.w, 1.f));
    double raw = mn + static_cast<double>(nt) * (mx - mn);
    if (st.step() > 0.0) raw = mn + std::round((raw - mn) / st.step()) * st.step();
    if (isInt) st.setInt(static_cast<int>(std::lround(raw)));
    else st.setFloat(static_cast<float>(raw));
  }

  const double cur = isInt ? static_cast<double>(st.asInt()) : static_cast<double>(st.asFloat());
  const float frac = mx > mn ? clamp01(static_cast<float>((cur - mn) / (mx - mn))) : 0.f;
  const Rect top{row.x, row.y, row.w, dp(20.f)};
  p.textLeft(top, dp(4.f), 13.f, th.text, fitText(p, st.label(), 13.f, row.w * 0.6f));
  p.textRight(top, dp(4.f), 13.f, th.textDim, formatValue(st));

  p.fill(track, th.track, 3.f);
  p.fill(Rect{track.x, track.y, std::max(track.w * frac, 0.f), track.h}, th.accent, 3.f);
  const float grow = anim.animate(hashId("thumb:" + path), active ? 1.f : 0.f, 20.f, dt);
  const float tx = track.x + track.w * frac;
  const float r = dp(9.f + 2.f * grow);
  p.disc(tx, cy + dp(1.f), r + dp(1.f), th.shadow, 0.2f);
  p.disc(tx, cy, r, white());
  p.ring(tx, cy, r, th.accent, dp(2.f));
}

void MenuView::Impl::drawChoice(Setting& st, const Rect& row, const std::string& path) {
  const bool open = state.popupOpen(path);
  const Rect head{row.x, row.y, row.w, dp(kRowChoiceDp)};
  bool held = false;
  if (tap("##choice", head, &held)) state.togglePopup(path);
  if (held) p.fill(head, th.surfaceHover, 8.f);

  p.textLeft(head, dp(4.f), 14.f, th.text, fitText(p, st.label(), 14.f, head.w * 0.5f));
  const float t = anim.animate(hashId("chev:" + path), open ? 1.f : 0.f, 16.f, dt);
  drawChevron(head.right() - dp(18.f), head.y + head.h * 0.5f, t, th.textDim);
  p.textRight(head, dp(34.f), 13.f, th.textDim, fitText(p, st.choiceName(), 13.f, head.w * 0.4f));

  if (!open) return;
  for (std::size_t i = 0; i < st.options().size(); ++i) {
    const Rect o{row.x, head.bottom() + static_cast<float>(i) * dp(kOptionDp), row.w, dp(kOptionDp)};
    const bool selected = static_cast<int>(i) == st.choiceIndex();
    ImGui::PushID(static_cast<int>(i));
    bool oheld = false;
    if (tap("##option", o, &oheld)) {
      st.setChoice(static_cast<int>(i));
      state.popupPath.clear();
    }
    ImGui::PopID();
    if (selected) p.fill(o.inset(dp(2.f)), th.accentSoft, 8.f);
    else if (oheld) p.fill(o.inset(dp(2.f)), th.surfaceHover, 8.f);
    p.textLeft(o, dp(14.f), 13.5f, selected ? th.accent : th.text, fitText(p, st.options()[i], 13.5f, o.w - dp(52.f)));
    if (selected) {
      const float cx = o.right() - dp(22.f), cy = o.y + o.h * 0.5f;
      const ImVec2 tick[3] = {V(cx - dp(5.f), cy), V(cx - dp(1.5f), cy + dp(3.5f)), V(cx + dp(5.f), cy - dp(3.5f))};
      p.dl->AddPolyline(tick, 3, p.col(th.accent), 0, dp(2.f));
    }
  }
}

void MenuView::Impl::drawColor(Setting& st, const Rect& row, const std::string& path) {
  const bool open = state.popupOpen(path);
  const Rect head{row.x, row.y, row.w, dp(kRowColorDp)};
  bool held = false;
  if (tap("##color", head, &held)) {
    state.togglePopup(path);
    if (state.popupOpen(path)) {
      const Hsv hsv = hsvFromColor(st.asColor());
      if (hsv.s > 0.01f && hsv.v > 0.01f) state.pickerHue = hsv.h;  // keep the old hue for grays
    }
  }
  if (held) p.fill(head, th.surfaceHover, 8.f);
  p.textLeft(head, dp(4.f), 14.f, th.text, fitText(p, st.label(), 14.f, head.w - dp(70.f)));
  const Rect sw{head.right() - dp(46.f), head.y + dp(8.f), dp(38.f), head.h - dp(16.f)};
  p.fill(sw, white(), 7.f);
  p.fill(sw, st.asColor(), 7.f);
  p.stroke(sw, th.border, 7.f);
  if (open) drawColorPopup(st, Rect{row.x, head.bottom(), row.w, dp(kColorPopupDp)});
}

void MenuView::Impl::drawColorPopup(Setting& st, const Rect& area) {
  const Rect sv{area.x + dp(2.f), area.y + dp(2.f), area.w - dp(4.f), dp(96.f)};
  const Rect hue{sv.x, sv.bottom() + dp(8.f), sv.w, dp(16.f)};
  const Rect alpha{sv.x, hue.bottom() + dp(8.f), sv.w, dp(16.f)};
  const Rect hex{sv.x, alpha.bottom() + dp(8.f), sv.w, dp(20.f)};

  Color c = st.asColor();
  Hsv cur = hsvFromColor(c);
  cur.h = state.pickerHue;

  if (dragArea("##sv", sv)) {
    const float sat = clamp01((io->MousePos.x - sv.x) / sv.w);
    const float val = 1.f - clamp01((io->MousePos.y - sv.y) / sv.h);
    st.setColor(colorFromHsv(Hsv{state.pickerHue, sat, val}, c.a));
  }
  if (dragArea("##hue", hue)) {
    state.pickerHue = std::min(clamp01((io->MousePos.x - hue.x) / hue.w), 0.999f);
    st.setColor(colorFromHsv(Hsv{state.pickerHue, cur.s, cur.v}, c.a));
  }
  if (dragArea("##alpha", alpha)) {
    Color n = c;
    n.a = static_cast<std::uint8_t>(clamp01((io->MousePos.x - alpha.x) / alpha.w) * 255.f + 0.5f);
    st.setColor(n);
  }

  c = st.asColor();
  cur = hsvFromColor(c);
  cur.h = state.pickerHue;

  // saturation / value square
  Color pure = colorFromHsv(Hsv{state.pickerHue, 1.f, 1.f});
  const ImU32 cw = p.col(white()), cb = p.col(Color::rgba(0, 0, 0)), cp = p.col(pure), cn = p.col(Color::rgba(0, 0, 0, 0));
  p.dl->AddRectFilledMultiColor(V(sv.x, sv.y), V(sv.right(), sv.bottom()), cw, cp, cp, cw);
  p.dl->AddRectFilledMultiColor(V(sv.x, sv.y), V(sv.right(), sv.bottom()), cn, cn, cb, cb);
  p.stroke(sv, th.border, 0.f);
  const float mx = sv.x + cur.s * sv.w, my = sv.y + (1.f - cur.v) * sv.h;
  p.ring(mx, my, dp(6.f), Color::rgba(0, 0, 0), dp(3.f));
  p.ring(mx, my, dp(6.f), white(), dp(1.8f));

  // hue strip
  const float segW = hue.w / 6.f;
  for (int i = 0; i < 6; ++i) {
    const ImU32 a = p.col(colorFromHsv(Hsv{static_cast<float>(i) / 6.f, 1.f, 1.f}));
    const ImU32 b = p.col(colorFromHsv(Hsv{static_cast<float>(i + 1) / 6.f, 1.f, 1.f}));
    p.dl->AddRectFilledMultiColor(V(hue.x + segW * static_cast<float>(i), hue.y),
                                  V(hue.x + segW * static_cast<float>(i + 1), hue.bottom()), a, b, b, a);
  }
  p.stroke(hue, th.border, 0.f);
  const float hx = hue.x + state.pickerHue * hue.w;
  p.fill(Rect{hx - dp(2.f), hue.y - dp(2.f), dp(4.f), hue.h + dp(4.f)}, white(), 2.f);
  p.stroke(Rect{hx - dp(2.f), hue.y - dp(2.f), dp(4.f), hue.h + dp(4.f)}, th.textDim, 2.f);

  // alpha strip
  Color opaque = c;
  opaque.a = 255;
  Color clear = c;
  clear.a = 0;
  p.fill(alpha, Color::rgba(236, 237, 240));
  p.dl->AddRectFilledMultiColor(V(alpha.x, alpha.y), V(alpha.right(), alpha.bottom()), p.col(clear), p.col(opaque),
                                p.col(opaque), p.col(clear));
  p.stroke(alpha, th.border, 0.f);
  const float ax = alpha.x + c.af() * alpha.w;
  p.fill(Rect{ax - dp(2.f), alpha.y - dp(2.f), dp(4.f), alpha.h + dp(4.f)}, white(), 2.f);
  p.stroke(Rect{ax - dp(2.f), alpha.y - dp(2.f), dp(4.f), alpha.h + dp(4.f)}, th.textDim, 2.f);

  p.textCenter(hex, 12.f, th.textDim, c.hex());
}

void MenuView::Impl::drawKey(Setting& st, const Rect& row, const std::string& path) {
  const bool listening = state.listeningPath == path;
  const std::string label = listening ? std::string("Press a key...") : keyName(st.asKey());
  const float bw = std::max(dp(76.f), p.textWidth(13.f, label) + dp(26.f));
  const Rect btn{row.right() - bw - dp(4.f), row.y + dp(7.f), bw, row.h - dp(14.f)};
  p.textLeft(row, dp(4.f), 14.f, th.text, fitText(p, st.label(), 14.f, row.w - bw - dp(60.f)));

  bool held = false;
  if (tap("##bind", btn, &held)) state.beginListening(path);
  if (listening) {
    const float pulse = 0.65f + 0.35f * std::sin(time * 6.f);
    p.fill(btn, th.accentSoft, 8.f);
    p.stroke(btn, withAlpha(th.accent, pulse), 8.f, 1.5f);
    p.textCenter(btn, 13.f, th.accent, label);
  } else {
    p.fill(btn, held ? th.surfaceHover : white(), 8.f);
    p.stroke(btn, th.border, 8.f);
    p.textCenter(btn, 13.f, st.asKey() == kNoKey ? th.textDim : th.text, label);
  }

  if (st.asKey() != kNoKey && !listening) {  // touch screens have no Backspace: offer a clear button
    const Rect clr{btn.x - dp(30.f), row.y + (row.h - dp(26.f)) * 0.5f, dp(26.f), dp(26.f)};
    bool cheld = false;
    if (tap("##clear", clr, &cheld)) st.setKey(kNoKey);
    if (cheld) p.fill(clr, th.surfaceHover, 13.f);
    const float cx = clr.x + clr.w * 0.5f, cy = clr.y + clr.h * 0.5f, d = dp(4.f);
    p.line(cx - d, cy - d, cx + d, cy + d, th.textDim, dp(1.6f));
    p.line(cx - d, cy + d, cx + d, cy - d, th.textDim, dp(1.6f));
  }
}

void MenuView::Impl::drawText(Setting& st, const Rect& row, const std::string& path) {
  bool held = false;
  if (tap("##text", row, &held)) {
    askText(TextRequest{st.label(), st.asText(), false, false, st.maxBytes()}, [this, path](const std::string& v) {
      if (Setting* target = modules.findSetting(path)) target->setText(v);
    });
  }
  if (held) p.fill(row, th.surfaceHover, 8.f);
  p.textLeft(row, dp(4.f), 14.f, th.text, fitText(p, st.label(), 14.f, row.w * 0.4f));
  const std::string value = st.asText().empty() ? std::string("(tap to edit)") : st.asText();
  p.textRight(row, dp(4.f), 13.f, th.textDim, fitText(p, value, 13.f, row.w * 0.5f));
}

// ------------------------------------------------------------ text input ----

void MenuView::Impl::askText(TextRequest request, std::function<void(const std::string&)> onText) {
  if (!input) {
    toastMsg("Text input is not available here.");
    return;
  }
  std::shared_ptr<bool> flag = alive;
  input->request(request, [flag, onText = std::move(onText)](std::optional<std::string> text) {
    if (*flag && text) onText(*text);
  });
}

bool MenuView::Impl::textButton(const char* id, const Rect& r, const std::string& label, Color color, bool filled) {
  bool held = false;
  const bool pressed = tap(id, r, &held);
  if (filled) p.fill(r, held ? mix(color, Color::rgba(0, 0, 0), 0.15f) : color, 10.f);
  else {
    p.fill(r, held ? th.surfaceHover : Color::rgba(255, 255, 255), 10.f);
    p.stroke(r, th.border, 10.f);
  }
  p.textCenter(r, 13.f, filled ? th.textOnAccent : color, fitText(p, label, 13.f, r.w - dp(8.f)));
  return pressed;
}

void MenuView::Impl::drawToast(const Rect& C) {
  if (toastLeft <= 0.f || toast.empty()) return;
  const float a = std::min(1.f, toastLeft * 2.f);
  const float oldAlpha = p.alpha;
  p.alpha = oldAlpha * a;
  const Rect r{C.x + dp(16.f), C.bottom() - dp(78.f), C.w - dp(32.f), dp(38.f)};
  p.fill(r, Color::rgba(32, 35, 42), 12.f);
  p.textCenter(r, 12.5f, white(), fitText(p, toast, 12.5f, r.w - dp(20.f)));
  p.alpha = oldAlpha;
}

// -------------------------------------------------------------- assistant ----

void MenuView::Impl::drawAi(const Layout& L) {
  const Rect& C = L.content;
  zones.clear();
  nextZones.clear();
  if (aiSettingsOpen) {
    drawAiSettings(C);
    return;
  }
  const float topH = dp(40.f), barH = dp(64.f);
  const Rect top{C.x, C.y, C.w, topH};
  const Rect list{C.x, C.y + topH, C.w, C.h - topH - barH};
  const Rect bar{C.x, C.bottom() - barH, C.w, barH};

  p.textLeft(top, dp(th.padding), 13.f, th.textDim, fitText(p, ai.session->configured() ? "Assistant" : "Assistant (no API key yet)", 13.f, top.w - dp(190.f)));
  ImGui::PushID("aitop");
  if (textButton("##settings", Rect{top.right() - dp(150.f), top.y + dp(5.f), dp(82.f), dp(30.f)}, "Settings", th.text, false)) aiSettingsOpen = true;
  if (textButton("##clear", Rect{top.right() - dp(62.f), top.y + dp(5.f), dp(52.f), dp(30.f)}, "Clear", th.text, false)) {
    ai.session->clearChat();
    aiScroll.scrollTo(0.f);
  }
  ImGui::PopID();

  drawAiMessages(list);
  drawAiBar(bar);
  p.line(bar.x, bar.y, bar.right(), bar.y, th.border, 1.f);
}

void MenuView::Impl::drawAiMessages(const Rect& list) {
  ai::AiSession& session = *ai.session;
  handleGesture(list, aiScroll);
  ImGui::PushClipRect(V(list.x, list.y), V(list.right(), list.bottom()), true);

  const float padX = dp(12.f), gap = dp(8.f), inner = dp(12.f), innerY = dp(8.f);
  const float top = list.y + dp(8.f) - aiScroll.offset();
  float y = top;

  if (session.lines().empty()) {
    const Rect hint{list.x + padX * 2.f, y, list.w - padX * 4.f, dp(110.f)};
    p.dl->AddText(p.font, dp(13.f), V(hint.x, hint.y), p.col(th.textDim),
                  "Ask me to change settings or make binds, for example:\n\n"
                  "- turn on FPS and make it bigger\n- set the zoom key to C\n- make the block overlay red\n"
                  "- bind G to send /home",
                  nullptr, hint.w);
    y += hint.h;
  }

  for (const ai::AiChatLine& line : session.lines()) {
    const bool user = line.kind == ai::AiChatLine::Kind::User;
    const bool notice = line.kind == ai::AiChatLine::Kind::Notice;
    const bool err = line.kind == ai::AiChatLine::Kind::Error;
    const float textPx = dp(notice ? 12.f : 13.5f);
    const float maxTextW = (notice ? list.w - 2.f * padX : list.w * 0.80f) - 2.f * inner;
    const ImVec2 sz = p.font->CalcTextSizeA(textPx, FLT_MAX, maxTextW, line.text.c_str());
    const float h = sz.y + 2.f * innerY;
    if (y + h >= list.y && y <= list.bottom()) {
      if (notice) {
        p.dl->AddText(p.font, textPx, V(list.x + (list.w - std::min(sz.x, maxTextW)) * 0.5f, y + innerY), p.col(th.textDim),
                      line.text.c_str(), nullptr, maxTextW);
      } else {
        const float w = sz.x + 2.f * inner;
        const Rect b{user ? list.right() - padX - w : list.x + padX, y, w, h};
        const Color bg = user ? th.accent : (err ? Color::rgba(253, 236, 236) : th.surface);
        const Color fg = user ? th.textOnAccent : (err ? Color::rgba(176, 42, 42) : th.text);
        p.fill(b, bg, 14.f);
        p.dl->AddText(p.font, textPx, V(b.x + inner, b.y + innerY), p.col(fg), line.text.c_str(), nullptr, maxTextW);
      }
    }
    y += h + gap;
  }

  if (session.busy()) {  // three pulsing dots while the model works
    const float cy = y + dp(12.f);
    for (int i = 0; i < 3; ++i) {
      const float pulse = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(time * 6.f - static_cast<float>(i) * 0.9f));
      p.disc(list.x + padX + dp(14.f) + static_cast<float>(i) * dp(12.f), cy, dp(3.5f), th.textDim, pulse);
    }
    y += dp(28.f);
  }

  // The proposal waits here until the user confirms it. Nothing is changed before that.
  if (session.hasPendingPlan() && !session.busy()) {
    const ai::PlanPreview preview = session.preview();
    const float cardW = list.w - 2.f * padX;
    const float textW = cardW - 2.f * inner;
    const float linePx = dp(12.5f);
    float contentH = dp(30.f);
    for (const std::string& l : preview.lines) contentH += p.font->CalcTextSizeA(linePx, FLT_MAX, textW - dp(12.f), l.c_str()).y + dp(5.f);
    for (const ChangeError& e : preview.errors) contentH += p.font->CalcTextSizeA(linePx, FLT_MAX, textW, (e.path + ": " + e.message).c_str()).y + dp(5.f);
    if (preview.lines.empty() && preview.errors.empty()) contentH += dp(22.f);
    const float cardH = contentH + dp(60.f);
    const Rect card{list.x + padX, y, cardW, cardH};
    if (card.bottom() >= list.y && card.y <= list.bottom()) {
      p.fill(card, th.surface, 14.f);
      p.stroke(card, th.accent, 14.f, 1.5f);
      const std::string title = session.pendingTitle().empty() ? std::string("Proposed changes") : "Proposed: " + session.pendingTitle();
      p.text(card.x + inner, card.y + dp(10.f), 13.5f, th.text, fitText(p, title, 13.5f, textW));
      float ly = card.y + dp(32.f);
      for (const std::string& l : preview.lines) {
        p.dl->AddText(p.font, linePx, V(card.x + inner, ly), p.col(th.accent), "-");
        p.dl->AddText(p.font, linePx, V(card.x + inner + dp(12.f), ly), p.col(th.text), l.c_str(), nullptr, textW - dp(12.f));
        ly += p.font->CalcTextSizeA(linePx, FLT_MAX, textW - dp(12.f), l.c_str()).y + dp(5.f);
      }
      for (const ChangeError& e : preview.errors) {
        const std::string msg = e.path + ": " + e.message;
        p.dl->AddText(p.font, linePx, V(card.x + inner, ly), p.col(Color::rgba(176, 42, 42)), msg.c_str(), nullptr, textW);
        ly += p.font->CalcTextSizeA(linePx, FLT_MAX, textW, msg.c_str()).y + dp(5.f);
      }
      if (preview.lines.empty() && preview.errors.empty()) p.text(card.x + inner, ly, 12.5f, th.textDim, "Nothing would change.");
      const bool canApply = preview.hasChanges && preview.errors.empty();
      const float bw = (cardW - 3.f * inner) * 0.5f;
      const Rect applyR{card.x + inner, card.bottom() - dp(50.f), bw, dp(38.f)};
      const Rect discardR{applyR.right() + inner, applyR.y, bw, dp(38.f)};
      ImGui::PushID("plan");
      if (canApply) {
        if (textButton("##apply", applyR, "Apply", th.accent, true)) session.applyPending();
      } else {
        p.fill(applyR, th.track, 10.f);
        p.textCenter(applyR, 13.f, th.textDim, "Apply");
      }
      if (textButton("##discard", discardR, "Discard", th.text, false)) session.discardPending();
      ImGui::PopID();
    }
    y += cardH + gap;
  } else if (session.canUndo() && !session.busy()) {
    const Rect row{list.x + padX, y, list.w - 2.f * padX, dp(44.f)};
    if (row.bottom() >= list.y && row.y <= list.bottom()) {
      p.fill(row, th.surface, 12.f);
      p.textLeft(row, inner, 12.5f, th.textDim, fitText(p, "Last change: " + session.undoTitle(), 12.5f, row.w - dp(110.f)));
      ImGui::PushID("undo");
      if (textButton("##undo", Rect{row.right() - dp(88.f), row.y + dp(7.f), dp(78.f), dp(30.f)}, "Undo", th.accent, false)) session.undo();
      ImGui::PopID();
    }
    y += row.h + gap;
  }

  aiContentHeight = (y - top) + dp(12.f);
  aiScroll.setBounds(aiContentHeight, list.h);
  const std::size_t lines = session.lines().size();
  const bool busy = session.busy(), pending = session.hasPendingPlan();
  if ((lines != aiLastLines || busy != aiLastBusy || pending != aiLastPending) && !aiScroll.dragging())
    aiScroll.scrollTo(aiScroll.maxOffset());  // follow the conversation
  aiLastLines = lines;
  aiLastBusy = busy;
  aiLastPending = pending;
  drawScrollbar(list, aiScroll);
  ImGui::PopClipRect();
}

void MenuView::Impl::drawAiBar(const Rect& bar) {
  ai::AiSession& session = *ai.session;
  Rect field{bar.x + dp(12.f), bar.y + dp(10.f), bar.w - dp(24.f), bar.h - dp(20.f)};
  if (session.busy()) field.w -= dp(88.f);
  ImGui::PushID("aibar");
  bool held = false;
  if (tap("##input", field, &held)) {
    if (!session.configured()) {
      aiSettingsOpen = true;
    } else if (!session.busy()) {
      askText(TextRequest{"Message to the assistant", "", false, true, ai::AiSession::kMaxUserBytes}, [this](const std::string& text) {
        if (!ai.session->send(text)) toastMsg(ai.session->lastError());
      });
    }
  }
  p.fill(field, held ? th.surfaceHover : white(), 14.f);
  p.stroke(field, th.border, 14.f);
  const char* hint = session.busy() ? "Thinking..." : (session.configured() ? "Tap to write a message" : "Add an API key first (Settings)");
  p.textLeft(field, dp(14.f), 13.5f, th.textDim, hint);
  if (session.busy() && textButton("##cancel", Rect{field.right() + dp(8.f), field.y, dp(80.f), field.h}, "Cancel", th.text, false)) session.cancel();
  ImGui::PopID();
}

void MenuView::Impl::drawAiSettings(const Rect& C) {
  const float padX = dp(th.padding), rowH = dp(52.f), gap = dp(8.f);
  float y = C.y + dp(8.f);
  ImGui::PushID("aisettings");
  if (textButton("##back", Rect{C.x + padX, y, dp(84.f), dp(34.f)}, "< Back", th.text, false)) aiSettingsOpen = false;
  y += dp(46.f);

  auto row = [&](const char* id, const std::string& label, const std::string& value, Color valueColor) {
    const Rect r{C.x + padX, y, C.w - 2.f * padX, rowH};
    bool held = false;
    const bool pressed = tap(id, r, &held);
    p.fill(r, held ? th.surfaceHover : th.surface, 12.f);
    p.textLeft(r, dp(14.f), 14.f, th.text, fitText(p, label, 14.f, r.w * 0.4f));
    p.textRight(r, dp(14.f), 13.f, valueColor, fitText(p, value, 13.f, r.w * 0.5f));
    y += rowH + gap;
    return pressed;
  };

  ai::AiSettings& cfg = *ai.settings;
  if (row("##provider", "Provider", ai::providerName(cfg.provider), th.textDim)) {
    cfg.setProvider(cfg.provider == ai::ProviderKind::Anthropic ? ai::ProviderKind::OpenAiCompatible : ai::ProviderKind::Anthropic);
    ai.settingsChanged();
  }
  if (row("##model", "Model", cfg.model, th.textDim)) {
    askText(TextRequest{"Model name", cfg.model, false, false, 100}, [this](const std::string& v) {
      std::string m = v;
      while (!m.empty() && (m.back() == ' ' || m.back() == '\n')) m.pop_back();
      while (!m.empty() && (m.front() == ' ' || m.front() == '\n')) m.erase(m.begin());
      bool ok = !m.empty() && m.size() <= 100;
      for (unsigned char c : m) ok = ok && c > 0x20 && c < 0x7F;
      if (!ok) {
        toastMsg("The model name cannot be empty or contain spaces.");
        return;
      }
      ai.settings->model = m;
      ai.settingsChanged();
    });
  }
  if (row("##endpoint", "API address", cfg.baseUrl.empty() ? std::string("default") : cfg.baseUrl, th.textDim)) {
    askText(TextRequest{"API address (empty = default). Must start with https://", cfg.baseUrl, false, false, 200}, [this](const std::string& v) {
      std::string url = v;
      while (!url.empty() && (url.back() == ' ' || url.back() == '\n')) url.pop_back();
      while (!url.empty() && (url.front() == ' ' || url.front() == '\n')) url.erase(url.begin());
      if (!url.empty()) {
        const std::string problem = ai::validateBaseUrl(url);
        if (!problem.empty()) {
          toastMsg("Address rejected: " + problem);
          return;
        }
      }
      ai.settings->baseUrl = url;
      ai.settingsChanged();
    });
  }
  const bool hasKey = ai.hasKey && ai.hasKey();
  if (row("##key", "API key", hasKey ? "saved (encrypted)" : "not set", hasKey ? th.success : Color::rgba(176, 42, 42))) {
    askText(TextRequest{"Paste your API key", "", true, false, 512}, [this](const std::string& v) {
      std::string key = v;
      while (!key.empty() && (key.back() == ' ' || key.back() == '\n' || key.back() == '\r' || key.back() == '\t')) key.pop_back();
      while (!key.empty() && (key.front() == ' ' || key.front() == '\n' || key.front() == '\r' || key.front() == '\t')) key.erase(key.begin());
      if (key.empty()) return;
      toastMsg(ai.saveKey && ai.saveKey(key) ? "Key saved." : "Could not store the key securely.");
    });
  }
  if (hasKey && row("##removekey", "Remove API key", "", th.textDim)) {
    if (ai.removeKey) ai.removeKey();
    toastMsg("Key removed.");
  }
  ImGui::PopID();

  const std::string info =
      "The key is stored encrypted with the Android Keystore on this phone, is sent only to the provider above, "
      "and is never written into profiles or logs.";
  p.dl->AddText(p.font, dp(11.5f), V(C.x + padX, y + dp(4.f)), p.col(th.textDim), info.c_str(), nullptr, C.w - 2.f * padX);
}

// --------------------------------------------------------------- public API ----

MenuView::MenuView(ModuleManager& modules, MenuModule& settings) : impl_(std::make_unique<Impl>(modules, settings)) {}
MenuView::~MenuView() = default;
MenuState& MenuView::state() { return impl_->state; }
void MenuView::setAi(AiUi ui) { impl_->ai = std::move(ui); }
void MenuView::setTextInput(TextInputProvider* input) { impl_->input = input; }
void MenuView::setStateChangedCallback(std::function<void()> callback) { impl_->onChanged = std::move(callback); }
void MenuView::frame(const FrameInfo& info, const char* status) { impl_->frame(info, status); }
bool MenuView::wantsTouch() const { return impl_->wantsTouch || impl_->state.open; }

}  // namespace lumen::ui
