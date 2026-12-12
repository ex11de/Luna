// SPDX-License-Identifier: AGPL-3.0-only
// PNG validation and a tiny encoder (for the generated pack icon).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::pack {

struct PngInfo {
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint8_t bitDepth = 0;
  std::uint8_t colorType = 0;
};

inline constexpr std::uint32_t kMaxPngDimension = 8192;

// Walks every chunk and verifies signature, IHDR, per-chunk CRC, PLTE for
// palette images, at least one IDAT and a final IEND. Does not decode pixels.
// A broken file is reported here instead of making the game ignore the pack.
std::optional<PngInfo> inspectPng(const std::uint8_t* data, std::size_t size, std::string* error = nullptr);
inline std::optional<PngInfo> inspectPng(const std::vector<std::uint8_t>& bytes, std::string* error = nullptr) {
  return inspectPng(bytes.data(), bytes.size(), error);
}

// 8-bit RGBA, uncompressed (stored deflate blocks). Returns an empty vector for
// invalid arguments. Size is fine for icons; do not use it for large images.
std::vector<std::uint8_t> encodePngRgba(std::uint32_t width, std::uint32_t height,
                                        const std::vector<std::uint8_t>& rgba);

}  // namespace lumen::pack
