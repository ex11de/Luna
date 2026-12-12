// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/ai/tools.hpp"

#include <algorithm>

namespace lumen::ai {

namespace {

json::Value prop(const char* type, const char* description) {
  json::Value p = json::Value::object();
  p["type"] = type;
  p["description"] = description;
  return p;
}

json::Value schema(json::Value properties, std::initializer_list<const char*> required) {
  json::Value s = json::Value::object();
  s["type"] = "object";
  s["properties"] = std::move(properties);
  if (required.size() > 0) {
    json::Value req = json::Value::array();
    for (const char* r : required) req.push(r);
    s["required"] = std::move(req);
  }
  return s;
}

ToolDef def(const char* name, const char* description, json::Value inputSchema, bool mutating) {
  return ToolDef{name, description, std::move(inputSchema), mutating};
}

std::vector<ToolDef> buildDefinitions() {
  std::vector<ToolDef> d;

  {
    json::Value props = json::Value::object();
    props["module"] = prop("string", "Module id (for example \"zoom\"). Leave out to get a short list of all modules.");
    d.push_back(def("get_client_state",
                    "Read the client. Without arguments: all modules (id, name, category, enabled). With `module`: "
                    "that module with every setting, its type, limits, allowed values and current value. Call this "
                    "before changing a setting you are not sure about.",
                    schema(std::move(props), {}), false));
  }
  d.push_back(def("list_binds", "List the existing binds (key + chain of actions) and the changes already proposed to them.",
                  schema(json::Value::object(), {}), false));
  {
    json::Value item = json::Value::object();
    item["type"] = "object";
    json::Value ip = json::Value::object();
    ip["path"] = prop("string", "\"module_id.setting_id\", or \"module_id.enabled\" to switch a module on / off.");
    json::Value value = json::Value::object();
    value["description"] =
        "New value: true/false for switches, a number for sliders, the exact option name for choices, \"#RRGGBB\" or "
        "\"#RRGGBBAA\" for colors, a key name like \"G\" / \"F5\" / \"Mouse2\" / \"None\" for keys, text for text fields. "
        "Numbers outside the allowed range are clamped.";
    ip["value"] = std::move(value);
    item["properties"] = std::move(ip);
    json::Value req = json::Value::array();
    req.push("path");
    req.push("value");
    item["required"] = std::move(req);
    json::Value arr = json::Value::object();
    arr["type"] = "array";
    arr["items"] = std::move(item);
    arr["description"] = "The settings to change.";
    json::Value props = json::Value::object();
    props["title"] = prop("string", "Short title of the whole proposal, shown to the user.");
    props["changes"] = std::move(arr);
    d.push_back(def("propose_changes",
                    "Propose changes to module settings and on/off state. NOTHING is applied: the user reviews the "
                    "proposal and confirms. Invalid paths or values are reported back so you can correct them.",
                    schema(std::move(props), {"changes"}), true));
  }
  {
    json::Value act = json::Value::object();
    act["type"] = "object";
    json::Value ap = json::Value::object();
    json::Value type = prop("string", "chat = send a chat message or a command (text starting with \"/\"), toggle_module, delay.");
    json::Value types = json::Value::array();
    types.push("chat");
    types.push("toggle_module");
    types.push("delay");
    type["enum"] = std::move(types);
    ap["type"] = std::move(type);
    ap["text"] = prop("string", "chat: the message or command, up to 256 characters, one line.");
    ap["module"] = prop("string", "toggle_module: module id.");
    json::Value mode = prop("string", "toggle_module: toggle (default), on or off.");
    json::Value modes = json::Value::array();
    modes.push("toggle");
    modes.push("on");
    modes.push("off");
    mode["enum"] = std::move(modes);
    ap["mode"] = std::move(mode);
    ap["ms"] = prop("integer", "delay: milliseconds to wait, 0..10000.");
    act["properties"] = std::move(ap);
    json::Value req = json::Value::array();
    req.push("type");
    act["required"] = std::move(req);
    json::Value actions = json::Value::object();
    actions["type"] = "array";
    actions["items"] = std::move(act);
    actions["description"] = "The chain of actions, run in order (1..16 actions, at most 30 s of waiting in total).";
    json::Value props = json::Value::object();
    props["name"] = prop("string", "Unique name, up to 32 characters.");
    props["key"] = prop("string", "Key name such as \"G\", \"F5\", \"Space\", \"Mouse2\", \"Btn3\" (on-screen button 3).");
    props["actions"] = std::move(actions);
    d.push_back(def("propose_bind", "Propose a new bind. NOTHING is applied until the user confirms.",
                    schema(std::move(props), {"name", "key", "actions"}), true));
  }
  {
    json::Value props = json::Value::object();
    props["bind"] = prop("string", "Id or name of the bind to remove (see list_binds).");
    d.push_back(def("propose_remove_bind", "Propose removing a bind. NOTHING is applied until the user confirms.",
                    schema(std::move(props), {"bind"}), true));
  }
  return d;
}

ToolResult error(const std::string& message) { return ToolResult{message, true}; }
ToolResult ok(const json::Value& v) { return ToolResult{v.dump(), false}; }

const char* kNotApplied = "These changes are only PROPOSED. The user has to confirm them; do not say they are applied.";

// ---- get_client_state ----

ToolResult getClientState(ToolContext& ctx, const json::Value& input) {
  const std::string& id = input["module"].str();
  if (!id.empty()) {
    const Module* m = ctx.modules.find(id);
    if (!m) return error("unknown module '" + id + "'. Call get_client_state without arguments for the list.");
    return ok(m->describeJson());
  }
  json::Value list = json::Value::array();
  for (const Module* m : ctx.modules.all()) {
    json::Value o = json::Value::object();
    o["id"] = m->id();
    o["name"] = m->name();
    o["category"] = categoryName(m->category());
    o["enabled"] = m->enabled();
    list.push(std::move(o));
  }
  json::Value out = json::Value::object();
  out["modules"] = std::move(list);
  out["hint"] = "Call get_client_state with `module` to see the settings of one module.";
  return ok(out);
}

// ---- propose_changes ----

ToolResult proposeChanges(ToolContext& ctx, const json::Value& input) {
  const json::Value& changes = input["changes"];
  if (!changes.isArray() || changes.size() == 0) return error("`changes` must be a non-empty array of {path, value}");
  if (changes.size() > 50) return error("too many changes at once (up to 50)");

  json::Value rejected = json::Value::array();
  std::vector<PathValue> accepted;
  for (const json::Value& item : changes.items()) {
    const std::string path = item["path"].str();
    if (!item.isObject() || path.empty() || !item.contains("value")) {
      json::Value r = json::Value::object();
      r["path"] = path;
      r["error"] = "each change needs a `path` and a `value`";
      rejected.push(std::move(r));
      continue;
    }
    const PlanResult single = ctx.modules.plan({PathValue{path, item["value"]}});
    if (!single.errors.empty()) {
      json::Value r = json::Value::object();
      r["path"] = path;
      r["error"] = single.errors.front().message;
      rejected.push(std::move(r));
      continue;
    }
    accepted.push_back(PathValue{path, item["value"]});
  }
  if (ctx.plan.operations.size() + accepted.size() > kMaxPlanOperations) return error("the proposal is too large");
  for (PathValue& a : accepted) {
    // The newest value for a path replaces the older proposal in place, so the list keeps the order it was proposed in.
    auto& ops = ctx.plan.operations;
    auto same = std::find_if(ops.begin(), ops.end(), [&](const PathValue& o) { return o.path == a.path; });
    if (same != ops.end()) same->value = a.value;
    else ops.push_back(a);
  }
  const std::string& title = input["title"].str();
  if (!title.empty()) ctx.plan.title = title.substr(0, 80);

  // Report what the combined proposal would do for the paths of this call.
  const PlanResult combined = ctx.modules.plan(ctx.plan.operations);
  json::Value acceptedOut = json::Value::array();
  json::Value unchanged = json::Value::array();
  for (const PathValue& a : accepted) {
    const Change* first = nullptr;
    const Change* last = nullptr;
    for (const Change& c : combined.changeSet.changes) {
      if (c.path != a.path) continue;
      if (!first) first = &c;
      last = &c;
    }
    if (!first) {
      unchanged.push(a.path);
      continue;
    }
    json::Value o = json::Value::object();
    o["path"] = a.path;
    o["from"] = first->before;
    o["to"] = last->after;
    acceptedOut.push(std::move(o));
  }
  json::Value out = json::Value::object();
  out["status"] = "proposed_not_applied";
  out["accepted"] = std::move(acceptedOut);
  out["unchanged_already_set"] = std::move(unchanged);
  out["rejected"] = std::move(rejected);
  out["note"] = kNotApplied;
  return ok(out);
}

// ---- binds ----

std::string lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return s;
}

ToolResult listBinds(ToolContext& ctx, const json::Value&) {
  json::Value out = json::Value::object();
  out["binds"] = ctx.binds.toJson()["binds"];
  json::Value pending = json::Value::array();
  for (const BindEdit& e : ctx.plan.bindEdits) {
    json::Value o = json::Value::object();
    o["change"] = e.kind == BindEdit::Kind::Add ? "add" : "remove";
    o["bind"] = e.kind == BindEdit::Kind::Add ? json::Value(e.bind.name) : json::Value(e.bind.id);
    pending.push(std::move(o));
  }
  out["pending_proposals"] = std::move(pending);
  return ok(out);
}

// Parses the model's action list; returns an error text or an empty string.
std::string parseActions(const json::Value& list, std::vector<BindAction>& out) {
  if (!list.isArray() || list.size() == 0) return "`actions` must be a non-empty array";
  for (const json::Value& x : list.items()) {
    BindAction a;
    const std::string& t = x["type"].str();
    if (t == "chat") {
      a.type = ActionType::Chat;
      a.text = x["text"].str();
    } else if (t == "toggle_module") {
      a.type = ActionType::ToggleModule;
      a.module = x["module"].str();
      const std::string& m = x["mode"].str();
      if (m.empty() || m == "toggle") a.mode = ToggleMode::Toggle;
      else if (m == "on") a.mode = ToggleMode::On;
      else if (m == "off") a.mode = ToggleMode::Off;
      else return "mode must be toggle, on or off";
    } else if (t == "delay") {
      a.type = ActionType::Delay;
      if (!x["ms"].isIntegral()) return "a delay needs an integer `ms`";
      a.delayMs = static_cast<int>(std::clamp<std::int64_t>(x["ms"].asInt(), -1, 1000000));
    } else {
      return "unknown action type '" + t + "' (use chat, toggle_module or delay)";
    }
    out.push_back(std::move(a));
  }
  return {};
}

ToolResult proposeBind(ToolContext& ctx, const json::Value& input) {
  if (ctx.plan.bindEdits.size() >= kMaxPlanBindEdits) return error("too many bind proposals in one go (up to 10)");
  Bind b;
  b.name = input["name"].str();
  const auto key = keyFromName(input["key"].str());
  if (!key || *key == kNoKey)
    return error("unknown key '" + input["key"].str() + "'; use names like G, F5, Space, Mouse2, WheelUp or Btn3");
  b.key = *key;
  if (std::string e = parseActions(input["actions"], b.actions); !e.empty()) return error(e);

  // Name clash must be judged against the state AFTER the pending proposals.
  std::string ignoreId;
  const Bind* sameName = ctx.binds.find(b.name);
  if (sameName)
    for (const BindEdit& e : ctx.plan.bindEdits)
      if (e.kind == BindEdit::Kind::Remove && e.bind.id == sameName->id) ignoreId = sameName->id;
  std::string problem = ctx.binds.validate(b, true, ignoreId);
  if (!problem.empty() && sameName && ignoreId.empty() && problem.find("already exists") != std::string::npos)
    problem += "; propose_remove_bind it first if you want to replace it";
  if (problem.empty())
    for (const BindEdit& e : ctx.plan.bindEdits)
      if (e.kind == BindEdit::Kind::Add && lower(e.bind.name) == lower(b.name)) problem = "a bind with this name is already proposed";
  if (!problem.empty()) return error(problem);

  BindEdit edit;
  edit.kind = BindEdit::Kind::Add;
  edit.bind = b;
  ctx.plan.bindEdits.push_back(std::move(edit));
  json::Value out = json::Value::object();
  out["status"] = "proposed_not_applied";
  out["bind"] = describeBind(b, &ctx.modules);
  out["note"] = kNotApplied;
  return ok(out);
}

ToolResult proposeRemoveBind(ToolContext& ctx, const json::Value& input) {
  const std::string& target = input["bind"].str();
  if (target.empty()) return error("`bind` must be the id or name of a bind");
  // A bind that was only proposed in this conversation turn can simply be dropped from the proposal.
  for (auto it = ctx.plan.bindEdits.begin(); it != ctx.plan.bindEdits.end(); ++it) {
    if (it->kind == BindEdit::Kind::Add && lower(it->bind.name) == lower(target)) {
      ctx.plan.bindEdits.erase(it);
      json::Value out = json::Value::object();
      out["status"] = "removed_from_proposal";
      return ok(out);
    }
  }
  const Bind* existing = ctx.binds.find(target);
  if (!existing) return error("no bind '" + target + "'. Call list_binds to see the existing ones.");
  for (const BindEdit& e : ctx.plan.bindEdits)
    if (e.kind == BindEdit::Kind::Remove && e.bind.id == existing->id) return error("this removal is already proposed");
  if (ctx.plan.bindEdits.size() >= kMaxPlanBindEdits) return error("too many bind proposals in one go (up to 10)");
  BindEdit edit;
  edit.kind = BindEdit::Kind::Remove;
  edit.bind.id = existing->id;
  ctx.plan.bindEdits.push_back(std::move(edit));
  json::Value out = json::Value::object();
  out["status"] = "proposed_not_applied";
  out["remove"] = describeBind(*existing, &ctx.modules);
  out["note"] = kNotApplied;
  return ok(out);
}

}  // namespace

const std::vector<ToolDef>& toolDefinitions() {
  static const std::vector<ToolDef> defs = buildDefinitions();
  return defs;
}

ToolResult executeTool(ToolContext& ctx, const std::string& name, const json::Value& input) {
  if (!input.isObject()) return error("the arguments must be a JSON object");
  if (name == "get_client_state") return getClientState(ctx, input);
  if (name == "list_binds") return listBinds(ctx, input);
  if (name == "propose_changes") return proposeChanges(ctx, input);
  if (name == "propose_bind") return proposeBind(ctx, input);
  if (name == "propose_remove_bind") return proposeRemoveBind(ctx, input);
  return error("unknown tool '" + name + "'");
}

}  // namespace lumen::ai
