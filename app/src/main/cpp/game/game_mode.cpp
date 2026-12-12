// SPDX-License-Identifier: AGPL-3.0-only
#include "game/game_mode.hpp"

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

#include "game/frame_hook.hpp"
#include "lumen/hook/rtti.hpp"
#include "lumen/log.hpp"

namespace lumen::game {

namespace {

constexpr const char* kTag = "game";
constexpr const char* kGameLibrary = "libminecraftpe.so";

// The process name of an Android app is its package name; /proc/self/cmdline holds it.
std::string processName() {
  std::string name;
  if (std::FILE* f = std::fopen("/proc/self/cmdline", "rb")) {
    char buf[256] = {};
    const std::size_t n = std::fread(buf, 1, sizeof buf - 1, f);
    std::fclose(f);
    name.assign(buf, buf + n);
    name.resize(std::char_traits<char>::length(name.c_str()));  // up to the first NUL
  }
  return name;
}

void watch(std::string version) {
  // The patched game loads liblumen.so before the game library. dl_iterate_phdr takes the linker's
  // lock, so it simply waits while a library is being loaded; once the game library shows up it is
  // fully relocated and the import table can be changed.
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(5);
  while (std::chrono::steady_clock::now() < deadline) {
    if (auto module = hook::findModule(kGameLibrary)) {
      FrameHookConfig config;
      const std::string process = processName();
      config.dataDir = "/data/data/" + (process.empty() ? std::string("com.mojang.minecraftpe") : process) + "/files/lumen";
      config.versionText = version;
      std::string error;
      if (FrameHook::install(*module, config, &error)) LUMEN_LOGI(kTag, "ready in %s", process.c_str());
      else LUMEN_LOGE(kTag, "could not hook the game: %s", error.c_str());
      return;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  LUMEN_LOGE(kTag, "%s never appeared in this process", kGameLibrary);
}

}  // namespace

void start(const char* versionText) {
  try {
    std::thread(watch, std::string(versionText ? versionText : "")).detach();
  } catch (...) {
    LUMEN_LOGE(kTag, "cannot start the watcher thread");
  }
}

}  // namespace lumen::game
