// SPDX-License-Identifier: AGPL-3.0-only
// The texture "slots" a user can fill: each maps to a file path inside a
// Bedrock resource pack.
//
// NOTE: the paths follow the vanilla Bedrock pack layout as I know it
// (textures/items, textures/blocks, textures/models/armor). They have not been
// checked against 26.60.x. A wrong path is harmless: the game just ignores the
// file, so the texture is not replaced.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::pack {

enum class SlotKind {
  Square,  // items and blocks: width == height, 8..1024
  Armor,   // armor on the player: width == 2 * height, 64..2048
};

struct Slot {
  std::string id;     // stable id, e.g. "sword_diamond"
  std::string label;  // shown in the menu
  std::string group;  // "Swords", "Blocks", ...
  std::string path;   // path inside the pack
  SlotKind kind = SlotKind::Square;
};

const std::vector<Slot>& slotCatalog();
const Slot* findSlot(std::string_view id);
// Explains the rule in `why` when the size is rejected.
bool dimensionsOk(SlotKind kind, std::uint32_t width, std::uint32_t height, std::string* why = nullptr);

}  // namespace lumen::pack
