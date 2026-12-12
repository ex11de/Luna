// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/pack/zip_writer.hpp"

#include "lumen/pack/checksum.hpp"

namespace lumen::pack {

namespace {

constexpr std::uint16_t kFlagUtf8 = 0x0800;
constexpr std::uint16_t kDosDate = ((2026 - 1980) << 9) | (1 << 5) | 1;  // fixed: builds are reproducible
constexpr std::uint16_t kDosTime = 0;
constexpr std::uint64_t kMaxBytes = 0xF0000000ull;  // stay far from the 4 GiB limit

void put16(std::vector<std::uint8_t>& out, std::uint32_t v) {
  out.push_back(static_cast<std::uint8_t>(v & 0xFF));
  out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
}

void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF));
}

void putBytes(std::vector<std::uint8_t>& out, const std::string& s) { out.insert(out.end(), s.begin(), s.end()); }

bool fail(std::string* error, const char* message) {
  if (error) *error = message;
  return false;
}

}  // namespace

bool isSafeArchivePath(std::string_view path) {
  if (path.empty() || path.size() > 255 || path.front() == '/' || path.back() == '/') return false;
  std::size_t segmentStart = 0;
  for (std::size_t i = 0; i <= path.size(); ++i) {
    if (i == path.size() || path[i] == '/') {
      const std::string_view seg = path.substr(segmentStart, i - segmentStart);
      if (seg.empty() || seg == "." || seg == "..") return false;
      segmentStart = i + 1;
      continue;
    }
    const unsigned char c = static_cast<unsigned char>(path[i]);
    if (c < 0x20 || c == 0x7F || c == '\\') return false;
  }
  return true;
}

bool ZipWriter::add(const std::string& path, const std::vector<std::uint8_t>& data, std::string* error) {
  if (!isSafeArchivePath(path)) return fail(error, "unsafe path");
  if (names_.count(path)) return fail(error, "duplicate path");
  if (entries_.size() >= 65535) return fail(error, "too many entries");
  if (body_.size() + data.size() + path.size() + 64 > kMaxBytes) return fail(error, "archive too large");

  Entry e;
  e.path = path;
  e.crc = crc32(data.data(), data.size());
  e.size = static_cast<std::uint32_t>(data.size());
  e.offset = static_cast<std::uint32_t>(body_.size());

  put32(body_, 0x04034B50);  // local file header
  put16(body_, 20);          // version needed
  put16(body_, kFlagUtf8);
  put16(body_, 0);           // method: stored
  put16(body_, kDosTime);
  put16(body_, kDosDate);
  put32(body_, e.crc);
  put32(body_, e.size);      // compressed size
  put32(body_, e.size);      // uncompressed size
  put16(body_, static_cast<std::uint32_t>(path.size()));
  put16(body_, 0);           // extra length
  putBytes(body_, path);
  body_.insert(body_.end(), data.begin(), data.end());

  names_.insert(path);
  entries_.push_back(std::move(e));
  return true;
}

bool ZipWriter::add(const std::string& path, std::string_view text, std::string* error) {
  return add(path, std::vector<std::uint8_t>(text.begin(), text.end()), error);
}

std::vector<std::uint8_t> ZipWriter::finish() const {
  std::vector<std::uint8_t> out = body_;
  const std::uint32_t centralOffset = static_cast<std::uint32_t>(out.size());
  for (const Entry& e : entries_) {
    put32(out, 0x02014B50);  // central directory header
    put16(out, 20);          // version made by
    put16(out, 20);          // version needed
    put16(out, kFlagUtf8);
    put16(out, 0);           // method: stored
    put16(out, kDosTime);
    put16(out, kDosDate);
    put32(out, e.crc);
    put32(out, e.size);
    put32(out, e.size);
    put16(out, static_cast<std::uint32_t>(e.path.size()));
    put16(out, 0);           // extra length
    put16(out, 0);           // comment length
    put16(out, 0);           // disk number
    put16(out, 0);           // internal attributes
    put32(out, 0);           // external attributes
    put32(out, e.offset);
    putBytes(out, e.path);
  }
  const std::uint32_t centralSize = static_cast<std::uint32_t>(out.size()) - centralOffset;
  put32(out, 0x06054B50);  // end of central directory
  put16(out, 0);
  put16(out, 0);
  put16(out, static_cast<std::uint32_t>(entries_.size()));
  put16(out, static_cast<std::uint32_t>(entries_.size()));
  put32(out, centralSize);
  put32(out, centralOffset);
  put16(out, 0);  // comment length
  return out;
}

}  // namespace lumen::pack
