// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/pack/uuid.hpp"

#include <cstdio>
#include <random>

namespace lumen::pack {

namespace {

std::uint64_t fnv1a64(std::uint64_t basis, std::string_view salt, std::string_view name) {
  std::uint64_t h = basis;
  auto feed = [&h](unsigned char c) {
    h ^= c;
    h *= 1099511628211ull;
  };
  for (unsigned char c : salt) feed(c);
  feed(0);
  for (unsigned char c : name) feed(c);
  return h;
}

}  // namespace

std::string uuidFromWords(std::uint64_t high, std::uint64_t low) {
  high = (high & 0xFFFFFFFFFFFF0FFFull) | 0x0000000000004000ull;  // version 4
  low = (low & 0x3FFFFFFFFFFFFFFFull) | 0x8000000000000000ull;    // variant 10xx
  char buf[40];
  std::snprintf(buf, sizeof buf, "%08x-%04x-%04x-%04x-%012llx", static_cast<unsigned>(high >> 32),
                static_cast<unsigned>((high >> 16) & 0xFFFF), static_cast<unsigned>(high & 0xFFFF),
                static_cast<unsigned>(low >> 48), static_cast<unsigned long long>(low & 0xFFFFFFFFFFFFull));
  return buf;
}

std::string randomUuid() {
  std::random_device rd;
  const std::uint64_t hi = (static_cast<std::uint64_t>(rd()) << 32) | rd();
  const std::uint64_t lo = (static_cast<std::uint64_t>(rd()) << 32) | rd();
  return uuidFromWords(hi, lo);
}

std::string uuidFromName(std::string_view salt, std::string_view name) {
  return uuidFromWords(fnv1a64(14695981039346656037ull, salt, name), fnv1a64(0x9E3779B97F4A7C15ull, salt, name));
}

bool isUuid(std::string_view t) {
  if (t.size() != 36) return false;
  for (std::size_t i = 0; i < t.size(); ++i) {
    const char c = t[i];
    if (i == 8 || i == 13 || i == 18 || i == 23) {
      if (c != '-') return false;
    } else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
      return false;
    }
  }
  return true;
}

}  // namespace lumen::pack
