// SPDX-License-Identifier: AGPL-3.0-only
// Host-side check of lumen::hook::RttiIndex against a real libminecraftpe.so:
// builds the in-memory image the Android loader would build (PT_LOAD segments +
// relocations), then runs the same lookup code the client uses at run time.
//
//   g++ -std=c++20 -O1 -Icore/include tools/rtti_probe.cpp core/src/hook/rtti.cpp -o /tmp/rtti_probe
// (the number in front of a name is its letter count: 14ClientInstance, 11LocalPlayer)
//   /tmp/rtti_probe libminecraftpe.so 19LevelRendererPlayer 11LocalPlayer ...
//
// The library itself is Mojang's property: never commit it to a repository.
#include <elf.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "lumen/hook/rtti.hpp"

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "usage: %s <libminecraftpe.so> <abi class name>...\n", argv[0]);
    return 2;
  }
  const int fd = open(argv[1], O_RDONLY);
  struct stat st;
  if (fd < 0 || fstat(fd, &st) != 0) return 2;
  const auto* file = static_cast<const std::uint8_t*>(mmap(nullptr, static_cast<size_t>(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0));
  const auto* eh = reinterpret_cast<const Elf64_Ehdr*>(file);
  if (std::memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0 || eh->e_machine != EM_AARCH64) {
    std::fprintf(stderr, "not an AArch64 ELF\n");
    return 2;
  }
  const auto* ph = reinterpret_cast<const Elf64_Phdr*>(file + eh->e_phoff);
  std::uint64_t extent = 0;
  for (int i = 0; i < eh->e_phnum; ++i)
    if (ph[i].p_type == PT_LOAD) extent = std::max<std::uint64_t>(extent, ph[i].p_vaddr + ph[i].p_memsz);
  extent = (extent + 0xFFF) & ~0xFFFull;
  auto* img = static_cast<std::uint8_t*>(mmap(nullptr, extent, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (img == MAP_FAILED) return 2;
  const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(img);
  for (int i = 0; i < eh->e_phnum; ++i)
    if (ph[i].p_type == PT_LOAD) std::memcpy(img + ph[i].p_vaddr, file + ph[i].p_offset, ph[i].p_filesz);

  // relocations
  const Elf64_Dyn* dyn = nullptr;
  for (int i = 0; i < eh->e_phnum; ++i)
    if (ph[i].p_type == PT_DYNAMIC) dyn = reinterpret_cast<const Elf64_Dyn*>(img + ph[i].p_vaddr);
  std::uint64_t rela = 0, relasz = 0, jmprel = 0, pltrelsz = 0;
  bool hasPacked = false;
  for (; dyn && dyn->d_tag != DT_NULL; ++dyn) {
    if (dyn->d_tag == DT_RELA) rela = dyn->d_un.d_ptr;
    if (dyn->d_tag == DT_RELASZ) relasz = dyn->d_un.d_val;
    if (dyn->d_tag == DT_JMPREL) jmprel = dyn->d_un.d_ptr;
    if (dyn->d_tag == DT_PLTRELSZ) pltrelsz = dyn->d_un.d_val;
    if (dyn->d_tag == 36 /*DT_RELR*/ || dyn->d_tag == 0x6000000f /*DT_ANDROID_RELA*/ || dyn->d_tag == 0x6000000d) hasPacked = true;
  }
  std::printf("relocations: .rela.dyn=%llu entries, .rela.plt=%llu entries, packed relocs: %s\n",
              (unsigned long long)(relasz / 24), (unsigned long long)(pltrelsz / 24), hasPacked ? "YES (not handled)" : "no");
  std::uint64_t relative = 0, imported = 0;
  auto apply = [&](std::uint64_t off, std::uint64_t bytes) {
    const auto* r = reinterpret_cast<const Elf64_Rela*>(img + off);
    for (std::uint64_t i = 0; i < bytes / sizeof(Elf64_Rela); ++i) {
      const std::uint32_t type = ELF64_R_TYPE(r[i].r_info), sym = ELF64_R_SYM(r[i].r_info);
      std::uint64_t* where = reinterpret_cast<std::uint64_t*>(img + r[i].r_offset);
      if (type == 1027) { *where = base + r[i].r_addend; ++relative; }                         // R_AARCH64_RELATIVE
      else if (sym && (type == 257 || type == 1025 || type == 1026)) { *where = 0x7000000000ull + sym * 16ull; ++imported; }  // imports: any plausible pointer
    }
  };
  apply(rela, relasz);
  apply(jmprel, pltrelsz);
  std::printf("applied: %llu relative, %llu imported-symbol relocations\n", (unsigned long long)relative, (unsigned long long)imported);

  lumen::hook::RttiIndex index(base, ph, eh->e_phnum);
  index.addKnownCode(0x7000000000ull, 0x7010000000ull);  // the fake import addresses written above
  std::printf("index valid: %s\n\n%-30s %-12s %-8s %-12s %s\n", index.valid() ? "yes" : "NO", "class", "typeinfo", "vtables", "primary", "functions");
  for (int a = 2; a < argc; ++a) {
    const std::uintptr_t ti = index.findTypeinfo(argv[a]);
    const auto vts = index.findVtables(argv[a]);
    if (!ti) { std::printf("%-30s NOT FOUND\n", argv[a]); continue; }
    if (vts.empty()) { std::printf("%-30s 0x%-10llx 0        -            -\n", argv[a], (unsigned long long)(ti - base)); continue; }
    std::printf("%-30s 0x%-10llx %-8zu 0x%-10llx %zu\n", argv[a], (unsigned long long)(ti - base), vts.size(),
                (unsigned long long)(vts[0].address - base), vts[0].functions.size());
  }
  return 0;
}
