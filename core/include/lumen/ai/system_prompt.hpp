// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <string>

#include "lumen/module_manager.hpp"

namespace lumen::ai {

// Rules for the model plus a compact index of the modules, so it knows the ids
// without spending a tool call.
std::string buildSystemPrompt(const ModuleManager& modules);

}  // namespace lumen::ai
