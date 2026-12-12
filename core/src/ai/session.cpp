// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/ai/session.hpp"

#include "lumen/ai/secret_store.hpp"
#include "lumen/ai/system_prompt.hpp"
#include "lumen/ai/tools.hpp"

namespace lumen::ai {

void trimHistory(std::vector<AiMessage>& history, std::size_t maxMessages) {
  while (history.size() > maxMessages) {
    std::size_t next = 1;
    while (next < history.size() && history[next].role != AiMessage::Role::User) ++next;
    if (next >= history.size()) break;  // only one turn left: keep it whole
    history.erase(history.begin(), history.begin() + static_cast<std::ptrdiff_t>(next));
  }
}

AiSession::AiSession(ModuleManager& modules, BindManager& binds, HttpTransport& transport)
    : modules_(modules), binds_(binds), transport_(transport), executor_(modules, binds) {}

AiSession::~AiSession() {
  std::lock_guard<std::mutex> lock(inbox_->mutex);
  inbox_->closed = true;  // a response arriving later is dropped, never delivered to a dead object
}

void AiSession::configure(const ProviderConfig& config, std::string apiKey) {
  config_ = config;
  apiKey_ = std::move(apiKey);
  configValid_ = !apiKey_.empty() && !config_.model.empty() &&
                 (config_.baseUrl.empty() || validateBaseUrl(config_.baseUrl).empty());
}

bool AiSession::configured() const { return configValid_; }

void AiSession::addLine(AiChatLine::Kind kind, std::string text) {
  lines_.push_back(AiChatLine{kind, redactSecret(std::move(text), apiKey_)});
  if (lines_.size() > kMaxLines) lines_.erase(lines_.begin(), lines_.begin() + static_cast<std::ptrdiff_t>(lines_.size() - kMaxLines));
}

void AiSession::clearChat() {
  cancel();
  lines_.clear();
  history_.clear();
  plan_.clear();
  contextNote_.clear();
}

bool AiSession::send(const std::string& userText) {
  if (busy_) {
    lastError_ = "Wait for the answer first.";
    return false;
  }
  if (!configValid_) {
    lastError_ = "Add an API key in the assistant settings first.";
    return false;
  }
  std::size_t a = 0, b = userText.size();
  while (a < b && (userText[a] == ' ' || userText[a] == '\n' || userText[a] == '\t')) ++a;
  while (b > a && (userText[b - 1] == ' ' || userText[b - 1] == '\n' || userText[b - 1] == '\t')) --b;
  const std::string text = userText.substr(a, b - a);
  if (text.empty()) {
    lastError_ = "Type a message first.";
    return false;
  }
  if (text.size() > kMaxUserBytes) {
    lastError_ = "The message is too long.";
    return false;
  }
  lastError_.clear();

  if (!plan_.empty()) {
    plan_.clear();
    addLine(AiChatLine::Kind::Notice, "The previous proposal was discarded.");
    contextNote_ = "(The user ignored your previous proposal; it was not applied.) ";
  }
  turnStart_ = history_.size();
  calls_ = 0;
  addLine(AiChatLine::Kind::User, text);
  AiMessage m;
  m.role = AiMessage::Role::User;
  m.text = contextNote_ + text;
  contextNote_.clear();
  history_.push_back(std::move(m));
  busy_ = true;
  startCall();
  return true;
}

void AiSession::startCall() {
  ++calls_;
  const HttpRequest request =
      buildRequest(config_, apiKey_, buildSystemPrompt(modules_), history_, toolDefinitions());
  const std::uint64_t generation = generation_;
  std::shared_ptr<Inbox> inbox = inbox_;
  transport_.post(request, [inbox, generation](HttpResponse response) {
    std::lock_guard<std::mutex> lock(inbox->mutex);
    if (inbox->closed) return;
    inbox->items.push_back(Inbox::Item{generation, std::move(response)});
  });
}

void AiSession::pump() {
  std::vector<Inbox::Item> items;
  {
    std::lock_guard<std::mutex> lock(inbox_->mutex);
    items.swap(inbox_->items);
  }
  for (Inbox::Item& item : items) {
    if (item.generation != generation_ || !busy_) continue;  // cancelled or stale
    handle(item.response);
  }
}

void AiSession::fail(const std::string& message) {
  addLine(AiChatLine::Kind::Error, message);
  history_.resize(turnStart_);  // the failed turn leaves no half-finished tool exchange behind
  plan_.clear();
  busy_ = false;
}

void AiSession::finishTurn() {
  busy_ = false;
  trimHistory(history_, kMaxHistoryMessages);
}

void AiSession::handle(const HttpResponse& response) {
  const ModelReply reply = parseResponse(config_.kind, response);
  if (!reply.ok) {
    fail(reply.error);
    return;
  }
  if (!reply.text.empty()) addLine(AiChatLine::Kind::Assistant, reply.text);
  if (reply.truncated) addLine(AiChatLine::Kind::Notice, "The answer was cut off (token limit).");

  AiMessage assistant;
  assistant.role = AiMessage::Role::Assistant;
  assistant.text = reply.text;
  assistant.calls = reply.calls;
  history_.push_back(std::move(assistant));

  if (reply.calls.empty()) {
    if (reply.text.empty()) addLine(AiChatLine::Kind::Notice, "(The assistant gave no answer.)");
    finishTurn();
    return;
  }

  AiMessage results;
  results.role = AiMessage::Role::ToolResults;
  ToolContext ctx{modules_, binds_, plan_};
  for (const AiMessage::Call& call : reply.calls) {
    const ToolResult r = executeTool(ctx, call.name, call.input);
    results.results.push_back(AiMessage::Result{call.id, r.content, r.isError});
  }
  history_.push_back(std::move(results));

  if (calls_ >= kMaxModelCalls) {
    AiMessage stop;  // keep user / assistant alternation valid for the next turn
    stop.role = AiMessage::Role::Assistant;
    stop.text = "(Stopped: too many steps.)";
    history_.push_back(std::move(stop));
    addLine(AiChatLine::Kind::Notice, "Stopped: the assistant used too many steps.");
    finishTurn();
    return;
  }
  startCall();
}

void AiSession::cancel() {
  if (!busy_) return;
  ++generation_;  // anything in flight is now stale
  history_.resize(turnStart_);
  plan_.clear();
  busy_ = false;
  addLine(AiChatLine::Kind::Notice, "Cancelled.");
}

bool AiSession::applyPending() {
  if (plan_.empty() || busy_) return false;
  std::string error;
  if (!executor_.apply(plan_, &error)) {
    addLine(AiChatLine::Kind::Error, "Could not apply: " + error);
    return false;
  }
  addLine(AiChatLine::Kind::Notice, "Applied: " + (plan_.title.empty() ? std::string("changes") : plan_.title));
  contextNote_ = "(The user applied your last proposal.) ";
  plan_.clear();
  return true;
}

void AiSession::discardPending() {
  if (plan_.empty()) return;
  plan_.clear();
  addLine(AiChatLine::Kind::Notice, "Proposal discarded.");
  contextNote_ = "(The user discarded your last proposal.) ";
}

bool AiSession::undo() {
  if (busy_ || !executor_.canUndo()) return false;
  const std::string title = executor_.undoTitle();
  executor_.undo();
  addLine(AiChatLine::Kind::Notice, "Undone: " + title);
  contextNote_ = "(The user undid the last applied proposal.) ";
  return true;
}

}  // namespace lumen::ai
