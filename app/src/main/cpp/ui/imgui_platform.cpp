// SPDX-License-Identifier: AGPL-3.0-only
#include "ui/imgui_platform.hpp"

#include <cfloat>
#include <cstdio>

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "lumen/log.hpp"

namespace lumen::ui {

namespace {

constexpr const char* kTag = "imgui";
constexpr float kFontPixels = 40.f;  // glyphs are rasterized once at this size and scaled per widget

// System fonts that carry Cyrillic; the first readable one wins.
const char* const kFontCandidates[] = {
    "/system/fonts/Roboto-Regular.ttf",
    "/system/fonts/RobotoStatic-Regular.ttf",
    "/system/fonts/NotoSans-Regular.ttf",
    "/system/fonts/DroidSans.ttf",
};

bool readable(const char* path) {
  std::FILE* f = std::fopen(path, "rb");
  if (!f) return false;
  std::fclose(f);
  return true;
}

}  // namespace

bool ImGuiPlatform::init() {
  if (context_) return true;
  context_ = ImGui::CreateContext();
  if (!context_) return false;

  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;  // never write imgui.ini into the game directory
  io.LogFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;

  ImFont* font = nullptr;
  ImFontConfig config;
  config.OversampleH = 1;
  config.OversampleV = 1;
  for (const char* path : kFontCandidates) {
    if (!readable(path)) continue;
    font = io.Fonts->AddFontFromFileTTF(path, kFontPixels, &config, io.Fonts->GetGlyphRangesCyrillic());
    if (font) {
      LUMEN_LOGI(kTag, "font: %s", path);
      break;
    }
  }
  if (!font) {
    io.Fonts->AddFontDefault();
    LUMEN_LOGW(kTag, "no system font found, using the built-in one (no Cyrillic)");
  }

  if (!ImGui_ImplOpenGL3_Init("#version 300 es")) {
    LUMEN_LOGE(kTag, "OpenGL ES 3 backend failed to initialize");
    ImGui::DestroyContext(context_);
    context_ = nullptr;
    return false;
  }
  backendReady_ = true;
  return true;
}

void ImGuiPlatform::shutdown() {
  if (backendReady_) ImGui_ImplOpenGL3_Shutdown();
  backendReady_ = false;
  if (context_) ImGui::DestroyContext(context_);
  context_ = nullptr;
}

void ImGuiPlatform::newFrame(int width, int height, float dt) {
  if (!context_) return;
  ImGuiIO& io = ImGui::GetIO();
  io.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));
  io.DisplayFramebufferScale = ImVec2(1.f, 1.f);
  io.DeltaTime = dt > 0.f ? dt : 1.f / 60.f;
  ImGui_ImplOpenGL3_NewFrame();
  ImGui::NewFrame();
}

void ImGuiPlatform::render() {
  if (!context_) return;
  ImGui::Render();
  ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

void ImGuiPlatform::touch(const TouchEvent& e) {
  if (!context_ || e.pointerId != 0) return;
  ImGuiIO& io = ImGui::GetIO();
  io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
  switch (e.action) {
    case TouchEvent::Action::Down:
      io.AddMousePosEvent(e.x, e.y);
      io.AddMouseButtonEvent(0, true);
      break;
    case TouchEvent::Action::Move:
      io.AddMousePosEvent(e.x, e.y);
      break;
    case TouchEvent::Action::Up:
    case TouchEvent::Action::Cancel:
      io.AddMousePosEvent(e.x, e.y);
      io.AddMouseButtonEvent(0, false);
      io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);  // fingers do not hover: clear the hover state
      break;
  }
}

}  // namespace lumen::ui
