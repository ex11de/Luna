// SPDX-License-Identifier: AGPL-3.0-only
// Profile-based persistence.
//
//   <dir>/state.json                 {"active": "<profile>"}
//   <dir>/profiles/<profile>.json    {"format": 1, "app": "lumen",
//                                     "modules": {...}, "sections": {...}}
//
//  * Writes are atomic (temp file + fsync + rename): a crash or power loss
//    never leaves a half-written profile.
//  * Loading is tolerant: unknown keys are ignored, invalid values fall back
//    to defaults and are counted in LoadResult::ignored.
//  * A corrupt file is moved to "<name>.json.bad" and defaults are used.
//  * A file written by a newer client (format > kConfigFormat) is never
//    overwritten: saving stays blocked until the user switches or "saves as".
//  * Other subsystems (binds, cosmetics, AI settings, ...) persist through
//    registerSection() without touching the file format.
//  * Changes are auto-saved a short while after the last edit (debounced by
//    TickEvent), so dragging a slider does not hit the disk every frame.
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "lumen/event_bus.hpp"
#include "lumen/json.hpp"
#include "lumen/module_manager.hpp"

namespace lumen {

inline constexpr int kConfigFormat = 1;

enum class LoadStatus { Ok, NotFound, Corrupt, TooNew, IoError, InvalidName };

struct LoadResult {
  LoadStatus status = LoadStatus::Ok;
  int applied = 0;
  int ignored = 0;
  std::string message;
  bool ok() const { return status == LoadStatus::Ok; }
};

class ConfigManager {
 public:
  struct Section {
    std::string name;                                 // valid id, e.g. "binds"
    std::function<json::Value()> save;                // current state -> JSON
    std::function<void(const json::Value&)> load;     // JSON (null = missing) -> state
  };

  ConfigManager(std::filesystem::path directory, ModuleManager& modules);
  ~ConfigManager();  // flushes pending changes
  ConfigManager(const ConfigManager&) = delete;
  ConfigManager& operator=(const ConfigManager&) = delete;

  // Register before init(). Invalid or duplicate names are rejected.
  bool registerSection(Section section);

  // Creates the directories, reads state.json and loads the active profile.
  // If that fails for any reason, all modules and sections start from their
  // defaults. NotFound means "first run": a profile file is created as well.
  // Corrupt files are moved aside; TooNew / IoError block saving so the file
  // on disk is never overwritten.
  LoadResult init();

  const std::string& activeProfile() const { return active_; }
  std::vector<std::string> listProfiles() const;
  std::filesystem::path profilePath(const std::string& name) const;
  static bool isValidProfileName(std::string_view name);

  // Loads a profile and makes it active. On failure nothing changes
  // (except that a corrupt file is moved aside).
  LoadResult loadProfile(const std::string& name);
  bool save();                                   // writes the active profile now
  bool saveAs(const std::string& name);          // copies current state, activates it
  bool removeProfile(const std::string& name);   // refuses the active profile
  bool renameProfile(const std::string& from, const std::string& to);

  // Auto-save. markDirty() is for sections whose data changed.
  void markDirty();
  bool dirty() const { return dirty_; }
  void flush() { if (dirty_) save(); }
  void setAutosaveDelay(float seconds) { delay_ = seconds; }
  bool saveBlocked() const { return saveBlocked_; }

 private:
  std::filesystem::path profilesDir() const { return dir_ / "profiles"; }
  std::filesystem::path statePath() const { return dir_ / "state.json"; }
  void writeState() const;
  void apply(const json::Value& doc, LoadResult& result);
  json::Value buildDocument() const;
  void onTick(float dt);

  std::filesystem::path dir_;
  ModuleManager& modules_;
  std::vector<Section> sections_;
  std::string active_ = "default";
  bool dirty_ = false;
  bool loading_ = false;
  bool saveBlocked_ = false;
  float delay_ = 1.5f;
  float sinceDirty_ = 0.f;
  std::vector<EventBus::Subscription> subscriptions_;
};

}  // namespace lumen
