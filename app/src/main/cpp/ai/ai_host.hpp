// SPDX-License-Identifier: AGPL-3.0-only
// Wires the assistant to Android: HTTPS transport, Keystore-backed secret store,
// text dialogs, and the "ai" section of the profile. Construct it before
// Client::config.init(), so the saved settings are loaded into it.
#pragma once

#include <filesystem>

#include "lumen/ai/ai_settings.hpp"
#include "lumen/ai/secret_store.hpp"
#include "lumen/ai/session.hpp"
#include "lumen/client.hpp"
#include "platform/platform_bridge.hpp"
#include "ui/menu_view.hpp"

namespace lumen {

class AiHost {
 public:
  // `dataDir`: a private directory; the encrypted key is stored in <dataDir>/secrets.
  AiHost(Client& client, const std::filesystem::path& dataDir);

  // Game / render thread, once per frame: delivers answers and finished dialogs.
  void pump();

  ai::AiSession& session() { return session_; }
  platform::AndroidTextInput& textInput() { return input_; }
  ui::AiUi ui();

 private:
  void reconfigure();  // key from the secret store + settings -> session

  Client& client_;
  platform::AndroidHttpTransport transport_;
  platform::AndroidCipher cipher_;
  ai::SecretStore secrets_;
  ai::AiSettings settings_;
  platform::AndroidTextInput input_;
  ai::AiSession session_;
};

}  // namespace lumen
