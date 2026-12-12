// SPDX-License-Identifier: AGPL-3.0-only
// Text entry on a touch screen. The platform shows its own dialog with the soft
// keyboard (a GL surface has no text field). The completion callback MUST run on
// the game / render thread.
#pragma once

#include <functional>
#include <optional>
#include <string>

namespace lumen {

struct TextRequest {
  std::string title;
  std::string initial;
  bool secret = false;     // password-style field (API key)
  bool multiline = false;
  std::size_t maxBytes = 1024;
};

class TextInputProvider {
 public:
  virtual ~TextInputProvider() = default;
  // `done` receives the text, or nullopt when the user cancelled.
  virtual void request(const TextRequest& request, std::function<void(std::optional<std::string>)> done) = 0;
};

}  // namespace lumen
