// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/module.hpp"

#include "lumen/log.hpp"

namespace lumen {

namespace {
constexpr const char* kTag = "module";
}

const char* categoryName(Category category) {
  switch (category) {
    case Category::Hud: return "HUD";
    case Category::Visuals: return "Visuals";
    case Category::Utility: return "Utility";
    case Category::Animations: return "Animations";
    case Category::Cosmetics: return "Cosmetics";
    case Category::Menu: return "Menu";
  }
  return "Other";
}

const char* categoryShortName(Category category) {
  switch (category) {
    case Category::Hud: return "HUD";
    case Category::Visuals: return "Visuals";
    case Category::Utility: return "Utility";
    case Category::Animations: return "Anim";
    case Category::Cosmetics: return "Skins";
    case Category::Menu: return "Menu";
  }
  return "Other";
}

Module::Module(std::string id, std::string name, Category category, std::string description)
    : id_(std::move(id)),
      name_(std::move(name)),
      description_(std::move(description)),
      category_(category) {
  if (!isValidId(id_)) {
    LUMEN_LOGE(kTag, "invalid module id '%s', using sanitized form", id_.c_str());
    id_ = sanitizeId(id_);
  }
}

Module::~Module() = default;

void Module::noBus() const {
  LUMEN_LOGW(kTag, "module '%s' called listen() before being registered; ignored", id_.c_str());
}

std::string Module::checkedId(std::string id) const {
  if (!isValidId(id) || id == "enabled") {
    LUMEN_LOGE(kTag, "module '%s': invalid setting id '%s'", id_.c_str(), id.c_str());
    id = sanitizeId(id);
    if (id == "enabled") id = "enabled_";
  }
  if (findSetting(id)) {
    const std::string base = id;
    for (int n = 2;; ++n) {
      id = base + "_" + std::to_string(n);
      if (!findSetting(id)) break;
    }
    LUMEN_LOGE(kTag, "module '%s': duplicate setting id '%s', renamed to '%s'", id_.c_str(),
               base.c_str(), id.c_str());
  }
  return id;
}

Setting& Module::add(Setting setting) {
  auto owned = std::make_unique<Setting>(std::move(setting));
  Setting& ref = *owned;
  ref.setListener([this](Setting& changed) {
    onSettingChanged(changed);
    if (bus_) {
      SettingChangedEvent e{this, &changed};
      bus_->dispatch(e);
    }
  });
  settings_.push_back(std::move(owned));
  return ref;
}

Setting& Module::addBool(std::string id, std::string label, bool def) {
  return add(Setting::makeBool(checkedId(std::move(id)), std::move(label), def));
}

Setting& Module::addInt(std::string id, std::string label, int def, int min, int max, int step) {
  return add(Setting::makeInt(checkedId(std::move(id)), std::move(label), def, min, max, step));
}

Setting& Module::addFloat(std::string id, std::string label, float def, float min, float max,
                          float step) {
  return add(Setting::makeFloat(checkedId(std::move(id)), std::move(label), def, min, max, step));
}

Setting& Module::addColor(std::string id, std::string label, Color def) {
  return add(Setting::makeColor(checkedId(std::move(id)), std::move(label), def));
}

Setting& Module::addChoice(std::string id, std::string label, std::vector<std::string> options,
                           int defIndex) {
  return add(Setting::makeChoice(checkedId(std::move(id)), std::move(label), std::move(options), defIndex));
}

Setting& Module::addKey(std::string id, std::string label, KeyCode def) {
  return add(Setting::makeKey(checkedId(std::move(id)), std::move(label), def));
}

Setting& Module::addText(std::string id, std::string label, std::string def, std::size_t maxBytes) {
  return add(Setting::makeText(checkedId(std::move(id)), std::move(label), std::move(def), maxBytes));
}

Setting* Module::findSetting(std::string_view id) {
  for (auto& s : settings_)
    if (s->id() == id) return s.get();
  return nullptr;
}

const Setting* Module::findSetting(std::string_view id) const {
  for (const auto& s : settings_)
    if (s->id() == id) return s.get();
  return nullptr;
}

bool Module::setEnabled(bool on) {
  if (on == enabled_) return false;
  enabled_ = on;
  if (on) {
    onEnable();
  } else {
    onDisable();
    subscriptions_.clear();
  }
  if (bus_) {
    ModuleToggleEvent e{this, on};
    bus_->dispatch(e);
  }
  return true;
}

json::Value Module::toJson() const {
  json::Value obj = json::Value::object();
  obj["enabled"] = enabled_;
  json::Value values = json::Value::object();
  for (const auto& s : settings_) values[s->id()] = s->toJson();
  obj["settings"] = std::move(values);
  return obj;
}

Module::LoadStats Module::fromJson(const json::Value& v) {
  LoadStats stats;
  const json::Value* values = v.isObject() ? v.find("settings") : nullptr;
  if (values && !values->isObject()) {
    ++stats.ignored;
    values = nullptr;
  }
  // Settings first, so onEnable() already sees the loaded values.
  for (auto& s : settings_) {
    const json::Value* sv = values ? values->find(s->id()) : nullptr;
    if (!sv) {
      s->reset();
    } else if (s->fromJson(*sv)) {
      ++stats.applied;
    } else {
      s->reset();
      ++stats.ignored;
    }
  }
  bool enable = defaultEnabled_;
  if (v.isObject()) {
    if (const json::Value* e = v.find("enabled")) {
      if (e->isBool()) enable = e->asBool();
      else ++stats.ignored;
    }
  }
  setEnabled(enable);
  return stats;
}

void Module::resetToDefaults() {
  for (auto& s : settings_) s->reset();
  setEnabled(defaultEnabled_);
}

json::Value Module::describeJson() const {
  json::Value o = json::Value::object();
  o["id"] = id_;
  o["name"] = name_;
  o["category"] = categoryName(category_);
  if (!description_.empty()) o["description"] = description_;
  o["enabled"] = enabled_;
  json::Value list = json::Value::array();
  for (const auto& s : settings_)
    if (!s->isHidden()) list.push(s->describeJson());
  o["settings"] = std::move(list);
  return o;
}

}  // namespace lumen
