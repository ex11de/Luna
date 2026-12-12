// SPDX-License-Identifier: AGPL-3.0-only
// Small file helpers shared by the config and the resource-pack installer.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace lumen {

enum class ReadStatus { Ok, Missing, TooBig, Error };

// Reads a whole file; refuses files larger than `maxBytes`.
ReadStatus readFile(const std::filesystem::path& path, std::string& out, std::uintmax_t maxBytes = 4u * 1024u * 1024u);

// temp file + fsync + rename: readers only ever see the old or the new content.
bool writeFileAtomic(const std::filesystem::path& path, const void* data, std::size_t size);
bool writeFileAtomic(const std::filesystem::path& path, const std::string& text);
bool writeFileAtomic(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes);

}  // namespace lumen
