// SPDX-License-Identifier: AGPL-3.0-only
// The menu's own settings (accent color, scale, animations). They live in a
// regular module, so they are saved with the profile and the AI assistant can
// change them like any other setting. The module is on by default and the menu
// does not show its enable switch.
#pragma once

#include "lumen/module.hpp"
#include "lumen/module_manager.hpp"
#include "lumen/ui/theme.hpp"

namespace lumen::ui {

class MenuModule : public Module {
 public:
  static constexpr const char* kId = "menu";
  MenuModule();

  Theme theme() const { return lightTheme(accent->asColor(), opacity->asFloat()); }
  float userScale() const { return scale->asFloat(); }

  Setting* accent;      // accent color
  Setting* scale;       // UI size multiplier
  Setting* opacity;     // panel opacity
  Setting* animations;  // master switch for animations
  Setting* speed;       // animation speed multiplier
};

// Returns the existing menu module or registers a new one.
MenuModule* ensureMenuModule(ModuleManager& modules);

}  // namespace lumen::ui
