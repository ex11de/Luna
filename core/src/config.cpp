// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/config.hpp"

#include <algorithm>
#include <system_error>

#include "lumen/events.hpp"
#include "lumen/fs_util.hpp"
#include "lumen/log.hpp"
#include "lumen/setting.hpp"

namespace fs = std::filesystem;

namespace lumen {

namespace {

constexpr const char* kTag = "config";

}  // namespace

bool ConfigManager::isValidProfileName(std::string_view name) {
  if (name.empty() || name.size() > 64) return false;
  if (name.front() == '.' || name.front() == ' ' || name.back() == '.' || name.back() == ' ')
    return false;
  if (name.find("..") != std::string_view::npos) return false;
  for (unsigned char c : name) {
    if (c < 0x20 || c == 0x7F) return false;
    switch (c) {
      case '/': case '\\': case ':': case '*': case '?': case '"': case '<': case '>': case '|':
        return false;
      default: break;  // ASCII letters/digits and UTF-8 bytes (e.g. Cyrillic names) are fine
    }
  }
  return true;
}

ConfigManager::ConfigManager(fs::path directory, ModuleManager& modules)
    : dir_(std::move(directory)), modules_(modules) {
  EventBus& bus = modules_.bus();
  subscriptions_.push_back(bus.subscribe<SettingChangedEvent>([this](SettingChangedEvent&) {
    if (!loading_) markDirty();
  }));
  subscriptions_.push_back(bus.subscribe<ModuleToggleEvent>([this](ModuleToggleEvent&) {
    if (!loading_) markDirty();
  }));
  subscriptions_.push_back(bus.subscribe<TickEvent>([this](TickEvent& e) { onTick(e.dt); }));
}

ConfigManager::~ConfigManager() {
  subscriptions_.clear();
  if (dirty_ && !saveBlocked_) save();
}

bool ConfigManager::registerSection(Section section) {
  if (!isValidId(section.name) || !section.save || !section.load) return false;
  for (const auto& s : sections_)
    if (s.name == section.name) return false;
  sections_.push_back(std::move(section));
  return true;
}

fs::path ConfigManager::profilePath(const std::string& name) const {
  return profilesDir() / (name + ".json");
}

std::vector<std::string> ConfigManager::listProfiles() const {
  std::vector<std::string> names;
  std::error_code ec;
  for (fs::directory_iterator it(profilesDir(), ec), end; !ec && it != end; it.increment(ec)) {
    if (!it->is_regular_file(ec)) continue;
    const fs::path& p = it->path();
    if (p.extension() != ".json") continue;  // skips .tmp and .json.bad
    std::string name = p.stem().string();
    if (isValidProfileName(name)) names.push_back(std::move(name));
  }
  std::sort(names.begin(), names.end());
  return names;
}

void ConfigManager::writeState() const {
  json::Value state = json::Value::object();
  state["active"] = active_;
  if (!writeFileAtomic(statePath(), state.dump(2) + "\n"))
    LUMEN_LOGW(kTag, "could not write %s", statePath().string().c_str());
}

json::Value ConfigManager::buildDocument() const {
  json::Value doc = json::Value::object();
  doc["format"] = kConfigFormat;
  doc["app"] = "lumen";
  doc["modules"] = modules_.toJson();
  json::Value sections = json::Value::object();
  for (const auto& s : sections_) sections[s.name] = s.save();
  doc["sections"] = std::move(sections);
  return doc;
}

void ConfigManager::apply(const json::Value& doc, LoadResult& result) {
  loading_ = true;
  const Module::LoadStats stats = modules_.fromJson(doc["modules"]);
  result.applied += stats.applied;
  result.ignored += stats.ignored;
  for (const auto& s : sections_) s.load(doc["sections"][s.name]);
  loading_ = false;
  dirty_ = false;
  sinceDirty_ = 0.f;
}

LoadResult ConfigManager::loadProfile(const std::string& name) {
  LoadResult result;
  if (!isValidProfileName(name)) {
    result.status = LoadStatus::InvalidName;
    result.message = "invalid profile name";
    return result;
  }
  const fs::path path = profilePath(name);
  std::string text;
  switch (readFile(path, text)) {
    case ReadStatus::Ok: break;
    case ReadStatus::Missing:
      result.status = LoadStatus::NotFound;
      result.message = "profile does not exist";
      return result;
    case ReadStatus::TooBig:
    case ReadStatus::Error:
      result.status = LoadStatus::IoError;
      result.message = "could not read " + path.string();
      return result;
  }

  std::string parseError;
  const auto parsed = json::Value::parse(text, &parseError);
  const json::Value nothing;
  const json::Value& root = parsed ? *parsed : nothing;
  const bool wellFormed = root.isObject() && root["format"].isIntegral() && root["format"].asInt() >= 1;
  if (!wellFormed) {
    fs::path bad = path;
    bad += ".bad";
    std::error_code ec;
    fs::remove(bad, ec);
    fs::rename(path, bad, ec);
    result.status = LoadStatus::Corrupt;
    result.message = parsed ? "missing or invalid format field" : parseError;
    LUMEN_LOGW(kTag, "profile '%s' is corrupt (%s); moved to %s", name.c_str(),
               result.message.c_str(), bad.string().c_str());
    return result;
  }
  if (root["format"].asInt() > kConfigFormat) {
    result.status = LoadStatus::TooNew;
    result.message = "profile was written by a newer client";
    return result;
  }

  apply(root, result);
  active_ = name;
  saveBlocked_ = false;
  writeState();
  return result;
}

LoadResult ConfigManager::init() {
  std::error_code ec;
  fs::create_directories(profilesDir(), ec);
  if (ec) {
    LoadResult r;
    r.status = LoadStatus::IoError;
    r.message = "could not create " + profilesDir().string();
    saveBlocked_ = true;
    return r;
  }

  std::string name = "default";
  std::string stateText;
  if (readFile(statePath(), stateText) == ReadStatus::Ok) {
    if (auto state = json::Value::parse(stateText)) {
      const std::string& candidate = (*state)["active"].str();
      if (isValidProfileName(candidate)) name = candidate;
    }
  }

  LoadResult r = loadProfile(name);
  if (!r.ok()) {
    // Whatever went wrong, start from a well-defined state: every module gets
    // its defaults (including "enabled by default") and every section is told
    // that its data is missing.
    LoadResult defaults;
    apply(json::Value::object(), defaults);
  }
  switch (r.status) {
    case LoadStatus::Ok:
      break;
    case LoadStatus::NotFound:
      active_ = name;
      save();  // first run: create the file so the user can find it
      writeState();
      break;
    case LoadStatus::Corrupt:
      active_ = name;  // file was moved aside; defaults stay, next save writes a fresh file
      break;
    case LoadStatus::TooNew:
    case LoadStatus::IoError:
    case LoadStatus::InvalidName:
      active_ = name;
      saveBlocked_ = true;  // never overwrite a file we could not understand
      break;
  }
  return r;
}

bool ConfigManager::save() {
  if (saveBlocked_) {
    LUMEN_LOGW(kTag, "save blocked for profile '%s'", active_.c_str());
    return false;
  }
  std::error_code ec;
  fs::create_directories(profilesDir(), ec);
  const std::string text = buildDocument().dump(2) + "\n";
  if (!writeFileAtomic(profilePath(active_), text)) {
    LUMEN_LOGE(kTag, "could not write %s", profilePath(active_).string().c_str());
    return false;
  }
  dirty_ = false;
  sinceDirty_ = 0.f;
  return true;
}

bool ConfigManager::saveAs(const std::string& name) {
  if (!isValidProfileName(name)) return false;
  const std::string previous = active_;
  const bool wasBlocked = saveBlocked_;
  active_ = name;
  saveBlocked_ = false;
  if (!save()) {
    active_ = previous;
    saveBlocked_ = wasBlocked;
    return false;
  }
  writeState();
  return true;
}

bool ConfigManager::removeProfile(const std::string& name) {
  if (!isValidProfileName(name) || name == active_) return false;
  std::error_code ec;
  return fs::remove(profilePath(name), ec) && !ec;
}

bool ConfigManager::renameProfile(const std::string& from, const std::string& to) {
  if (!isValidProfileName(from) || !isValidProfileName(to) || from == to) return false;
  std::error_code ec;
  if (!fs::exists(profilePath(from), ec) || fs::exists(profilePath(to), ec)) return false;
  fs::rename(profilePath(from), profilePath(to), ec);
  if (ec) return false;
  if (active_ == from) {
    active_ = to;
    writeState();
  }
  return true;
}

void ConfigManager::markDirty() {
  dirty_ = true;
  sinceDirty_ = 0.f;
}

void ConfigManager::onTick(float dt) {
  if (!dirty_ || saveBlocked_) return;
  sinceDirty_ += dt;
  if (sinceDirty_ >= delay_) {
    if (!save()) sinceDirty_ = 0.f;  // retry after another delay
  }
}

}  // namespace lumen
