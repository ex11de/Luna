// SPDX-License-Identifier: AGPL-3.0-only
#include "ai/ai_host.hpp"

namespace lumen {

namespace {
constexpr const char* kKeyName = "api_key";
}

AiHost::AiHost(Client& client, const std::filesystem::path& dataDir)
    : client_(client),
      secrets_(dataDir / "secrets", cipher_),
      session_(client.modules, client.binds, transport_) {
  // Only the provider, model and address go into the profile. The API key never does.
  client.config.registerSection({"ai", [this] { return settings_.toJson(); }, [this](const json::Value& v) {
                                   settings_.fromJson(v);
                                   reconfigure();
                                 }});
  reconfigure();
}

void AiHost::reconfigure() {
  const std::optional<std::string> key = secrets_.load(kKeyName);
  session_.configure(settings_.toConfig(), key.value_or(std::string()));
}

void AiHost::pump() {
  input_.pump();
  session_.pump();
}

ui::AiUi AiHost::ui() {
  ui::AiUi u;
  u.session = &session_;
  u.settings = &settings_;
  u.hasKey = [this] { return secrets_.has(kKeyName); };
  u.saveKey = [this](const std::string& key) {
    if (!secrets_.save(kKeyName, key)) return false;
    reconfigure();
    return true;
  };
  u.removeKey = [this] {
    secrets_.remove(kKeyName);
    reconfigure();
  };
  u.settingsChanged = [this] {
    client_.config.markDirty();
    reconfigure();
  };
  return u;
}

}  // namespace lumen
