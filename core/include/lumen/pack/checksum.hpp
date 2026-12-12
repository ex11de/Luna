// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <cstddef>
#include <cstdint>

namespace lumen::pack {

// CRC-32 (IEEE 802.3, as used by ZIP and PNG). Pass the previous result as
// `seed` to continue over several buffers; start with 0.
std::uint32_t crc32(const std::uint8_t* data, std::size_t size, std::uint32_t seed = 0);

// Adler-32 (zlib trailer).
std::uint32_t adler32(const std::uint8_t* data, std::size_t size);

}  // namespace lumen::pack
