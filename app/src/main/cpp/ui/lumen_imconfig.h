// SPDX-License-Identifier: AGPL-3.0-only
// Dear ImGui build configuration (selected with IMGUI_USER_CONFIG).
// ImGui runs inside the game's process: an assert must never abort the game.
#pragma once

#define IM_ASSERT(_EXPR) ((void)(_EXPR))
#define IMGUI_DISABLE_DEMO_WINDOWS
#define IMGUI_DISABLE_DEBUG_TOOLS
#define IMGUI_DISABLE_OBSOLETE_FUNCTIONS
