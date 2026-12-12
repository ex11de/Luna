// SPDX-License-Identifier: AGPL-3.0-only
// Runs binds: a key press starts the bind's chain, Delay actions wait on
// TickEvents. Chat actions go through a sink that the game hook provides
// (stage 7); without a sink they are skipped with a log line.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "lumen/binds.hpp"
#include "lumen/event_bus.hpp"
#include "lumen/events.hpp"
#include "lumen/module_manager.hpp"

namespace lumen {

class BindEngine {
 public:
  using ChatSink = std::function<void(const std::string&)>;

  // The bus, modules and binds must outlive the engine.
  BindEngine(EventBus& bus, ModuleManager& modules, BindManager& binds);
  BindEngine(const BindEngine&) = delete;
  BindEngine& operator=(const BindEngine&) = delete;

  void setChatSink(ChatSink sink) { chat_ = std::move(sink); }
  // While this returns true no key starts a bind (menu open, text input, ...).
  void setBlockedPredicate(std::function<bool()> blocked) { blocked_ = std::move(blocked); }

  // Starts a bind by id or name (also used by on-screen buttons). False if the
  // bind is unknown, already running, or too many chains are running.
  bool trigger(const std::string& idOrName);
  std::size_t runningCount() const { return runs_.size(); }

  static constexpr std::size_t kMaxConcurrentRuns = 8;

 private:
  struct Run {
    std::string bindId;
    std::size_t next = 0;
    float wait = 0.f;  // seconds left of the current Delay
  };
  void onKey(KeyEvent& e);
  void onTick(TickEvent& e);
  bool advance(Run& run);  // returns true when the chain is finished

  ModuleManager& modules_;
  BindManager& binds_;
  ChatSink chat_;
  std::function<bool()> blocked_;
  std::vector<Run> runs_;
  std::vector<EventBus::Subscription> subscriptions_;
};

}  // namespace lumen
