// SPDX-License-Identifier: AGPL-3.0-only
// Zoom: magnifies the picture while a key is held (or toggled). The module only decides HOW MUCH
// to magnify; the renderer (app/.../render/zoom_pass.cpp) reads sourceRect() and draws that part of
// the frame over the whole screen. Because it works on the finished picture it needs no knowledge
// of the game. The game's own HUD is magnified together with the picture.
#pragma once

#include "lumen/module.hpp"

namespace lumen {

// The part of the frame that should fill the screen. Normalized (0..1), origin top-left.
struct ZoomRect {
  float x = 0.f;
  float y = 0.f;
  float w = 1.f;
  float h = 1.f;
};

class ZoomModule : public Module {
 public:
  ZoomModule();

  // Current magnification: 1 = off. Changes smoothly while it follows the target.
  float factor() const { return factor_; }
  bool zooming() const { return factor_ > 1.001f; }
  // Key is held / toggled on right now (the target, not the animated state).
  bool active() const { return active_; }
  ZoomRect sourceRect() const;

 protected:
  void onEnable() override;
  void onDisable() override;

 private:
  void onKey(KeyEvent& e);
  void onScroll(ScrollEvent& e);
  void onTick(TickEvent& e);

  Setting* key_ = nullptr;
  Setting* mode_ = nullptr;
  Setting* level_ = nullptr;
  Setting* smooth_ = nullptr;
  Setting* smoothness_ = nullptr;
  Setting* wheel_ = nullptr;
  bool active_ = false;
  float factor_ = 1.f;
};

}  // namespace lumen
