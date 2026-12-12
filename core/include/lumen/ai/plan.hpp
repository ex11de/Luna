// SPDX-License-Identifier: AGPL-3.0-only
// What the assistant proposes, how it is shown, applied and undone.
//
// The model never changes anything itself: its tools only collect an AiPlan.
// The user sees preview(), confirms, and only then apply() runs. Every applied
// plan can be taken back with undo() (settings and binds together).
#pragma once

#include <string>
#include <vector>

#include "lumen/binds.hpp"
#include "lumen/changeset.hpp"
#include "lumen/json.hpp"
#include "lumen/module_manager.hpp"

namespace lumen::ai {

struct BindEdit {
  enum class Kind { Add, Remove };
  Kind kind = Kind::Add;
  Bind bind;  // Add: the new bind (id is assigned on apply). Remove: bind.id is the target.
};

struct AiPlan {
  std::string title;
  std::vector<PathValue> operations;  // "module.setting" / "module.enabled" writes
  std::vector<BindEdit> bindEdits;
  bool empty() const { return operations.empty() && bindEdits.empty(); }
  void clear() {
    title.clear();
    operations.clear();
    bindEdits.clear();
  }
};

struct PlanPreview {
  std::vector<std::string> lines;     // one human-readable line per change
  std::vector<ChangeError> errors;    // things that would fail if applied now
  bool hasChanges = false;
};

// "Zoom > Zoom level: 4.0 -> 6.5", "FPS: turn on".
std::string describeChange(const ModuleManager& modules, const Change& change);

class PlanExecutor {
 public:
  PlanExecutor(ModuleManager& modules, BindManager& binds) : modules_(modules), binds_(binds) {}

  // Computed against the current state, so it stays correct if the user changed
  // something by hand while the proposal was waiting.
  PlanPreview preview(const AiPlan& plan) const;

  // All or nothing. On failure nothing is changed and `error` says why.
  bool apply(const AiPlan& plan, std::string* error = nullptr);

  bool canUndo() const { return !history_.empty(); }
  std::string undoTitle() const { return history_.empty() ? std::string() : history_.back().title; }
  std::size_t historySize() const { return history_.size(); }
  // Restores the settings and binds from before the last applied plan.
  bool undo();

  static constexpr std::size_t kMaxHistory = 10;

 private:
  struct Applied {
    std::string title;
    ChangeSet settings;
    json::Value bindsBefore;
    bool bindsChanged = false;
  };
  ModuleManager& modules_;
  BindManager& binds_;
  std::vector<Applied> history_;
};

}  // namespace lumen::ai
