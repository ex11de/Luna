// SPDX-License-Identifier: AGPL-3.0-only
// The function-calling interface offered to the model.
//
//   read-only : get_client_state, list_binds
//   proposing : propose_changes, propose_bind, propose_remove_bind
//
// "Proposing" tools only add to the pending AiPlan; nothing is applied until
// the user confirms. Tool results are plain JSON text for the model.
#pragma once

#include <string>
#include <vector>

#include "lumen/ai/plan.hpp"
#include "lumen/binds.hpp"
#include "lumen/json.hpp"
#include "lumen/module_manager.hpp"

namespace lumen::ai {

struct ToolDef {
  std::string name;
  std::string description;
  json::Value inputSchema;  // JSON Schema object
  bool mutating = false;    // true: proposes a change (never applies it)
};

const std::vector<ToolDef>& toolDefinitions();

struct ToolContext {
  ModuleManager& modules;
  BindManager& binds;
  AiPlan& plan;  // the proposal being built during this turn
};

struct ToolResult {
  std::string content;  // JSON text (or a plain error sentence)
  bool isError = false;
};

inline constexpr std::size_t kMaxPlanOperations = 100;
inline constexpr std::size_t kMaxPlanBindEdits = 10;

ToolResult executeTool(ToolContext& ctx, const std::string& name, const json::Value& input);

}  // namespace lumen::ai
