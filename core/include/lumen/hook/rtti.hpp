// SPDX-License-Identifier: AGPL-3.0-only
// Finds C++ virtual tables of a LOADED shared library through RTTI, without
// symbols. Minecraft's own functions are not exported, but its classes keep their
// RTTI: typeinfo name -> typeinfo object -> vtable -> virtual function addresses.
// Because everything is looked up at run time by class name, nothing depends on
// a fixed offset, and the same code works for every 26.60.x build.
//
// Itanium C++ ABI layout used here (64-bit):
//   typeinfo : [vptr][const char* name][...]
//   vtable   : [offset_to_top][typeinfo*][virtual function 0][virtual function 1]...
#pragma once

#include <elf.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::hook {

struct ModuleInfo {
  std::uintptr_t base = 0;                 // load bias
  const Elf64_Phdr* phdr = nullptr;
  std::size_t phnum = 0;
  std::string name;                        // path as the loader knows it
};

// First loaded module whose path contains `nameSubstring` (e.g. "libminecraftpe.so").
std::optional<ModuleInfo> findModule(std::string_view nameSubstring);

struct Vtable {
  std::uintptr_t address = 0;              // address of virtual function 0
  std::int64_t offsetToTop = 0;            // 0 for the primary vtable, negative for base-class sub-objects
  std::vector<std::uintptr_t> functions;   // as stored in memory (already relocated)
};

class RttiIndex {
 public:
  RttiIndex(std::uintptr_t base, const Elf64_Phdr* phdr, std::size_t phnum);
  explicit RttiIndex(const ModuleInfo& module) : RttiIndex(module.base, module.phdr, module.phnum) {}

  bool valid() const { return !data_.empty() && !code_.empty(); }

  // A virtual slot only counts as a function if it points into executable memory: this module's
  // own code or the code of another loaded module (an import such as __cxa_pure_virtual). The
  // constructor collects the executable segments of all modules loaded at that moment; call this
  // for code the loader does not know about (tests, or a library mapped by hand).
  void addKnownCode(std::uintptr_t begin, std::uintptr_t end);

  // `abiName` is the name exactly as stored in the binary, including the length
  // prefix: "18LevelRendererPlayer", "N3foo3BarE", "St9exception". 0 if not found.
  std::uintptr_t findTypeinfo(std::string_view abiName) const;
  // Every vtable that points to the class's typeinfo (primary first when present).
  std::vector<Vtable> findVtables(std::string_view abiName) const;

  // Safety limit for one vtable.
  static constexpr std::size_t kMaxVtableEntries = 4096;

 private:
  struct Range {
    std::uintptr_t begin = 0;
    std::uintptr_t end = 0;
  };
  bool inData(std::uintptr_t p) const;
  bool inCode(std::uintptr_t p) const;
  bool plausiblePointer(std::uintptr_t v) const;
  std::vector<std::uintptr_t> findSlotsEqual(std::uintptr_t value) const;

  std::vector<Range> data_;      // readable, not executable (relro, data): where typeinfo and vtables live
  std::vector<Range> code_;      // executable
  std::vector<Range> external_;  // executable segments of every module loaded when the index was built
  std::vector<Range> readable_;  // every readable segment: name strings may sit in the executable one
                                 // (lld merges .rodata into the R+X segment, as in libminecraftpe.so)
};

}  // namespace lumen::hook
