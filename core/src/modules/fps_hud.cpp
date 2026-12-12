// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/modules/fps_hud.hpp"

namespace lumen {

FpsHudModule::FpsHudModule() : Module("fps", "FPS", Category::Hud, "Frames per second") {
  addFloat("scale", "Scale", 1.0f, 0.5f, 3.0f, 0.05f);
  addColor("color", "Text color", Color::rgba(255, 255, 255));
  Setting& bg = addBool("background", "Background", true);
  addColor("background_color", "Background color", Color::rgba(0, 0, 0, 110)).showIf([s = &bg] { return s->asBool(); });
  addBool("shadow", "Text shadow", true);
}

std::string FpsHudModule::text() const {
  return counter_.hasValue() ? std::to_string(counter_.fps()) + " FPS" : std::string("-- FPS");
}

void FpsHudModule::onEnable() {
  counter_.reset();  // a number measured before the module was switched off is stale
  listen<TickEvent>([this](TickEvent& e) { counter_.addFrame(e.dt); });
}

}  // namespace lumen
