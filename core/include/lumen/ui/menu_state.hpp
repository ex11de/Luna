// SPDX-License-Identifier: AGPL-3.0-only
// Everything the menu remembers between frames: open/close animation, selected
// tab, expanded cards, scroll positions, the inline editor that is open and the
// "press a key to bind" state. No rendering, so it is fully unit-testable.
#pragma once

#include <set>
#include <string>

#include "lumen/events.hpp"
#include "lumen/json.hpp"
#include "lumen/module.hpp"
#include "lumen/module_manager.hpp"
#include "lumen/ui/scroll.hpp"

namespace lumen::ui {

inline constexpr int kTabCount = 6;
// Tab order: HUD, Visuals, Utility, Animations, Cosmetics, Menu.
Category tabCategory(int index);

struct MenuState {
  bool open = false;
  float openAnim = 0.f;  // 0 closed .. 1 open, drives fade / slide
  int tab = 0;
  bool aiOpen = false;               // the assistant chat replaces the tab content
  std::set<std::string> expanded;    // module ids whose settings are unfolded
  KineticScroll scroll[kTabCount];
  std::string popupPath;             // setting whose inline editor (dropdown / picker) is open
  std::string listeningPath;         // key setting waiting for the next key press
  float pickerHue = 0.f;             // hue kept while the picker is open (gray colors lose it)
  float launcherX = 0.04f;           // floating open button, normalized 0..1 screen position
  float launcherY = 0.35f;

  void setOpen(bool value);
  void toggleOpen() { setOpen(!open); }
  void update(float dt, float speed = 1.f);

  bool isExpanded(const std::string& moduleId) const { return expanded.count(moduleId) != 0; }
  void setExpanded(const std::string& moduleId, bool value);

  void selectTab(int index);  // also closes the inline editor and cancels key capture
  void togglePopup(const std::string& path);
  bool popupOpen(const std::string& path) const { return !path.empty() && popupPath == path; }

  // Key capture. A key press is consumed (cancelled) and written to the setting.
  // Esc / Back cancel, Backspace / Delete unbind. Returns true if the event was consumed.
  bool beginListening(const std::string& path);
  void cancelListening() { listeningPath.clear(); }
  bool listening() const { return !listeningPath.empty(); }
  bool handleKey(KeyEvent& event, ModuleManager& modules);

  // Persistence (ConfigManager section "menu_state").
  json::Value toJson() const;
  void fromJson(const json::Value& value);
};

}  // namespace lumen::ui
