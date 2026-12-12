// SPDX-License-Identifier: AGPL-3.0-only
// Touch scrolling with momentum and rubber-band overscroll.
//
// Offsets are in pixels, 0 = top. Feed it with the finger movement while the
// finger is down, call update() every frame otherwise.
#pragma once

namespace lumen::ui {

class KineticScroll {
 public:
  void setBounds(float contentHeight, float viewHeight);
  float maxOffset() const { return maxOffset_; }

  void beginDrag();                 // finger down: stops any momentum
  void drag(float fingerDy, float dt);  // finger moved down by fingerDy px => content follows
  void endDrag();                   // finger up: starts the fling
  void update(float dt);            // momentum, friction, spring back

  void scrollTo(float offset);      // instant, clamped, stops momentum

  float offset() const { return offset_; }  // may leave [0, max] a little while overscrolling
  bool dragging() const { return dragging_; }
  bool moving() const { return dragging_ || velocity_ != 0.f || offset_ < 0.f || offset_ > maxOffset_; }
  float velocity() const { return velocity_; }

 private:
  float overscroll() const;
  float offset_ = 0.f;
  float velocity_ = 0.f;  // px/s in offset space
  float maxOffset_ = 0.f;
  bool dragging_ = false;
};

}  // namespace lumen::ui
