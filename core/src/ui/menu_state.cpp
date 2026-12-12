// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/ui/menu_state.hpp"

#include <algorithm>

#include "lumen/ui/anim.hpp"

namespace lumen::ui {

namespace {
constexpr KeyCode kAndroidBack = 4;      // AKEYCODE_BACK
constexpr KeyCode kAndroidEscape = 111;  // AKEYCODE_ESCAPE
constexpr KeyCode kAndroidDel = 67;      // AKEYCODE_DEL (Backspace)
constexpr KeyCode kAndroidFwdDel = 112;  // AKEYCODE_FORWARD_DEL
constexpr std::size_t kMaxExpanded = 128;
}  // namespace

Category tabCategory(int index) {
  static const Category kOrder[kTabCount] = {Category::Hud,        Category::Visuals,   Category::Utility,
                                             Category::Animations, Category::Cosmetics, Category::Menu};
  return kOrder[std::clamp(index, 0, kTabCount - 1)];
}

void MenuState::setOpen(bool value) {
  open = value;
  if (!open) {
    aiOpen = false;
    popupPath.clear();
    listeningPath.clear();
  }
}

void MenuState::update(float dt, float speed) {
  openAnim = approach(openAnim, open ? 1.f : 0.f, 14.f * speed, dt);
}

void MenuState::setExpanded(const std::string& moduleId, bool value) {
  if (value) expanded.insert(moduleId);
  else expanded.erase(moduleId);
}

void MenuState::selectTab(int index) {
  tab = std::clamp(index, 0, kTabCount - 1);
  aiOpen = false;
  popupPath.clear();
  listeningPath.clear();
}

void MenuState::togglePopup(const std::string& path) {
  popupPath = (popupPath == path) ? std::string() : path;
}

bool MenuState::beginListening(const std::string& path) {
  if (path.empty()) return false;
  listeningPath = (listeningPath == path) ? std::string() : path;  // tapping again cancels
  return !listeningPath.empty();
}

bool MenuState::handleKey(KeyEvent& event, ModuleManager& modules) {
  if (listeningPath.empty()) return false;
  Setting* setting = modules.findSetting(listeningPath);
  if (!setting || setting->type() != SettingType::Key) {
    listeningPath.clear();
    return false;
  }
  if (!event.down || event.repeat) return false;  // act on the initial press only

  if (event.key == kAndroidEscape || event.key == kAndroidBack) {
    // cancel, keep the old binding
  } else if (event.key == kAndroidDel || event.key == kAndroidFwdDel) {
    setting->setKey(kNoKey);
  } else {
    setting->setKey(event.key);
  }
  listeningPath.clear();
  event.cancelled = true;  // the game must not also react to this key
  return true;
}

json::Value MenuState::toJson() const {
  json::Value o = json::Value::object();
  o["tab"] = tab;
  json::Value list = json::Value::array();
  for (const auto& id : expanded) list.push(id);
  o["expanded"] = std::move(list);
  json::Value l = json::Value::object();
  l["x"] = static_cast<double>(launcherX);
  l["y"] = static_cast<double>(launcherY);
  o["launcher"] = std::move(l);
  return o;
}

void MenuState::fromJson(const json::Value& v) {
  tab = 0;
  expanded.clear();
  launcherX = 0.04f;
  launcherY = 0.35f;
  if (!v.isObject()) return;
  if (v["tab"].isIntegral()) tab = static_cast<int>(std::clamp<std::int64_t>(v["tab"].asInt(), 0, kTabCount - 1));
  for (const auto& item : v["expanded"].items()) {
    if (expanded.size() >= kMaxExpanded) break;
    if (item.isString() && !item.str().empty() && item.str().size() <= 64) expanded.insert(item.str());
  }
  const json::Value& l = v["launcher"];
  if (l["x"].isNumber()) launcherX = clamp01(static_cast<float>(l["x"].asDouble()));
  if (l["y"].isNumber()) launcherY = clamp01(static_cast<float>(l["y"].asDouble()));
}

}  // namespace lumen::ui
