// SPDX-License-Identifier: AGPL-3.0-only
// Minimal ZIP writer (stored, no compression) for .mcpack files. Minecraft only
// needs a valid zip with manifest.json at its root; PNG files are already
// compressed, so storing them costs almost nothing.
#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::pack {

// Relative, forward slashes, no "..", no empty segments, no control characters.
bool isSafeArchivePath(std::string_view path);

class ZipWriter {
 public:
  // Fails (returns false, fills `error`) for unsafe or duplicate paths and when
  // the archive would exceed the classic ZIP limits (65535 entries, 4 GiB).
  bool add(const std::string& path, const std::vector<std::uint8_t>& data, std::string* error = nullptr);
  bool add(const std::string& path, std::string_view text, std::string* error = nullptr);

  std::size_t count() const { return entries_.size(); }
  // Archive bytes (local entries + central directory). Can be called repeatedly.
  std::vector<std::uint8_t> finish() const;

 private:
  struct Entry {
    std::string path;
    std::uint32_t crc = 0;
    std::uint32_t size = 0;
    std::uint32_t offset = 0;
  };
  std::vector<std::uint8_t> body_;
  std::vector<Entry> entries_;
  std::set<std::string> names_;
};

}  // namespace lumen::pack
