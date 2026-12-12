// SPDX-License-Identifier: AGPL-3.0-only
// Registry of modules plus path-based access ("zoom.smoothness", "fps.enabled")
// and the plan / apply / revert transaction API used by the AI assistant.
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "lumen/changeset.hpp"
#include "lumen/event_bus.hpp"
#include "lumen/json.hpp"
#include "lumen/module.hpp"

namespace lumen {

class ModuleManager {
 public:
  // The bus must outlive the manager.
  explicit ModuleManager(EventBus& bus) : bus_(bus) {}
  // Disables every enabled module (so their handlers are released) before
  // the modules are destroyed.
  ~ModuleManager();
  ModuleManager(const ModuleManager&) = delete;
  ModuleManager& operator=(const ModuleManager&) = delete;

  // Registers a module. Returns nullptr (and logs) if the id is already used.
  Module* add(std::unique_ptr<Module> module);
  template <class T, class... Args>
  T* emplace(Args&&... args) {
    return static_cast<T*>(add(std::make_unique<T>(std::forward<Args>(args)...)));
  }

  Module* find(std::string_view id);
  const Module* find(std::string_view id) const;
  // Registration order.
  const std::vector<Module*>& all() const { return ordered_; }
  std::vector<Module*> byCategory(Category category) const;
  EventBus& bus() { return bus_; }

  // --- path access ---
  Setting* findSetting(std::string_view path);
  // Current JSON value of "module.setting" or "module.enabled".
  std::optional<json::Value> getPath(std::string_view path) const;
  // Sets a value; false if the path is unknown or the value is rejected.
  bool setPath(std::string_view path, const json::Value& value);

  // --- persistence ({"module_id": {...}}) ---
  json::Value toJson() const;
  // Every registered module takes the state from the JSON, or its defaults
  // when it is missing there. Unknown ids in the JSON are ignored.
  Module::LoadStats fromJson(const json::Value& modules);
  void resetAll();

  // --- transactions ---
  // Validates and normalizes every operation without changing anything.
  PlanResult plan(const std::vector<PathValue>& operations, std::string title = {}) const;
  // Applies all changes or none (rolls back and returns false on failure).
  bool apply(const ChangeSet& changes);
  // Restores the "before" values in reverse order.
  void revert(const ChangeSet& changes);

  // Every module with its visible settings, limits and current values.
  json::Value describeJson() const;

 private:
  EventBus& bus_;
  std::vector<std::unique_ptr<Module>> modules_;
  std::vector<Module*> ordered_;
};

}  // namespace lumen
