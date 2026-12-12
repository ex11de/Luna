// SPDX-License-Identifier: AGPL-3.0-only
// Key codes used by binds and settings.
//
//  * 0 .. 0xFFFF      Android AKEYCODE_* values (hardware / Bluetooth keyboards)
//  * 0x10000 + N      on-screen button N created by the client (virtual buttons)
//  * 0x20000 + N      mouse button N (0 = left, 1 = right, 2 = middle, 3 = back, 4 = forward)
//  * kWheelUp/Down    mouse wheel "buttons" (so Zoom can be bound to the wheel)
//  * kNoKey (-1)      unbound
//
// Names are stable text ("G", "F5", "Space", "Mouse2", "Btn3"...) and are what
// gets written to config files, so reordering codes never breaks saved binds.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lumen {

using KeyCode = std::int32_t;

inline constexpr KeyCode kNoKey = -1;
inline constexpr KeyCode kVirtualButtonBase = 0x10000;
inline constexpr KeyCode kMouseBase = 0x20000;
inline constexpr KeyCode kWheelUp = kMouseBase + 0x100;
inline constexpr KeyCode kWheelDown = kMouseBase + 0x101;

constexpr KeyCode virtualButton(int index) { return kVirtualButtonBase + index; }
constexpr KeyCode mouseButton(int index) { return kMouseBase + index; }
constexpr bool isVirtualButton(KeyCode k) { return k >= kVirtualButtonBase && k < kMouseBase; }
constexpr bool isMouseButton(KeyCode k) { return k >= kMouseBase && k < kMouseBase + 8; }

// Never empty. Unknown codes are written as "Key<code>" and parse back.
std::string keyName(KeyCode key);
// Case-insensitive. Returns nullopt for names that are not understood.
std::optional<KeyCode> keyFromName(std::string_view name);

}  // namespace lumen
