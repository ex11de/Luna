// SPDX-License-Identifier: AGPL-3.0-only
// SHA-256 (FIPS 180-4). Own implementation so the APK signer needs no crypto library for hashing.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace lumen::apk {

class Sha256 {
 public:
  using Digest = std::array<std::uint8_t, 32>;
  Sha256();
  void update(const std::uint8_t* data, std::size_t size);
  Digest finish();  // the object must not be used afterwards

 private:
  void block(const std::uint8_t* p);
  std::array<std::uint32_t, 8> h_;
  std::array<std::uint8_t, 64> buf_{};
  std::size_t used_ = 0;
  std::uint64_t total_ = 0;
};

}  // namespace lumen::apk
