// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/pack/png.hpp"

#include <cstring>

#include "lumen/pack/checksum.hpp"

namespace lumen::pack {

namespace {

constexpr std::uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

std::uint32_t be32(const std::uint8_t* p) {
  return (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) |
         (static_cast<std::uint32_t>(p[2]) << 8) | static_cast<std::uint32_t>(p[3]);
}

void putBe32(std::vector<std::uint8_t>& out, std::uint32_t v) {
  for (int i = 3; i >= 0; --i) out.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF));
}

std::optional<PngInfo> fail(std::string* error, const char* message) {
  if (error) *error = message;
  return std::nullopt;
}

bool validCombo(std::uint8_t colorType, std::uint8_t depth) {
  switch (colorType) {
    case 0: return depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16;
    case 2: return depth == 8 || depth == 16;
    case 3: return depth == 1 || depth == 2 || depth == 4 || depth == 8;
    case 4: return depth == 8 || depth == 16;
    case 6: return depth == 8 || depth == 16;
    default: return false;
  }
}

void appendChunk(std::vector<std::uint8_t>& out, const char type[4], const std::vector<std::uint8_t>& body) {
  putBe32(out, static_cast<std::uint32_t>(body.size()));
  const std::size_t typeStart = out.size();
  out.insert(out.end(), type, type + 4);
  out.insert(out.end(), body.begin(), body.end());
  putBe32(out, crc32(out.data() + typeStart, 4 + body.size()));
}

}  // namespace

std::optional<PngInfo> inspectPng(const std::uint8_t* data, std::size_t size, std::string* error) {
  if (!data || size < 8 + 25 + 12) return fail(error, "file is too small to be a PNG");
  if (std::memcmp(data, kSignature, 8) != 0) return fail(error, "not a PNG file (bad signature)");

  PngInfo info;
  bool sawIhdr = false, sawPlte = false, sawIdat = false, sawIend = false;
  std::size_t pos = 8;
  int chunks = 0;
  while (pos < size) {
    if (sawIend) return fail(error, "data after the end of the PNG");
    if (size - pos < 12) return fail(error, "truncated PNG chunk");
    const std::uint32_t length = be32(data + pos);
    if (length > size - pos - 12) return fail(error, "truncated PNG chunk");
    const std::uint8_t* type = data + pos + 4;
    const std::uint8_t* body = data + pos + 8;
    std::uint32_t crc = crc32(type, 4);
    crc = crc32(body, length, crc);
    if (crc != be32(body + length)) return fail(error, "PNG chunk checksum mismatch (file is damaged)");
    if (++chunks > 100000) return fail(error, "too many PNG chunks");

    if (!sawIhdr) {
      if (std::memcmp(type, "IHDR", 4) != 0 || length != 13) return fail(error, "PNG does not start with IHDR");
      info.width = be32(body);
      info.height = be32(body + 4);
      info.bitDepth = body[8];
      info.colorType = body[9];
      if (info.width == 0 || info.height == 0) return fail(error, "PNG has zero size");
      if (info.width > kMaxPngDimension || info.height > kMaxPngDimension) return fail(error, "PNG is too large");
      if (!validCombo(info.colorType, info.bitDepth)) return fail(error, "unsupported PNG color format");
      if (body[10] != 0 || body[11] != 0 || body[12] > 1) return fail(error, "unsupported PNG options");
      sawIhdr = true;
    } else if (std::memcmp(type, "IHDR", 4) == 0) {
      return fail(error, "duplicate IHDR chunk");
    } else if (std::memcmp(type, "PLTE", 4) == 0) {
      sawPlte = true;
    } else if (std::memcmp(type, "IDAT", 4) == 0) {
      sawIdat = true;
    } else if (std::memcmp(type, "IEND", 4) == 0) {
      if (length != 0) return fail(error, "invalid IEND chunk");
      sawIend = true;
    }
    pos += 12 + length;
  }
  if (!sawIhdr) return fail(error, "PNG has no header");
  if (info.colorType == 3 && !sawPlte) return fail(error, "palette PNG without a palette");
  if (!sawIdat) return fail(error, "PNG has no image data");
  if (!sawIend) return fail(error, "PNG is cut off (no end marker)");
  return info;
}

std::vector<std::uint8_t> encodePngRgba(std::uint32_t width, std::uint32_t height,
                                        const std::vector<std::uint8_t>& rgba) {
  if (width == 0 || height == 0 || width > 4096 || height > 4096) return {};
  if (rgba.size() != static_cast<std::size_t>(width) * height * 4) return {};

  // scanlines, each prefixed with filter type 0 (none)
  std::vector<std::uint8_t> raw;
  raw.reserve(static_cast<std::size_t>(height) * (1 + width * 4));
  for (std::uint32_t y = 0; y < height; ++y) {
    raw.push_back(0);
    const std::uint8_t* row = rgba.data() + static_cast<std::size_t>(y) * width * 4;
    raw.insert(raw.end(), row, row + static_cast<std::size_t>(width) * 4);
  }

  // zlib stream made of stored (uncompressed) deflate blocks
  std::vector<std::uint8_t> z = {0x78, 0x01};
  std::size_t offset = 0;
  do {
    const std::size_t n = std::min<std::size_t>(65535, raw.size() - offset);
    const bool last = offset + n >= raw.size();
    z.push_back(last ? 1 : 0);
    z.push_back(static_cast<std::uint8_t>(n & 0xFF));
    z.push_back(static_cast<std::uint8_t>((n >> 8) & 0xFF));
    z.push_back(static_cast<std::uint8_t>(~n & 0xFF));
    z.push_back(static_cast<std::uint8_t>((~n >> 8) & 0xFF));
    z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(offset),
             raw.begin() + static_cast<std::ptrdiff_t>(offset + n));
    offset += n;
  } while (offset < raw.size());
  putBe32(z, adler32(raw.data(), raw.size()));

  std::vector<std::uint8_t> out(kSignature, kSignature + 8);
  std::vector<std::uint8_t> ihdr;
  putBe32(ihdr, width);
  putBe32(ihdr, height);
  ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});  // 8-bit RGBA, deflate, adaptive filter, no interlace
  appendChunk(out, "IHDR", ihdr);
  appendChunk(out, "IDAT", z);
  appendChunk(out, "IEND", {});
  return out;
}

}  // namespace lumen::pack
