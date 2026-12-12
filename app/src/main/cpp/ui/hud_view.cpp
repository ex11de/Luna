// SPDX-License-Identifier: AGPL-3.0-only
#include "ui/hud_view.hpp"

#include <cfloat>
#include <string>

#include "imgui.h"
#include "lumen/modules/fps_hud.hpp"

namespace lumen::ui {

namespace {

constexpr float kTextDp = 16.f;
constexpr float kMarginDp = 12.f;

void drawLabel(const Module& m, const std::string& text, float density, float x, float y) {
  const float scale = m.findSetting("scale") ? m.findSetting("scale")->asFloat() : 1.f;
  const float px = kTextDp * density * scale;
  ImDrawList* dl = ImGui::GetBackgroundDrawList();
  ImFont* font = ImGui::GetFont();
  const ImVec2 size = font->CalcTextSizeA(px, FLT_MAX, 0.f, text.c_str());
  const float pad = 6.f * density * scale;

  if (const Setting* bg = m.findSetting("background"); bg && bg->asBool()) {
    const Setting* bgColor = m.findSetting("background_color");
    const ImU32 c = bgColor ? bgColor->asColor().abgr() : IM_COL32(0, 0, 0, 110);
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + size.x + 2.f * pad, y + size.y + 2.f * pad), c, 6.f * density * scale);
  }
  const ImVec2 pos(x + pad, y + pad);
  if (const Setting* shadow = m.findSetting("shadow"); shadow && shadow->asBool()) {
    const float d = 1.2f * density * scale;
    dl->AddText(font, px, ImVec2(pos.x + d, pos.y + d), IM_COL32(0, 0, 0, 170), text.c_str());
  }
  const Setting* color = m.findSetting("color");
  dl->AddText(font, px, pos, color ? color->asColor().abgr() : IM_COL32(255, 255, 255, 255), text.c_str());
}

}  // namespace

void drawHud(ModuleManager& modules, int width, int height, float density) {
  (void)width;
  (void)height;
  if (const auto* fps = dynamic_cast<const FpsHudModule*>(modules.find("fps")); fps && fps->enabled())
    drawLabel(*fps, fps->text(), density, kMarginDp * density, kMarginDp * density);
}

}  // namespace lumen::ui
