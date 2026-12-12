// SPDX-License-Identifier: AGPL-3.0-only
// Data types for "plan -> confirm -> apply -> undo" flows.
//
// The AI assistant (and any other bulk editor) never mutates settings
// directly. It asks ModuleManager::plan() for a ChangeSet, shows the diff to
// the user, and only after confirmation calls apply(). The same ChangeSet is
// kept so revert() can undo everything with one tap.
//
// Paths: "<module_id>.<setting_id>" or "<module_id>.enabled".
#pragma once

#include <string>
#include <vector>

#include "lumen/json.hpp"

namespace lumen {

struct PathValue {
  std::string path;
  json::Value value;
};

struct Change {
  std::string path;
  json::Value before;  // value when the plan was made (or after earlier ops of the same plan)
  json::Value after;   // normalized (clamped) value that will be stored
};

struct ChangeError {
  std::string path;
  std::string message;
};

struct ChangeSet {
  std::string title;
  std::vector<Change> changes;
  bool empty() const { return changes.empty(); }
};

struct PlanResult {
  ChangeSet changeSet;
  std::vector<ChangeError> errors;
  int unchanged = 0;  // operations that would not change anything
};

}  // namespace lumen
