// SPDX-License-Identifier: AGPL-3.0-only
// Root object: owns the event bus, the module registry and the config.
//
// Member order matters: the bus is destroyed last, so every subscription held
// by modules / the config can unsubscribe safely.
//
// Typical startup (done by the JNI bridge once the game process is ready):
//   Client::create(dataDir);
//   registerBuiltinModules(Client::instance().modules);   // later stages
//   Client::instance().config.init();                     // loads the profile
#pragma once

#include <filesystem>
#include <memory>

#include "lumen/bind_engine.hpp"
#include "lumen/binds.hpp"
#include "lumen/config.hpp"
#include "lumen/event_bus.hpp"
#include "lumen/module_manager.hpp"

namespace lumen {

class Client {
 public:
  // Idempotent: returns false (and keeps the existing instance) if already created.
  static bool create(const std::filesystem::path& dataDir);
  static bool exists();
  // Precondition: exists().
  static Client& instance();
  // Flushes the config and destroys everything.
  static void shutdown();

  EventBus bus;
  ModuleManager modules;
  BindManager binds;    // saved in the profile (config section "binds")
  BindEngine engine;    // runs the binds; the game hook sets its chat sink
  ConfigManager config;

  ~Client() = default;
  Client(const Client&) = delete;
  Client& operator=(const Client&) = delete;

 private:
  explicit Client(const std::filesystem::path& dataDir);
};

}  // namespace lumen
