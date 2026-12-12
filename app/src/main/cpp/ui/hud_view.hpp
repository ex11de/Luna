// SPDX-License-Identifier: AGPL-3.0-only
// Draws the HUD modules (for now the FPS counter) with Dear ImGui. The modules do the measuring and
// hold the settings; this only turns them into pixels.
#pragma once

#include "lumen/module_manager.hpp"

namespace lumen::ui {

// Call between ImGui::NewFrame() and ImGui::Render(), BEFORE the menu, so the menu stays on top.
void drawHud(ModuleManager& modules, int width, int height, float density);

}  // namespace lumen::ui
