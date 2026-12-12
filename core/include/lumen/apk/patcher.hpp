// SPDX-License-Identifier: AGPL-3.0-only
// Patches one APK of the installed game: points the manifest's component factory at the Lumen
// loader, adds the loader dex and extra files (liblumen.so), drops the old signature. Signing is a
// separate step (signApkV2) because every part of the game must be signed with the same key.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "lumen/apk/sign.hpp"
#include "lumen/apk/zip.hpp"

namespace lumen::apk {

constexpr const char* kLoaderFactoryClass = "org.lumen.loader.LumenFactory";

struct PatchOptions {
  // Base APK: set to true (needs the manifest). Splits that only need re-signing leave it false.
  bool patchManifest = false;
  std::string factoryClass = kLoaderFactoryClass;
  std::vector<std::uint8_t> loaderDex;  // added as the next free classesN.dex (only with patchManifest)
  std::vector<NewEntry> files;          // for example lib/arm64-v8a/liblumen.so in the arm64 split
};

struct PatchResult {
  bool ok = false;
  std::string error;
  std::string note;  // what was done, for the log shown to the user
};

// Writes the patched, still unsigned APK to outPath.
PatchResult patchApk(const std::string& inPath, const std::string& outPath, const PatchOptions& options);

// patchApk + signApkV2 in one go (the unsigned file is a temporary next to the output).
PatchResult patchAndSignApk(const std::string& inPath, const std::string& outPath, const PatchOptions& options, const SigningKey& key);

// The name for a new dex: classesN.dex with N one above the highest present ("classes.dex" is 1).
std::string nextDexName(const std::vector<std::string>& entryNames);

}  // namespace lumen::apk
