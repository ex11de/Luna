// SPDX-License-Identifier: AGPL-3.0-only
// Host check of the menu's touch handling on the REAL Dear ImGui (no GPU needed: the draw lists are
// built and thrown away). Found the "any tap closes the menu" defect: unit tests of the menu logic
// never ran ImGui's hit testing.
//
// Build and run: scripts/run-menu-check.sh
#include <cstdio>
#include <filesystem>
#include <string>

#include "demo/demo_modules.hpp"
#include "imgui.h"
#include "lumen/client.hpp"
#include "lumen/ui/layout.hpp"
#include "lumen/ui/menu_module.hpp"
#include "ui/menu_view.hpp"

namespace {

int g_checks = 0;
int g_failed = 0;

void check(bool ok, const std::string& what) {
  ++g_checks;
  if (!ok) ++g_failed;
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

struct Harness {
  lumen::ui::MenuView* view = nullptr;
  int width = 1080, height = 2340;
  float density = 2.75f;

  void frames(int n) {
    ImGuiIO& io = ImGui::GetIO();
    for (int i = 0; i < n; ++i) {
      io.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));
      io.DeltaTime = 1.f / 60.f;
      ImGui::NewFrame();
      lumen::ui::FrameInfo info;
      info.width = width;
      info.height = height;
      info.density = density;
      info.dt = 1.f / 60.f;
      view->frame(info, "test");
      ImGui::Render();
    }
  }

  // A finger: touch down, a few frames, lift. Same event order as ImGuiPlatform::touch.
  void tap(float x, float y) {
    ImGuiIO& io = ImGui::GetIO();
    io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    io.AddMousePosEvent(x, y);
    io.AddMouseButtonEvent(0, true);
    frames(4);
    io.AddMousePosEvent(x, y);
    io.AddMouseButtonEvent(0, false);
    io.AddMousePosEvent(-3.4e38f, -3.4e38f);
    frames(4);
  }
};

}  // namespace

int main() {
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / "lumen_menu_check";
  fs::remove_all(dir);
  fs::create_directories(dir);

  lumen::Client::create(dir);
  lumen::Client& client = lumen::Client::instance();
  lumen::demo::registerDemoModules(client.modules);
  lumen::ui::MenuModule* menu = lumen::ui::ensureMenuModule(client.modules);

  ImGuiContext* ctx = ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.Fonts->AddFontDefault();
  unsigned char* pixels = nullptr;
  int fw = 0, fh = 0;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &fw, &fh);  // what the GL backend would upload
  io.Fonts->SetTexID(static_cast<ImTextureID>(1));

  {
    lumen::ui::MenuView view(client.modules, *menu);
    Harness h;
    h.view = &view;

    lumen::ui::LayoutInput in;
    in.displayW = static_cast<float>(h.width);
    in.displayH = static_cast<float>(h.height);
    in.density = h.density;
    const lumen::ui::Layout L = lumen::ui::computeLayout(in);
    check(L.valid, "layout is valid");

    // 1) the launcher button opens the menu
    h.frames(10);
    check(!view.state().open, "menu starts closed");
    const float w = static_cast<float>(h.width), hh = static_cast<float>(h.height);
    h.tap(view.state().launcherX * w, view.state().launcherY * hh);
    check(view.state().open, "tap on the floating button opens the menu");
    h.frames(60);

    // 2) a tap on an empty spot of the panel must NOT close it
    const float cx = L.content.x + L.content.w * 0.5f;
    const float cy = L.content.y + L.content.h - 20.f;
    h.tap(cx, cy);
    check(view.state().open, "tap on the panel keeps the menu open");

    // 3) a tap on a tab selects it
    const float tabW = L.tabs.w / static_cast<float>(lumen::ui::kTabCount);
    const int before = view.state().tab;
    const int target = before == 2 ? 3 : 2;
    h.tap(L.tabs.x + (static_cast<float>(target) + 0.5f) * tabW, L.tabs.y + L.tabs.h * 0.5f);
    check(view.state().open, "tap on a tab keeps the menu open");
    check(view.state().tab == target, "tap on a tab selects it");

    // 4) a tap outside the panel closes it
    h.tap(4.f, 4.f);
    check(!view.state().open, "tap outside the panel closes the menu");

    // 5) open again, the cross in the header closes it
    h.frames(60);
    h.tap(view.state().launcherX * w, view.state().launcherY * hh);
    h.frames(60);
    check(view.state().open, "menu opens again");
    h.tap(L.header.right() - 30.f * L.scale, L.header.y + L.header.h * 0.5f);  // centre of the 36 dp cross
    check(!view.state().open, "tap on the cross closes the menu");
  }

  ImGui::DestroyContext(ctx);
  lumen::Client::shutdown();
  fs::remove_all(dir);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed == 0 ? 0 : 1;
}
