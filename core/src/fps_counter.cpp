// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/fps_counter.hpp"

#include <cmath>

namespace lumen {

void FpsCounter::addFrame(double dt) {
  if (!std::isfinite(dt) || dt <= 0.0) return;
  if (dt > kMaxFrameSeconds) {  // a pause, not a frame
    elapsed_ = 0.0;
    frames_ = 0;
    return;
  }
  elapsed_ += dt;
  ++frames_;
  if (elapsed_ < interval_) return;
  fps_ = static_cast<int>(std::lround(frames_ / elapsed_));
  if (fps_ < 1) fps_ = 1;
  frameMs_ = elapsed_ / frames_ * 1000.0;
  elapsed_ = 0.0;
  frames_ = 0;
}

void FpsCounter::reset() {
  elapsed_ = 0.0;
  frames_ = 0;
  fps_ = 0;
  frameMs_ = 0.0;
}

}  // namespace lumen
