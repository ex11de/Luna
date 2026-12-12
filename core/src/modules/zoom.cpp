// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/modules/zoom.hpp"

#include <algorithm>
#include <cmath>

#include "lumen/input.hpp"

namespace lumen {

namespace {
constexpr float kWheelStep = 1.12f;   // one wheel notch changes the level by 12 %
constexpr float kMaxTickSeconds = 0.25f;  // longer frames (pauses) must not make the zoom jump
constexpr int kModeHold = 0;
constexpr int kModeToggle = 1;
}  // namespace

ZoomModule::ZoomModule() : Module("zoom", "Zoom", Category::Utility, "Magnifies the picture while a key is held") {
  key_ = &addKey("key", "Zoom key", keyFromName("c").value_or(kNoKey));
  mode_ = &addChoice("mode", "Key mode", {"Hold", "Toggle"}, kModeHold);
  level_ = &addFloat("level", "Zoom level", 4.0f, 1.5f, 10.0f, 0.1f);
  smooth_ = &addBool("smooth", "Smooth zoom", true);
  smoothness_ = &addFloat("smoothness", "Smoothness", 6.0f, 1.0f, 12.0f, 0.5f);
  smoothness_->showIf([s = smooth_] { return s->asBool(); });
  wheel_ = &addBool("wheel", "Change level with the wheel", true);
}

ZoomRect ZoomModule::sourceRect() const {
  const float f = std::max(factor_, 1.f);
  const float size = 1.f / f;
  const float origin = (1.f - size) * 0.5f;
  return ZoomRect{origin, origin, size, size};
}

void ZoomModule::onEnable() {
  active_ = false;
  factor_ = 1.f;
  listen<KeyEvent>([this](KeyEvent& e) { onKey(e); });
  listen<ScrollEvent>([this](ScrollEvent& e) { onScroll(e); });
  listen<TickEvent>([this](TickEvent& e) { onTick(e); });
}

void ZoomModule::onDisable() {
  active_ = false;
  factor_ = 1.f;  // a disabled module gets no ticks, so it cannot animate back: show the normal picture at once
}

void ZoomModule::onKey(KeyEvent& e) {
  if (e.cancelled) return;  // somebody else (for example "press a key to bind") already took this key
  const KeyCode key = key_->asKey();
  if (key == kNoKey || e.key != key) return;
  // A wheel notch has no "release", so wheel keys always toggle.
  const bool wheelKey = key == kWheelUp || key == kWheelDown;
  if (wheelKey || mode_->choiceIndex() == kModeToggle) {
    if (e.down && !e.repeat) active_ = !active_;
  } else {
    active_ = e.down;  // key repeat keeps it on; release turns it off
  }
  e.cancelled = true;  // the game must not also react to the zoom key
}

void ZoomModule::onScroll(ScrollEvent& e) {
  if (e.cancelled || !active_ || !wheel_->asBool() || !std::isfinite(e.dy) || e.dy == 0.f) return;
  level_->setFloat(level_->asFloat() * std::pow(kWheelStep, e.dy));  // clamped by the setting; saved with the profile
  e.cancelled = true;  // do not also scroll the hotbar
}

void ZoomModule::onTick(TickEvent& e) {
  const float target = active_ ? level_->asFloat() : 1.f;
  if (!smooth_->asBool()) {
    factor_ = target;
    return;
  }
  if (!std::isfinite(e.dt) || e.dt <= 0.f) return;
  const float dt = std::min(e.dt, kMaxTickSeconds);
  // Move in log space: zooming 1x->4x then feels as even as 4x->16x, and the result does not
  // depend on the frame rate (two half steps equal one whole step).
  const float k = 1.f - std::exp(-smoothness_->asFloat() * dt);
  const float now = std::log(std::max(factor_, 1.f));
  const float goal = std::log(target);
  factor_ = std::exp(now + (goal - now) * k);
  if (std::fabs(factor_ - target) < 0.002f) factor_ = target;
}

}  // namespace lumen
