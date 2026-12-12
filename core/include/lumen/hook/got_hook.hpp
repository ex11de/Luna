// SPDX-License-Identifier: AGPL-3.0-only
// GOT hook: redirects the calls a loaded module makes to one imported function.
//
// Every shared library calls functions of other libraries through a table of
// addresses (the GOT). The dynamic linker fills it in when the library loads. If we
// replace one entry, every call from THAT module goes to our function first. We
// then call the original ourselves. Nothing on disk is touched, and the game's
// code is not edited: only one pointer in memory changes.
//
// The slot is found by the imported symbol's NAME (for example "eglSwapBuffers") from
// the module's own relocation tables, so no address is hardcoded and the same code
// works for every build of the game.
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "lumen/hook/rtti.hpp"  // ModuleInfo

namespace lumen::hook {

// The program itself (first entry the loader reports). Used by the host tests.
std::optional<ModuleInfo> findMainModule();

struct ImportSlot {
  std::uintptr_t* address = nullptr;  // the GOT entry
  std::uintptr_t value = 0;           // what it holds right now
};

// Every GOT entry of `module` (JUMP_SLOT or GLOB_DAT) that is bound to the import `symbol`.
// Usually one; empty if the module does not import it.
std::vector<ImportSlot> findImportSlots(const ModuleInfo& module, std::string_view symbol);

// Current memory protection (PROT_READ | PROT_WRITE | PROT_EXEC bits) of the page holding
// `address`, from /proc/self/maps. -1 if the address is not mapped or maps are unreadable.
int memoryProtection(const void* address);

// Stores `value` into a pointer-sized, aligned slot even if its page is read-only (the
// loader makes the GOT read-only after relocation, "RELRO"). The page protection is
// restored afterwards. False if the slot is unaligned or the page cannot be made writable.
bool writeSlot(std::uintptr_t* slot, std::uintptr_t value);

class GotHook {
 public:
  enum class Result { Ok, AlreadyInstalled, SymbolNotFound, WriteFailed };

  GotHook() = default;
  ~GotHook() { remove(); }
  GotHook(const GotHook&) = delete;
  GotHook& operator=(const GotHook&) = delete;

  // Redirects every call `module` makes to `symbol` to `replacement`. All or nothing.
  Result install(const ModuleInfo& module, std::string_view symbol, void* replacement);
  // Puts the original pointers back. A slot that somebody else changed after us is left
  // alone (we must not undo their hook); then false is returned.
  bool remove();

  bool installed() const { return !entries_.empty(); }
  // The function that was called before the hook: call this from the replacement.
  void* original() const { return entries_.empty() ? nullptr : reinterpret_cast<void*>(entries_.front().original); }
  std::size_t slotCount() const { return entries_.size(); }

 private:
  struct Entry {
    std::uintptr_t* slot = nullptr;
    std::uintptr_t original = 0;
  };
  std::vector<Entry> entries_;
  std::uintptr_t replacement_ = 0;
};

}  // namespace lumen::hook
