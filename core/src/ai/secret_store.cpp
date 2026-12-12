// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/ai/secret_store.hpp"

#include <system_error>

#include "lumen/fs_util.hpp"
#include "lumen/setting.hpp"

namespace fs = std::filesystem;

namespace lumen::ai {

namespace {
constexpr char kMagic[4] = {'L', 'S', 'E', 'C'};
constexpr std::uint8_t kVersion = 1;
constexpr std::size_t kMaxValue = 4096;
}  // namespace

bool SecretStore::save(const std::string& name, const std::string& value) {
  if (!isValidId(name) || value.empty() || value.size() > kMaxValue) return false;
  std::vector<std::uint8_t> sealed;
  if (!cipher_.encrypt(std::vector<std::uint8_t>(value.begin(), value.end()), sealed) || sealed.empty()) return false;

  std::vector<std::uint8_t> file(kMagic, kMagic + 4);
  file.push_back(kVersion);
  file.insert(file.end(), sealed.begin(), sealed.end());

  std::error_code ec;
  fs::create_directories(dir_, ec);
  if (ec) return false;
  const fs::path path = pathFor(name);
  if (!writeFileAtomic(path, file)) return false;
  // Owner only. Best effort: some Android file systems ignore POSIX permissions.
  fs::permissions(path, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, ec);
  return true;
}

std::optional<std::string> SecretStore::load(const std::string& name) const {
  if (!isValidId(name)) return std::nullopt;
  std::string raw;
  if (readFile(pathFor(name), raw, kMaxValue + 4096) != ReadStatus::Ok) return std::nullopt;
  if (raw.size() < 6 || raw.compare(0, 4, kMagic, 4) != 0 || static_cast<std::uint8_t>(raw[4]) != kVersion) return std::nullopt;
  const std::vector<std::uint8_t> sealed(raw.begin() + 5, raw.end());
  std::vector<std::uint8_t> plain;
  if (!cipher_.decrypt(sealed, plain) || plain.empty() || plain.size() > kMaxValue) return std::nullopt;
  return std::string(plain.begin(), plain.end());
}

bool SecretStore::remove(const std::string& name) {
  if (!isValidId(name)) return false;
  std::error_code ec;
  return fs::remove(pathFor(name), ec) && !ec;
}

bool SecretStore::has(const std::string& name) const {
  std::error_code ec;
  return isValidId(name) && fs::exists(pathFor(name), ec);
}

std::string redactSecret(std::string text, const std::string& secret) {
  if (secret.size() < 4) return text;
  std::size_t pos = 0;
  while ((pos = text.find(secret, pos)) != std::string::npos) {
    text.replace(pos, secret.size(), "[hidden]");
    pos += 8;
  }
  return text;
}

}  // namespace lumen::ai
