// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/ai/plan.hpp"

namespace lumen::ai {

namespace {

std::string display(const json::Value& v) {
  if (v.isBool()) return v.asBool() ? "on" : "off";
  if (v.isString()) return v.str();
  return v.dump();
}

}  // namespace

std::string describeChange(const ModuleManager& modules, const Change& c) {
  const std::size_t dot = c.path.find('.');
  const std::string moduleId = c.path.substr(0, dot);
  const std::string key = dot == std::string::npos ? std::string() : c.path.substr(dot + 1);
  const Module* m = modules.find(moduleId);
  const std::string moduleName = m ? m->name() : moduleId;
  if (key == "enabled") return moduleName + ": turn " + (c.after.asBool() ? "on" : "off");
  const Setting* s = m ? m->findSetting(key) : nullptr;
  const std::string label = s ? s->label() : key;
  return moduleName + " > " + label + ": " + display(c.before) + " -> " + display(c.after);
}

PlanPreview PlanExecutor::preview(const AiPlan& plan) const {
  PlanPreview out;
  const PlanResult pr = modules_.plan(plan.operations, plan.title);
  // Several writes to one setting are shown once, as "first value -> last value",
  // and not at all when the net effect is nothing.
  std::vector<Change> net;
  for (const Change& c : pr.changeSet.changes) {
    bool merged = false;
    for (Change& n : net) {
      if (n.path == c.path) {
        n.after = c.after;
        merged = true;
        break;
      }
    }
    if (!merged) net.push_back(c);
  }
  for (const Change& c : net)
    if (!(c.before == c.after)) out.lines.push_back(describeChange(modules_, c));
  out.errors = pr.errors;
  for (const BindEdit& e : plan.bindEdits) {
    if (e.kind == BindEdit::Kind::Add) {
      out.lines.push_back("Add bind: " + describeBind(e.bind, &modules_));
    } else if (const Bind* existing = binds_.find(e.bind.id)) {
      out.lines.push_back("Remove bind: " + describeBind(*existing, &modules_));
    } else {
      out.errors.push_back(ChangeError{"binds", "bind '" + e.bind.id + "' no longer exists"});
    }
  }
  out.hasChanges = !out.lines.empty();
  return out;
}

bool PlanExecutor::apply(const AiPlan& plan, std::string* error) {
  auto fail = [error](const std::string& message) {
    if (error) *error = message;
    return false;
  };

  const PlanResult pr = modules_.plan(plan.operations, plan.title);
  if (!pr.errors.empty()) return fail(pr.errors.front().path + ": " + pr.errors.front().message);

  const json::Value bindsBefore = binds_.toJson();
  bool bindsChanged = false;
  for (const BindEdit& e : plan.bindEdits) {
    std::string problem;
    if (e.kind == BindEdit::Kind::Add) {
      problem = binds_.add(e.bind);
    } else if (!binds_.remove(e.bind.id)) {
      problem = "bind '" + e.bind.id + "' no longer exists";
    }
    if (!problem.empty()) {
      binds_.fromJson(bindsBefore);  // undo the binds already changed by this plan
      return fail(problem);
    }
    bindsChanged = true;
  }
  if (!modules_.apply(pr.changeSet)) {
    binds_.fromJson(bindsBefore);
    return fail("could not apply the settings");
  }

  Applied applied;
  applied.title = plan.title.empty() ? std::string("assistant changes") : plan.title;
  applied.settings = pr.changeSet;
  applied.bindsBefore = bindsBefore;
  applied.bindsChanged = bindsChanged;
  history_.push_back(std::move(applied));
  if (history_.size() > kMaxHistory) history_.erase(history_.begin());
  return true;
}

bool PlanExecutor::undo() {
  if (history_.empty()) return false;
  Applied top = std::move(history_.back());
  history_.pop_back();
  modules_.revert(top.settings);
  if (top.bindsChanged) binds_.fromJson(top.bindsBefore);
  return true;
}

}  // namespace lumen::ai
