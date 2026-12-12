// SPDX-License-Identifier: AGPL-3.0-only
// Owns the Dear ImGui context for the menu: font, OpenGL ES 3 backend, touch input.
// Every method must run on the thread that owns the current GL context.
#pragma once

#include "lumen/events.hpp"

struct ImGuiContext;

namespace lumen::ui {

class ImGuiPlatform {
 public:
  ImGuiPlatform() = default;
  ~ImGuiPlatform() { shutdown(); }
  ImGuiPlatform(const ImGuiPlatform&) = delete;
  ImGuiPlatform& operator=(const ImGuiPlatform&) = delete;

  // Needs a current OpenGL ES 3 context. Safe to call again after shutdown().
  bool init();
  void shutdown();
  bool ready() const { return context_ != nullptr; }

  void newFrame(int width, int height, float dt);
  void render();

  // The first pointer acts as the mouse; other pointers are ignored.
  void touch(const TouchEvent& event);

 private:
  ImGuiContext* context_ = nullptr;
  bool backendReady_ = false;
};

}  // namespace lumen::ui
