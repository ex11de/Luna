// SPDX-License-Identifier: AGPL-3.0-only
// Binds: a key (keyboard, mouse button, wheel or on-screen button) that runs a
// chain of actions. Action types: send a chat message / command, switch a
// module on / off / toggle it, wait. Everything is stored in the profile
// (config section "binds").
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "lumen/input.hpp"
#include "lumen/json.hpp"
#include "lumen/module_manager.hpp"

namespace lumen {

enum class ActionType { Chat, ToggleModule, Delay };
enum class ToggleMode { Toggle, On, Off };

struct BindAction {
  ActionType type = ActionType::Chat;
  std::string text;                    // Chat: message, or a command such as "/home"
  std::string module;                  // ToggleModule: module id
  ToggleMode mode = ToggleMode::Toggle;
  int delayMs = 0;                     // Delay
  bool operator==(const BindAction&) const = default;
};

struct Bind {
  std::string id;  // assigned by BindManager ("b1", "b2", ...), never reused
  std::string name;
  KeyCode key = kNoKey;
  std::vector<BindAction> actions;
  bool operator==(const Bind&) const = default;
};

inline constexpr std::size_t kMaxBinds = 64;
inline constexpr std::size_t kMaxActions = 16;
inline constexpr std::size_t kMaxChatBytes = 256;
inline constexpr std::size_t kMaxBindNameBytes = 32;
inline constexpr int kMaxDelayMs = 10000;
inline constexpr int kMaxChainMs = 30000;

const char* toggleModeName(ToggleMode mode);
// One-line human description, e.g. `"Fly" on G: say "/fly" -> wait 500 ms -> toggle Zoom`.
std::string describeBind(const Bind& bind, const ModuleManager* modules = nullptr);

class BindManager {
 public:
  // `modules` is used to check that toggled modules exist when a bind is added.
  explicit BindManager(const ModuleManager& modules) : modules_(modules) {}

  // Empty string means valid. `ignoreId`: an existing bind that is about to be
  // replaced (its name may be reused). checkModules=false is used when loading.
  std::string validate(const Bind& bind, bool checkModules = true, const std::string& ignoreId = {}) const;

  // Returns an error text, or an empty string on success. The assigned id is
  // written to `added` when it is not null.
  std::string add(Bind bind, Bind* added = nullptr);
  bool remove(const std::string& idOrName);
  const Bind* find(const std::string& idOrName) const;  // by id, else by name (case-insensitive)
  const std::vector<Bind>& all() const { return binds_; }
  void clear();

  // {"next_id": N, "binds": [...]}. fromJson is tolerant: damaged entries are
  // skipped (see skippedOnLoad) and the rest is kept. Used for config and undo.
  json::Value toJson() const;
  void fromJson(const json::Value& value);
  int skippedOnLoad() const { return skipped_; }

  // Called after every change (config autosave hooks in here).
  void setChangeListener(std::function<void()> listener) { onChange_ = std::move(listener); }

 private:
  const ModuleManager& modules_;
  std::vector<Bind> binds_;
  int nextId_ = 1;
  int skipped_ = 0;
  std::function<void()> onChange_;
};

}  // namespace lumen
