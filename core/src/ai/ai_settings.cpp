// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/ai/ai_settings.hpp"

#include <algorithm>

namespace lumen::ai {

namespace {

bool validModel(const std::string& m) {
  if (m.empty() || m.size() > 100) return false;
  for (unsigned char c : m)
    if (c <= 0x20 || c >= 0x7F) return false;
  return true;
}

}  // namespace

void AiSettings::setProvider(ProviderKind kind) {
  if (kind == provider) return;
  const bool usesDefaultModel = model == defaultModel(provider);
  provider = kind;
  if (usesDefaultModel) model = defaultModel(kind);
  baseUrl.clear();
}

json::Value AiSettings::toJson() const {
  json::Value o = json::Value::object();
  o["provider"] = provider == ProviderKind::Anthropic ? "anthropic" : "openai_compatible";
  o["model"] = model;
  o["base_url"] = baseUrl;
  o["max_tokens"] = maxTokens;
  return o;
}

void AiSettings::fromJson(const json::Value& v) {
  *this = AiSettings{};
  if (!v.isObject()) return;
  if (v["provider"].str() == "openai_compatible") provider = ProviderKind::OpenAiCompatible;
  model = validModel(v["model"].str()) ? v["model"].str() : defaultModel(provider);
  if (!v["base_url"].str().empty() && validateBaseUrl(v["base_url"].str()).empty()) baseUrl = v["base_url"].str();
  if (v["max_tokens"].isIntegral())
    maxTokens = static_cast<int>(std::clamp<std::int64_t>(v["max_tokens"].asInt(), 128, 4096));
}

}  // namespace lumen::ai
