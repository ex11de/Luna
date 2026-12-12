// SPDX-License-Identifier: AGPL-3.0-only
// Resource-pack tests. Called from core_tests.cpp.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <unistd.h>

#include "lumen/fs_util.hpp"
#include "lumen/json.hpp"
#include "lumen/log.hpp"
#include "lumen/pack/checksum.hpp"
#include "lumen/pack/pack_builder.hpp"
#include "lumen/pack/pack_install.hpp"
#include "lumen/pack/png.hpp"
#include "lumen/pack/slots.hpp"
#include "lumen/pack/uuid.hpp"
#include "lumen/pack/zip_writer.hpp"

using namespace lumen;
using namespace lumen::pack;
namespace fs = std::filesystem;

static int* g_checks = nullptr;
static int* g_failed = nullptr;

#define CHECK(cond)                                                              \
  do {                                                                           \
    ++*g_checks;                                                                 \
    if (!(cond)) {                                                               \
      ++*g_failed;                                                               \
      std::fprintf(stderr, "  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);     \
    }                                                                            \
  } while (0)

namespace {

using Bytes = std::vector<std::uint8_t>;

Bytes bytesOf(const char* s) { return Bytes(s, s + std::strlen(s)); }

Bytes solidPng(std::uint32_t w, std::uint32_t h, std::uint8_t r = 200, std::uint8_t g = 40, std::uint8_t b = 40) {
  Bytes px(static_cast<std::size_t>(w) * h * 4);
  for (std::size_t i = 0; i < px.size(); i += 4) {
    px[i] = r;
    px[i + 1] = g;
    px[i + 2] = b;
    px[i + 3] = 255;
  }
  return encodePngRgba(w, h, px);
}

std::uint32_t rd16(const Bytes& b, std::size_t p) { return b[p] | (b[p + 1] << 8); }
std::uint32_t rd32(const Bytes& b, std::size_t p) { return rd16(b, p) | (rd16(b, p + 2) << 16); }

// Independent ZIP reader (central directory based), used to verify what the writer produced.
bool readZip(const Bytes& z, std::map<std::string, Bytes>& out) {
  if (z.size() < 22 || rd32(z, z.size() - 22) != 0x06054B50) return false;
  const std::size_t count = rd16(z, z.size() - 22 + 10);
  std::size_t p = rd32(z, z.size() - 22 + 16);
  for (std::size_t i = 0; i < count; ++i) {
    if (p + 46 > z.size() || rd32(z, p) != 0x02014B50) return false;
    const std::uint32_t crc = rd32(z, p + 16), csize = rd32(z, p + 20), usize = rd32(z, p + 24);
    const std::size_t nameLen = rd16(z, p + 28), extraLen = rd16(z, p + 30), commentLen = rd16(z, p + 32);
    const std::size_t local = rd32(z, p + 42);
    const std::string name(z.begin() + static_cast<std::ptrdiff_t>(p + 46), z.begin() + static_cast<std::ptrdiff_t>(p + 46 + nameLen));
    if (rd16(z, p + 10) != 0 || csize != usize) return false;  // stored only
    if (local + 30 > z.size() || rd32(z, local) != 0x04034B50) return false;
    const std::size_t dataStart = local + 30 + rd16(z, local + 26) + rd16(z, local + 28);
    if (dataStart + usize > z.size()) return false;
    Bytes data(z.begin() + static_cast<std::ptrdiff_t>(dataStart), z.begin() + static_cast<std::ptrdiff_t>(dataStart + usize));
    if (crc32(data.data(), data.size()) != crc) return false;
    out[name] = std::move(data);
    p += 46 + nameLen + extraLen + commentLen;
  }
  return true;
}

struct TempDir {
  fs::path path;
  TempDir() {
    static int n = 0;
    path = fs::temp_directory_path() / ("lumen_pack_test_" + std::to_string(::getpid()) + "_" + std::to_string(n++));
    fs::remove_all(path);
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

std::string slurp(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

void silent(LogLevel, const char*, const char*) {}

}  // namespace

static void testChecksums() {
  std::puts("pack: checksums");
  const Bytes digits = bytesOf("123456789");
  CHECK(crc32(digits.data(), digits.size()) == 0xCBF43926u);  // the standard check value
  CHECK(crc32(nullptr, 0) == 0);
  const std::uint32_t partial = crc32(digits.data(), 4);
  CHECK(crc32(digits.data() + 4, 5, partial) == 0xCBF43926u);  // chaining
  const Bytes wiki = bytesOf("Wikipedia");
  CHECK(adler32(wiki.data(), wiki.size()) == 0x11E60398u);
  CHECK(adler32(nullptr, 0) == 1);
}

static void testZip() {
  std::puts("pack: zip writer");
  CHECK(isSafeArchivePath("manifest.json") && isSafeArchivePath("textures/items/a.png"));
  for (const char* bad : {"", "/abs", "a//b", "../x", "a/../b", "a/./b", "a\\b", "dir/", "a\x01"})
    CHECK(!isSafeArchivePath(bad));
  CHECK(!isSafeArchivePath(std::string(256, 'a')));

  ZipWriter empty;
  std::map<std::string, Bytes> none;
  CHECK(empty.finish().size() == 22 && readZip(empty.finish(), none) && none.empty());

  ZipWriter zip;
  std::string err;
  Bytes big(100000);
  for (std::size_t i = 0; i < big.size(); ++i) big[i] = static_cast<std::uint8_t>(i * 7);
  CHECK(zip.add("manifest.json", std::string_view("{\"a\":1}"), &err));
  CHECK(zip.add("textures/items/big.bin", big, &err));
  CHECK(zip.add("textures/пример.png", bytesOf("utf8 name"), &err));
  CHECK(zip.add("empty.txt", Bytes{}, &err));
  CHECK(!zip.add("manifest.json", std::string_view("dup"), &err) && err == "duplicate path");
  CHECK(!zip.add("../evil", std::string_view("x"), &err) && err == "unsafe path");
  CHECK(zip.count() == 4);

  std::map<std::string, Bytes> files;
  CHECK(readZip(zip.finish(), files));
  CHECK(files.size() == 4 && files["manifest.json"] == bytesOf("{\"a\":1}"));
  CHECK(files["textures/items/big.bin"] == big && files["empty.txt"].empty());
  CHECK(files["textures/пример.png"] == bytesOf("utf8 name"));
  CHECK(zip.finish() == zip.finish());  // reproducible: no timestamps, no randomness
}

static void testPng() {
  std::puts("pack: png");
  std::string err;
  const Bytes ok = solidPng(16, 16);
  auto info = inspectPng(ok, &err);
  CHECK(info && info->width == 16 && info->height == 16 && info->bitDepth == 8 && info->colorType == 6);
  CHECK(inspectPng(solidPng(64, 32))->width == 64 && inspectPng(solidPng(300, 3))->height == 3);  // multi-block IDAT
  CHECK(encodePngRgba(0, 8, Bytes{}).empty() && encodePngRgba(2, 2, Bytes(3)).empty() && encodePngRgba(5000, 1, Bytes(20000)).empty());

  Bytes badSig = ok;
  badSig[1] = 'X';
  CHECK(!inspectPng(badSig, &err) && err.find("signature") != std::string::npos);
  Bytes flipped = ok;
  flipped[ok.size() / 2] ^= 0x55;  // inside IDAT
  CHECK(!inspectPng(flipped, &err) && err.find("checksum") != std::string::npos);
  CHECK(!inspectPng(Bytes(ok.begin(), ok.end() - 5), &err));            // truncated
  CHECK(!inspectPng(Bytes(ok.begin(), ok.begin() + 40), &err));         // cut inside the data
  Bytes trailing = ok;
  trailing.push_back(0);
  CHECK(!inspectPng(trailing, &err));                                    // junk after IEND
  CHECK(!inspectPng(Bytes{}, &err) && !inspectPng(Bytes(10, 0), &err));
  CHECK(!inspectPng(bytesOf("GIF89a not a png at all, but long enough to pass the size check....."), &err));

  Bytes zero = ok;  // width 0 with a repaired IHDR checksum must still be rejected
  for (int i = 0; i < 4; ++i) zero[16 + i] = 0;
  const std::uint32_t crc = crc32(zero.data() + 12, 17);
  for (int i = 0; i < 4; ++i) zero[29 + i] = static_cast<std::uint8_t>(crc >> (24 - 8 * i));
  CHECK(!inspectPng(zero, &err) && err.find("zero") != std::string::npos);

  Bytes badCombo = ok;  // 8-bit palette-less palette image: color type 3 without PLTE
  badCombo[25] = 3;
  const std::uint32_t crc2 = crc32(badCombo.data() + 12, 17);
  for (int i = 0; i < 4; ++i) badCombo[29 + i] = static_cast<std::uint8_t>(crc2 >> (24 - 8 * i));
  CHECK(!inspectPng(badCombo, &err) && err.find("palette") != std::string::npos);
}

static void testUuid() {
  std::puts("pack: uuid");
  const std::string a = randomUuid(), b = randomUuid();
  CHECK(isUuid(a) && isUuid(b) && a != b);
  CHECK(a[14] == '4' && (a[19] == '8' || a[19] == '9' || a[19] == 'a' || a[19] == 'b'));
  CHECK(uuidFromName("s", "My pack") == uuidFromName("s", "My pack"));
  CHECK(uuidFromName("s", "My pack") != uuidFromName("s", "My pack2") && uuidFromName("s", "x") != uuidFromName("t", "x"));
  CHECK(isUuid(uuidFromName("s", "Мой пак")));
  CHECK(uuidFromWords(0, 0) == "00000000-0000-4000-8000-000000000000");
  CHECK(!isUuid("") && !isUuid("00000000-0000-4000-8000-00000000000g") && !isUuid("0000000000004000800000000000000000"));
  CHECK(!isUuid("00000000-0000-4000-8000-00000000000A"));  // upper case is not what we write or accept
}

static void testSlots() {
  std::puts("pack: slots");
  const auto& cat = slotCatalog();
  CHECK(cat.size() == 91);  // 30 tools + 24 armor icons + 12 armor models + 16 blocks + 9 items
  std::map<std::string, int> ids, paths;
  for (const Slot& s : cat) {
    ++ids[s.id];
    ++paths[s.path];
    CHECK(s.path.rfind("textures/", 0) == 0 && s.path.size() > 4 && s.path.substr(s.path.size() - 4) == ".png");
    CHECK(isSafeArchivePath(s.path) && !s.label.empty() && !s.group.empty());
  }
  bool unique = true;
  for (auto& kv : ids) unique = unique && kv.second == 1;
  for (auto& kv : paths) unique = unique && kv.second == 1;
  CHECK(unique);
  CHECK(findSlot("sword_diamond") && findSlot("sword_diamond")->path == "textures/items/diamond_sword.png");
  CHECK(findSlot("sword_wood")->path == "textures/items/wood_sword.png" && findSlot("sword_gold")->path == "textures/items/gold_sword.png");
  CHECK(findSlot("armor_model_diamond_1")->kind == SlotKind::Armor && findSlot("armor_model_diamond_1")->path == "textures/models/armor/diamond_1.png");
  CHECK(findSlot("block_stone")->path == "textures/blocks/stone.png" && findSlot("block_stone")->kind == SlotKind::Square);
  CHECK(findSlot("nope") == nullptr);

  std::string why;
  CHECK(dimensionsOk(SlotKind::Square, 16, 16) && dimensionsOk(SlotKind::Square, 1024, 1024) && dimensionsOk(SlotKind::Square, 8, 8));
  CHECK(!dimensionsOk(SlotKind::Square, 16, 32, &why) && why.find("square") != std::string::npos);
  CHECK(!dimensionsOk(SlotKind::Square, 4, 4) && !dimensionsOk(SlotKind::Square, 2048, 2048));
  CHECK(dimensionsOk(SlotKind::Armor, 64, 32) && dimensionsOk(SlotKind::Armor, 128, 64));
  CHECK(!dimensionsOk(SlotKind::Armor, 64, 64, &why) && why.find("twice") != std::string::npos);
  CHECK(!dimensionsOk(SlotKind::Armor, 32, 16) && !dimensionsOk(SlotKind::Armor, 4096, 2048));
}

static PackSpec goodSpec(const std::string& name = "My pack") {
  PackSpec spec;
  spec.name = name;
  spec.assets.push_back({"sword_diamond", solidPng(16, 16)});
  spec.assets.push_back({"block_stone", solidPng(32, 32, 10, 120, 200)});
  spec.assets.push_back({"armor_model_iron_1", solidPng(64, 32)});
  return spec;
}

static void testBuilder() {
  std::puts("pack: builder");
  PackResult r = buildPack(goodSpec());
  CHECK(r.ok && r.issues.empty());
  CHECK(isUuid(r.packId) && isUuid(r.moduleId) && r.packId != r.moduleId);
  CHECK(r.packId == packIdForName("My pack") && r.packId == buildPack(goodSpec()).packId);  // stable
  CHECK(r.folderName == "Lumen_My_pack_" + r.packId.substr(0, 8) && isSafeFolderName(r.folderName));
  CHECK(r.files.size() == 5 && r.files[0].path == "manifest.json" && r.files[1].path == "pack_icon.png");
  CHECK(r.files[2].path == "textures/blocks/stone.png" && r.files[3].path == "textures/items/diamond_sword.png");  // sorted
  CHECK(r.files[4].path == "textures/models/armor/iron_1.png");

  const std::string text(r.files[0].data.begin(), r.files[0].data.end());
  auto manifest = json::Value::parse(text);
  CHECK(manifest && (*manifest)["format_version"].asInt() == 2);
  CHECK((*manifest)["header"]["name"].str() == "My pack" && (*manifest)["header"]["uuid"].str() == r.packId);
  CHECK((*manifest)["header"]["version"].size() == 3 && (*manifest)["header"]["min_engine_version"].at(0).asInt() == 1);
  CHECK((*manifest)["modules"].size() == 1 && (*manifest)["modules"].at(0)["type"].str() == "resources");
  CHECK((*manifest)["modules"].at(0)["uuid"].str() == r.moduleId && r.moduleId != r.packId);
  CHECK((*manifest)["header"]["description"].str() == "Generated by Lumen");

  auto icon = inspectPng(r.files[1].data);
  CHECK(icon && icon->width == 128 && icon->height == 128);
  CHECK(buildPack(goodSpec("Другой пак")).files[1].data != r.files[1].data);  // icon depends on the name
  CHECK(buildPack(goodSpec("Другой пак")).folderName.rfind("Lumen_pack_", 0) == 0);  // non-ASCII name -> safe folder

  std::map<std::string, Bytes> zipped;
  CHECK(readZip(r.mcpack, zipped) && zipped.size() == r.files.size());
  for (const PackFile& f : r.files) CHECK(zipped.count(f.path) && zipped[f.path] == f.data);  // zip == files
  CHECK(r.mcpack == buildPack(goodSpec()).mcpack);                                              // reproducible

  PackSpec v = goodSpec();
  v.version = {2, 5, 9};
  v.description = "  hello  ";
  PackResult rv = buildPack(v);
  const auto mv = json::Value::parse(std::string(rv.files[0].data.begin(), rv.files[0].data.end()));
  CHECK(rv.ok && (*mv)["header"]["version"].at(2).asInt() == 9 && (*mv)["modules"].at(0)["version"].at(1).asInt() == 5);
  CHECK((*mv)["header"]["description"].str() == "hello" && rv.packId == r.packId);  // version does not change the id

  // problems are reported per slot, nothing is built
  PackSpec bad;
  bad.name = "  ";
  bad.assets.push_back({"sword_diamond", solidPng(16, 32)});                      // not square
  bad.assets.push_back({"sword_diamond", solidPng(16, 16)});                      // duplicate
  bad.assets.push_back({"nope", solidPng(16, 16)});                               // unknown slot
  bad.assets.push_back({"block_stone", bytesOf("this is definitely not a png file, no way, none")});
  bad.assets.push_back({"armor_model_iron_1", solidPng(32, 32)});                 // armor must be 2:1
  Bytes damaged = solidPng(16, 16);
  damaged[damaged.size() / 2] ^= 1;
  bad.assets.push_back({"block_dirt", damaged});
  PackResult rb = buildPack(bad);
  CHECK(!rb.ok && rb.files.empty() && rb.mcpack.empty());
  int perSlot = 0;
  bool nameIssue = false;
  for (const PackIssue& i : rb.issues) {
    if (i.slotId.empty() && i.message.find("name") != std::string::npos) nameIssue = true;
    if (!i.slotId.empty()) ++perSlot;
  }
  CHECK(nameIssue && perSlot == 6);  // size, duplicate, unknown slot, not a PNG, armor ratio, damaged PNG

  PackSpec noTextures;
  noTextures.name = "x";
  CHECK(!buildPack(noTextures).ok);                                               // no textures
  PackSpec longName = goodSpec(std::string(97, 'a'));
  CHECK(!buildPack(longName).ok);
  PackSpec control = goodSpec("bad\x01name");
  CHECK(!buildPack(control).ok);
  PackSpec badVersion = goodSpec();
  badVersion.version = {1, -1, 0};
  CHECK(!buildPack(badVersion).ok);
}

static void testInstall() {
  std::puts("pack: install / activate");
  setLogSink(silent);
  TempDir tmp;
  const fs::path mojang = tmp.path / "com.mojang";
  const fs::path exports = tmp.path / "exports";

  PackSpec spec = goodSpec();
  CHECK((nextPackVersion(mojang, packIdForName(spec.name)) == std::array<int, 3>{1, 0, 0}));  // nothing installed yet
  spec.version = nextPackVersion(mojang, packIdForName(spec.name));
  PackResult built = buildPack(spec);
  InstallResult r = installPack(built, mojang, exports);
  CHECK(r.ok && r.activated && r.message == "installed and activated");
  CHECK(r.packFolder == mojang / "resource_packs" / built.folderName);
  CHECK(fs::exists(r.packFolder / "manifest.json") && fs::exists(r.packFolder / "pack_icon.png"));
  CHECK(fs::exists(r.packFolder / "textures/items/diamond_sword.png"));
  CHECK(slurp(r.packFolder / "textures/blocks/stone.png") == std::string(built.files[2].data.begin(), built.files[2].data.end()));
  CHECK(fs::exists(r.mcpackPath) && slurp(r.mcpackPath).size() == built.mcpack.size());

  const fs::path listPath = mojang / "minecraftpe" / "global_resource_packs.json";
  auto list = json::Value::parse(slurp(listPath));
  CHECK(list && list->isArray() && list->size() == 1);
  CHECK((*list).at(0)["pack_id"].str() == built.packId && (*list).at(0)["version"].at(0).asInt() == 1);

  // other packs in the list are kept; rebuilding replaces our copy and bumps the version
  json::Value other = json::Value::object();
  other["pack_id"] = "11111111-1111-4111-8111-111111111111";
  other["version"] = json::Value::array();
  list->push(other);
  fs::remove(listPath);
  CHECK(writeFileAtomic(listPath, list->dump(2)));
  spec.version = nextPackVersion(mojang, built.packId);
  CHECK((spec.version == std::array<int, 3>{1, 0, 1}));
  spec.assets.pop_back();  // fewer textures this time: stale files must disappear
  PackResult second = buildPack(spec);
  CHECK(second.packId == built.packId && second.folderName == built.folderName);
  CHECK(installPack(second, mojang, exports).ok);
  CHECK(!fs::exists(mojang / "resource_packs" / built.folderName / "textures/models/armor/iron_1.png"));
  int folders = 0;
  for (auto& e : fs::directory_iterator(mojang / "resource_packs")) folders += e.is_directory() ? 1 : 0;
  CHECK(folders == 1);
  list = json::Value::parse(slurp(listPath));
  CHECK(list && list->size() == 2);
  int ours = 0, others = 0;
  for (const json::Value& e : list->items()) {
    if (e["pack_id"].str() == built.packId) {
      ++ours;
      CHECK(e["version"].at(2).asInt() == 1);
    }
    if (e["pack_id"].str() == "11111111-1111-4111-8111-111111111111") ++others;
  }
  CHECK(ours == 1 && others == 1);

  // not activating leaves the list alone
  TempDir tmp2;
  CHECK(installPack(built, tmp2.path / "mj", {}, InstallOptions{.activate = false}).message == "installed");
  CHECK(!fs::exists(tmp2.path / "mj" / "minecraftpe" / "global_resource_packs.json"));

  // a damaged list is moved aside, not silently destroyed
  TempDir tmp3;
  const fs::path mj3 = tmp3.path / "mj";
  fs::create_directories(mj3 / "minecraftpe");
  { std::ofstream(mj3 / "minecraftpe" / "global_resource_packs.json") << "[ broken"; }
  CHECK(installPack(built, mj3, {}).activated);
  CHECK(fs::exists(mj3 / "minecraftpe" / "global_resource_packs.json.bad"));
  CHECK(json::Value::parse(slurp(mj3 / "minecraftpe" / "global_resource_packs.json"))->size() == 1);

  // refuses unsafe input
  PackResult evil = built;
  evil.folderName = "../escape";
  CHECK(!installPack(evil, tmp3.path / "x", {}).ok && !fs::exists(tmp3.path / "escape"));
  evil = built;
  evil.files[2].path = "../../outside.png";
  CHECK(!installPack(evil, tmp3.path / "y", {}).ok);
  PackResult broken;
  CHECK(!installPack(broken, tmp3.path / "z", {}).ok);
  CHECK(!isSafeFolderName("") && !isSafeFolderName("a/b") && !isSafeFolderName("a b") && !isSafeFolderName("..") && isSafeFolderName("Lumen_x-1"));

  // removal
  CHECK(removePack(mojang, built.packId));
  CHECK(!fs::exists(mojang / "resource_packs" / built.folderName));
  list = json::Value::parse(slurp(listPath));
  CHECK(list && list->size() == 1 && (*list).at(0)["pack_id"].str() == "11111111-1111-4111-8111-111111111111");
  CHECK(!removePack(mojang, "not-a-uuid"));
  setLogSink(nullptr);
}

void runPackTests(int& checks, int& failed) {
  g_checks = &checks;
  g_failed = &failed;
  testChecksums();
  testZip();
  testPng();
  testUuid();
  testSlots();
  testBuilder();
  testInstall();
}
