// SPDX-License-Identifier: AGPL-3.0-only
// Turns "slot -> PNG" choices into a Bedrock resource pack: manifest.json with
// stable UUIDs, pack_icon.png, textures at the right paths, and a .mcpack zip.
// Pure in-memory work: nothing here touches the disk (see pack_install.hpp).
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::pack {

struct PackAsset {
  std::string slotId;
  std::vector<std::uint8_t> png;
};

struct PackSpec {
  std::string name;         // shown in the game, 1..96 bytes
  std::string description;  // optional, up to 160 bytes
  std::vector<PackAsset> assets;
  std::array<int, 3> version{1, 0, 0};            // bump on every rebuild, or the game keeps the old copy
  std::array<int, 3> minEngineVersion{1, 16, 0};  // low on purpose: newer games accept it too
};

struct PackIssue {
  std::string slotId;  // empty for problems of the pack as a whole
  std::string message;
};

struct PackFile {
  std::string path;
  std::vector<std::uint8_t> data;
};

struct PackResult {
  bool ok = false;  // true only when there are no issues
  std::vector<PackIssue> issues;
  std::string packId;      // manifest header uuid
  std::string moduleId;    // manifest module uuid
  std::string folderName;  // folder inside resource_packs
  std::array<int, 3> version{1, 0, 0};
  std::vector<PackFile> files;          // manifest.json, pack_icon.png, textures (sorted by path)
  std::vector<std::uint8_t> mcpack;     // the same files as a zip
};

// The header UUID is derived from the pack name, so rebuilding a pack with the
// same name replaces it instead of adding a second copy.
std::string packIdForName(std::string_view name);

PackResult buildPack(const PackSpec& spec);

}  // namespace lumen::pack
