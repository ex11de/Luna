// SPDX-License-Identifier: AGPL-3.0-only
// FPS counter. The module measures; the app draws the text (app/.../ui/hud_view.cpp) from
// text() and the settings (scale, color, background, shadow).
#pragma once

#include <string>

#include "lumen/fps_counter.hpp"
#include "lumen/module.hpp"

namespace lumen {

class FpsHudModule : public Module {
 public:
  FpsHudModule();

  // "144 FPS", or "-- FPS" until the first measurement is ready.
  std::string text() const;
  int fps() const { return counter_.fps(); }
  const FpsCounter& counter() const { return counter_; }

 protected:
  void onEnable() override;

 private:
  FpsCounter counter_;
};

}  // namespace lumen
