// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/ui/anim.hpp"

#include <cmath>

namespace lumen::ui {

float easeOutCubic(float t) {
  const float u = 1.f - clamp01(t);
  return 1.f - u * u * u;
}

float easeInOutCubic(float t) {
  t = clamp01(t);
  if (t < 0.5f) return 4.f * t * t * t;
  const float u = -2.f * t + 2.f;
  return 1.f - u * u * u / 2.f;
}

float approach(float current, float target, float rate, float dt) {
  if (dt <= 0.f || rate <= 0.f) return current;
  const float k = 1.f - std::exp(-rate * dt);
  float v = current + (target - current) * k;
  if (std::fabs(target - v) < 1e-3f) v = target;  // settle exactly, no endless tail
  return v;
}

std::uint32_t hashId(std::string_view text) {
  std::uint32_t h = 2166136261u;
  for (unsigned char c : text) {
    h ^= c;
    h *= 16777619u;
  }
  return h;
}

void Animator::beginFrame() {
  for (auto& kv : channels_) kv.second.touched = false;
}

void Animator::endFrame() {
  for (auto it = channels_.begin(); it != channels_.end();) {
    if (!it->second.touched) it = channels_.erase(it);
    else ++it;
  }
}

float Animator::animateFrom(std::uint32_t id, float initial, float target, float rate, float dt) {
  auto it = channels_.find(id);
  if (it == channels_.end()) it = channels_.emplace(id, Channel{enabled_ ? initial : target, false}).first;
  Channel& c = it->second;
  c.touched = true;
  c.value = enabled_ ? approach(c.value, target, rate * speed_, dt) : target;
  return c.value;
}

}  // namespace lumen::ui
