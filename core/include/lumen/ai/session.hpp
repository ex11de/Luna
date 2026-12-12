// SPDX-License-Identifier: AGPL-3.0-only
// One chat with the assistant.
//
//  * send() starts a turn; the model may call tools several times; the answer
//    and a pending proposal (AiPlan) come out at the end.
//  * Nothing is applied until applyPending(). undo() takes the last applied
//    proposal back (settings and binds together).
//  * Single-threaded contract: everything except the transport callback runs on
//    the game thread. Responses are parked in a mutex-protected inbox and
//    processed by pump(), which the owner calls every frame.
//  * The API key lives only in this object (memory) and in request headers. Any
//    text shown to the user is passed through redactSecret().
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "lumen/ai/plan.hpp"
#include "lumen/ai/provider.hpp"
#include "lumen/binds.hpp"
#include "lumen/module_manager.hpp"

namespace lumen::ai {

// Sends HTTPS requests. `done` may be called from any thread, even before post() returns.
class HttpTransport {
 public:
  virtual ~HttpTransport() = default;
  virtual void post(const HttpRequest& request, std::function<void(HttpResponse)> done) = 0;
};

struct AiChatLine {
  enum class Kind { User, Assistant, Notice, Error };
  Kind kind = Kind::Notice;
  std::string text;
};

// Drops the oldest whole turns (a turn starts at a User message) until at most
// `maxMessages` remain; never splits a tool call from its result.
void trimHistory(std::vector<AiMessage>& history, std::size_t maxMessages);

class AiSession {
 public:
  static constexpr int kMaxModelCalls = 8;            // per user message
  static constexpr std::size_t kMaxHistoryMessages = 40;
  static constexpr std::size_t kMaxUserBytes = 2000;
  static constexpr std::size_t kMaxLines = 200;

  AiSession(ModuleManager& modules, BindManager& binds, HttpTransport& transport);
  ~AiSession();
  AiSession(const AiSession&) = delete;
  AiSession& operator=(const AiSession&) = delete;

  // Empty key = not configured. An invalid base URL also counts as not configured.
  void configure(const ProviderConfig& config, std::string apiKey);
  bool configured() const;

  // False (reason in lastError()) when busy, not configured, empty or too long.
  bool send(const std::string& userText);
  void pump();
  void cancel();  // forgets the running turn; a late answer is ignored

  bool busy() const { return busy_; }
  const std::string& lastError() const { return lastError_; }
  const std::vector<AiChatLine>& lines() const { return lines_; }
  void clearChat();

  bool hasPendingPlan() const { return !plan_.empty(); }
  PlanPreview preview() const { return executor_.preview(plan_); }
  const std::string& pendingTitle() const { return plan_.title; }
  bool applyPending();
  void discardPending();
  bool canUndo() const { return executor_.canUndo(); }
  std::string undoTitle() const { return executor_.undoTitle(); }
  bool undo();

 private:
  struct Inbox {
    std::mutex mutex;
    struct Item {
      std::uint64_t generation = 0;
      HttpResponse response;
    };
    std::vector<Item> items;
    bool closed = false;  // the session is gone: drop late responses
  };

  void startCall();
  void handle(const HttpResponse& response);
  void fail(const std::string& message);
  void finishTurn();
  void addLine(AiChatLine::Kind kind, std::string text);

  ModuleManager& modules_;
  BindManager& binds_;
  HttpTransport& transport_;
  PlanExecutor executor_;
  ProviderConfig config_;
  std::string apiKey_;
  bool configValid_ = false;

  std::vector<AiMessage> history_;
  std::vector<AiChatLine> lines_;
  AiPlan plan_;
  std::string contextNote_;  // tells the model what the user did with the last proposal
  std::string lastError_;

  bool busy_ = false;
  int calls_ = 0;
  std::size_t turnStart_ = 0;
  std::uint64_t generation_ = 0;
  std::shared_ptr<Inbox> inbox_ = std::make_shared<Inbox>();
};

}  // namespace lumen::ai
