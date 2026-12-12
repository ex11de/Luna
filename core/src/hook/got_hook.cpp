// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/hook/got_hook.hpp"

#include <elf.h>
#include <link.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>

namespace lumen::hook {

namespace {

// Relocation types that bind a GOT slot to an imported function.
#if defined(__aarch64__)
constexpr std::uint32_t kRelGlobDat = 1025;   // R_AARCH64_GLOB_DAT
constexpr std::uint32_t kRelJumpSlot = 1026;  // R_AARCH64_JUMP_SLOT
#elif defined(__x86_64__)
constexpr std::uint32_t kRelGlobDat = 6;      // R_X86_64_GLOB_DAT
constexpr std::uint32_t kRelJumpSlot = 7;     // R_X86_64_JUMP_SLOT
#else
constexpr std::uint32_t kRelGlobDat = 0xFFFFFFFFu;  // unsupported architecture: nothing is ever found
constexpr std::uint32_t kRelJumpSlot = 0xFFFFFFFFu;
#endif

// Android keeps the addresses in the dynamic section as offsets from the load base; glibc rewrites
// them to absolute addresses after loading. Both are handled: a value below the base is an offset.
std::uintptr_t resolve(std::uintptr_t base, std::uint64_t value) {
  return (base != 0 && value >= base) ? static_cast<std::uintptr_t>(value) : base + static_cast<std::uintptr_t>(value);
}

int onFirstModule(struct dl_phdr_info* info, std::size_t, void* data) {
  auto* out = static_cast<std::optional<ModuleInfo>*>(data);
  ModuleInfo m;
  m.base = static_cast<std::uintptr_t>(info->dlpi_addr);
  m.phdr = reinterpret_cast<const Elf64_Phdr*>(info->dlpi_phdr);
  m.phnum = info->dlpi_phnum;
  m.name = info->dlpi_name ? info->dlpi_name : "";
  *out = std::move(m);
  return 1;  // the first one is the program itself
}

}  // namespace

std::optional<ModuleInfo> findMainModule() {
  std::optional<ModuleInfo> result;
  dl_iterate_phdr(onFirstModule, &result);
  return result;
}

std::vector<ImportSlot> findImportSlots(const ModuleInfo& module, std::string_view symbol) {
  std::vector<ImportSlot> out;
  if (symbol.empty() || !module.phdr) return out;

  const Elf64_Dyn* dyn = nullptr;
  for (std::size_t i = 0; i < module.phnum; ++i)
    if (module.phdr[i].p_type == PT_DYNAMIC) dyn = reinterpret_cast<const Elf64_Dyn*>(module.base + module.phdr[i].p_vaddr);
  if (!dyn) return out;

  std::uint64_t symtab = 0, strtab = 0, jmprel = 0, pltrelsz = 0, rela = 0, relasz = 0;
  for (; dyn->d_tag != DT_NULL; ++dyn) {
    switch (dyn->d_tag) {
      case DT_SYMTAB: symtab = dyn->d_un.d_ptr; break;
      case DT_STRTAB: strtab = dyn->d_un.d_ptr; break;
      case DT_JMPREL: jmprel = dyn->d_un.d_ptr; break;
      case DT_PLTRELSZ: pltrelsz = dyn->d_un.d_val; break;
      case DT_RELA: rela = dyn->d_un.d_ptr; break;
      case DT_RELASZ: relasz = dyn->d_un.d_val; break;
      default: break;
    }
  }
  if (!symtab || !strtab) return out;
  const auto* syms = reinterpret_cast<const Elf64_Sym*>(resolve(module.base, symtab));
  const char* strings = reinterpret_cast<const char*>(resolve(module.base, strtab));

  auto scan = [&](std::uint64_t table, std::uint64_t bytes) {
    if (!table || bytes < sizeof(Elf64_Rela)) return;
    const auto* relocs = reinterpret_cast<const Elf64_Rela*>(resolve(module.base, table));
    const std::size_t count = static_cast<std::size_t>(bytes / sizeof(Elf64_Rela));
    for (std::size_t i = 0; i < count; ++i) {
      const std::uint32_t type = ELF64_R_TYPE(relocs[i].r_info);
      const std::uint32_t sym = ELF64_R_SYM(relocs[i].r_info);
      if (!sym || (type != kRelJumpSlot && type != kRelGlobDat)) continue;
      const char* name = strings + syms[sym].st_name;
      if (std::strncmp(name, symbol.data(), symbol.size()) != 0 || name[symbol.size()] != '\0') continue;
      auto* slot = reinterpret_cast<std::uintptr_t*>(module.base + relocs[i].r_offset);
      out.push_back(ImportSlot{slot, *slot});
    }
  };
  scan(jmprel, pltrelsz);
  scan(rela, relasz);
  return out;
}

int memoryProtection(const void* address) {
  std::FILE* f = std::fopen("/proc/self/maps", "re");
  if (!f) return -1;
  const auto target = reinterpret_cast<std::uintptr_t>(address);
  char line[1024];
  bool continuation = false;  // a line longer than the buffer arrives in pieces
  int result = -1;
  while (std::fgets(line, sizeof line, f)) {
    const std::size_t len = std::strlen(line);
    const bool wasContinuation = continuation;
    continuation = len > 0 && line[len - 1] != '\n';
    if (wasContinuation) continue;
    unsigned long long lo = 0, hi = 0;
    char perms[8] = {};
    if (std::sscanf(line, "%llx-%llx %7s", &lo, &hi, perms) != 3) continue;
    if (target < lo || target >= hi) continue;
    result = 0;
    if (perms[0] == 'r') result |= PROT_READ;
    if (perms[1] == 'w') result |= PROT_WRITE;
    if (perms[2] == 'x') result |= PROT_EXEC;
    break;
  }
  std::fclose(f);
  return result;
}

bool writeSlot(std::uintptr_t* slot, std::uintptr_t value) {
  const auto address = reinterpret_cast<std::uintptr_t>(slot);
  if (!slot || address % sizeof(std::uintptr_t) != 0) return false;

  const int before = memoryProtection(slot);
  if (before >= 0 && (before & PROT_WRITE)) {  // already writable (lazy binding, or no RELRO)
    __atomic_store_n(slot, value, __ATOMIC_RELEASE);
    return true;
  }
  const long pageSize = sysconf(_SC_PAGESIZE);
  if (pageSize <= 0) return false;
  void* page = reinterpret_cast<void*>(address & ~static_cast<std::uintptr_t>(pageSize - 1));
  if (mprotect(page, static_cast<std::size_t>(pageSize), PROT_READ | PROT_WRITE) != 0) return false;
  __atomic_store_n(slot, value, __ATOMIC_RELEASE);
  // Put the protection back (a RELRO page is read-only). Unknown before: read-only is the safe guess.
  mprotect(page, static_cast<std::size_t>(pageSize), before >= 0 ? before : PROT_READ);
  return true;
}

GotHook::Result GotHook::install(const ModuleInfo& module, std::string_view symbol, void* replacement) {
  if (installed()) return Result::AlreadyInstalled;
  if (!replacement) return Result::WriteFailed;
  const std::vector<ImportSlot> found = findImportSlots(module, symbol);
  if (found.empty()) return Result::SymbolNotFound;

  replacement_ = reinterpret_cast<std::uintptr_t>(replacement);
  for (const ImportSlot& s : found) {
    if (!writeSlot(s.address, replacement_)) {
      remove();  // all or nothing
      return Result::WriteFailed;
    }
    entries_.push_back(Entry{s.address, s.value});
  }
  return Result::Ok;
}

bool GotHook::remove() {
  bool clean = true;
  for (const Entry& e : entries_) {
    if (__atomic_load_n(e.slot, __ATOMIC_ACQUIRE) != replacement_) {
      clean = false;  // somebody hooked on top of us: do not undo their work
      continue;
    }
    if (!writeSlot(e.slot, e.original)) clean = false;
  }
  entries_.clear();
  return clean;
}

}  // namespace lumen::hook
