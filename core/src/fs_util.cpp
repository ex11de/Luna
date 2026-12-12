// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/fs_util.hpp"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <system_error>

#if defined(__unix__) || defined(__APPLE__) || defined(__ANDROID__)
#include <unistd.h>
#define LUMEN_HAVE_FSYNC 1
#endif

namespace fs = std::filesystem;

namespace lumen {

ReadStatus readFile(const fs::path& path, std::string& out, std::uintmax_t maxBytes) {
  std::error_code ec;
  if (!fs::exists(path, ec)) return ReadStatus::Missing;
  const auto size = fs::file_size(path, ec);
  if (ec) return ReadStatus::Error;
  if (size > maxBytes) return ReadStatus::TooBig;
  std::ifstream in(path, std::ios::binary);
  if (!in) return ReadStatus::Error;
  out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return in.bad() ? ReadStatus::Error : ReadStatus::Ok;
}

bool writeFileAtomic(const fs::path& path, const void* data, std::size_t size) {
  fs::path tmp = path;
  tmp += ".tmp";
  const std::string tmpName = tmp.string();
  std::FILE* f = std::fopen(tmpName.c_str(), "wb");
  if (!f) return false;
  bool ok = size == 0 || std::fwrite(data, 1, size, f) == size;
  ok = (std::fflush(f) == 0) && ok;
#ifdef LUMEN_HAVE_FSYNC
  if (ok) ok = ::fsync(::fileno(f)) == 0;
#endif
  ok = (std::fclose(f) == 0) && ok;
  std::error_code ec;
  if (ok) fs::rename(tmp, path, ec);
  if (!ok || ec) {
    fs::remove(tmp, ec);
    return false;
  }
  return true;
}

bool writeFileAtomic(const fs::path& path, const std::string& text) {
  return writeFileAtomic(path, text.data(), text.size());
}

bool writeFileAtomic(const fs::path& path, const std::vector<std::uint8_t>& bytes) {
  return writeFileAtomic(path, bytes.data(), bytes.size());
}

}  // namespace lumen
