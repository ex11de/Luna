// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/apk/axml.hpp"

#include <cstdio>

namespace lumen::apk {

namespace {

constexpr std::uint16_t kXmlFile = 0x0003, kStringPool = 0x0001, kResourceMap = 0x0180;
constexpr std::uint16_t kStartElement = 0x0102, kEndElement = 0x0103;
constexpr std::uint32_t kUtf8Flag = 1u << 8;
constexpr std::uint8_t kTypeReference = 0x01, kTypeString = 0x03, kTypeInt = 0x10, kTypeHex = 0x11, kTypeBoolean = 0x12;

struct Fail {
  std::string message;
};
[[noreturn]] void fail(std::string m) { throw Fail{std::move(m)}; }

using Bytes = std::vector<std::uint8_t>;

class Reader {
 public:
  explicit Reader(const Bytes& b) : d_(b) {}
  std::size_t size() const { return d_.size(); }
  void need(std::size_t o, std::size_t n) const {
    if (o > d_.size() || n > d_.size() - o) fail("data ends unexpectedly");
  }
  std::uint8_t u8(std::size_t o) const {
    need(o, 1);
    return d_[o];
  }
  std::uint16_t u16(std::size_t o) const {
    need(o, 2);
    return static_cast<std::uint16_t>(d_[o] | (d_[o + 1] << 8));
  }
  std::uint32_t u32(std::size_t o) const {
    need(o, 4);
    return static_cast<std::uint32_t>(d_[o]) | (static_cast<std::uint32_t>(d_[o + 1]) << 8) |
           (static_cast<std::uint32_t>(d_[o + 2]) << 16) | (static_cast<std::uint32_t>(d_[o + 3]) << 24);
  }
  std::int32_t i32(std::size_t o) const { return static_cast<std::int32_t>(u32(o)); }
  const std::uint8_t* at(std::size_t o) const { return d_.data() + o; }

 private:
  const Bytes& d_;
};

void put16(Bytes& b, std::uint16_t v) {
  b.push_back(static_cast<std::uint8_t>(v));
  b.push_back(static_cast<std::uint8_t>(v >> 8));
}
void put32(Bytes& b, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
void set32(Bytes& b, std::size_t o, std::uint32_t v) {
  for (std::size_t i = 0; i < 4; ++i) b[o + i] = static_cast<std::uint8_t>(v >> (8 * i));
}

struct Pool {
  std::size_t chunk = 0;  // offset of the pool chunk in the file
  std::size_t chunkSize = 0;
  std::size_t headerSize = 0;
  std::uint32_t count = 0;
  std::uint32_t flags = 0;
  std::size_t stringsStart = 0;  // from the chunk start
  std::vector<std::uint32_t> offsets;
  bool utf8() const { return (flags & kUtf8Flag) != 0; }
};

Pool readPool(const Reader& r, std::size_t off) {
  Pool p;
  p.chunk = off;
  p.headerSize = r.u16(off + 2);
  p.chunkSize = r.u32(off + 4);
  if (p.headerSize < 28 || p.chunkSize < p.headerSize) fail("bad string pool header");
  r.need(off, p.chunkSize);
  p.count = r.u32(off + 8);
  if (r.u32(off + 12) != 0) fail("the string pool has styled strings (not supported)");
  p.flags = r.u32(off + 16);
  p.stringsStart = r.u32(off + 20);
  if (p.count > p.chunkSize / 4) fail("the string pool is too large for its chunk");
  if (p.stringsStart > p.chunkSize) fail("bad string pool layout");
  if (p.stringsStart != p.headerSize + 4ull * p.count) fail("unexpected data between the pool offsets and the strings");
  for (std::uint32_t i = 0; i < p.count; ++i) p.offsets.push_back(r.u32(off + p.headerSize + 4ull * i));
  return p;
}

std::string decodeString(const Reader& r, const Pool& p, std::uint32_t index) {
  if (index >= p.count) fail("string index out of range");
  std::size_t o = p.chunk + p.stringsStart + p.offsets[index];
  const std::size_t limit = p.chunk + p.chunkSize;
  if (o >= limit) fail("string offset out of range");
  std::string out;
  if (p.utf8()) {
    std::size_t chars = r.u8(o++);
    if (chars & 0x80) chars = ((chars & 0x7f) << 8) | r.u8(o++);
    std::size_t bytes = r.u8(o++);
    if (bytes & 0x80) bytes = ((bytes & 0x7f) << 8) | r.u8(o++);
    if (o + bytes > limit) fail("a string runs past the pool");
    out.assign(reinterpret_cast<const char*>(r.at(o)), bytes);
  } else {
    std::size_t chars = r.u16(o);
    o += 2;
    if (chars & 0x8000) {
      chars = ((chars & 0x7fff) << 16) | r.u16(o);
      o += 2;
    }
    if (o + chars * 2 > limit) fail("a string runs past the pool");
    for (std::size_t i = 0; i < chars; ++i) {  // names here are ASCII; anything else shows as '?'
      const std::uint16_t c = r.u16(o + 2 * i);
      out.push_back(c < 0x80 ? static_cast<char>(c) : '?');
    }
  }
  return out;
}

// The raw bytes of one new string entry, encoded the way this pool encodes its strings.
Bytes encodeString(const Pool& p, std::string_view s) {
  for (char ch : s)
    if (static_cast<unsigned char>(ch) >= 0x80) fail("only ASCII class names are supported");
  if (s.empty() || s.size() > 0x7fff) fail("the new value must be 1 to 32767 characters");
  Bytes e;
  if (p.utf8()) {
    auto length = [&] {  // 1 byte below 0x80, otherwise 2 bytes with the high bit set
      if (s.size() > 0x7f) {
        e.push_back(static_cast<std::uint8_t>(0x80 | (s.size() >> 8)));
        e.push_back(static_cast<std::uint8_t>(s.size() & 0xff));
      } else {
        e.push_back(static_cast<std::uint8_t>(s.size()));
      }
    };
    length();  // characters
    length();  // bytes (equal for ASCII)
    e.insert(e.end(), s.begin(), s.end());
    e.push_back(0);
  } else {
    put16(e, static_cast<std::uint16_t>(s.size()));
    for (char ch : s) put16(e, static_cast<std::uint16_t>(static_cast<unsigned char>(ch)));
    put16(e, 0);
  }
  return e;
}

struct Attr {
  std::size_t at = 0;  // offset of the attribute record in the file
  std::int32_t ns = -1, name = -1, raw = -1;
  std::uint8_t type = 0;
  std::uint32_t data = 0;
};

struct Event {
  bool start = false;
  std::size_t chunk = 0;
  std::int32_t name = -1;
  std::vector<Attr> attrs;
};

struct Parsed {
  Pool pool;
  std::vector<std::uint32_t> resMap;
  std::vector<Event> events;  // start and end of elements, in file order
};

Parsed parse(const Reader& r) {
  if (r.size() < 8 || r.u16(0) != kXmlFile || r.u16(2) != 8) fail("not a binary XML file");
  const std::size_t total = r.u32(4);
  if (total > r.size() || total < 8) fail("the size in the header does not match the file");
  Parsed out;
  bool havePool = false;
  for (std::size_t off = 8; off + 8 <= total;) {
    const std::uint16_t type = r.u16(off);
    const std::size_t size = r.u32(off + 4);
    if (size < 8 || size > total - off) fail("bad chunk size");
    if (type == kStringPool) {
      if (havePool) fail("two string pools");
      out.pool = readPool(r, off);
      havePool = true;
    } else if (type == kResourceMap) {
      for (std::size_t o = off + 8; o + 4 <= off + size; o += 4) out.resMap.push_back(r.u32(o));
    } else if (type == kStartElement) {
      if (!havePool) fail("an element comes before the string pool");
      if (size < 36) fail("bad element chunk");
      Event ev;
      ev.start = true;
      ev.chunk = off;
      ev.name = r.i32(off + 20);
      const std::size_t attrStart = r.u16(off + 24), attrSize = r.u16(off + 26), count = r.u16(off + 28);
      if (attrSize != 20) fail("unexpected attribute size");
      const std::size_t first = off + 16 + attrStart;
      if (first > off + size || count * attrSize > off + size - first) fail("the attributes run past the element");
      for (std::size_t i = 0; i < count; ++i) {
        const std::size_t a = first + i * attrSize;
        ev.attrs.push_back(Attr{a, r.i32(a), r.i32(a + 4), r.i32(a + 8), r.u8(a + 15), r.u32(a + 16)});
      }
      out.events.push_back(std::move(ev));
    } else if (type == kEndElement) {
      out.events.push_back(Event{});
    }
    off += size;  // other chunk types (namespaces, text) are skipped as they are
  }
  if (!havePool) fail("no string pool");
  return out;
}

std::string valueText(const Reader& r, const Pool& pool, const Attr& a) {
  char buf[24];
  if (a.raw >= 0 && static_cast<std::uint32_t>(a.raw) < pool.count) return decodeString(r, pool, static_cast<std::uint32_t>(a.raw));
  switch (a.type) {
    case kTypeBoolean: return a.data ? "true" : "false";
    case kTypeInt: return std::to_string(static_cast<std::int32_t>(a.data));
    case kTypeHex: std::snprintf(buf, sizeof buf, "0x%x", a.data); return buf;
    case kTypeReference: std::snprintf(buf, sizeof buf, "@0x%08x", a.data); return buf;
    case kTypeString:
      if (a.data < pool.count) return decodeString(r, pool, a.data);
      break;
    default: break;
  }
  return "type" + std::to_string(a.type) + ":" + std::to_string(a.data);
}

// The attribute of the first <application> element whose name has this android resource id.
const Attr* findApplicationAttr(const Reader& r, const Parsed& p, std::uint32_t resId) {
  for (const Event& ev : p.events) {
    if (!ev.start || ev.name < 0 || decodeString(r, p.pool, static_cast<std::uint32_t>(ev.name)) != "application") continue;
    for (const Attr& a : ev.attrs)
      if (a.name >= 0 && static_cast<std::size_t>(a.name) < p.resMap.size() && p.resMap[static_cast<std::size_t>(a.name)] == resId) return &a;
    return nullptr;
  }
  return nullptr;
}

}  // namespace

std::string axmlToText(const std::vector<std::uint8_t>& axml) {
  try {
    const Reader r(axml);
    const Parsed p = parse(r);
    std::string text;
    int depth = 0;
    for (const Event& ev : p.events) {
      if (!ev.start) {
        --depth;
        continue;
      }
      text += std::string(static_cast<std::size_t>(depth) * 2, ' ') + "<" + decodeString(r, p.pool, static_cast<std::uint32_t>(ev.name));
      for (const Attr& a : ev.attrs) {
        const std::string name = a.name >= 0 ? decodeString(r, p.pool, static_cast<std::uint32_t>(a.name)) : "?";
        text += " " + std::string(a.ns >= 0 ? "android:" : "") + name + "=\"" + valueText(r, p.pool, a) + "\"";
      }
      text += ">\n";
      ++depth;
    }
    return text;
  } catch (const Fail&) {
    return {};
  }
}

std::optional<std::string> readApplicationString(const std::vector<std::uint8_t>& axml, std::uint32_t attrResId) {
  try {
    const Reader r(axml);
    const Parsed p = parse(r);
    const Attr* a = findApplicationAttr(r, p, attrResId);
    if (!a || a->type != kTypeString || a->raw < 0) return std::nullopt;
    return decodeString(r, p.pool, static_cast<std::uint32_t>(a->raw));
  } catch (const Fail&) {
    return std::nullopt;
  }
}

AxmlEdit setApplicationString(const std::vector<std::uint8_t>& axml, std::uint32_t attrResId, std::string_view value) {
  AxmlEdit result;
  try {
    const Reader r(axml);
    const Parsed p = parse(r);
    const Attr* attr = findApplicationAttr(r, p, attrResId);
    if (!attr) fail("the <application> element has no such attribute");
    if (attr->type != kTypeString || attr->raw < 0) fail("the attribute is not a plain string");
    const Pool& pool = p.pool;
    if (attr->at < pool.chunk + pool.chunkSize) fail("the attribute comes before the string pool");

    // New pool chunk = the old header, the old offsets plus one for the new string, the old string
    // data untouched, then the new string. Old strings keep their offsets and indices.
    const Bytes entry = encodeString(pool, value);
    const std::size_t dataStart = pool.chunk + pool.stringsStart;
    const std::size_t dataEnd = pool.chunk + pool.chunkSize;
    Bytes np;
    np.reserve(pool.chunkSize + 8 + entry.size());
    np.insert(np.end(), r.at(pool.chunk), r.at(pool.chunk) + pool.headerSize);
    for (std::uint32_t o : pool.offsets) put32(np, o);
    put32(np, static_cast<std::uint32_t>(dataEnd - dataStart));
    const std::size_t newStringsStart = np.size();
    np.insert(np.end(), r.at(dataStart), r.at(dataStart) + (dataEnd - dataStart));
    np.insert(np.end(), entry.begin(), entry.end());
    while (np.size() % 4) np.push_back(0);
    set32(np, 4, static_cast<std::uint32_t>(np.size()));        // chunk size
    set32(np, 8, pool.count + 1);                                 // string count
    set32(np, 20, static_cast<std::uint32_t>(newStringsStart));   // strings start

    Bytes out;
    out.reserve(axml.size() + np.size());
    out.insert(out.end(), axml.begin(), axml.begin() + static_cast<std::ptrdiff_t>(pool.chunk));
    out.insert(out.end(), np.begin(), np.end());
    out.insert(out.end(), axml.begin() + static_cast<std::ptrdiff_t>(dataEnd), axml.end());
    const std::size_t newTotal = r.u32(4) - pool.chunkSize + np.size();
    set32(out, 4, static_cast<std::uint32_t>(newTotal));

    const std::size_t rec = attr->at - pool.chunkSize + np.size();  // the record moved with everything after the pool
    set32(out, rec + 8, pool.count);   // raw value -> the new string
    set32(out, rec + 16, pool.count);  // typed value data (the type stays "string")
    result.ok = true;
    result.data = std::move(out);
  } catch (const Fail& e) {
    result.error = e.message;
  }
  return result;
}

}  // namespace lumen::apk
