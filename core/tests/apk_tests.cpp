// SPDX-License-Identifier: AGPL-3.0-only
// Binary manifest (AXML) reading and the one edit the patcher makes. Called from core_tests.cpp.
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <zlib.h>

#include <algorithm>
#include <filesystem>

#include "lumen/apk/axml.hpp"
#include "lumen/apk/patcher.hpp"
#include "lumen/apk/sha256.hpp"
#include "lumen/apk/sign.hpp"
#include "lumen/apk/zip.hpp"

using namespace lumen::apk;

static int* g_checks = nullptr;
static int* g_failed = nullptr;

#define CHECK(cond)                                                          \
  do {                                                                       \
    ++*g_checks;                                                             \
    if (!(cond)) {                                                           \
      ++*g_failed;                                                           \
      std::fprintf(stderr, "  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
    }                                                                        \
  } while (0)

namespace {

using Bytes = std::vector<std::uint8_t>;

void p16(Bytes& b, std::uint32_t v) {
  b.push_back(static_cast<std::uint8_t>(v));
  b.push_back(static_cast<std::uint8_t>(v >> 8));
}
void p32(Bytes& b, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}

// String indices of the sample manifest (the first four are attribute names that have resource ids).
enum : std::uint32_t { S_name, S_debuggable, S_factory, S_icon, S_prefix, S_uri, S_manifest, S_package, S_application, S_pkg, S_app, S_core, S_activity, S_main, S_count };

struct AttrSpec {
  std::int32_t ns, name, raw;
  std::uint8_t type;
  std::uint32_t data;
};

void element(Bytes& out, std::uint32_t name, const std::vector<AttrSpec>& attrs) {
  p16(out, 0x0102);
  p16(out, 16);
  p32(out, 36 + 20 * static_cast<std::uint32_t>(attrs.size()));
  p32(out, 1);
  p32(out, 0xFFFFFFFF);
  p32(out, 0xFFFFFFFF);
  p32(out, name);
  p16(out, 20);
  p16(out, 20);
  p16(out, static_cast<std::uint32_t>(attrs.size()));
  p16(out, 0);
  p16(out, 0);
  p16(out, 0);
  for (const AttrSpec& a : attrs) {
    p32(out, static_cast<std::uint32_t>(a.ns));
    p32(out, static_cast<std::uint32_t>(a.name));
    p32(out, static_cast<std::uint32_t>(a.raw));
    p16(out, 8);
    out.push_back(0);
    out.push_back(a.type);
    p32(out, a.data);
  }
}

void endElement(Bytes& out, std::uint32_t name) {
  p16(out, 0x0103);
  p16(out, 16);
  p32(out, 24);
  p32(out, 1);
  p32(out, 0xFFFFFFFF);
  p32(out, 0xFFFFFFFF);
  p32(out, name);
}

void ns(Bytes& out, std::uint16_t type) {
  p16(out, type);
  p16(out, 16);
  p32(out, 24);
  p32(out, 1);
  p32(out, 0xFFFFFFFF);
  p32(out, S_prefix);
  p32(out, S_uri);
}

Bytes sampleManifest(bool utf8, const std::string& factory = "androidx.core.app.CoreComponentFactory", bool withFactory = true) {
  std::vector<std::string> strings = {"name", "debuggable", "appComponentFactory", "icon", "android", "http://schemas.android.com/apk/res/android",
                                      "manifest", "package", "application", "com.example", "com.example.App", factory, "activity", "com.example.Main"};
  Bytes pool;  // string data
  std::vector<std::uint32_t> offsets;
  for (const std::string& s : strings) {
    offsets.push_back(static_cast<std::uint32_t>(pool.size()));
    if (utf8) {
      pool.push_back(static_cast<std::uint8_t>(s.size()));  // sample strings are short
      pool.push_back(static_cast<std::uint8_t>(s.size()));
      pool.insert(pool.end(), s.begin(), s.end());
      pool.push_back(0);
    } else {
      p16(pool, static_cast<std::uint32_t>(s.size()));
      for (char c : s) p16(pool, static_cast<std::uint8_t>(c));
      p16(pool, 0);
    }
  }
  while (pool.size() % 4) pool.push_back(0);

  Bytes chunk;
  const std::uint32_t stringsStart = 28 + 4 * static_cast<std::uint32_t>(strings.size());
  p16(chunk, 0x0001);
  p16(chunk, 28);
  p32(chunk, stringsStart + static_cast<std::uint32_t>(pool.size()));
  p32(chunk, static_cast<std::uint32_t>(strings.size()));
  p32(chunk, 0);
  p32(chunk, utf8 ? 0x100 : 0);
  p32(chunk, stringsStart);
  p32(chunk, 0);
  for (std::uint32_t o : offsets) p32(chunk, o);
  chunk.insert(chunk.end(), pool.begin(), pool.end());

  Bytes body = chunk;
  p16(body, 0x0180);  // resource map for the first four strings
  p16(body, 8);
  p32(body, 8 + 16);
  p32(body, 0x01010003);
  p32(body, 0x0101000f);
  p32(body, 0x0101057a);
  p32(body, 0x01010002);
  ns(body, 0x0100);
  element(body, S_manifest, {{-1, S_package, S_pkg, 0x03, S_pkg}});
  std::vector<AttrSpec> appAttrs = {{S_uri, S_icon, -1, 0x01, 0x7f080001},  // sorted by resource id, as aapt writes them
                                    {S_uri, S_name, S_app, 0x03, S_app},
                                    {S_uri, S_debuggable, -1, 0x12, 0xFFFFFFFF}};
  if (withFactory) appAttrs.push_back({S_uri, S_factory, S_core, 0x03, S_core});
  element(body, S_application, appAttrs);
  element(body, S_activity, {{S_uri, S_name, S_main, 0x03, S_main}});
  endElement(body, S_activity);
  endElement(body, S_application);
  endElement(body, S_manifest);
  ns(body, 0x0101);

  Bytes file;
  p16(file, 0x0003);
  p16(file, 8);
  p32(file, 8 + static_cast<std::uint32_t>(body.size()));
  file.insert(file.end(), body.begin(), body.end());
  return file;
}

std::string withoutFactoryLine(const std::string& text) {  // the dump minus the attribute we change
  std::string out = text;
  const std::string key = " android:appComponentFactory=\"";
  const std::size_t at = out.find(key);
  if (at != std::string::npos) out.erase(at, out.find('"', at + key.size()) + 1 - at);
  return out;
}

void testReadAndEdit(bool utf8) {
  std::printf("apk: axml %s pool\n", utf8 ? "UTF-8" : "UTF-16");
  const Bytes in = sampleManifest(utf8);
  const std::string text = axmlToText(in);
  CHECK(text.find("<manifest package=\"com.example\">") != std::string::npos);
  CHECK(text.find("<application android:icon=\"@0x7f080001\" android:name=\"com.example.App\" android:debuggable=\"true\" "
                  "android:appComponentFactory=\"androidx.core.app.CoreComponentFactory\">") != std::string::npos);
  CHECK(text.find("  <activity android:name=\"com.example.Main\">") != std::string::npos);  // nesting depth is right

  CHECK(readApplicationString(in, kAttrAppComponentFactory) == "androidx.core.app.CoreComponentFactory");
  CHECK(readApplicationString(in, kAttrName) == "com.example.App");

  const AxmlEdit edit = setApplicationString(in, kAttrAppComponentFactory, "org.lumen.loader.LumenFactory");
  CHECK(edit.ok && edit.error.empty() && !edit.data.empty());
  CHECK(readApplicationString(edit.data, kAttrAppComponentFactory) == "org.lumen.loader.LumenFactory");
  CHECK(readApplicationString(edit.data, kAttrName) == "com.example.App");  // neighbours untouched
  const std::string after = axmlToText(edit.data);
  CHECK(after.find("android:appComponentFactory=\"org.lumen.loader.LumenFactory\"") != std::string::npos);
  CHECK(withoutFactoryLine(after) == withoutFactoryLine(text));           // nothing else changed
  CHECK(edit.data.size() > in.size() && edit.data.size() % 4 == 0);        // chunks stay 4-byte aligned
  const std::uint32_t declared = static_cast<std::uint32_t>(edit.data[4] | (edit.data[5] << 8) | (edit.data[6] << 16) | (edit.data[7] << 24));
  CHECK(declared == edit.data.size());                                     // the size in the header is right

  const AxmlEdit twice = setApplicationString(edit.data, kAttrAppComponentFactory, "a.B");  // editing the edited file works
  CHECK(twice.ok && readApplicationString(twice.data, kAttrAppComponentFactory) == "a.B");
  CHECK(axmlToText(twice.data).find("android:name=\"com.example.Main\"") != std::string::npos);

  std::string longName = "org.lumen." + std::string(200, 'x') + ".Factory";  // needs the two-byte length form in UTF-8
  const AxmlEdit big = setApplicationString(in, kAttrAppComponentFactory, longName);
  CHECK(big.ok && readApplicationString(big.data, kAttrAppComponentFactory) == longName);
}

void testRefusals() {
  std::puts("apk: axml refusals");
  const Bytes in = sampleManifest(false);
  CHECK(!setApplicationString(in, 0x01010123, "x.Y").ok);                                  // no such attribute
  CHECK(setApplicationString(in, 0x01010123, "x.Y").error.find("no such attribute") != std::string::npos);
  CHECK(!setApplicationString(in, 0x0101000f, "x.Y").ok);                                  // a boolean, not a string
  CHECK(!setApplicationString(in, 0x01010002, "x.Y").ok);                                  // a reference, not a string
  CHECK(!setApplicationString(in, kAttrAppComponentFactory, "").ok);                       // empty
  CHECK(!setApplicationString(in, kAttrAppComponentFactory, "org.lumen.Fäctory").ok);      // not ASCII
  CHECK(!readApplicationString(in, 0x0101000f).has_value());
  CHECK(!readApplicationString(Bytes{}, kAttrName).has_value() && axmlToText(Bytes{}).empty());
  Bytes notXml(64, 0x41);
  CHECK(!setApplicationString(notXml, kAttrName, "a.B").ok && axmlToText(notXml).empty());

  Bytes styled = in;  // a pool with styled strings is refused, not mangled
  styled[8 + 12] = 1;
  CHECK(!setApplicationString(styled, kAttrAppComponentFactory, "a.B").ok);
}

// Input comes from a file we did not write: no prefix, no flipped byte may crash (ASan and UBSan watch).
void testHostileInput() {
  std::puts("apk: axml damaged input");
  for (bool utf8 : {false, true}) {
    const Bytes in = sampleManifest(utf8);
    for (std::size_t n = 0; n < in.size(); ++n) {
      const Bytes cut(in.begin(), in.begin() + static_cast<std::ptrdiff_t>(n));
      (void)axmlToText(cut);
      (void)readApplicationString(cut, kAttrAppComponentFactory);
      (void)setApplicationString(cut, kAttrAppComponentFactory, "a.B");
    }
    std::uint32_t seed = 12345;
    for (int round = 0; round < 3000; ++round) {
      Bytes m = in;
      for (int k = 0; k < 3; ++k) {
        seed = seed * 1664525u + 1013904223u;
        m[(seed >> 8) % m.size()] = static_cast<std::uint8_t>(seed >> 24);
      }
      (void)axmlToText(m);
      const AxmlEdit e = setApplicationString(m, kAttrAppComponentFactory, "org.lumen.loader.LumenFactory");
      if (e.ok) (void)axmlToText(e.data);
    }
    CHECK(true);  // reaching here without a sanitizer report is the result
  }
}


// ---------------------------------------------------------------------------------------------
// SHA-256, ZIP repacking, APK v2 signing, the patcher
// ---------------------------------------------------------------------------------------------
std::string hex(const std::uint8_t* p, std::size_t n) {
  static const char* d = "0123456789abcdef";
  std::string s;
  for (std::size_t i = 0; i < n; ++i) {
    s.push_back(d[p[i] >> 4]);
    s.push_back(d[p[i] & 15]);
  }
  return s;
}

std::string sha256Hex(const std::string& text) {
  Sha256 h;
  h.update(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
  const auto d = h.finish();
  return hex(d.data(), d.size());
}

void testSha256() {
  std::puts("apk: sha256");
  CHECK(sha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  CHECK(sha256Hex(std::string(1000000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  // the same bytes fed in odd pieces give the same digest (block boundaries must not matter)
  const std::string text(1000, 'x');
  Sha256 whole;
  whole.update(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
  const auto want = whole.finish();
  for (std::size_t piece : {1u, 3u, 63u, 64u, 65u, 127u, 999u}) {
    Sha256 h;
    for (std::size_t off = 0; off < text.size(); off += piece)
      h.update(reinterpret_cast<const std::uint8_t*>(text.data()) + off, std::min(piece, text.size() - off));
    CHECK(h.finish() == want);
  }
  for (std::size_t len : {55u, 56u, 57u, 63u, 64u, 65u}) {  // padding edge cases around the 56-byte mark
    const std::string a(len, 'q');
    CHECK(sha256Hex(a).size() == 64);
  }
  CHECK(sha256Hex(std::string(55, 'a')) == "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318");
  CHECK(sha256Hex(std::string(56, 'a')) == "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a");
  CHECK(sha256Hex(std::string(64, 'a')) == "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb");
}

std::string tempPath(const std::string& name) {
  static int counter = 0;
  return (std::filesystem::temp_directory_path() / ("lumen_apk_test_" + std::to_string(::getpid()) + "_" + std::to_string(counter++) + "_" + name)).string();
}

struct TempFiles {
  std::vector<std::string> paths;
  std::string make(const std::string& name) {
    paths.push_back(tempPath(name));
    return paths.back();
  }
  ~TempFiles() {
    for (const auto& p : paths) std::remove(p.c_str());
  }
};

void put16(Bytes& b, std::uint32_t v) {
  b.push_back(static_cast<std::uint8_t>(v));
  b.push_back(static_cast<std::uint8_t>(v >> 8));
}
void put32(Bytes& b, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}

struct SrcEntry {
  std::string name;
  Bytes data;
  bool deflate;
  bool dataDescriptor;     // like many tools: sizes are zero in the local header and follow the data
  std::string localExtra;  // junk in the local header that a repack must not trip over
  SrcEntry(std::string n, Bytes d, bool z, bool descriptor = false, std::string extra = {})
      : name(std::move(n)), data(std::move(d)), deflate(z), dataDescriptor(descriptor), localExtra(std::move(extra)) {}
};

// Writes a ZIP by hand (so the test does not depend on the code under test).
Bytes makeZip(const std::vector<SrcEntry>& entries) {
  Bytes out, cd;
  for (const SrcEntry& e : entries) {
    Bytes body = e.data;
    if (e.deflate) {
      z_stream z{};
      deflateInit2(&z, 6, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
      Bytes tmp(deflateBound(&z, static_cast<uLong>(e.data.size())) + 16);
      z.next_in = const_cast<Bytef*>(e.data.data());
      z.avail_in = static_cast<uInt>(e.data.size());
      z.next_out = tmp.data();
      z.avail_out = static_cast<uInt>(tmp.size());
      deflate(&z, Z_FINISH);
      tmp.resize(z.total_out);
      deflateEnd(&z);
      body = tmp;
    }
    const std::uint32_t crc = static_cast<std::uint32_t>(crc32(0, e.data.data(), static_cast<uInt>(e.data.size())));
    const std::uint32_t offset = static_cast<std::uint32_t>(out.size());
    put32(out, 0x04034b50);
    put16(out, 20);
    put16(out, e.dataDescriptor ? 0x0008 : 0);
    put16(out, e.deflate ? 8 : 0);
    put16(out, 0);
    put16(out, 0x21);
    put32(out, e.dataDescriptor ? 0 : crc);
    put32(out, e.dataDescriptor ? 0 : static_cast<std::uint32_t>(body.size()));
    put32(out, e.dataDescriptor ? 0 : static_cast<std::uint32_t>(e.data.size()));
    put16(out, static_cast<std::uint32_t>(e.name.size()));
    put16(out, static_cast<std::uint32_t>(e.localExtra.size()));
    out.insert(out.end(), e.name.begin(), e.name.end());
    out.insert(out.end(), e.localExtra.begin(), e.localExtra.end());
    out.insert(out.end(), body.begin(), body.end());
    if (e.dataDescriptor) {
      put32(out, 0x08074b50);
      put32(out, crc);
      put32(out, static_cast<std::uint32_t>(body.size()));
      put32(out, static_cast<std::uint32_t>(e.data.size()));
    }
    put32(cd, 0x02014b50);
    put16(cd, 0x031e);
    put16(cd, 20);
    put16(cd, e.dataDescriptor ? 0x0008 : 0);
    put16(cd, e.deflate ? 8 : 0);
    put16(cd, 0);
    put16(cd, 0x21);
    put32(cd, crc);
    put32(cd, static_cast<std::uint32_t>(body.size()));
    put32(cd, static_cast<std::uint32_t>(e.data.size()));
    put16(cd, static_cast<std::uint32_t>(e.name.size()));
    put16(cd, 0);
    put16(cd, 0);
    put16(cd, 0);
    put16(cd, 0);
    put32(cd, 0);
    put32(cd, offset);
    cd.insert(cd.end(), e.name.begin(), e.name.end());
  }
  const std::uint32_t cdOffset = static_cast<std::uint32_t>(out.size());
  out.insert(out.end(), cd.begin(), cd.end());
  put32(out, 0x06054b50);
  put16(out, 0);
  put16(out, 0);
  put16(out, static_cast<std::uint32_t>(entries.size()));
  put16(out, static_cast<std::uint32_t>(entries.size()));
  put32(out, static_cast<std::uint32_t>(cd.size()));
  put32(out, cdOffset);
  put16(out, 0);
  return out;
}

void writeFile(const std::string& path, const Bytes& b) {
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
}
Bytes readFile(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return Bytes((std::istreambuf_iterator<char>(f)), {});
}
Bytes bytesOf(const std::string& s) { return Bytes(s.begin(), s.end()); }
std::uint32_t rd32(const Bytes& b, std::size_t o) { return static_cast<std::uint32_t>(b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (static_cast<std::uint32_t>(b[o + 3]) << 24)); }
std::uint32_t rd16(const Bytes& b, std::size_t o) { return static_cast<std::uint32_t>(b[o] | (b[o + 1] << 8)); }

struct Located {
  std::string name;
  std::uint32_t method;
  std::uint64_t dataStart;
  std::uint32_t csize;
};

// Reads the central directory of a ZIP we wrote and finds where each entry's data begins.
std::vector<Located> locate(const Bytes& zip) {
  std::vector<Located> out;
  std::size_t eocd = zip.size() - 22;
  while (rd32(zip, eocd) != 0x06054b50) --eocd;
  std::size_t p = rd32(zip, eocd + 16);
  for (std::uint32_t i = 0, n = rd16(zip, eocd + 10); i < n; ++i) {
    const std::uint32_t local = rd32(zip, p + 42);
    Located l;
    l.method = rd16(zip, p + 10);
    l.csize = rd32(zip, p + 20);
    l.name.assign(reinterpret_cast<const char*>(&zip[p + 46]), rd16(zip, p + 28));
    l.dataStart = local + 30 + rd16(zip, local + 26) + rd16(zip, local + 28);
    out.push_back(l);
    p += 46 + rd16(zip, p + 28) + rd16(zip, p + 30) + rd16(zip, p + 32);
  }
  return out;
}

void testNextDexName() {
  std::puts("apk: next dex name");
  CHECK(nextDexName({}) == "classes.dex");  // never "classes1.dex": the loader would not see it
  CHECK(nextDexName({"classes.dex"}) == "classes2.dex");
  CHECK(nextDexName({"classes.dex", "classes2.dex", "classes3.dex", "classes4.dex"}) == "classes5.dex");
  CHECK(nextDexName({"classes4.dex", "classes.dex", "classes2.dex"}) == "classes5.dex");  // order does not matter
  CHECK(nextDexName({"classes.dex", "classes10.dex"}) == "classes11.dex");
  CHECK(nextDexName({"classes.dex", "lib/arm64-v8a/classes7.dex", "classesX.dex", "classes02.dex"}) == "classes2.dex");  // only real dex names count
}

void testZipRepack() {
  std::puts("apk: zip repack");
  TempFiles tmp;
  Bytes big(3 * 1024 * 1024 + 17);
  std::uint32_t seed = 7;
  for (auto& b : big) {
    seed = seed * 1103515245u + 12345u;
    b = static_cast<std::uint8_t>(seed >> 16);
  }
  const std::string text(5000, 'z');
  std::vector<SrcEntry> src = {
      {"AndroidManifest.xml", bytesOf("old manifest " + text), true},
      {"classes.dex", bytesOf("dex-one " + text), true, true},                       // with a data descriptor
      {"resources.arsc", Bytes(1001, 0x11), false},                                   // stored, odd size
      {"lib/arm64-v8a/libgame.so", big, false, false, std::string("\x34\x12\x03\x00xyz", 7)},  // stored, junk extra field
      {"lib/arm64-v8a/libother.so", Bytes(123, 0x22), false},
      {"assets/a.txt", bytesOf(text), true},
      {"META-INF/MANIFEST.MF", bytesOf("Manifest-Version: 1.0"), true},
      {"META-INF/CERT.SF", bytesOf("sf"), true},
      {"META-INF/CERT.RSA", bytesOf("rsa"), false},
      {"META-INF/services/x", bytesOf("keep"), true},
      {"drop/me.txt", bytesOf("bye"), true},
      {"dir/", Bytes{}, false},
  };
  const std::string in = tmp.make("in.zip"), out = tmp.make("out.zip");
  writeFile(in, makeZip(src));

  RepackPlan plan;
  plan.drop = {"drop/me.txt"};
  plan.put.push_back(NewEntry{"AndroidManifest.xml", bytesOf("NEW MANIFEST"), false, 0});
  plan.put.push_back(NewEntry{"classes2.dex", bytesOf("loader"), true, 4});
  plan.put.push_back(NewEntry{"lib/arm64-v8a/liblumen.so", Bytes(100, 0x33), true, 16384});
  const ZipResult r = repackZip(in, out, plan);
  CHECK(r.ok && r.error.empty());
  if (!r.ok) return;

  std::vector<std::string> names;
  CHECK(listZip(out, names).ok);
  const std::vector<std::string> want = {"AndroidManifest.xml", "classes.dex", "resources.arsc", "lib/arm64-v8a/libgame.so", "lib/arm64-v8a/libother.so",
                                         "assets/a.txt", "META-INF/services/x", "dir/", "classes2.dex", "lib/arm64-v8a/liblumen.so"};
  CHECK(names == want);  // original order kept, signature files and the dropped entry gone, new entries last

  Bytes got;
  CHECK(readZipEntry(out, "AndroidManifest.xml", got).ok && got == bytesOf("NEW MANIFEST"));  // replaced in place
  CHECK(readZipEntry(out, "classes.dex", got).ok && got == bytesOf("dex-one " + text));       // descriptor entry survives
  CHECK(readZipEntry(out, "lib/arm64-v8a/libgame.so", got).ok && got == big);                 // big stored entry intact
  CHECK(readZipEntry(out, "resources.arsc", got).ok && got == Bytes(1001, 0x11));
  CHECK(readZipEntry(out, "assets/a.txt", got).ok && got == bytesOf(text));
  CHECK(readZipEntry(out, "classes2.dex", got).ok && got == bytesOf("loader"));
  CHECK(readZipEntry(out, "lib/arm64-v8a/liblumen.so", got).ok && got == Bytes(100, 0x33));
  CHECK(!readZipEntry(out, "META-INF/CERT.RSA", got).ok && !readZipEntry(out, "drop/me.txt", got).ok);

  const Bytes outBytes = readFile(out);
  bool aligned = true;
  for (const Located& l : locate(outBytes)) {
    if (l.method != 0 || l.name.back() == '/') continue;
    const std::uint64_t need = l.name.size() > 3 && l.name.compare(l.name.size() - 3, 3, ".so") == 0 ? 16384 : 4;
    if (l.csize > 0 && l.dataStart % need != 0) aligned = false;
  }
  CHECK(aligned);  // stored data: 4 bytes, native libraries 16 KB (zipalign -p style)
  CHECK(outBytes.size() > 3 * 1024 * 1024);

  // the same repack, nothing to change: still a valid, equal-content ZIP
  const std::string again = tmp.make("again.zip");
  RepackPlan none;
  CHECK(repackZip(out, again, none).ok);
  CHECK(readZipEntry(again, "lib/arm64-v8a/libgame.so", got).ok && got == big);

  // damaged input: an error, never a crash and never a leftover output
  const Bytes good = makeZip(src);
  const std::string bad = tmp.make("bad.zip"), badOut = tmp.make("bad_out.zip");
  for (std::size_t n : {std::size_t{0}, std::size_t{10}, std::size_t{21}, good.size() / 2, good.size() - 1}) {
    writeFile(bad, Bytes(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(n)));
    CHECK(!repackZip(bad, badOut, none).ok);
    CHECK(!std::filesystem::exists(badOut));
  }
  CHECK(!repackZip(tmp.make("missing.zip"), badOut, none).ok);
  std::uint32_t s2 = 99;
  for (int round = 0; round < 400; ++round) {  // flipped bytes in the structure
    Bytes m = good;
    for (int k = 0; k < 3; ++k) {
      s2 = s2 * 1664525u + 1013904223u;
      m[(s2 >> 8) % m.size()] = static_cast<std::uint8_t>(s2 >> 24);
    }
    writeFile(bad, m);
    (void)repackZip(bad, badOut, plan);
    std::remove(badOut.c_str());
  }
  CHECK(true);
}

bool haveOpenssl() { return std::system("openssl version > /dev/null 2>&1") == 0; }

struct TestKey {
  SigningKey key;
  std::string pubPem;
};

TestKey makeTestKey(TempFiles& tmp) {
  TestKey k;
  const std::string pem = tmp.make("key.pem"), crt = tmp.make("cert.pem"), der = tmp.make("cert.der"), pub = tmp.make("pub.der");
  k.pubPem = tmp.make("pub.pem");
  const std::string cmds[] = {"openssl req -x509 -newkey rsa:2048 -nodes -keyout '" + pem + "' -out '" + crt + "' -days 3650 -subj '/CN=Lumen Test' > /dev/null 2>&1",
                              "openssl x509 -in '" + crt + "' -outform DER -out '" + der + "'",
                              "openssl pkey -in '" + pem + "' -pubout -outform DER -out '" + pub + "'",
                              "openssl pkey -in '" + pem + "' -pubout -out '" + k.pubPem + "'"};
  for (const auto& c : cmds)
    if (std::system(c.c_str()) != 0) std::fprintf(stderr, "  openssl command failed: %s\n", c.c_str());
  k.key.certificateDer = readFile(der);
  k.key.publicKeyDer = readFile(pub);
  k.key.sign = [pem, &tmp](const Bytes& data, Bytes& sig) {
    const std::string in = tmp.make("tosign.bin"), outSig = tmp.make("sig.bin");
    writeFile(in, data);
    const int rc = std::system(("openssl dgst -sha256 -sign '" + pem + "' -out '" + outSig + "' '" + in + "'").c_str());
    sig = readFile(outSig);
    return rc == 0 && !sig.empty();
  };
  return k;
}

struct Block {
  bool ok = false;
  std::uint64_t start = 0, cdOffset = 0, cdSize = 0;
  Bytes signedData, signature, publicKey;
  Bytes contentDigest;
};

Block parseSigningBlock(const Bytes& apk) {
  Block b;
  std::size_t eocd = apk.size() - 22;
  while (rd32(apk, eocd) != 0x06054b50) --eocd;
  b.cdOffset = rd32(apk, eocd + 16);
  b.cdSize = rd32(apk, eocd + 12);
  if (std::memcmp(&apk[b.cdOffset - 16], "APK Sig Block 42", 16) != 0) return b;
  const std::uint64_t size = rd32(apk, b.cdOffset - 24) | (static_cast<std::uint64_t>(rd32(apk, b.cdOffset - 20)) << 32);
  b.start = b.cdOffset - size - 8;
  if (rd32(apk, b.start) != size) return b;                                  // size repeated at the start
  std::size_t p = b.start + 8;
  if (rd32(apk, p + 8) != 0x7109871a) return b;                              // pair: length(8) id(4)
  p += 12 + 4 + 4;                                                           // value: signers length, signer length
  const std::uint32_t signedLen = rd32(apk, p);
  b.signedData.assign(apk.begin() + static_cast<std::ptrdiff_t>(p + 4), apk.begin() + static_cast<std::ptrdiff_t>(p + 4 + signedLen));
  std::size_t q = p + 4 + signedLen + 4 + 4 + 4;                             // signatures length, record length, algorithm
  const std::uint32_t sigLen = rd32(apk, q);
  b.signature.assign(apk.begin() + static_cast<std::ptrdiff_t>(q + 4), apk.begin() + static_cast<std::ptrdiff_t>(q + 4 + sigLen));
  q += 4 + sigLen;
  const std::uint32_t keyLen = rd32(apk, q);
  b.publicKey.assign(apk.begin() + static_cast<std::ptrdiff_t>(q + 4), apk.begin() + static_cast<std::ptrdiff_t>(q + 4 + keyLen));
  b.contentDigest.assign(b.signedData.begin() + 16, b.signedData.begin() + 16 + 32);  // digests length, record length, algorithm, digest length
  b.ok = true;
  return b;
}

// The verifier's way to compute the digest, written again here from the spec, over the OUTPUT file.
Bytes expectedDigest(const Bytes& apk, const Block& b) {
  Bytes eocd(apk.begin() + static_cast<std::ptrdiff_t>(b.cdOffset + b.cdSize), apk.end());
  for (int i = 0; i < 4; ++i) eocd[16 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(b.start >> (8 * i));
  std::vector<Sha256::Digest> chunks;
  auto section = [&](const std::uint8_t* p, std::size_t n) {
    for (std::size_t off = 0; off < n; off += 1 << 20) {
      const std::size_t len = std::min<std::size_t>(1 << 20, n - off);
      Sha256 h;
      const std::uint8_t head[5] = {0xA5, static_cast<std::uint8_t>(len), static_cast<std::uint8_t>(len >> 8), static_cast<std::uint8_t>(len >> 16), 0};
      h.update(head, 5);
      h.update(p + off, len);
      chunks.push_back(h.finish());
    }
  };
  section(apk.data(), b.start);
  section(apk.data() + b.cdOffset, b.cdSize);
  section(eocd.data(), eocd.size());
  Sha256 top;
  const std::uint8_t head[5] = {0x5A, static_cast<std::uint8_t>(chunks.size()), 0, 0, 0};
  top.update(head, 5);
  for (const auto& d : chunks) top.update(d.data(), d.size());
  const auto d = top.finish();
  return Bytes(d.begin(), d.end());
}

void testSigning() {
  if (!haveOpenssl()) {
    std::puts("apk: signing SKIPPED (no openssl on this machine)");
    return;
  }
  std::puts("apk: v2 signing");
  TempFiles tmp;
  TestKey k = makeTestKey(tmp);
  CHECK(!k.key.certificateDer.empty() && !k.key.publicKeyDer.empty());

  Bytes big(2 * 1024 * 1024 + 123, 0x5a);  // more than one 1 MiB piece, and a ragged last piece
  const std::string in = tmp.make("plain.zip"), out = tmp.make("signed.apk");
  writeFile(in, makeZip({{"AndroidManifest.xml", bytesOf("m"), true}, {"big.bin", big, false}, {"a.txt", bytesOf("hello"), true}}));
  const SignResult r = signApkV2(in, out, k.key);
  CHECK(r.ok && r.error.empty());
  if (!r.ok) return;

  const Bytes plain = readFile(in), apk = readFile(out);
  const Block b = parseSigningBlock(apk);
  CHECK(b.ok);
  if (!b.ok) return;
  CHECK(b.publicKey == k.key.publicKeyDer);
  CHECK(Bytes(apk.begin(), apk.begin() + static_cast<std::ptrdiff_t>(b.start)) == Bytes(plain.begin(), plain.begin() + static_cast<std::ptrdiff_t>(b.start)));  // entries untouched
  std::vector<std::string> names;
  CHECK(listZip(out, names).ok && names.size() == 3);                                   // still a readable ZIP
  CHECK(b.contentDigest == expectedDigest(apk, b));                                      // digest matches the output file
  // the RSA signature is valid for the signed data (checked by openssl, independent of our code)
  const std::string data = tmp.make("sd.bin"), sig = tmp.make("sd.sig");
  writeFile(data, b.signedData);
  writeFile(sig, b.signature);
  CHECK(std::system(("openssl dgst -sha256 -verify '" + k.pubPem + "' -signature '" + sig + "' '" + data + "' > /dev/null 2>&1").c_str()) == 0);

  Bytes tampered = b.signedData;  // a flipped byte must make that check fail (the check itself is meaningful)
  tampered[40] ^= 1;
  writeFile(data, tampered);
  CHECK(std::system(("openssl dgst -sha256 -verify '" + k.pubPem + "' -signature '" + sig + "' '" + data + "' > /dev/null 2>&1").c_str()) != 0);

  // signing an already signed APK replaces the old block instead of stacking a second one
  const std::string again = tmp.make("signed_again.apk");
  CHECK(signApkV2(out, again, k.key).ok);
  const Bytes apk2 = readFile(again);
  const Block b2 = parseSigningBlock(apk2);
  CHECK(b2.ok && apk2.size() == apk.size() && b2.contentDigest == expectedDigest(apk2, b2) && b2.contentDigest == b.contentDigest);

  // refusals
  SigningKey broken = k.key;
  broken.sign = [](const Bytes&, Bytes&) { return false; };
  const std::string none = tmp.make("none.apk");
  CHECK(!signApkV2(in, none, broken).ok && !std::filesystem::exists(none));
  SigningKey empty;
  CHECK(!signApkV2(in, none, empty).ok);
  writeFile(none, Bytes(100, 7));
  CHECK(!signApkV2(none, tmp.make("x.apk"), k.key).ok);  // not a ZIP
}

void testPatcher() {
  std::puts("apk: patcher");
  TempFiles tmp;
  const Bytes manifest = sampleManifest(false);
  const Bytes dex = bytesOf("DEXLOADER");
  const std::string base = tmp.make("base.apk"), out = tmp.make("base_patched.apk");
  writeFile(base, makeZip({{"AndroidManifest.xml", manifest, true},
                           {"classes.dex", bytesOf("d1"), true},
                           {"classes2.dex", bytesOf("d2"), true},
                           {"resources.arsc", Bytes(64, 1), false},
                           {"META-INF/CERT.SF", bytesOf("old"), true}}));

  PatchOptions opt;
  opt.patchManifest = true;
  opt.loaderDex = dex;
  PatchResult r = patchApk(base, out, opt);
  CHECK(r.ok && r.note.find("classes3.dex") != std::string::npos);
  Bytes got;
  CHECK(readZipEntry(out, "AndroidManifest.xml", got).ok);
  CHECK(readApplicationString(got, kAttrAppComponentFactory) == kLoaderFactoryClass);
  CHECK(readApplicationString(got, kAttrName) == "com.example.App");  // the app's own class stays
  CHECK(readZipEntry(out, "classes3.dex", got).ok && got == dex);
  CHECK(!readZipEntry(out, "META-INF/CERT.SF", got).ok);

  // patching the patched file again does not add a second loader
  const std::string twice = tmp.make("twice.apk");
  r = patchApk(out, twice, opt);
  CHECK(r.ok && r.note.find("already") != std::string::npos);
  std::vector<std::string> names;
  CHECK(listZip(twice, names).ok && std::count(names.begin(), names.end(), "classes3.dex") == 1 && std::count(names.begin(), names.end(), "classes4.dex") == 0);

  // a split: only add files (no manifest work)
  PatchOptions libs;
  libs.files.push_back(NewEntry{"lib/arm64-v8a/liblumen.so", Bytes(50, 9), true, 16384});
  const std::string split = tmp.make("split.apk");
  r = patchApk(base, split, libs);
  CHECK(r.ok && readZipEntry(split, "lib/arm64-v8a/liblumen.so", got).ok);
  CHECK(readZipEntry(split, "AndroidManifest.xml", got).ok && got == manifest);  // manifest untouched

  // refusals, each with a reason
  const std::string noFactory = tmp.make("nofactory.apk");
  writeFile(noFactory, makeZip({{"AndroidManifest.xml", sampleManifest(false, "x.Y", false), true}}));
  r = patchApk(noFactory, tmp.make("o0.apk"), opt);
  CHECK(!r.ok && r.error.find("appComponentFactory") != std::string::npos);  // says what is missing
  writeFile(noFactory, makeZip({{"AndroidManifest.xml", bytesOf("not a manifest"), true}}));
  CHECK(!patchApk(noFactory, tmp.make("o1.apk"), opt).ok);
  writeFile(noFactory, makeZip({{"classes.dex", bytesOf("d"), true}}));
  r = patchApk(noFactory, tmp.make("o2.apk"), opt);
  CHECK(!r.ok && r.error.find("AndroidManifest.xml") != std::string::npos);
  PatchOptions noDex = opt;
  noDex.loaderDex.clear();
  CHECK(!patchApk(base, tmp.make("o3.apk"), noDex).ok);
  CHECK(!patchApk(tmp.make("missing.apk"), tmp.make("o4.apk"), opt).ok);

  if (haveOpenssl()) {  // the whole path: patch and sign
    TestKey k = makeTestKey(tmp);
    const std::string signedApk = tmp.make("final.apk");
    r = patchAndSignApk(base, signedApk, opt, k.key);
    CHECK(r.ok && r.note.find("signed") != std::string::npos);
    const Bytes apk = readFile(signedApk);
    const Block b = parseSigningBlock(apk);
    CHECK(b.ok && b.contentDigest == expectedDigest(apk, b));
    CHECK(!std::filesystem::exists(signedApk + ".unsigned"));  // the temporary file is gone
  }
}

// The real manifest of the installed game, when its path is in LUMEN_TEST_MANIFEST (not kept in the repo).
void testRealManifest() {
  const char* path = std::getenv("LUMEN_TEST_MANIFEST");
  if (!path) return;
  std::puts("apk: axml on the real manifest");
  std::ifstream f(path, std::ios::binary);
  const Bytes in((std::istreambuf_iterator<char>(f)), {});
  CHECK(!in.empty() && !axmlToText(in).empty());
  const auto before = readApplicationString(in, kAttrAppComponentFactory);
  CHECK(before.has_value());
  const AxmlEdit e = setApplicationString(in, kAttrAppComponentFactory, "org.lumen.loader.LumenFactory");
  CHECK(e.ok && readApplicationString(e.data, kAttrAppComponentFactory) == "org.lumen.loader.LumenFactory");
  CHECK(withoutFactoryLine(axmlToText(e.data)) == withoutFactoryLine(axmlToText(in)));
}

}  // namespace

void runApkTests(int& checks, int& failed) {
  g_checks = &checks;
  g_failed = &failed;
  testReadAndEdit(false);
  testReadAndEdit(true);
  testRefusals();
  testHostileInput();
  testSha256();
  testNextDexName();
  testZipRepack();
  testSigning();
  testPatcher();
  testRealManifest();
}
