// SPDX-License-Identifier: AGPL-3.0-only
// ZIP/APK repacking. The patcher must change a few files of an APK and leave the rest alone: the
// 340 MB game library is copied as stored bytes (never inflated or recompressed). Stored files
// (resources.arsc, native libraries) are re-aligned the way zipalign does, because everything
// after a changed entry moves. ZIP64 is not supported (the APK parts here are far below 4 GB).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace lumen::apk {

struct NewEntry {
  std::string name;
  std::vector<std::uint8_t> data;
  bool store = false;        // true: keep the bytes uncompressed (native libraries, dex for fast loading)
  std::uint32_t align = 0;   // for stored data: alignment of the first data byte (0 = none)
};

struct RepackPlan {
  std::vector<std::string> drop;      // exact entry names to remove
  bool dropSignatureFiles = true;     // META-INF/MANIFEST.MF and *.SF *.RSA *.DSA *.EC (the old v1 signature)
  std::vector<NewEntry> put;          // replaces the entry of the same name, otherwise appended at the end
};

struct ZipResult {
  bool ok = false;
  std::string error;
};

// Writes `outPath` = `inPath` with the plan applied. The original APK signing block is not copied
// (the contents changed, it would not be valid anyway). Nothing is written if reading fails early.
ZipResult repackZip(const std::string& inPath, const std::string& outPath, const RepackPlan& plan);

// Reads one entry completely (inflated if it is compressed).
ZipResult readZipEntry(const std::string& zipPath, const std::string& name, std::vector<std::uint8_t>& data);

// Names of all entries in file order.
ZipResult listZip(const std::string& zipPath, std::vector<std::string>& names);

}  // namespace lumen::apk
