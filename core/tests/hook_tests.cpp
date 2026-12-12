// SPDX-License-Identifier: AGPL-3.0-only
// RTTI / vtable discovery tests. Called from core_tests.cpp.
#include <dlfcn.h>
#include <elf.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "lumen/hook/got_hook.hpp"
#include "lumen/hook/rtti.hpp"

using namespace lumen::hook;

static int* g_checks = nullptr;
static int* g_failed = nullptr;

#define CHECK(cond)                                                              \
  do {                                                                           \
    ++*g_checks;                                                                 \
    if (!(cond)) {                                                               \
      ++*g_failed;                                                               \
      std::fprintf(stderr, "  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);     \
    }                                                                            \
  } while (0)

namespace {

struct FreeDeleter {
  void operator()(void* p) const { std::free(p); }
};

// A hand-made "loaded module": text, rodata and data segments with a class that
// has two vtables, a decoy name, and a derived typeinfo that points at the class.
struct FakeModule {
  std::unique_ptr<std::uint8_t, FreeDeleter> mem;
  std::uintptr_t base = 0;
  Elf64_Phdr phdr[3] = {};

  std::uint8_t* at(std::size_t vaddr) { return mem.get() + vaddr; }
  void put64(std::size_t vaddr, std::uint64_t v) { std::memcpy(at(vaddr), &v, 8); }
  void putStr(std::size_t vaddr, const char* s) { std::memcpy(at(vaddr), s, std::strlen(s) + 1); }

  std::size_t phnum = 3;

  // mergedRodata: like libminecraftpe.so, where .rodata (with the RTTI name strings) is part of the
  // R+X segment and only relro/data are separate.
  explicit FakeModule(bool mergedRodata = false) {
    mem.reset(static_cast<std::uint8_t*>(std::aligned_alloc(4096, 0x4000)));
    std::memset(mem.get(), 0, 0x4000);
    base = reinterpret_cast<std::uintptr_t>(mem.get());
    auto seg = [&](int i, std::uint32_t flags, std::uint64_t vaddr, std::uint64_t size) {
      phdr[i].p_type = PT_LOAD;
      phdr[i].p_flags = flags;
      phdr[i].p_vaddr = vaddr;
      phdr[i].p_memsz = size;
      phdr[i].p_filesz = size;
    };
    if (mergedRodata) {
      seg(0, PF_R | PF_X, 0x0000, 0x2000);  // text + rodata
      seg(1, PF_R | PF_W, 0x2000, 0x2000);  // data / relro
      phnum = 2;
    } else {
      seg(0, PF_R | PF_X, 0x0000, 0x1000);  // text
      seg(1, PF_R, 0x1000, 0x1000);         // rodata
      seg(2, PF_R | PF_W, 0x2000, 0x2000);  // data / relro
    }

    // rodata: names are stored as "\0<abi name>\0"
    putStr(0x1100 + 1, "11FakeClass");
    putStr(0x1200 + 1, "4Fake");           // decoy: a shorter name that nothing refers to
    putStr(0x1400 + 1, "7Derived");

    const std::uint64_t kImport = 0x7f0000001234ull;  // a function in another library (e.g. __cxa_pure_virtual)
    // typeinfo of FakeClass at data+0x000: [vptr][name]
    put64(0x2000, kImport);
    put64(0x2008, base + 0x1101);
    // typeinfo of Derived at data+0x080: [vptr][name][base_type -> FakeClass typeinfo]  (must NOT look like a vtable)
    put64(0x2080, kImport);
    put64(0x2088, base + 0x1401);
    put64(0x2090, base + 0x2000);
    // primary vtable of FakeClass
    put64(0x2200, 0);                                  // offset_to_top
    put64(0x2208, base + 0x2000);                      // typeinfo
    put64(0x2210, base + 0x10);                        // virtual 0
    put64(0x2218, base + 0x20);                        // virtual 1
    put64(0x2220, kImport);                            // virtual 2 (imported)
    // secondary vtable right behind it (multiple inheritance)
    put64(0x2228, static_cast<std::uint64_t>(-16));    // offset_to_top
    put64(0x2230, base + 0x2000);
    put64(0x2238, base + 0x30);
    put64(0x2240, base + 0x40);
    // Behind the vtable: a raw constant that looks like a pointer (as in the real game) and then 0.
    put64(0x2248, 300647711157ull);                    // not executable memory: end of the vtable
  }
};

}  // namespace

static void testSyntheticModule() {
  std::puts("hook: rtti on a synthetic module");
  FakeModule m;
  RttiIndex index(m.base, m.phdr, 3);
  index.addKnownCode(0x7f0000000000ull, 0x7f0000010000ull);  // where kImport lives
  CHECK(index.valid());
  CHECK(index.findTypeinfo("11FakeClass") == m.base + 0x2000);
  CHECK(index.findTypeinfo("7Derived") == m.base + 0x2080);
  CHECK(index.findTypeinfo("4Fake") == 0);          // the string exists, but nothing uses it as a name
  CHECK(index.findTypeinfo("11FakeClas") == 0);     // a prefix never matches
  CHECK(index.findTypeinfo("FakeClass") == 0);      // the length prefix is part of the name
  CHECK(index.findTypeinfo("") == 0 && index.findTypeinfo("NoSuchThing") == 0);

  const std::vector<Vtable> vts = index.findVtables("11FakeClass");
  CHECK(vts.size() == 2);                           // the base pointer inside Derived's typeinfo is not a vtable
  if (vts.size() == 2) {
    CHECK(vts[0].offsetToTop == 0 && vts[0].address == m.base + 0x2210);
    CHECK(vts[0].functions.size() == 3);
    if (vts[0].functions.size() == 3) {
      CHECK(vts[0].functions[0] == m.base + 0x10 && vts[0].functions[1] == m.base + 0x20);
      CHECK(vts[0].functions[2] == 0x7f0000001234ull);  // an import keeps the table going
    }
    CHECK(vts[1].offsetToTop == -16 && vts[1].address == m.base + 0x2238 && vts[1].functions.size() == 2);
  }
  CHECK(index.findVtables("7Derived").empty());     // typeinfo without a vtable of its own
  CHECK(index.findVtables("NoSuchThing").empty());

  // Without the import range registered, the import slot ends the table instead of extending it.
  RttiIndex strict(m.base, m.phdr, 3);
  const std::vector<Vtable> sv = strict.findVtables("11FakeClass");
  CHECK(sv.size() == 2 && sv[0].functions.size() == 2);

  RttiIndex empty(0, nullptr, 0);
  CHECK(!empty.valid() && empty.findTypeinfo("11FakeClass") == 0 && empty.findVtables("11FakeClass").empty());
  RttiIndex noCode(m.base, m.phdr + 1, 2);          // without an executable segment there is nothing to hook
  CHECK(!noCode.valid());
}

// Real layout of libminecraftpe.so: name strings live in the executable segment.
static void testMergedRodata() {
  std::puts("hook: rtti with rodata inside the executable segment");
  FakeModule m(true);
  RttiIndex index(m.base, m.phdr, m.phnum);
  index.addKnownCode(0x7f0000000000ull, 0x7f0000010000ull);
  CHECK(index.valid());
  CHECK(index.findTypeinfo("11FakeClass") == m.base + 0x2000);
  CHECK(index.findTypeinfo("7Derived") == m.base + 0x2080);
  CHECK(index.findTypeinfo("4Fake") == 0);
  const std::vector<Vtable> vts = index.findVtables("11FakeClass");
  CHECK(vts.size() == 2);
  if (vts.size() == 2) CHECK(vts[0].functions.size() == 3 && vts[1].functions.size() == 2);
}

// The real thing: a library that is loaded and relocated by the system loader, just like the game.
static void testRealLibrary() {
  std::puts("hook: rtti on the loaded libstdc++");
  auto mod = findModule("libstdc++");
  if (!mod) {
    std::puts("  (libstdc++ is not a separate module here; skipped)");
    return;
  }
  CHECK(mod->base != 0 && mod->phnum > 0);
  RttiIndex index(*mod);
  CHECK(index.valid());
  for (const char* name : {"St9exception", "St13runtime_error", "St9bad_alloc", "St11logic_error"}) {
    CHECK(index.findTypeinfo(name) != 0);
    const std::vector<Vtable> vts = index.findVtables(name);
    CHECK(!vts.empty());
    if (vts.empty()) continue;
    CHECK(vts[0].offsetToTop == 0);
    CHECK(vts[0].functions.size() == 3);  // ~T() complete, ~T() deleting, what()
    for (std::uintptr_t fn : vts[0].functions) CHECK(fn > 0x10000);
  }
  CHECK(index.findTypeinfo("11NoSuchClass") == 0);
  CHECK(!findModule("this_module_does_not_exist.so"));
}


// ---------------------------------------------------------------------------------------------
// GOT hook. The program itself imports getpid() through its own GOT; a hook on it is the same
// mechanism that will redirect eglSwapBuffers inside the game. On a normal Linux build that GOT
// is read-only after loading (RELRO), which is exactly the situation on Android.
// ---------------------------------------------------------------------------------------------
static int g_fakeCalls = 0;
static pid_t fakeGetpid() {
  ++g_fakeCalls;
  return 4242;
}
[[gnu::noinline]] static pid_t callGetpid() { return ::getpid(); }  // a call through the program's GOT
static pid_t realGetpid() { return static_cast<pid_t>(::syscall(SYS_getpid)); }

static void testGotHook() {
  std::puts("hook: GOT hook by symbol name");
  auto main = findMainModule();
  CHECK(main.has_value() && main->phnum > 0);
  if (!main) return;

  const std::vector<ImportSlot> slots = findImportSlots(*main, "getpid");
  CHECK(!slots.empty());
  if (slots.empty()) return;
  void* resolved = dlsym(RTLD_DEFAULT, "getpid");
  CHECK(resolved && slots[0].value == reinterpret_cast<std::uintptr_t>(resolved));  // the slot holds libc's function
  const int protectionBefore = memoryProtection(slots[0].address);
  CHECK(protectionBefore > 0 && (protectionBefore & PROT_READ));
  std::printf("  (the GOT page is %s here)\n", (protectionBefore & PROT_WRITE) ? "writable" : "read-only, like RELRO on Android");

  CHECK(callGetpid() == realGetpid());
  {
    GotHook hook;
    CHECK(!hook.installed() && hook.original() == nullptr);
    CHECK(hook.install(*main, "getpid", reinterpret_cast<void*>(&fakeGetpid)) == GotHook::Result::Ok);
    CHECK(hook.installed() && hook.slotCount() == slots.size());
    g_fakeCalls = 0;
    CHECK(callGetpid() == 4242 && g_fakeCalls == 1);               // our function runs instead
    auto real = reinterpret_cast<pid_t (*)()>(hook.original());
    CHECK(real && real() == realGetpid());                         // and the original is still callable
    CHECK(memoryProtection(slots[0].address) == protectionBefore); // protection restored after the write
    CHECK(hook.install(*main, "getpid", reinterpret_cast<void*>(&fakeGetpid)) == GotHook::Result::AlreadyInstalled);
    CHECK(hook.remove() && !hook.installed());
    g_fakeCalls = 0;
    CHECK(callGetpid() == realGetpid() && g_fakeCalls == 0);       // back to normal
    CHECK(hook.remove());                                          // removing twice is harmless
  }
  {  // the destructor undoes the hook
    {
      GotHook hook;
      CHECK(hook.install(*main, "getpid", reinterpret_cast<void*>(&fakeGetpid)) == GotHook::Result::Ok);
      CHECK(callGetpid() == 4242);
    }
    CHECK(callGetpid() == realGetpid());
  }
  {  // somebody else hooked the same slot after us: leave their hook alone
    GotHook hook;
    CHECK(hook.install(*main, "getpid", reinterpret_cast<void*>(&fakeGetpid)) == GotHook::Result::Ok);
    std::uintptr_t* slot = findImportSlots(*main, "getpid")[0].address;
    const std::uintptr_t other = reinterpret_cast<std::uintptr_t>(&callGetpid);
    CHECK(writeSlot(slot, other));
    CHECK(!hook.remove());
    CHECK(*slot == other);                                         // not overwritten
    CHECK(writeSlot(slot, reinterpret_cast<std::uintptr_t>(resolved)));  // put the test program back in order
    CHECK(callGetpid() == realGetpid());
  }
  {
    GotHook hook;
    CHECK(hook.install(*main, "no_such_function_xyz", reinterpret_cast<void*>(&fakeGetpid)) == GotHook::Result::SymbolNotFound);
    CHECK(hook.install(*main, "getpid", nullptr) == GotHook::Result::WriteFailed && !hook.installed());
    CHECK(!hook.installed());
  }
  CHECK(findImportSlots(*main, "main").empty());                   // defined here, not imported
  CHECK(findImportSlots(*main, "").empty() && findImportSlots(*main, "getpi").empty());
  CHECK(findImportSlots(*main, "getpid ").empty());                // the whole name must match
  CHECK(findImportSlots(ModuleInfo{}, "getpid").empty());

  // writeSlot on pages with different protection, and on bad input
  const long page = sysconf(_SC_PAGESIZE);
  void* ro = mmap(nullptr, static_cast<std::size_t>(page), PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  CHECK(ro != MAP_FAILED);
  if (ro != MAP_FAILED) {
    auto* word = static_cast<std::uintptr_t*>(ro) + 3;
    CHECK(memoryProtection(word) == PROT_READ);
    CHECK(writeSlot(word, 0x1234));
    CHECK(*word == 0x1234 && memoryProtection(word) == PROT_READ);  // changed, and read-only again
    CHECK(!writeSlot(reinterpret_cast<std::uintptr_t*>(reinterpret_cast<char*>(word) + 1), 1));  // unaligned
    munmap(ro, static_cast<std::size_t>(page));
    CHECK(memoryProtection(word) == -1);
    CHECK(!writeSlot(word, 1));                                     // unmapped: refused, no crash
  }
  CHECK(!writeSlot(nullptr, 1));

  // A real library loaded by the system: the import tables are read from its own relocations.
  if (auto mod = findModule("libstdc++")) {
    const bool any = !findImportSlots(*mod, "memcpy").empty() || !findImportSlots(*mod, "malloc").empty() ||
                     !findImportSlots(*mod, "strlen").empty() || !findImportSlots(*mod, "free").empty();
    CHECK(any);
  }
}

void runHookTests(int& checks, int& failed) {
  g_checks = &checks;
  g_failed = &failed;
  testSyntheticModule();
  testMergedRodata();
  testRealLibrary();
  testGotHook();
}
