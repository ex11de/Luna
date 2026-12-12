// SPDX-License-Identifier: AGPL-3.0-only
// Digital zoom on the finished picture: copies the current frame into a texture and draws the
// middle part of it over the whole screen. It knows nothing about the game, so it works with any
// frame (the demo's test pattern now, the game's picture once eglSwapBuffers is hooked).
// All methods must run on the thread that owns the current OpenGL ES 3 context. The GL state the
// pass touches is saved and restored, so it is safe to call from inside someone else's frame.
#pragma once

#include "lumen/modules/zoom.hpp"

namespace lumen::render {

class ZoomPass {
 public:
  ZoomPass() = default;
  ~ZoomPass() { shutdown(); }
  ZoomPass(const ZoomPass&) = delete;
  ZoomPass& operator=(const ZoomPass&) = delete;

  // Needs a current context. Safe to call again after shutdown() (a new context needs it).
  bool init();
  void shutdown();
  bool ready() const { return program_ != 0; }

  // `width` x `height`: size of the framebuffer being presented. Does nothing when the rectangle
  // is the whole frame (zoom off), so it is free to call every frame.
  void apply(int width, int height, const ZoomRect& source);

 private:
  unsigned program_ = 0;
  unsigned texture_ = 0;
  int rectLocation_ = -1;
  int textureLocation_ = -1;
  int textureWidth_ = 0;
  int textureHeight_ = 0;
  bool errorLogged_ = false;
};

}  // namespace lumen::render
