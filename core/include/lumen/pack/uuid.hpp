// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace lumen::pack {

// "xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx" (lower case) with the version and
// variant bits of a random (v4) UUID.
std::string uuidFromWords(std::uint64_t high, std::uint64_t low);
std::string randomUuid();
// Stable id derived from text: the same (salt, name) always gives the same
// UUID, so regenerating a pack updates it in place instead of piling up copies.
std::string uuidFromName(std::string_view salt, std::string_view name);
bool isUuid(std::string_view text);

}  // namespace lumen::pack
