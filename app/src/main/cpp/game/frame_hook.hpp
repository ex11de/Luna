// SPDX-License-Identifier: AGPL-3.0-only
// The overlay inside the game: replaces the game's call to eglSwapBuffers (found by name in the
// game library's own import table) with a function that draws our things over the finished frame,
// then calls the real eglSwapBuffers. Per frame: tick events, zoom, FPS counter, status line.
//
// Rules for code that lives in someone else's render loop:
//  - it never throws into the game and never stops the game from presenting its frame;
//  - it touches OpenGL only on the thread and context that is current in the swap call;
//  - if anything fails the overlay switches itself off and the hook only forwards the call.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#include "lumen/hook/rtti.hpp"

namespace lumen::game {

struct FrameHookConfig {
  std::filesystem::path dataDir;  // profile and settings are kept here
  // A status line in the corner for the first seconds. On a phone without a PC it is the only
  // way to see that the hook works and what the GL context looks like.
  bool showStatus = true;
  float statusSeconds = 25.f;
  std::string versionText = "dev";
};

class FrameHook {
 public:
  // Redirects eglSwapBuffers as imported by `module`. False with a reason in `error`.
  static bool install(const hook::ModuleInfo& module, const FrameHookConfig& config, std::string* error = nullptr);
  // Puts the original pointer back. Needs the GL context current (it releases overlay objects);
  // inside the game this is never called, the hook lives as long as the process.
  static void remove();

  static bool installed();
  static std::uint64_t frames();  // frames that went through the hook
  static bool overlayActive();    // the overlay initialised and has not switched itself off
  static std::string status();    // one line: what works, what failed
};

}  // namespace lumen::game
