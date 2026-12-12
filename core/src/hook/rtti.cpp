// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/hook/rtti.hpp"

#include <link.h>

#include <algorithm>
#include <cstring>
#include <utility>

namespace lumen::hook {

namespace {

struct FindState {
  std::string_view needle;
  std::optional<ModuleInfo> result;
};

int onModule(struct dl_phdr_info* info, std::size_t, void* data) {
  auto* state = static_cast<FindState*>(data);
  if (!info->dlpi_name) return 0;
  const std::string_view name(info->dlpi_name);
  if (name.find(state->needle) == std::string_view::npos) return 0;
  ModuleInfo m;
  m.base = static_cast<std::uintptr_t>(info->dlpi_addr);
  m.phdr = reinterpret_cast<const Elf64_Phdr*>(info->dlpi_phdr);
  m.phnum = info->dlpi_phnum;
  m.name = std::string(name);
  state->result = std::move(m);
  return 1;  // stop
}

int onCodeSegments(struct dl_phdr_info* info, std::size_t, void* data) {
  auto* out = static_cast<std::vector<std::pair<std::uintptr_t, std::uintptr_t>>*>(data);
  for (std::size_t i = 0; i < info->dlpi_phnum; ++i) {
    const Elf64_Phdr& h = info->dlpi_phdr[i];
    if (h.p_type == PT_LOAD && (h.p_flags & PF_X) && h.p_memsz)
      out->emplace_back(static_cast<std::uintptr_t>(info->dlpi_addr) + h.p_vaddr,
                        static_cast<std::uintptr_t>(info->dlpi_addr) + h.p_vaddr + h.p_memsz);
  }
  return 0;
}

}  // namespace

std::optional<ModuleInfo> findModule(std::string_view nameSubstring) {
  FindState state{nameSubstring, std::nullopt};
  dl_iterate_phdr(onModule, &state);
  return state.result;
}

RttiIndex::RttiIndex(std::uintptr_t base, const Elf64_Phdr* phdr, std::size_t phnum) {
  std::vector<std::pair<std::uintptr_t, std::uintptr_t>> loaded;
  dl_iterate_phdr(onCodeSegments, &loaded);
  for (const auto& [b, e] : loaded) external_.push_back(Range{b, e});
  if (!phdr) return;
  for (std::size_t i = 0; i < phnum; ++i) {
    const Elf64_Phdr& h = phdr[i];
    if (h.p_type != PT_LOAD || h.p_memsz == 0) continue;
    Range r{base + h.p_vaddr, base + h.p_vaddr + h.p_memsz};
    if (h.p_flags & PF_R) readable_.push_back(r);
    if (h.p_flags & PF_X) code_.push_back(r);
    else if (h.p_flags & PF_R) data_.push_back(r);
  }
}

bool RttiIndex::inData(std::uintptr_t p) const {
  for (const Range& r : data_)
    if (p >= r.begin && p < r.end) return true;
  return false;
}

bool RttiIndex::inCode(std::uintptr_t p) const {
  for (const Range& r : code_)
    if (p >= r.begin && p < r.end) return true;
  return false;
}

void RttiIndex::addKnownCode(std::uintptr_t begin, std::uintptr_t end) {
  if (begin < end) external_.push_back(Range{begin, end});
}

// A value that can be a virtual function: it points into executable memory, either this module's
// or another loaded module's (imports). Raw constants that happen to sit behind a vtable do not.
bool RttiIndex::plausiblePointer(std::uintptr_t v) const {
  if (v < 0x10000 || v >= (std::uintptr_t{1} << 48)) return false;
  if (inCode(v)) return true;
  for (const Range& r : external_)
    if (v >= r.begin && v < r.end) return true;
  return false;
}

std::vector<std::uintptr_t> RttiIndex::findSlotsEqual(std::uintptr_t value) const {
  std::vector<std::uintptr_t> hits;
  for (const Range& r : data_) {
    std::uintptr_t p = (r.begin + 7) & ~std::uintptr_t{7};
    for (; p + sizeof(std::uintptr_t) <= r.end; p += sizeof(std::uintptr_t))
      if (*reinterpret_cast<const std::uintptr_t*>(p) == value) hits.push_back(p);
  }
  return hits;
}

std::uintptr_t RttiIndex::findTypeinfo(std::string_view abiName) const {
  if (!valid() || abiName.empty()) return 0;
  std::string needle;
  needle.reserve(abiName.size() + 2);
  needle.push_back('\0');
  needle.append(abiName);
  needle.push_back('\0');  // whole-string match: "4Fake" must not hit inside "11FakeClass"

  for (const Range& r : readable_) {
    const char* begin = reinterpret_cast<const char*>(r.begin);
    const char* end = reinterpret_cast<const char*>(r.end);
    const char* cursor = begin;
    while (cursor < end) {
      const void* hit = memmem(cursor, static_cast<std::size_t>(end - cursor), needle.data(), needle.size());
      if (!hit) break;
      const std::uintptr_t nameAddr = reinterpret_cast<std::uintptr_t>(hit) + 1;
      for (std::uintptr_t slot : findSlotsEqual(nameAddr)) {
        const std::uintptr_t typeinfo = slot - sizeof(std::uintptr_t);  // the name is the second field
        if (inData(typeinfo)) return typeinfo;
      }
      cursor = static_cast<const char*>(hit) + 1;
    }
  }
  return 0;
}

std::vector<Vtable> RttiIndex::findVtables(std::string_view abiName) const {
  std::vector<Vtable> out;
  const std::uintptr_t typeinfo = findTypeinfo(abiName);
  if (!typeinfo) return out;

  for (std::uintptr_t slot : findSlotsEqual(typeinfo)) {
    const std::uintptr_t top = slot - sizeof(std::uintptr_t);
    if (!inData(top)) continue;
    const std::int64_t offsetToTop = *reinterpret_cast<const std::int64_t*>(top);
    if (offsetToTop > 0x10000 || offsetToTop < -0x10000) continue;  // a base-class pointer inside another typeinfo, not a vtable
    const std::uintptr_t first = slot + sizeof(std::uintptr_t);
    if (!inData(first) || !plausiblePointer(*reinterpret_cast<const std::uintptr_t*>(first))) continue;

    Vtable vt;
    vt.address = first;
    vt.offsetToTop = offsetToTop;
    for (std::size_t i = 0; i < kMaxVtableEntries; ++i) {
      const std::uintptr_t entry = first + i * sizeof(std::uintptr_t);
      if (!inData(entry)) break;
      const std::uintptr_t fn = *reinterpret_cast<const std::uintptr_t*>(entry);
      // Imports (such as __cxa_pure_virtual) point outside this module, which is fine.
      // The next vtable starts with offset_to_top (0 or a small negative number): not a pointer.
      if (!plausiblePointer(fn)) break;
      vt.functions.push_back(fn);
    }
    out.push_back(std::move(vt));
  }
  std::stable_sort(out.begin(), out.end(), [](const Vtable& a, const Vtable& b) {
    return (a.offsetToTop == 0) > (b.offsetToTop == 0);  // primary vtable first
  });
  return out;
}

}  // namespace lumen::hook
