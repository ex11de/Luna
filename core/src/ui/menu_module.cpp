// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/ui/menu_module.hpp"

namespace lumen::ui {

MenuModule::MenuModule() : Module(kId, "Menu", Category::Menu, "Look and feel of this menu") {
  defaultEnabled_ = true;
  accent = &addColor("accent", "Accent color", Color::rgba(79, 107, 237));
  scale = &addFloat("ui_scale", "UI size", 1.0f, 0.7f, 1.6f, 0.05f);
  opacity = &addFloat("opacity", "Panel opacity", 0.97f, 0.6f, 1.0f, 0.01f);
  animations = &addBool("animations", "Animations", true);
  speed = &addFloat("anim_speed", "Animation speed", 1.0f, 0.5f, 2.0f, 0.1f);
  speed->showIf([this] { return animations->asBool(); });
}

MenuModule* ensureMenuModule(ModuleManager& modules) {
  if (Module* existing = modules.find(MenuModule::kId)) return static_cast<MenuModule*>(existing);
  return modules.emplace<MenuModule>();
}

}  // namespace lumen::ui
