// SPDX-License-Identifier: AGPL-3.0-only
// Events dispatched through EventBus. Plain aggregates, so they can be built
// with designated initializers: KeyEvent{.key = k, .down = true}.
// Events with a `cancelled` flag let a handler ask the producer (the game hook)
// to swallow the original input / action.
#pragma once

#include <cstdint>
#include <string>

#include "lumen/input.hpp"

namespace lumen {

class Module;
class Setting;

// Once per rendered frame, before the UI is drawn. dt in seconds.
struct TickEvent {
  float dt = 0.f;
  std::uint64_t frame = 0;
};

// HUD / overlay drawing pass. Size is the framebuffer size in pixels.
struct RenderEvent {
  int width = 0;
  int height = 0;
  float dt = 0.f;
};

struct KeyEvent {
  KeyCode key = kNoKey;
  bool down = false;
  bool repeat = false;
  bool cancelled = false;
};

struct ScrollEvent {
  float dx = 0.f;
  float dy = 0.f;
  bool cancelled = false;
};

struct TouchEvent {
  enum class Action { Down, Move, Up, Cancel };
  int pointerId = 0;
  Action action = Action::Down;
  float x = 0.f;  // pixels
  float y = 0.f;
  bool cancelled = false;
};

// Outgoing chat message / command, before the game sends it.
struct ChatSendEvent {
  std::string message;
  bool cancelled = false;
};

struct ModuleToggleEvent {
  Module* module = nullptr;
  bool enabled = false;
};

struct SettingChangedEvent {
  Module* module = nullptr;
  Setting* setting = nullptr;
};

}  // namespace lumen
