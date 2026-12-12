// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/client.hpp"

#include "lumen/log.hpp"

namespace lumen {

namespace {
std::unique_ptr<Client> g_client;
}

Client::Client(const std::filesystem::path& dataDir)
    : bus(), modules(bus), binds(modules), engine(bus, modules, binds), config(dataDir, modules) {
  config.registerSection({"binds", [this] { return binds.toJson(); }, [this](const json::Value& v) { binds.fromJson(v); }});
  binds.setChangeListener([this] { config.markDirty(); });
}

bool Client::create(const std::filesystem::path& dataDir) {
  if (g_client) return false;
  g_client.reset(new Client(dataDir));
  LUMEN_LOGI("client", "created, data dir: %s", dataDir.string().c_str());
  return true;
}

bool Client::exists() { return g_client != nullptr; }

Client& Client::instance() { return *g_client; }

void Client::shutdown() { g_client.reset(); }

}  // namespace lumen
