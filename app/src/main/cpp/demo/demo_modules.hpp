// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "lumen/module_manager.hpp"

namespace lumen::demo {

// UI PREVIEW ONLY. Registers modules that carry the intended settings of the
// planned features (ids and value ranges are the future config format) but have
// no game behavior yet: that arrives with the hooks in stages 7-10, where these
// definitions move into the real module classes.
void registerDemoModules(ModuleManager& modules);

}  // namespace lumen::demo
