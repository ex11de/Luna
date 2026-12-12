// SPDX-License-Identifier: AGPL-3.0-only
// Native side of org.lumen.client.Platform: implements the HTTP, encryption and
// text-input interfaces of the core with calls into Java.
#pragma once

#include <jni.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "lumen/ai/secret_store.hpp"
#include "lumen/ai/session.hpp"
#include "lumen/text_input.hpp"

namespace lumen::platform {

void setJavaVm(JavaVM* vm);
// Caches the Platform class and binds its natives. False when the class is missing.
bool registerNatives(JNIEnv* env);
bool available();

class AndroidHttpTransport : public ai::HttpTransport {
 public:
  // `done` runs on a Java worker thread (or immediately if the request cannot be started).
  void post(const ai::HttpRequest& request, std::function<void(ai::HttpResponse)> done) override;
};

class AndroidCipher : public ai::Cipher {
 public:
  bool encrypt(const std::vector<std::uint8_t>& plain, std::vector<std::uint8_t>& out) override;
  bool decrypt(const std::vector<std::uint8_t>& in, std::vector<std::uint8_t>& plain) override;
};

class AndroidTextInput : public TextInputProvider {
 public:
  void request(const TextRequest& request, std::function<void(std::optional<std::string>)> done) override;
  // Runs the completed callbacks. Call on the game / render thread, every frame.
  void pump();
};

}  // namespace lumen::platform
