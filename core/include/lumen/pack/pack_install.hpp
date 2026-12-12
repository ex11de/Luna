// SPDX-License-Identifier: AGPL-3.0-only
// Puts a built pack where Minecraft Bedrock looks for it and activates it.
//
//   <com.mojang>/resource_packs/<folder>/...             the pack, unpacked
//   <com.mojang>/minecraftpe/global_resource_packs.json  list of globally active packs
//
// Because the client runs inside the game's own process it can write to the
// game's own data directory (Android/data/<game package>/files/games/com.mojang)
// without any storage permission. SAF is only needed to READ the PNG files the
// user picks.
//
// Unverified for 26.60.x: the global_resource_packs.json format and where in its
// list a pack gets the highest priority. The pack is appended at the end.
#pragma once

#include <array>
#include <filesystem>
#include <string>
#include <string_view>

#include "lumen/pack/pack_builder.hpp"

namespace lumen::pack {

struct InstallOptions {
  bool activate = true;  // add the pack to global_resource_packs.json
};

struct InstallResult {
  bool ok = false;
  std::string message;
  std::filesystem::path packFolder;
  std::filesystem::path mcpackPath;  // copy for sharing (empty if exportDir was empty)
  bool activated = false;
};

// Letters, digits, '_' and '-' only: safe to join to a directory.
bool isSafeFolderName(std::string_view name);

// 1.0.0 for a new pack, otherwise the installed version with the last number + 1.
// The game keeps a cached copy while uuid and version are unchanged.
std::array<int, 3> nextPackVersion(const std::filesystem::path& comMojang, std::string_view packId);

// Replaces any older copy of the same pack (same uuid), writes the files, writes
// <exportDir>/<folder>.mcpack (when exportDir is not empty) and activates the pack.
InstallResult installPack(const PackResult& pack, const std::filesystem::path& comMojang,
                          const std::filesystem::path& exportDir, const InstallOptions& options = {});

// Removes the pack folder(s) with this uuid and its entry in global_resource_packs.json.
bool removePack(const std::filesystem::path& comMojang, std::string_view packId);

}  // namespace lumen::pack
