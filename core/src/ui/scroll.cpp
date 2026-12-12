// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/ui/scroll.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::ui {

namespace {
constexpr float kMaxVelocity = 8000.f;  // px/s
constexpr float kMinFling = 80.f;       // slower releases do not fling
constexpr float kFriction = 3.5f;       // 1/s, exponential decay of the fling
constexpr float kSpringRate = 16.f;     // 1/s, pull back from overscroll
constexpr float kRubber = 0.04f;        // resistance per px of overscroll
}  // namespace

void KineticScroll::setBounds(float contentHeight, float viewHeight) {
  maxOffset_ = std::max(0.f, contentHeight - viewHeight);
}

float KineticScroll::overscroll() const {
  if (offset_ < 0.f) return -offset_;
  if (offset_ > maxOffset_) return offset_ - maxOffset_;
  return 0.f;
}

void KineticScroll::beginDrag() {
  dragging_ = true;
  velocity_ = 0.f;
}

void KineticScroll::drag(float fingerDy, float dt) {
  if (!dragging_) beginDrag();
  const float startOffset = offset_;
  float delta = -fingerDy;  // movement of the content offset still to apply

  // 1) coming back from an overscroll: no resistance until the edge is reached
  if (offset_ < 0.f && delta > 0.f) {
    const float back = std::min(delta, -offset_);
    offset_ += back;
    delta -= back;
  } else if (offset_ > maxOffset_ && delta < 0.f) {
    const float back = std::min(-delta, offset_ - maxOffset_);
    offset_ -= back;
    delta += back;
  }
  // 2) the part that still fits inside the bounds moves the content 1:1
  if (delta < 0.f && offset_ > 0.f) {
    const float inside = std::min(offset_, -delta);
    offset_ -= inside;
    delta += inside;
  } else if (delta > 0.f && offset_ < maxOffset_) {
    const float inside = std::min(maxOffset_ - offset_, delta);
    offset_ += inside;
    delta -= inside;
  }
  // 3) whatever is left pushes further past the edge: rubber-band resistance,
  //    based on the average overscroll during this movement
  if (delta != 0.f) offset_ += delta / (1.f + (overscroll() + std::fabs(delta) * 0.5f) * kRubber);

  // velocity follows the real movement of the content, low-passed against jitter
  if (dt > 1e-4f) velocity_ = velocity_ * 0.6f + ((offset_ - startOffset) / dt) * 0.4f;
}

void KineticScroll::endDrag() {
  dragging_ = false;
  if (std::fabs(velocity_) < kMinFling) velocity_ = 0.f;
  velocity_ = std::clamp(velocity_, -kMaxVelocity, kMaxVelocity);
}

void KineticScroll::update(float dt) {
  if (dragging_ || dt <= 0.f) return;
  if (offset_ < 0.f || offset_ > maxOffset_) {
    const float target = offset_ < 0.f ? 0.f : maxOffset_;
    offset_ += (target - offset_) * (1.f - std::exp(-kSpringRate * dt));
    velocity_ = 0.f;  // momentum into the edge is absorbed
    if (std::fabs(target - offset_) < 0.25f) offset_ = target;
    return;
  }
  if (velocity_ == 0.f) return;
  offset_ += velocity_ * dt;
  velocity_ *= std::exp(-kFriction * dt);
  if (std::fabs(velocity_) < 8.f) velocity_ = 0.f;
}

void KineticScroll::scrollTo(float offset) {
  offset_ = std::clamp(offset, 0.f, maxOffset_);
  velocity_ = 0.f;
}

}  // namespace lumen::ui
