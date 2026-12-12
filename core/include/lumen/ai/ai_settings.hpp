// SPDX-License-Identifier: AGPL-3.0-only
// Non-secret assistant settings (provider, model, endpoint). Stored in the
// profile as config section "ai". The API key is NOT here: see SecretStore.
#pragma once

#include "lumen/ai/provider.hpp"
#include "lumen/json.hpp"

namespace lumen::ai {

struct AiSettings {
  ProviderKind provider = ProviderKind::Anthropic;
  std::string model = defaultModel(ProviderKind::Anthropic);
  std::string baseUrl;  // empty = provider default
  int maxTokens = 1024;

  ProviderConfig toConfig() const { return ProviderConfig{provider, model, baseUrl, maxTokens}; }
  // Switching the provider also switches the model if it was still the other provider's default.
  void setProvider(ProviderKind kind);

  json::Value toJson() const;
  // Tolerant: anything invalid falls back to the default for that field.
  void fromJson(const json::Value& v);
};

}  // namespace lumen::ai
