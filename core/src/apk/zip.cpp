// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/apk/zip.hpp"

#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <memory>

namespace lumen::apk {

namespace {

constexpr std::uint32_t kLocalSig = 0x04034b50, kCentralSig = 0x02014b50, kEndSig = 0x06054b50;
constexpr std::uint32_t kNoZip64 = 0xFFFFFFFFu;
constexpr std::size_t kCopyBuffer = 1 << 20;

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

std::uint64_t fileSize(std::FILE* f) {
  if (fseeko(f, 0, SEEK_END) != 0) fail("cannot seek");
  const off_t n = ftello(f);
  if (n < 0) fail("cannot get the file size");
  return static_cast<std::uint64_t>(n);
}

void readAt(std::FILE* f, std::uint64_t off, void* dst, std::size_t n) {
  if (fseeko(f, static_cast<off_t>(off), SEEK_SET) != 0 || (n && std::fread(dst, 1, n, f) != n)) fail("cannot read the file (truncated?)");
}

std::uint16_t g16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
std::uint32_t g32(const std::uint8_t* p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) | (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}
void w16(std::vector<std::uint8_t>& b, std::uint32_t v) {
  b.push_back(static_cast<std::uint8_t>(v));
  b.push_back(static_cast<std::uint8_t>(v >> 8));
}
void w32(std::vector<std::uint8_t>& b, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}

struct CdEntry {
  std::string name;
  std::uint16_t versionMade = 20, flags = 0, method = 0, time = 0, date = 0x21, intAttr = 0;
  std::uint32_t crc = 0, csize = 0, usize = 0, extAttr = 0, localOffset = 0;
};

struct Directory {
  std::vector<CdEntry> entries;
};

Directory readDirectory(std::FILE* f) {
  const std::uint64_t size = fileSize(f);
  if (size < 22) fail("the file is too small to be a ZIP");
  const std::size_t tail = static_cast<std::size_t>(std::min<std::uint64_t>(size, 22 + 65535));
  std::vector<std::uint8_t> t(tail);
  readAt(f, size - tail, t.data(), tail);
  std::size_t eocd = std::string::npos;
  for (std::size_t i = tail - 22 + 1; i-- > 0;) {
    if (g32(&t[i]) == kEndSig && i + 22 + g16(&t[i + 20]) == tail) {
      eocd = i;
      break;
    }
  }
  if (eocd == std::string::npos) fail("no end-of-central-directory record: not a ZIP file");
  const std::uint8_t* e = &t[eocd];
  if (g16(e + 4) != 0 || g16(e + 6) != 0) fail("multi-disk ZIP files are not supported");
  const std::uint32_t count = g16(e + 10), cdSize = g32(e + 12), cdOffset = g32(e + 16);
  if (g16(e + 8) != count) fail("inconsistent entry count");
  if (count == 0xFFFF || cdSize == kNoZip64 || cdOffset == kNoZip64) fail("ZIP64 is not supported");
  if (static_cast<std::uint64_t>(cdOffset) + cdSize > size) fail("the central directory is outside the file");

  std::vector<std::uint8_t> cd(cdSize);
  readAt(f, cdOffset, cd.data(), cdSize);
  Directory dir;
  std::size_t p = 0;
  for (std::uint32_t i = 0; i < count; ++i) {
    if (p + 46 > cd.size() || g32(&cd[p]) != kCentralSig) fail("damaged central directory");
    const std::uint8_t* h = &cd[p];
    CdEntry c;
    c.versionMade = g16(h + 4);
    c.flags = g16(h + 8);
    c.method = g16(h + 10);
    c.time = g16(h + 12);
    c.date = g16(h + 14);
    c.crc = g32(h + 16);
    c.csize = g32(h + 20);
    c.usize = g32(h + 24);
    const std::size_t nameLen = g16(h + 28), extraLen = g16(h + 30), commentLen = g16(h + 32);
    c.intAttr = g16(h + 36);
    c.extAttr = g32(h + 38);
    c.localOffset = g32(h + 42);
    if (p + 46 + nameLen + extraLen + commentLen > cd.size()) fail("damaged central directory entry");
    if (c.csize == kNoZip64 || c.usize == kNoZip64 || c.localOffset == kNoZip64) fail("ZIP64 entries are not supported");
    if (c.flags & 1) fail("encrypted entries are not supported");
    if (c.method != 0 && c.method != 8) fail("unsupported compression method in " + std::string(reinterpret_cast<const char*>(h + 46), nameLen));
    c.name.assign(reinterpret_cast<const char*>(h + 46), nameLen);
    dir.entries.push_back(std::move(c));
    p += 46 + nameLen + extraLen + commentLen;
  }
  return dir;
}

// Offset of the first data byte of an entry (the local header has its own name and extra lengths).
std::uint64_t dataOffset(std::FILE* f, const CdEntry& c, std::uint64_t fileLen) {
  std::uint8_t h[30];
  readAt(f, c.localOffset, h, 30);
  if (g32(h) != kLocalSig) fail("bad local header for " + c.name);
  const std::uint64_t off = static_cast<std::uint64_t>(c.localOffset) + 30 + g16(h + 26) + g16(h + 28);
  if (off + c.csize > fileLen) fail("entry data runs past the end of the file: " + c.name);
  return off;
}

bool isSignatureFile(const std::string& name) {
  std::string n = name;
  std::transform(n.begin(), n.end(), n.begin(), [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
  if (n.rfind("META-INF/", 0) != 0 || n.find('/', 9) != std::string::npos) return false;
  if (n == "META-INF/MANIFEST.MF") return true;
  for (const char* ext : {".SF", ".RSA", ".DSA", ".EC"})
    if (n.size() > std::strlen(ext) && n.compare(n.size() - std::strlen(ext), std::strlen(ext), ext) == 0) return true;
  return false;
}

class Out {
 public:
  explicit Out(std::FILE* f) : f_(f) {}
  void write(const void* p, std::size_t n) {
    if (n && std::fwrite(p, 1, n, f_) != n) fail("cannot write the output file (disk full?)");
    pos_ += n;
  }
  std::uint64_t pos() const { return pos_; }

 private:
  std::FILE* f_;
  std::uint64_t pos_ = 0;
};

// Writes a local header and returns nothing; pads the extra field so stored data starts at a multiple of `align`.
void writeLocalHeader(Out& out, const CdEntry& c, std::uint32_t align) {
  std::vector<std::uint8_t> extra;
  if (c.method == 0 && align > 1) {
    const std::uint64_t dataStart = out.pos() + 30 + c.name.size();
    std::uint64_t pad = (align - dataStart % align) % align;
    while (pad > 0 && pad < 4) pad += align;  // an extra field needs at least 4 bytes (id + length)
    if (pad > 0xFFFF) fail("alignment padding is too large");
    if (pad) {
      w16(extra, 0xD935);  // the id zipalign uses for padding
      w16(extra, static_cast<std::uint32_t>(pad - 4));
      extra.resize(pad, 0);
    }
  }
  std::vector<std::uint8_t> h;
  w32(h, kLocalSig);
  w16(h, 20);
  w16(h, c.flags & 0x0800);  // keep "UTF-8 names"; the data descriptor flag is gone, sizes are written here
  w16(h, c.method);
  w16(h, c.time);
  w16(h, c.date);
  w32(h, c.crc);
  w32(h, c.csize);
  w32(h, c.usize);
  w16(h, static_cast<std::uint32_t>(c.name.size()));
  w16(h, static_cast<std::uint32_t>(extra.size()));
  out.write(h.data(), h.size());
  out.write(c.name.data(), c.name.size());
  out.write(extra.data(), extra.size());
}

std::vector<std::uint8_t> deflateRaw(const std::vector<std::uint8_t>& in) {
  z_stream z{};
  if (deflateInit2(&z, 6, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) fail("zlib: cannot start compression");
  std::vector<std::uint8_t> out(deflateBound(&z, static_cast<uLong>(in.size())) + 16);
  z.next_in = const_cast<Bytef*>(in.data());
  z.avail_in = static_cast<uInt>(in.size());
  z.next_out = out.data();
  z.avail_out = static_cast<uInt>(out.size());
  const int rc = deflate(&z, Z_FINISH);
  const std::size_t n = z.total_out;
  deflateEnd(&z);
  if (rc != Z_STREAM_END) fail("zlib: compression failed");
  out.resize(n);
  return out;
}

std::vector<std::uint8_t> inflateRaw(const std::uint8_t* in, std::size_t n, std::size_t expected) {
  std::vector<std::uint8_t> out(expected);
  z_stream z{};
  if (inflateInit2(&z, -15) != Z_OK) fail("zlib: cannot start decompression");
  z.next_in = const_cast<Bytef*>(in);
  z.avail_in = static_cast<uInt>(n);
  z.next_out = out.data();
  z.avail_out = static_cast<uInt>(out.size());
  const int rc = inflate(&z, Z_FINISH);
  const std::size_t produced = z.total_out;
  inflateEnd(&z);
  if (rc != Z_STREAM_END || produced != expected) fail("damaged compressed data");
  return out;
}

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return s;
}

}  // namespace

ZipResult listZip(const std::string& zipPath, std::vector<std::string>& names) {
  ZipResult r;
  try {
    File in;
    in.f = std::fopen(zipPath.c_str(), "rb");
    if (!in.f) fail("cannot open " + zipPath);
    names.clear();
    for (const CdEntry& c : readDirectory(in.f).entries) names.push_back(c.name);
    r.ok = true;
  } catch (const Fail& e) {
    r.error = e.message;
  }
  return r;
}

ZipResult readZipEntry(const std::string& zipPath, const std::string& name, std::vector<std::uint8_t>& data) {
  ZipResult r;
  try {
    File in;
    in.f = std::fopen(zipPath.c_str(), "rb");
    if (!in.f) fail("cannot open " + zipPath);
    const std::uint64_t len = fileSize(in.f);
    const Directory dir = readDirectory(in.f);
    for (const CdEntry& c : dir.entries) {
      if (c.name != name) continue;
      if (c.usize > (256u << 20) || c.csize > (256u << 20)) fail("entry is too large to read into memory: " + name);
      std::vector<std::uint8_t> raw(c.csize);
      readAt(in.f, dataOffset(in.f, c, len), raw.data(), raw.size());
      data = c.method == 0 ? std::move(raw) : inflateRaw(raw.data(), raw.size(), c.usize);
      if (data.size() != c.usize) fail("size mismatch in " + name);
      if (crc32(0, data.data(), static_cast<uInt>(data.size())) != c.crc) fail("checksum mismatch in " + name);
      r.ok = true;
      return r;
    }
    fail("no entry named " + name);
  } catch (const Fail& e) {
    r.error = e.message;
  }
  return r;
}

ZipResult repackZip(const std::string& inPath, const std::string& outPath, const RepackPlan& plan) {
  ZipResult r;
  File out;
  try {
    File in;
    in.f = std::fopen(inPath.c_str(), "rb");
    if (!in.f) fail("cannot open " + inPath);
    const std::uint64_t inLen = fileSize(in.f);
    const Directory dir = readDirectory(in.f);
    out.f = std::fopen(outPath.c_str(), "wb");
    if (!out.f) fail("cannot create " + outPath);
    Out o(out.f);

    std::vector<CdEntry> written;
    std::vector<bool> used(plan.put.size(), false);
    auto putEntry = [&](const NewEntry& n) {
      CdEntry c;
      c.name = n.name;
      c.flags = 0x0800;
      c.usize = static_cast<std::uint32_t>(n.data.size());
      c.crc = static_cast<std::uint32_t>(crc32(0, n.data.data(), static_cast<uInt>(n.data.size())));
      std::vector<std::uint8_t> packed;
      if (n.store) {
        c.method = 0;
      } else {
        packed = deflateRaw(n.data);
        c.method = 8;
      }
      const std::vector<std::uint8_t>& body = n.store ? n.data : packed;
      if (body.size() >= kNoZip64 || n.data.size() >= kNoZip64) fail("entry too large for ZIP: " + n.name);
      c.csize = static_cast<std::uint32_t>(body.size());
      c.localOffset = static_cast<std::uint32_t>(o.pos());
      writeLocalHeader(o, c, n.align);
      o.write(body.data(), body.size());
      written.push_back(std::move(c));
    };

    std::vector<std::uint8_t> buf(kCopyBuffer);
    for (const CdEntry& c : dir.entries) {
      if (std::find(plan.drop.begin(), plan.drop.end(), c.name) != plan.drop.end()) continue;
      if (plan.dropSignatureFiles && isSignatureFile(c.name)) continue;
      bool replaced = false;
      for (std::size_t i = 0; i < plan.put.size(); ++i)
        if (plan.put[i].name == c.name) {
          if (!used[i]) putEntry(plan.put[i]);
          used[i] = true;
          replaced = true;
          break;
        }
      if (replaced) continue;
      // copy as is: the stored or deflated bytes are not touched
      CdEntry copy = c;
      const bool dataDescriptor = (c.flags & 0x0008) != 0;
      (void)dataDescriptor;  // sizes and crc come from the central directory, the descriptor is dropped
      copy.localOffset = static_cast<std::uint32_t>(o.pos());
      if (o.pos() + c.csize + 64 + c.name.size() >= kNoZip64) fail("the output would exceed 4 GB (ZIP64 is not supported)");
      const std::uint32_t align = c.method == 0 ? (lower(c.name).size() > 3 && lower(c.name).compare(lower(c.name).size() - 3, 3, ".so") == 0 ? 16384u : 4u) : 0u;
      writeLocalHeader(o, copy, align);
      std::uint64_t src = dataOffset(in.f, c, inLen);
      std::uint64_t left = c.csize;
      while (left > 0) {
        const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(left, buf.size()));
        readAt(in.f, src, buf.data(), n);
        o.write(buf.data(), n);
        src += n;
        left -= n;
      }
      written.push_back(std::move(copy));
    }
    for (std::size_t i = 0; i < plan.put.size(); ++i)
      if (!used[i]) putEntry(plan.put[i]);

    if (written.size() >= 0xFFFF) fail("too many entries");
    const std::uint64_t cdStart = o.pos();
    for (const CdEntry& c : written) {
      std::vector<std::uint8_t> h;
      w32(h, kCentralSig);
      w16(h, c.versionMade);
      w16(h, 20);
      w16(h, c.flags & 0x0800);
      w16(h, c.method);
      w16(h, c.time);
      w16(h, c.date);
      w32(h, c.crc);
      w32(h, c.csize);
      w32(h, c.usize);
      w16(h, static_cast<std::uint32_t>(c.name.size()));
      w16(h, 0);
      w16(h, 0);
      w16(h, 0);
      w16(h, c.intAttr);
      w32(h, c.extAttr);
      w32(h, c.localOffset);
      o.write(h.data(), h.size());
      o.write(c.name.data(), c.name.size());
    }
    const std::uint64_t cdSize = o.pos() - cdStart;
    std::vector<std::uint8_t> e;
    w32(e, kEndSig);
    w16(e, 0);
    w16(e, 0);
    w16(e, static_cast<std::uint32_t>(written.size()));
    w16(e, static_cast<std::uint32_t>(written.size()));
    w32(e, static_cast<std::uint32_t>(cdSize));
    w32(e, static_cast<std::uint32_t>(cdStart));
    w16(e, 0);
    o.write(e.data(), e.size());
    if (std::fflush(out.f) != 0) fail("cannot write the output file");
    r.ok = true;
  } catch (const Fail& e) {
    r.error = e.message;
  }
  if (!r.ok && out.f) {
    std::fclose(out.f);
    out.f = nullptr;
    std::remove(outPath.c_str());  // never leave a half-written APK around
  }
  return r;
}

}  // namespace lumen::apk
