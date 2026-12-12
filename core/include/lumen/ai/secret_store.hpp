// SPDX-License-Identifier: AGPL-3.0-only
// Encrypted storage for secrets such as the API key.
//
// The cipher is supplied by the platform: on Android it is an AES-256-GCM key
// that lives in the Android Keystore (hardware-backed where available) and never
// leaves it. This class only owns the file format, the permissions and the
// atomic writes. The key is NOT part of any profile or config file, and it is
// never compiled into the app.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::ai {

class Cipher {
 public:
  virtual ~Cipher() = default;
  // Authenticated encryption: decrypt() must fail on any modification.
  virtual bool encrypt(const std::vector<std::uint8_t>& plain, std::vector<std::uint8_t>& out) = 0;
  virtual bool decrypt(const std::vector<std::uint8_t>& in, std::vector<std::uint8_t>& plain) = 0;
};

class SecretStore {
 public:
  SecretStore(std::filesystem::path directory, Cipher& cipher) : dir_(std::move(directory)), cipher_(cipher) {}

  // `name` is a valid id ([a-z0-9_]+). Values are limited to 4096 bytes.
  bool save(const std::string& name, const std::string& value);
  // nullopt when missing, damaged, or the cipher refuses (for example the key was lost).
  std::optional<std::string> load(const std::string& name) const;
  bool remove(const std::string& name);
  bool has(const std::string& name) const;

 private:
  std::filesystem::path pathFor(const std::string& name) const { return dir_ / (name + ".sec"); }
  std::filesystem::path dir_;
  Cipher& cipher_;
};

// Replaces every occurrence of `secret` in `text` (for error messages and logs).
std::string redactSecret(std::string text, const std::string& secret);

}  // namespace lumen::ai
