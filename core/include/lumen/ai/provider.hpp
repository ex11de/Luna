// SPDX-License-Identifier: AGPL-3.0-only
// Wire formats for tool-calling chat APIs. Two flavours:
//   Anthropic         POST {base}/v1/messages          (x-api-key header)
//   OpenAI-compatible POST {base}/chat/completions     (Authorization: Bearer)
// Pure request building / response parsing, so it can be unit-tested without a network.
//
// The API key only ever appears in a request header. It is never part of a body
// and must never be logged.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "lumen/ai/tools.hpp"
#include "lumen/json.hpp"

namespace lumen::ai {

enum class ProviderKind { Anthropic, OpenAiCompatible };

const char* providerName(ProviderKind kind);
std::string defaultBaseUrl(ProviderKind kind);
std::string defaultModel(ProviderKind kind);
// Only https:// URLs without credentials are accepted. Returns "" when fine, else the reason.
std::string validateBaseUrl(const std::string& url);

struct ProviderConfig {
  ProviderKind kind = ProviderKind::Anthropic;
  std::string model;
  std::string baseUrl;  // empty = provider default
  int maxTokens = 1024;
};

// Provider-neutral conversation entry.
struct AiMessage {
  enum class Role { User, Assistant, ToolResults };
  struct Call {
    std::string id;
    std::string name;
    json::Value input;
  };
  struct Result {
    std::string callId;
    std::string content;
    bool isError = false;
  };
  Role role = Role::User;
  std::string text;
  std::vector<Call> calls;      // Assistant
  std::vector<Result> results;  // ToolResults
};

struct HttpRequest {
  std::string url;
  std::vector<std::pair<std::string, std::string>> headers;
  std::string body;
  int timeoutMs = 60000;
};

struct HttpResponse {
  int status = 0;
  std::string body;
  std::string error;  // transport failure (no connection, timeout, ...), empty if a response arrived
};

HttpRequest buildRequest(const ProviderConfig& config, const std::string& apiKey, const std::string& system,
                         const std::vector<AiMessage>& history, const std::vector<ToolDef>& tools);

struct ModelReply {
  bool ok = false;
  std::string error;  // user-readable, never contains the key
  std::string text;
  std::vector<AiMessage::Call> calls;
  bool truncated = false;  // the model hit its token limit
};

ModelReply parseResponse(ProviderKind kind, const HttpResponse& response);

}  // namespace lumen::ai
