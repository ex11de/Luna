// SPDX-License-Identifier: AGPL-3.0-only
// Draws the menu with Dear ImGui primitives and turns touches into setting
// changes. All decisions that can be tested without a GPU live in
// core/include/lumen/ui; this class only draws and reads the pointer.
#pragma once

#include <functional>
#include <memory>

#include "lumen/ai/ai_settings.hpp"
#include "lumen/ai/session.hpp"
#include "lumen/module_manager.hpp"
#include "lumen/text_input.hpp"
#include "lumen/ui/menu_module.hpp"
#include "lumen/ui/menu_state.hpp"

namespace lumen::ui {

struct FrameInfo {
  int width = 0;       // framebuffer, pixels
  int height = 0;
  float density = 1.f; // pixels per dp
  float dt = 0.016f;   // seconds
};

// Everything the assistant window needs, without the platform details behind it.
struct AiUi {
  ai::AiSession* session = nullptr;
  ai::AiSettings* settings = nullptr;
  std::function<bool()> hasKey;                      // is an API key stored?
  std::function<bool(const std::string&)> saveKey;   // store (encrypted); false on failure
  std::function<void()> removeKey;
  std::function<void()> settingsChanged;             // persist settings + reconfigure the session
};

class MenuView {
 public:
  // Registers a KeyEvent handler (priority 1000) for "press a key to bind".
  MenuView(ModuleManager& modules, MenuModule& settings);
  ~MenuView();
  MenuView(const MenuView&) = delete;
  MenuView& operator=(const MenuView&) = delete;

  MenuState& state();

  // Optional services. Without them the "AI" button is hidden and text settings stay read-only.
  void setAi(AiUi ui);
  void setTextInput(TextInputProvider* input);

  // Called when something worth saving changed (tab, expanded card, launcher position).
  void setStateChangedCallback(std::function<void()> callback);

  // Call between ImGui::NewFrame() and ImGui::Render(). `status` is the small
  // pill next to the title ("ready", "demo", ...).
  void frame(const FrameInfo& info, const char* status);

  // True while the menu is open or the launcher button is being touched: the
  // game must not receive that touch.
  bool wantsTouch() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace lumen::ui
