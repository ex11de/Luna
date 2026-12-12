// SPDX-License-Identifier: AGPL-3.0-only
// Animation helpers for the menu. Pure logic, no rendering dependencies.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <unordered_map>

namespace lumen::ui {

inline float clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }

float easeOutCubic(float t);
float easeInOutCubic(float t);

// Frame-rate independent exponential smoothing: after 1/rate seconds about 63%
// of the remaining distance is covered, whatever the frame time is.
float approach(float current, float target, float rate, float dt);

// FNV-1a, 32 bit. Turns widget names into animation channel ids.
std::uint32_t hashId(std::string_view text);

// Named float channels ("this toggle's knob position", "that card's height").
// Call beginFrame()/endFrame() around the UI pass: channels that were not
// touched in a frame are dropped, so removed widgets do not leak memory.
class Animator {
 public:
  void setEnabled(bool on) { enabled_ = on; }  // off: values jump to their target
  bool enabled() const { return enabled_; }
  void setSpeed(float speed) { speed_ = speed > 0.05f ? speed : 0.05f; }

  void beginFrame();
  void endFrame();

  // A new channel starts at `target`, so freshly shown widgets do not slide in.
  float animate(std::uint32_t id, float target, float rate, float dt) {
    return animateFrom(id, target, target, rate, dt);
  }
  // A new channel starts at `initial` and moves towards `target`.
  float animateFrom(std::uint32_t id, float initial, float target, float rate, float dt);

  bool has(std::uint32_t id) const { return channels_.count(id) != 0; }
  std::size_t size() const { return channels_.size(); }

 private:
  struct Channel {
    float value = 0.f;
    bool touched = false;
  };
  std::unordered_map<std::uint32_t, Channel> channels_;
  bool enabled_ = true;
  float speed_ = 1.f;
};

}  // namespace lumen::ui
