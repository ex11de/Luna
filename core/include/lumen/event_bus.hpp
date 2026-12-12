// SPDX-License-Identifier: AGPL-3.0-only
// Type-safe publish/subscribe bus.
//
//  * Hooks dispatch events, modules listen to them (same decoupling Flarial uses).
//  * Handlers run in priority order (higher first, FIFO among equals).
//  * Subscribing / unsubscribing from inside a handler is allowed: dispatch
//    works on a snapshot and skips handlers that were removed meanwhile.
//  * Events are never "stopped": a handler may set `event.cancelled`, later
//    handlers still run and decide for themselves whether to honour it.
//  * The bus must outlive every Subscription created from it.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace lumen {

class EventBus {
 public:
  using Token = std::uint64_t;

  // Move-only RAII handle; unsubscribes on destruction.
  class Subscription {
   public:
    Subscription() = default;
    Subscription(EventBus* bus, Token token) : bus_(bus), token_(token) {}
    Subscription(Subscription&& o) noexcept : bus_(o.bus_), token_(o.token_) { o.bus_ = nullptr; }
    Subscription& operator=(Subscription&& o) noexcept {
      if (this != &o) {
        reset();
        bus_ = o.bus_;
        token_ = o.token_;
        o.bus_ = nullptr;
      }
      return *this;
    }
    Subscription(const Subscription&) = delete;
    Subscription& operator=(const Subscription&) = delete;
    ~Subscription() { reset(); }

    void reset() {
      if (bus_) bus_->unsubscribe(token_);
      bus_ = nullptr;
    }
    bool active() const { return bus_ != nullptr; }

   private:
    EventBus* bus_ = nullptr;
    Token token_ = 0;
  };

  template <class E>
  Subscription subscribe(std::function<void(E&)> handler, int priority = 0) {
    auto entry = std::make_shared<Entry>();
    entry->priority = priority;
    entry->fn = [h = std::move(handler)](void* p) { h(*static_cast<E*>(p)); };
    const std::size_t type = typeId<E>();
    std::lock_guard<std::mutex> lock(mutex_);
    entry->token = ++lastToken_;
    auto& list = handlers_[type];
    // Keep the list sorted by priority (desc), stable for equal priorities.
    auto pos = std::upper_bound(list.begin(), list.end(), priority,
                                [](int p, const std::shared_ptr<Entry>& e) { return p > e->priority; });
    list.insert(pos, entry);
    tokenType_[entry->token] = type;
    return Subscription(this, entry->token);
  }

  template <class E>
  void dispatch(E& event) {
    std::vector<std::shared_ptr<Entry>> snapshot;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto it = handlers_.find(typeId<E>());
      if (it == handlers_.end()) return;
      snapshot = it->second;
    }
    for (auto& entry : snapshot)
      if (entry->active.load()) entry->fn(&event);
  }

  // Convenience for temporaries: bus.emit(TickEvent{...}).
  template <class E>
  void emit(E event) {
    dispatch(event);
  }

  void unsubscribe(Token token) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto t = tokenType_.find(token);
    if (t == tokenType_.end()) return;
    auto& list = handlers_[t->second];
    for (auto it = list.begin(); it != list.end(); ++it) {
      if ((*it)->token == token) {
        (*it)->active.store(false);
        list.erase(it);
        break;
      }
    }
    tokenType_.erase(t);
  }

  template <class E>
  std::size_t subscriberCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = handlers_.find(typeId<E>());
    return it == handlers_.end() ? 0 : it->second.size();
  }

 private:
  struct Entry {
    Token token = 0;
    int priority = 0;
    std::atomic<bool> active{true};
    std::function<void(void*)> fn;
  };

  static std::size_t nextTypeId() {
    static std::atomic<std::size_t> counter{0};
    return counter.fetch_add(1);
  }
  template <class E>
  static std::size_t typeId() {
    static const std::size_t id = nextTypeId();
    return id;
  }

  mutable std::mutex mutex_;
  Token lastToken_ = 0;
  std::unordered_map<std::size_t, std::vector<std::shared_ptr<Entry>>> handlers_;
  std::unordered_map<Token, std::size_t> tokenType_;
};

}  // namespace lumen
