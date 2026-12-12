// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/ai/provider.hpp"

namespace lumen::ai {

namespace {

std::string trimSlash(std::string s) {
  while (!s.empty() && s.back() == '/') s.pop_back();
  return s;
}

json::Value messageToAnthropic(const AiMessage& m) {
  json::Value o = json::Value::object();
  switch (m.role) {
    case AiMessage::Role::User:
      o["role"] = "user";
      o["content"] = m.text;
      break;
    case AiMessage::Role::Assistant: {
      o["role"] = "assistant";
      json::Value blocks = json::Value::array();
      if (!m.text.empty()) {
        json::Value t = json::Value::object();
        t["type"] = "text";
        t["text"] = m.text;
        blocks.push(std::move(t));
      }
      for (const AiMessage::Call& c : m.calls) {
        json::Value u = json::Value::object();
        u["type"] = "tool_use";
        u["id"] = c.id;
        u["name"] = c.name;
        u["input"] = c.input.isObject() ? c.input : json::Value::object();
        blocks.push(std::move(u));
      }
      if (blocks.size() == 0) {  // the API rejects empty assistant turns
        json::Value t = json::Value::object();
        t["type"] = "text";
        t["text"] = "(no answer)";
        blocks.push(std::move(t));
      }
      o["content"] = std::move(blocks);
      break;
    }
    case AiMessage::Role::ToolResults: {
      o["role"] = "user";
      json::Value blocks = json::Value::array();
      for (const AiMessage::Result& r : m.results) {
        json::Value b = json::Value::object();
        b["type"] = "tool_result";
        b["tool_use_id"] = r.callId;
        b["content"] = r.content;
        if (r.isError) b["is_error"] = true;
        blocks.push(std::move(b));
      }
      o["content"] = std::move(blocks);
      break;
    }
  }
  return o;
}

void appendOpenAi(json::Value& messages, const AiMessage& m) {
  switch (m.role) {
    case AiMessage::Role::User: {
      json::Value o = json::Value::object();
      o["role"] = "user";
      o["content"] = m.text;
      messages.push(std::move(o));
      break;
    }
    case AiMessage::Role::Assistant: {
      json::Value o = json::Value::object();
      o["role"] = "assistant";
      o["content"] = m.text.empty() ? json::Value() : json::Value(m.text);
      if (!m.calls.empty()) {
        json::Value calls = json::Value::array();
        for (const AiMessage::Call& c : m.calls) {
          json::Value fn = json::Value::object();
          fn["name"] = c.name;
          fn["arguments"] = (c.input.isObject() ? c.input : json::Value::object()).dump();
          json::Value call = json::Value::object();
          call["id"] = c.id;
          call["type"] = "function";
          call["function"] = std::move(fn);
          calls.push(std::move(call));
        }
        o["tool_calls"] = std::move(calls);
      }
      messages.push(std::move(o));
      break;
    }
    case AiMessage::Role::ToolResults:
      for (const AiMessage::Result& r : m.results) {
        json::Value o = json::Value::object();
        o["role"] = "tool";
        o["tool_call_id"] = r.callId;
        o["content"] = r.content;
        messages.push(std::move(o));
      }
      break;
  }
}

std::string errorMessage(const HttpResponse& r) {
  if (!r.error.empty()) return "Network problem: " + r.error;
  std::string detail;
  if (auto parsed = json::Value::parse(r.body)) {
    const json::Value& e = (*parsed)["error"];
    detail = e.isObject() ? e["message"].str() : e.str();
  }
  std::string head;
  if (r.status == 401 || r.status == 403) head = "The API key was rejected (HTTP " + std::to_string(r.status) + ")";
  else if (r.status == 429) head = "Rate limit or quota reached (HTTP 429)";
  else if (r.status >= 500) head = "The provider has a problem (HTTP " + std::to_string(r.status) + ")";
  else head = "Request failed (HTTP " + std::to_string(r.status) + ")";
  if (!detail.empty()) head += ": " + detail.substr(0, 300);
  return head;
}

ModelReply parseAnthropic(const json::Value& root) {
  ModelReply out;
  for (const json::Value& block : root["content"].items()) {
    const std::string& type = block["type"].str();
    if (type == "text") {
      if (!out.text.empty()) out.text += "\n";
      out.text += block["text"].str();
    } else if (type == "tool_use") {
      out.calls.push_back(AiMessage::Call{block["id"].str(), block["name"].str(), block["input"]});
    }
  }
  out.truncated = root["stop_reason"].str() == "max_tokens";
  out.ok = true;
  return out;
}

ModelReply parseOpenAi(const json::Value& root) {
  ModelReply out;
  const json::Value& choice = root["choices"].at(0);
  const json::Value& msg = choice["message"];
  if (!choice.isObject() || !msg.isObject()) {
    out.error = "The answer had an unexpected format.";
    return out;
  }
  out.text = msg["content"].str();
  for (const json::Value& call : msg["tool_calls"].items()) {
    const json::Value& fn = call["function"];
    json::Value input;  // stays null if the arguments are not valid JSON: the tool then reports an error
    if (auto args = json::Value::parse(fn["arguments"].str())) input = *args;
    out.calls.push_back(AiMessage::Call{call["id"].str(), fn["name"].str(), std::move(input)});
  }
  out.truncated = choice["finish_reason"].str() == "length";
  out.ok = true;
  return out;
}

}  // namespace

const char* providerName(ProviderKind kind) {
  return kind == ProviderKind::Anthropic ? "Anthropic" : "OpenAI-compatible";
}

std::string defaultBaseUrl(ProviderKind kind) {
  return kind == ProviderKind::Anthropic ? "https://api.anthropic.com" : "https://api.openai.com/v1";
}

std::string defaultModel(ProviderKind kind) {
  return kind == ProviderKind::Anthropic ? "claude-haiku-5-5" : "gpt-4o-mini";
}

std::string validateBaseUrl(const std::string& url) {
  if (url.size() > 200) return "the address is too long";
  if (url.rfind("https://", 0) != 0) return "the address must start with https://";
  if (url.size() <= 8) return "the address has no host";
  for (unsigned char c : url) {
    if (c <= 0x20 || c == 0x7F) return "the address cannot contain spaces or control characters";
    if (c == '@') return "the address cannot contain a user name or password";
    if (c == '#' || c == '?') return "the address cannot contain # or ?";
  }
  return {};
}

HttpRequest buildRequest(const ProviderConfig& cfg, const std::string& apiKey, const std::string& system,
                         const std::vector<AiMessage>& history, const std::vector<ToolDef>& tools) {
  HttpRequest req;
  const std::string base = trimSlash(cfg.baseUrl.empty() ? defaultBaseUrl(cfg.kind) : cfg.baseUrl);
  json::Value body = json::Value::object();
  body["model"] = cfg.model;
  body["max_tokens"] = cfg.maxTokens;

  json::Value toolList = json::Value::array();
  if (cfg.kind == ProviderKind::Anthropic) {
    req.url = base + "/v1/messages";
    req.headers = {{"content-type", "application/json"}, {"x-api-key", apiKey}, {"anthropic-version", "2023-06-01"}};
    body["system"] = system;
    json::Value messages = json::Value::array();
    for (const AiMessage& m : history) messages.push(messageToAnthropic(m));
    body["messages"] = std::move(messages);
    for (const ToolDef& t : tools) {
      json::Value o = json::Value::object();
      o["name"] = t.name;
      o["description"] = t.description;
      o["input_schema"] = t.inputSchema;
      toolList.push(std::move(o));
    }
  } else {
    req.url = base + "/chat/completions";
    req.headers = {{"content-type", "application/json"}, {"authorization", "Bearer " + apiKey}};
    json::Value messages = json::Value::array();
    json::Value sys = json::Value::object();
    sys["role"] = "system";
    sys["content"] = system;
    messages.push(std::move(sys));
    for (const AiMessage& m : history) appendOpenAi(messages, m);
    body["messages"] = std::move(messages);
    for (const ToolDef& t : tools) {
      json::Value fn = json::Value::object();
      fn["name"] = t.name;
      fn["description"] = t.description;
      fn["parameters"] = t.inputSchema;
      json::Value o = json::Value::object();
      o["type"] = "function";
      o["function"] = std::move(fn);
      toolList.push(std::move(o));
    }
  }
  body["tools"] = std::move(toolList);
  req.body = body.dump();
  return req;
}

ModelReply parseResponse(ProviderKind kind, const HttpResponse& response) {
  ModelReply out;
  if (!response.error.empty() || response.status < 200 || response.status >= 300) {
    out.error = errorMessage(response);
    return out;
  }
  const auto root = json::Value::parse(response.body);
  if (!root || !root->isObject()) {
    out.error = "The answer was not valid JSON.";
    return out;
  }
  if (kind == ProviderKind::Anthropic && (*root)["type"].str() == "error") {
    out.error = (*root)["error"]["message"].str();
    if (out.error.empty()) out.error = "The provider returned an error.";
    return out;
  }
  return kind == ProviderKind::Anthropic ? parseAnthropic(*root) : parseOpenAi(*root);
}

}  // namespace lumen::ai
