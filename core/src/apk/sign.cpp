// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/apk/sign.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "lumen/apk/sha256.hpp"

namespace lumen::apk {

namespace {

constexpr std::uint32_t kEndSig = 0x06054b50;
constexpr std::uint32_t kSchemeV2Id = 0x7109871a;
constexpr std::uint32_t kRsaPkcs1Sha256 = 0x0103;
constexpr std::size_t kChunk = 1 << 20;  // the spec hashes 1 MiB pieces
constexpr char kMagic[17] = "APK Sig Block 42";

struct Fail {
  std::string message;
};
[[noreturn]] void fail(std::string m) { throw Fail{std::move(m)}; }

struct File {
  std::FILE* f = nullptr;
  ~File() {
    if (f) std::fclose(f);
  }
};

using Bytes = std::vector<std::uint8_t>;

std::uint16_t g16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
std::uint32_t g32(const std::uint8_t* p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) | (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}
std::uint64_t g64(const std::uint8_t* p) { return static_cast<std::uint64_t>(g32(p)) | (static_cast<std::uint64_t>(g32(p + 4)) << 32); }
void w32(Bytes& b, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
void w64(Bytes& b, std::uint64_t v) {
  for (int i = 0; i < 8; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
void append(Bytes& b, const Bytes& more) { b.insert(b.end(), more.begin(), more.end()); }

Bytes lengthPrefixed(const Bytes& inner) {
  Bytes b;
  w32(b, static_cast<std::uint32_t>(inner.size()));
  append(b, inner);
  return b;
}

std::uint64_t fileSize(std::FILE* f) {
  if (fseeko(f, 0, SEEK_END) != 0) fail("cannot seek");
  const off_t n = ftello(f);
  if (n < 0) fail("cannot get the file size");
  return static_cast<std::uint64_t>(n);
}

void readAt(std::FILE* f, std::uint64_t off, void* dst, std::size_t n) {
  if (fseeko(f, static_cast<off_t>(off), SEEK_SET) != 0 || (n && std::fread(dst, 1, n, f) != n)) fail("cannot read the file (truncated?)");
}

// Digest of one 1 MiB piece: SHA-256(0xA5 | length (u32 LE) | bytes)
Sha256::Digest chunkDigest(const std::uint8_t* p, std::size_t n) {
  Sha256 h;
  std::uint8_t head[5] = {0xA5, static_cast<std::uint8_t>(n), static_cast<std::uint8_t>(n >> 8), static_cast<std::uint8_t>(n >> 16), static_cast<std::uint8_t>(n >> 24)};
  h.update(head, 5);
  h.update(p, n);
  return h.finish();
}

void digestMemory(const Bytes& data, std::vector<Sha256::Digest>& out) {
  for (std::size_t off = 0; off < data.size(); off += kChunk) out.push_back(chunkDigest(data.data() + off, std::min(kChunk, data.size() - off)));
}

void digestFile(std::FILE* f, std::uint64_t start, std::uint64_t length, std::vector<Sha256::Digest>& out) {
  Bytes buf(kChunk);
  for (std::uint64_t off = 0; off < length; off += kChunk) {
    const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(kChunk, length - off));
    readAt(f, start + off, buf.data(), n);
    out.push_back(chunkDigest(buf.data(), n));
  }
}

}  // namespace

SignResult signApkV2(const std::string& inPath, const std::string& outPath, const SigningKey& key) {
  SignResult r;
  File out;
  try {
    if (!key.sign || key.certificateDer.empty() || key.publicKeyDer.empty()) fail("the signing key is incomplete");
    File in;
    in.f = std::fopen(inPath.c_str(), "rb");
    if (!in.f) fail("cannot open " + inPath);
    const std::uint64_t size = fileSize(in.f);
    if (size < 22) fail("the file is too small to be a ZIP");

    // End of central directory
    const std::size_t tail = static_cast<std::size_t>(std::min<std::uint64_t>(size, 22 + 65535));
    Bytes t(tail);
    readAt(in.f, size - tail, t.data(), tail);
    std::size_t eocdAt = std::string::npos;
    for (std::size_t i = tail - 22 + 1; i-- > 0;)
      if (g32(&t[i]) == kEndSig && i + 22 + g16(&t[i + 20]) == tail) {
        eocdAt = i;
        break;
      }
    if (eocdAt == std::string::npos) fail("not a ZIP file");
    Bytes eocd(t.begin() + static_cast<std::ptrdiff_t>(eocdAt), t.end());
    const std::uint32_t cdSize = g32(&eocd[12]), cdOffset = g32(&eocd[16]);
    if (cdOffset == 0xFFFFFFFFu || cdSize == 0xFFFFFFFFu) fail("ZIP64 is not supported");
    if (static_cast<std::uint64_t>(cdOffset) + cdSize + eocd.size() != size) fail("unexpected data after the central directory");

    // An existing signing block sits right before the central directory: it is dropped.
    std::uint64_t entriesEnd = cdOffset;
    if (cdOffset >= 32) {
      std::uint8_t foot[24];
      readAt(in.f, cdOffset - 24, foot, 24);
      if (std::memcmp(foot + 8, kMagic, 16) == 0) {
        const std::uint64_t blockSize = g64(foot);
        if (blockSize + 8 > cdOffset || blockSize < 24) fail("damaged APK signing block");
        entriesEnd = cdOffset - blockSize - 8;
      }
    }

    // Digests of the three sections. The end record is hashed as if the central directory started
    // where the signing block will start (that is what the verifier does).
    Bytes cd(cdSize);
    readAt(in.f, cdOffset, cd.data(), cdSize);
    Bytes eocdForDigest = eocd;
    for (int i = 0; i < 4; ++i) eocdForDigest[16 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(entriesEnd >> (8 * i));
    std::vector<Sha256::Digest> chunks;
    digestFile(in.f, 0, entriesEnd, chunks);
    digestMemory(cd, chunks);
    digestMemory(eocdForDigest, chunks);
    Sha256 top;
    const std::uint8_t topHead[5] = {0x5A, static_cast<std::uint8_t>(chunks.size()), static_cast<std::uint8_t>(chunks.size() >> 8),
                                     static_cast<std::uint8_t>(chunks.size() >> 16), static_cast<std::uint8_t>(chunks.size() >> 24)};
    top.update(topHead, 5);
    for (const auto& d : chunks) top.update(d.data(), d.size());
    const Sha256::Digest contentDigest = top.finish();

    // signed data = digests, certificates, additional attributes (each length-prefixed)
    Bytes digestRecord;
    w32(digestRecord, kRsaPkcs1Sha256);
    append(digestRecord, lengthPrefixed(Bytes(contentDigest.begin(), contentDigest.end())));
    Bytes signedData = lengthPrefixed(lengthPrefixed(digestRecord));
    append(signedData, lengthPrefixed(lengthPrefixed(key.certificateDer)));
    append(signedData, lengthPrefixed(Bytes{}));

    Bytes signature;
    if (!key.sign(signedData, signature) || signature.empty()) fail("the signing callback failed");
    Bytes sigRecord;
    w32(sigRecord, kRsaPkcs1Sha256);
    append(sigRecord, lengthPrefixed(signature));

    Bytes signer = lengthPrefixed(signedData);
    append(signer, lengthPrefixed(lengthPrefixed(sigRecord)));
    append(signer, lengthPrefixed(key.publicKeyDer));
    const Bytes v2Value = lengthPrefixed(lengthPrefixed(signer));

    // signing block = size | (length | id | value) | size | magic
    Bytes pair;
    w64(pair, 4 + v2Value.size());
    w32(pair, kSchemeV2Id);
    append(pair, v2Value);
    const std::uint64_t blockSize = pair.size() + 8 + 16;
    Bytes block;
    w64(block, blockSize);
    append(block, pair);
    w64(block, blockSize);
    block.insert(block.end(), kMagic, kMagic + 16);

    out.f = std::fopen(outPath.c_str(), "wb");
    if (!out.f) fail("cannot create " + outPath);
    Bytes buf(kChunk);
    for (std::uint64_t off = 0; off < entriesEnd; off += kChunk) {
      const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(kChunk, entriesEnd - off));
      readAt(in.f, off, buf.data(), n);
      if (std::fwrite(buf.data(), 1, n, out.f) != n) fail("cannot write the output file (disk full?)");
    }
    if (std::fwrite(block.data(), 1, block.size(), out.f) != block.size()) fail("cannot write the output file");
    if (!cd.empty() && std::fwrite(cd.data(), 1, cd.size(), out.f) != cd.size()) fail("cannot write the output file");
    const std::uint64_t newCdOffset = entriesEnd + block.size();
    if (newCdOffset >= 0xFFFFFFFFu) fail("the signed APK would exceed 4 GB (ZIP64 is not supported)");
    for (int i = 0; i < 4; ++i) eocd[16 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(newCdOffset >> (8 * i));
    if (std::fwrite(eocd.data(), 1, eocd.size(), out.f) != eocd.size() || std::fflush(out.f) != 0) fail("cannot write the output file");
    r.ok = true;
  } catch (const Fail& e) {
    r.error = e.message;
  }
  if (!r.ok && out.f) {
    std::fclose(out.f);
    out.f = nullptr;
    std::remove(outPath.c_str());
  }
  return r;
}

}  // namespace lumen::apk
