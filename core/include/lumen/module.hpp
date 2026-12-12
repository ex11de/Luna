// SPDX-License-Identifier: AGPL-3.0-only
// Base class for every client feature.
//
// A module owns its settings and reacts to game events. Event handlers are
// registered with listen<>() from onEnable() and are removed automatically
// when the module is disabled, so disabled modules cost nothing.
//
//   class FpsHud : public Module {
//    public:
//     FpsHud() : Module("fps", "FPS", Category::Hud, "Shows frames per second") {
//       color_ = &addColor("color", "Text color", Color::rgba(255, 255, 255));
//     }
//    protected:
//     void onEnable() override { listen<RenderEvent>([this](RenderEvent& e) { draw(e); }); }
//    private:
//     Setting* color_;
//   };
//
// Threading: all calls happen on one thread (the game / render thread).
#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "lumen/event_bus.hpp"
#include "lumen/events.hpp"
#include "lumen/json.hpp"
#include "lumen/setting.hpp"

namespace lumen {

enum class Category { Hud, Visuals, Utility, Animations, Cosmetics, Menu };
const char* categoryName(Category category);
// Compact label for narrow tab bars.
const char* categoryShortName(Category category);

class Module {
 public:
  Module(std::string id, std::string name, Category category, std::string description = {});
  virtual ~Module();
  Module(const Module&) = delete;
  Module& operator=(const Module&) = delete;

  const std::string& id() const { return id_; }
  const std::string& name() const { return name_; }
  const std::string& description() const { return description_; }
  Category category() const { return category_; }

  bool enabled() const { return enabled_; }
  // Returns true if the state changed. Fires onEnable()/onDisable() and a
  // ModuleToggleEvent.
  bool setEnabled(bool on);
  bool toggle() { return setEnabled(!enabled_); }

  // --- settings (references stay valid for the lifetime of the module) ---
  Setting& addBool(std::string id, std::string label, bool def);
  Setting& addInt(std::string id, std::string label, int def, int min, int max, int step = 1);
  Setting& addFloat(std::string id, std::string label, float def, float min, float max,
                    float step = 0.01f);
  Setting& addColor(std::string id, std::string label, Color def);
  Setting& addChoice(std::string id, std::string label, std::vector<std::string> options,
                     int defIndex = 0);
  Setting& addKey(std::string id, std::string label, KeyCode def = kNoKey);
  Setting& addText(std::string id, std::string label, std::string def, std::size_t maxBytes = 256);

  Setting* findSetting(std::string_view id);
  const Setting* findSetting(std::string_view id) const;
  const std::vector<std::unique_ptr<Setting>>& settings() const { return settings_; }

  // --- persistence ---
  // {"enabled": bool, "settings": {id: value, ...}}
  json::Value toJson() const;
  struct LoadStats {
    int applied = 0;  // settings restored from the JSON
    int ignored = 0;  // present but invalid (reset to default)
  };
  // State becomes exactly what the JSON describes: missing or invalid entries
  // fall back to defaults. A non-object resets the module completely.
  LoadStats fromJson(const json::Value& v);
  void resetToDefaults();

  // For menus / the AI: metadata of the module and its visible settings.
  json::Value describeJson() const;

 protected:
  virtual void onEnable() {}
  virtual void onDisable() {}
  virtual void onSettingChanged(Setting&) {}

  // Subscribe while enabled. Silently ignored (with a log line) before the
  // module is registered in a ModuleManager.
  template <class E>
  void listen(std::function<void(E&)> handler, int priority = 0) {
    if (!bus_) {
      noBus();
      return;
    }
    subscriptions_.push_back(bus_->subscribe<E>(std::move(handler), priority));
  }

  EventBus* bus() const { return bus_; }
  bool defaultEnabled_ = false;

 private:
  friend class ModuleManager;
  void attach(EventBus* bus) { bus_ = bus; }
  Setting& add(Setting setting);
  std::string checkedId(std::string id) const;
  void noBus() const;

  std::string id_;
  std::string name_;
  std::string description_;
  Category category_;
  bool enabled_ = false;
  EventBus* bus_ = nullptr;
  std::vector<std::unique_ptr<Setting>> settings_;
  std::vector<EventBus::Subscription> subscriptions_;
};

}  // namespace lumen
