// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/pack/pack_install.hpp"

#include <algorithm>
#include <system_error>

#include "lumen/fs_util.hpp"
#include "lumen/json.hpp"
#include "lumen/log.hpp"
#include "lumen/pack/uuid.hpp"
#include "lumen/pack/zip_writer.hpp"

namespace fs = std::filesystem;

namespace lumen::pack {

namespace {

constexpr const char* kTag = "pack";

fs::path packsDir(const fs::path& comMojang) { return comMojang / "resource_packs"; }
fs::path globalListPath(const fs::path& comMojang) { return comMojang / "minecraftpe" / "global_resource_packs.json"; }

struct Installed {
  fs::path folder;
  std::array<int, 3> version{0, 0, 0};
};

// Pack folders whose manifest header uuid equals `packId`.
std::vector<Installed> findInstalled(const fs::path& comMojang, std::string_view packId) {
  std::vector<Installed> found;
  std::error_code ec;
  for (fs::directory_iterator it(packsDir(comMojang), ec), end; !ec && it != end; it.increment(ec)) {
    if (!it->is_directory(ec)) continue;
    std::string text;
    if (readFile(it->path() / "manifest.json", text, 1u << 20) != ReadStatus::Ok) continue;
    const auto manifest = json::Value::parse(text);
    if (!manifest || (*manifest)["header"]["uuid"].str() != packId) continue;
    Installed i;
    i.folder = it->path();
    const json::Value& v = (*manifest)["header"]["version"];
    for (std::size_t k = 0; k < 3; ++k) i.version[k] = static_cast<int>(v.at(k).asInt(0));
    found.push_back(std::move(i));
  }
  return found;
}

// Loads the list; a damaged file is moved aside instead of being overwritten silently.
json::Value loadGlobalList(const fs::path& path) {
  std::string text;
  const ReadStatus status = readFile(path, text, 1u << 20);
  if (status == ReadStatus::Missing) return json::Value::array();
  if (status == ReadStatus::Ok) {
    auto parsed = json::Value::parse(text);
    if (parsed && parsed->isArray()) return *parsed;
    if (text.find_first_not_of(" \t\r\n") == std::string::npos) return json::Value::array();
  }
  fs::path bad = path;
  bad += ".bad";
  std::error_code ec;
  fs::remove(bad, ec);
  fs::rename(path, bad, ec);
  LUMEN_LOGW(kTag, "global_resource_packs.json was unreadable; moved to %s", bad.string().c_str());
  return json::Value::array();
}

json::Value withoutPack(const json::Value& list, std::string_view packId) {
  json::Value out = json::Value::array();
  for (const json::Value& entry : list.items())
    if (!(entry.isObject() && entry["pack_id"].str() == packId)) out.push(entry);
  return out;
}

bool activate(const fs::path& comMojang, std::string_view packId, const std::array<int, 3>& version) {
  const fs::path path = globalListPath(comMojang);
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
  json::Value list = withoutPack(loadGlobalList(path), packId);
  json::Value entry = json::Value::object();
  entry["pack_id"] = std::string(packId);
  json::Value v = json::Value::array();
  for (int part : version) v.push(part);
  entry["version"] = std::move(v);
  list.push(std::move(entry));
  return writeFileAtomic(path, list.dump(2) + "\n");
}

}  // namespace

bool isSafeFolderName(std::string_view name) {
  if (name.empty() || name.size() > 96) return false;
  for (char c : name) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    if (!ok) return false;
  }
  return true;
}

std::array<int, 3> nextPackVersion(const fs::path& comMojang, std::string_view packId) {
  const auto installed = findInstalled(comMojang, packId);
  if (installed.empty()) return {1, 0, 0};
  std::array<int, 3> best = installed.front().version;
  for (const Installed& i : installed)
    if (i.version > best) best = i.version;
  best[2] += 1;
  return best;
}

InstallResult installPack(const PackResult& pack, const fs::path& comMojang, const fs::path& exportDir,
                          const InstallOptions& options) {
  InstallResult r;
  auto fail = [&r](std::string message) {
    r.ok = false;
    r.message = std::move(message);
    return r;
  };
  if (!pack.ok || pack.files.empty()) return fail("the pack has problems and cannot be installed");
  if (!isSafeFolderName(pack.folderName) || !isUuid(pack.packId)) return fail("invalid pack identity");
  for (const PackFile& f : pack.files)
    if (!isSafeArchivePath(f.path)) return fail("unsafe file path in the pack: " + f.path);

  std::error_code ec;
  const fs::path root = packsDir(comMojang);
  fs::create_directories(root, ec);
  if (ec) return fail("could not create " + root.string());

  for (const Installed& old : findInstalled(comMojang, pack.packId)) fs::remove_all(old.folder, ec);  // replace, never duplicate

  const fs::path folder = root / pack.folderName;
  fs::remove_all(folder, ec);
  for (const PackFile& f : pack.files) {
    const fs::path target = folder / f.path;
    fs::create_directories(target.parent_path(), ec);
    if (ec || !writeFileAtomic(target, f.data)) {
      fs::remove_all(folder, ec);  // no half-written pack
      return fail("could not write " + target.string());
    }
  }
  r.packFolder = folder;

  if (!exportDir.empty()) {
    fs::create_directories(exportDir, ec);
    const fs::path out = exportDir / (pack.folderName + ".mcpack");
    if (writeFileAtomic(out, pack.mcpack)) r.mcpackPath = out;
    else LUMEN_LOGW(kTag, "could not write %s", out.string().c_str());
  }

  if (options.activate) {
    r.activated = activate(comMojang, pack.packId, pack.version);
    if (!r.activated) {
      r.message = "installed, but could not activate (global_resource_packs.json is not writable)";
      r.ok = true;
      return r;
    }
  }
  r.ok = true;
  r.message = options.activate ? "installed and activated" : "installed";
  return r;
}

bool removePack(const fs::path& comMojang, std::string_view packId) {
  if (!isUuid(packId)) return false;
  std::error_code ec;
  bool removed = false;
  for (const Installed& i : findInstalled(comMojang, packId)) removed = fs::remove_all(i.folder, ec) > 0 || removed;
  const fs::path path = globalListPath(comMojang);
  if (fs::exists(path, ec)) {
    const json::Value list = withoutPack(loadGlobalList(path), packId);
    writeFileAtomic(path, list.dump(2) + "\n");
  }
  return removed;
}

}  // namespace lumen::pack
