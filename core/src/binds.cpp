// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/binds.hpp"

#include <algorithm>
#include <cctype>

namespace lumen {

namespace {

std::string lowerAscii(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return s;
}

bool hasControl(const std::string& s) {
  for (unsigned char c : s)
    if (c < 0x20 || c == 0x7F) return true;
  return false;
}

std::string trimmed(const std::string& s) {
  std::size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) --b;
  return s.substr(a, b - a);
}

const char* typeName(ActionType t) {
  switch (t) {
    case ActionType::Chat: return "chat";
    case ActionType::ToggleModule: return "toggle_module";
    case ActionType::Delay: return "delay";
  }
  return "chat";
}

}  // namespace

const char* toggleModeName(ToggleMode mode) {
  switch (mode) {
    case ToggleMode::Toggle: return "toggle";
    case ToggleMode::On: return "on";
    case ToggleMode::Off: return "off";
  }
  return "toggle";
}

std::string describeBind(const Bind& b, const ModuleManager* modules) {
  std::string out = "\"" + b.name + "\" on " + keyName(b.key) + ": ";
  for (std::size_t i = 0; i < b.actions.size(); ++i) {
    if (i) out += " -> ";
    const BindAction& a = b.actions[i];
    switch (a.type) {
      case ActionType::Chat:
        out += (!a.text.empty() && a.text[0] == '/') ? "run " : "say ";
        out += "\"" + a.text + "\"";
        break;
      case ActionType::ToggleModule: {
        const Module* m = modules ? modules->find(a.module) : nullptr;
        const std::string name = m ? m->name() : a.module;
        out += a.mode == ToggleMode::Toggle ? "toggle " + name : (a.mode == ToggleMode::On ? "turn on " : "turn off ") + name;
        break;
      }
      case ActionType::Delay:
        out += "wait " + std::to_string(a.delayMs) + " ms";
        break;
    }
  }
  return out;
}

std::string BindManager::validate(const Bind& b, bool checkModules, const std::string& ignoreId) const {
  const std::string name = trimmed(b.name);
  if (name.empty()) return "the bind needs a name";
  if (name.size() > kMaxBindNameBytes) return "the bind name is too long (up to 32 bytes)";
  if (hasControl(name)) return "the bind name cannot contain control characters";
  if (b.key == kNoKey || b.key < 0) return "the bind needs a key";
  if (b.actions.empty()) return "the bind needs at least one action";
  if (b.actions.size() > kMaxActions) return "too many actions (up to 16)";

  int totalDelay = 0;
  for (const BindAction& a : b.actions) {
    switch (a.type) {
      case ActionType::Chat:
        if (trimmed(a.text).empty()) return "a chat action needs text";
        if (a.text.size() > kMaxChatBytes) return "chat text is too long (up to 256 bytes)";
        if (hasControl(a.text)) return "chat text cannot contain line breaks or control characters";
        break;
      case ActionType::ToggleModule:
        if (a.module.empty()) return "a toggle action needs a module";
        if (checkModules && !modules_.find(a.module)) return "unknown module '" + a.module + "'";
        break;
      case ActionType::Delay:
        if (a.delayMs < 0 || a.delayMs > kMaxDelayMs) return "a wait must be between 0 and 10000 ms";
        totalDelay += a.delayMs;
        break;
    }
  }
  if (totalDelay > kMaxChainMs) return "the chain waits too long (up to 30 seconds in total)";

  const std::string lowered = lowerAscii(name);
  for (const Bind& other : binds_)
    if (other.id != ignoreId && lowerAscii(other.name) == lowered) return "a bind named \"" + other.name + "\" already exists";
  return {};
}

std::string BindManager::add(Bind bind, Bind* added) {
  if (binds_.size() >= kMaxBinds) return "too many binds (up to 64)";
  const std::string error = validate(bind);
  if (!error.empty()) return error;
  bind.name = trimmed(bind.name);
  bind.id = "b" + std::to_string(nextId_++);
  if (added) *added = bind;
  binds_.push_back(std::move(bind));
  if (onChange_) onChange_();
  return {};
}

const Bind* BindManager::find(const std::string& idOrName) const {
  for (const Bind& b : binds_)
    if (b.id == idOrName) return &b;
  const std::string lowered = lowerAscii(trimmed(idOrName));
  for (const Bind& b : binds_)
    if (lowerAscii(b.name) == lowered) return &b;
  return nullptr;
}

bool BindManager::remove(const std::string& idOrName) {
  const Bind* found = find(idOrName);
  if (!found) return false;
  const std::string id = found->id;
  binds_.erase(std::remove_if(binds_.begin(), binds_.end(), [&](const Bind& b) { return b.id == id; }), binds_.end());
  if (onChange_) onChange_();
  return true;
}

void BindManager::clear() {
  binds_.clear();
  if (onChange_) onChange_();
}

json::Value BindManager::toJson() const {
  json::Value root = json::Value::object();
  root["next_id"] = nextId_;
  json::Value list = json::Value::array();
  for (const Bind& b : binds_) {
    json::Value o = json::Value::object();
    o["id"] = b.id;
    o["name"] = b.name;
    o["key"] = keyName(b.key);
    json::Value actions = json::Value::array();
    for (const BindAction& a : b.actions) {
      json::Value x = json::Value::object();
      x["type"] = typeName(a.type);
      if (a.type == ActionType::Chat) x["text"] = a.text;
      if (a.type == ActionType::ToggleModule) {
        x["module"] = a.module;
        x["mode"] = toggleModeName(a.mode);
      }
      if (a.type == ActionType::Delay) x["ms"] = a.delayMs;
      actions.push(std::move(x));
    }
    o["actions"] = std::move(actions);
    list.push(std::move(o));
  }
  root["binds"] = std::move(list);
  return root;
}

void BindManager::fromJson(const json::Value& v) {
  binds_.clear();
  skipped_ = 0;
  nextId_ = 1;
  if (v.isObject()) {
    int maxSeen = 0;
    for (const json::Value& item : v["binds"].items()) {
      if (binds_.size() >= kMaxBinds) {
        ++skipped_;
        continue;
      }
      Bind b;
      b.id = item["id"].str();
      b.name = item["name"].str();
      const auto key = keyFromName(item["key"].str());
      b.key = key ? *key : kNoKey;
      bool bad = !item["actions"].isArray();
      for (const json::Value& x : item["actions"].items()) {
        BindAction a;
        const std::string& t = x["type"].str();
        if (t == "chat") {
          a.type = ActionType::Chat;
          a.text = x["text"].str();
        } else if (t == "toggle_module") {
          a.type = ActionType::ToggleModule;
          a.module = x["module"].str();
          const std::string& m = x["mode"].str();
          if (m == "on") a.mode = ToggleMode::On;
          else if (m == "off") a.mode = ToggleMode::Off;
          else if (m == "toggle" || m.empty()) a.mode = ToggleMode::Toggle;
          else bad = true;
        } else if (t == "delay") {
          a.type = ActionType::Delay;
          a.delayMs = static_cast<int>(x["ms"].asInt(-1));
        } else {
          bad = true;
        }
        b.actions.push_back(std::move(a));
      }
      bool clash = false;
      for (const Bind& other : binds_) clash = clash || other.id == b.id;
      // Module existence is not checked on load: a missing module just makes the action a no-op.
      if (bad || b.id.size() < 2 || b.id[0] != 'b' || clash || !validate(b, false).empty()) {
        ++skipped_;
        continue;
      }
      try {
        maxSeen = std::max(maxSeen, std::stoi(b.id.substr(1)));
      } catch (...) {
        ++skipped_;
        continue;
      }
      binds_.push_back(std::move(b));
    }
    const int declared = static_cast<int>(std::clamp<std::int64_t>(v["next_id"].asInt(1), 1, 1000000));
    nextId_ = std::max(declared, maxSeen + 1);  // ids are never handed out twice
  }
  if (onChange_) onChange_();
}

}  // namespace lumen
