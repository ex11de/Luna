// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/module_manager.hpp"

#include <unordered_map>

#include "lumen/log.hpp"

namespace lumen {

namespace {

constexpr const char* kTag = "modules";

// "module.key" -> {"module", "key"}; both parts must be non-empty.
bool splitPath(std::string_view path, std::string_view& module, std::string_view& key) {
  const std::size_t dot = path.find('.');
  if (dot == std::string_view::npos || dot == 0 || dot + 1 >= path.size()) return false;
  module = path.substr(0, dot);
  key = path.substr(dot + 1);
  return true;
}

std::string numberText(double v) {
  return json::Value(v).dump();
}

std::string expectation(const Setting& s) {
  switch (s.type()) {
    case SettingType::Bool: return "expected true or false";
    case SettingType::Int:
      return "expected an integer from " + numberText(s.minimum()) + " to " + numberText(s.maximum());
    case SettingType::Float:
      return "expected a number from " + numberText(s.minimum()) + " to " + numberText(s.maximum());
    case SettingType::Choice: {
      std::string out = "expected one of: ";
      for (std::size_t i = 0; i < s.options().size(); ++i) {
        if (i) out += ", ";
        out += s.options()[i];
      }
      return out;
    }
    case SettingType::Color: return "expected a color like #RRGGBB or #RRGGBBAA";
    case SettingType::Key: return "expected a key name like G, F5, Space, Mouse2, Btn3 or None";
    case SettingType::Text: return "expected a text string";
  }
  return "invalid value";
}

}  // namespace

ModuleManager::~ModuleManager() {
  for (Module* m : ordered_) m->setEnabled(false);
}

Module* ModuleManager::add(std::unique_ptr<Module> module) {
  if (!module) return nullptr;
  if (find(module->id())) {
    LUMEN_LOGE(kTag, "duplicate module id '%s' rejected", module->id().c_str());
    return nullptr;
  }
  module->attach(&bus_);
  Module* raw = module.get();
  modules_.push_back(std::move(module));
  ordered_.push_back(raw);
  return raw;
}

Module* ModuleManager::find(std::string_view id) {
  for (Module* m : ordered_)
    if (m->id() == id) return m;
  return nullptr;
}

const Module* ModuleManager::find(std::string_view id) const {
  for (const Module* m : ordered_)
    if (m->id() == id) return m;
  return nullptr;
}

std::vector<Module*> ModuleManager::byCategory(Category category) const {
  std::vector<Module*> out;
  for (Module* m : ordered_)
    if (m->category() == category) out.push_back(m);
  return out;
}

Setting* ModuleManager::findSetting(std::string_view path) {
  std::string_view moduleId, key;
  if (!splitPath(path, moduleId, key)) return nullptr;
  Module* m = find(moduleId);
  return m ? m->findSetting(key) : nullptr;
}

std::optional<json::Value> ModuleManager::getPath(std::string_view path) const {
  std::string_view moduleId, key;
  if (!splitPath(path, moduleId, key)) return std::nullopt;
  const Module* m = find(moduleId);
  if (!m) return std::nullopt;
  if (key == "enabled") return json::Value(m->enabled());
  const Setting* s = m->findSetting(key);
  if (!s) return std::nullopt;
  return s->toJson();
}

bool ModuleManager::setPath(std::string_view path, const json::Value& value) {
  std::string_view moduleId, key;
  if (!splitPath(path, moduleId, key)) return false;
  Module* m = find(moduleId);
  if (!m) return false;
  if (key == "enabled") {
    if (!value.isBool()) return false;
    m->setEnabled(value.asBool());
    return true;
  }
  Setting* s = m->findSetting(key);
  return s && s->fromJson(value);
}

json::Value ModuleManager::toJson() const {
  json::Value obj = json::Value::object();
  for (const Module* m : ordered_) obj[m->id()] = m->toJson();
  return obj;
}

Module::LoadStats ModuleManager::fromJson(const json::Value& modules) {
  Module::LoadStats total;
  const json::Value empty;
  for (Module* m : ordered_) {
    const json::Value* mv = modules.isObject() ? modules.find(m->id()) : nullptr;
    const Module::LoadStats s = m->fromJson(mv ? *mv : empty);
    total.applied += s.applied;
    total.ignored += s.ignored;
  }
  return total;
}

void ModuleManager::resetAll() {
  for (Module* m : ordered_) m->resetToDefaults();
}

PlanResult ModuleManager::plan(const std::vector<PathValue>& operations, std::string title) const {
  PlanResult result;
  result.changeSet.title = std::move(title);
  std::unordered_map<std::string, json::Value> pending;  // value after earlier ops of this plan

  auto fail = [&](const std::string& path, std::string message) {
    result.errors.push_back(ChangeError{path, std::move(message)});
  };

  for (const PathValue& op : operations) {
    std::string_view moduleId, key;
    if (!splitPath(op.path, moduleId, key)) {
      fail(op.path, "path must look like 'module.setting'");
      continue;
    }
    const Module* m = find(moduleId);
    if (!m) {
      fail(op.path, "unknown module '" + std::string(moduleId) + "'");
      continue;
    }

    json::Value before, after;
    if (key == "enabled") {
      if (!op.value.isBool()) {
        fail(op.path, "expected true or false");
        continue;
      }
      before = json::Value(m->enabled());
      after = op.value;
    } else {
      const Setting* s = m->findSetting(key);
      if (!s || s->isHidden()) {
        fail(op.path, "unknown setting '" + std::string(key) + "' in module '" + std::string(moduleId) + "'");
        continue;
      }
      auto normalized = s->normalize(op.value);
      if (!normalized) {
        fail(op.path, expectation(*s));
        continue;
      }
      before = s->toJson();
      after = std::move(*normalized);
    }

    if (auto it = pending.find(op.path); it != pending.end()) before = it->second;
    if (before == after) {
      ++result.unchanged;
      continue;
    }
    pending[op.path] = after;
    result.changeSet.changes.push_back(Change{op.path, std::move(before), std::move(after)});
  }
  return result;
}

bool ModuleManager::apply(const ChangeSet& changes) {
  std::size_t done = 0;
  for (; done < changes.changes.size(); ++done) {
    const Change& c = changes.changes[done];
    if (!setPath(c.path, c.after)) break;
  }
  if (done == changes.changes.size()) return true;
  LUMEN_LOGW(kTag, "apply failed at '%s', rolling back %zu change(s)",
             changes.changes[done].path.c_str(), done);
  for (std::size_t i = done; i-- > 0;) setPath(changes.changes[i].path, changes.changes[i].before);
  return false;
}

void ModuleManager::revert(const ChangeSet& changes) {
  for (std::size_t i = changes.changes.size(); i-- > 0;)
    setPath(changes.changes[i].path, changes.changes[i].before);
}

json::Value ModuleManager::describeJson() const {
  json::Value list = json::Value::array();
  for (const Module* m : ordered_) list.push(m->describeJson());
  return list;
}

}  // namespace lumen
