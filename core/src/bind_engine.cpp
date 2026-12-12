// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/bind_engine.hpp"

#include <algorithm>

#include "lumen/log.hpp"

namespace lumen {

namespace {
constexpr const char* kTag = "binds";
}

BindEngine::BindEngine(EventBus& bus, ModuleManager& modules, BindManager& binds) : modules_(modules), binds_(binds) {
  // Below the menu (priority 1000), so a key captured for binding never fires a bind.
  subscriptions_.push_back(bus.subscribe<KeyEvent>([this](KeyEvent& e) { onKey(e); }, 0));
  subscriptions_.push_back(bus.subscribe<TickEvent>([this](TickEvent& e) { onTick(e); }, 0));
}

void BindEngine::onKey(KeyEvent& e) {
  if (e.cancelled || !e.down || e.repeat) return;
  if (blocked_ && blocked_()) return;
  // Copy the ids first: running a chain may change the bind list.
  std::vector<std::string> ids;
  for (const Bind& b : binds_.all())
    if (b.key == e.key) ids.push_back(b.id);
  for (const std::string& id : ids) trigger(id);
}

bool BindEngine::trigger(const std::string& idOrName) {
  const Bind* bind = binds_.find(idOrName);
  if (!bind) return false;
  for (const Run& r : runs_)
    if (r.bindId == bind->id) return false;  // still running: ignore the repeat
  if (runs_.size() >= kMaxConcurrentRuns) {
    LUMEN_LOGW(kTag, "too many running binds, '%s' skipped", bind->name.c_str());
    return false;
  }
  Run run;
  run.bindId = bind->id;
  if (!advance(run)) runs_.push_back(std::move(run));  // finished immediately: nothing to keep
  return true;
}

bool BindEngine::advance(Run& run) {
  const Bind* bind = binds_.find(run.bindId);
  if (!bind) return true;  // deleted while running
  while (run.next < bind->actions.size()) {
    const BindAction action = bind->actions[run.next++];  // copy: the actions below may touch the bind list
    switch (action.type) {
      case ActionType::Chat:
        if (chat_) chat_(action.text);
        else LUMEN_LOGW(kTag, "no chat sink: \"%s\" was not sent", action.text.c_str());
        break;
      case ActionType::ToggleModule: {
        Module* m = modules_.find(action.module);
        if (!m) break;  // module no longer exists: skip
        if (action.mode == ToggleMode::Toggle) m->toggle();
        else m->setEnabled(action.mode == ToggleMode::On);
        break;
      }
      case ActionType::Delay:
        if (action.delayMs > 0) {
          run.wait = static_cast<float>(action.delayMs) / 1000.f;
          return false;
        }
        break;
    }
    bind = binds_.find(run.bindId);
    if (!bind) return true;
  }
  return true;
}

void BindEngine::onTick(TickEvent& e) {
  if (runs_.empty()) return;
  // Index loop: advancing a run can start nothing new, but keep it robust anyway.
  for (std::size_t i = 0; i < runs_.size();) {
    Run& run = runs_[i];
    run.wait -= e.dt;
    if (run.wait <= 0.f && advance(run)) {
      runs_.erase(runs_.begin() + static_cast<std::ptrdiff_t>(i));
      continue;
    }
    ++i;
  }
}

}  // namespace lumen
