#pragma once
#include <gpui/frame.h>

#include <atomic>
namespace gpui {
// Only one callback runs per owner. Waiting and cancellation use a mutex,
// but no mutex is held while calling application code.
class DialogOwner {
  struct Shared {
    // One stable, non-owning identity per executing thread, shared by every
    // callback type. The token is never dereferenced or retained after run.
    static const void* caller() noexcept {
      static thread_local const char token{};
      return &token;
    }
    std::atomic<const void*> running{nullptr};
    std::mutex serial;
    std::condition_variable available;
    unsigned waiting = 0;  // Protected by serial.
    std::atomic<bool> needsWake{false};
    std::stop_source stop;

    bool try_enter(const void* self) noexcept {
      const void* idle = nullptr;
      return running.compare_exchange_strong(idle, self);
    }
    void leave() noexcept {
      running.store(nullptr);
      // At most one wake is needed until a waiter checks the predicate
      // again. The mutex bridges the gap between that check and parking.
      if (needsWake.load() && needsWake.exchange(false)) {
        std::lock_guard lock(serial);
        available.notify_one();
      }
    }
    void interrupt() noexcept {
      std::lock_guard lock(serial);
      available.notify_all();
    }
  };
  std::shared_ptr<Shared> state = std::make_shared<Shared>();

 public:
  class Request {
    friend class DialogOwner;
    std::shared_ptr<Shared> owner;
    std::stop_source stop;

   public:
    bool cancelled() const { return stop.stop_requested() || (owner && owner->stop.stop_requested()); }
    bool allow_cancel(bool button) const { return button || cancelled(); }
    void cancel() {
      if (stop.request_stop() && owner)
        owner->interrupt();
    }
    template <class F>
    bool run(F fn) const {
      if (cancelled())
        return false;
      if (!owner) {
        fn(*this);
        return true;
      }
      const auto self = Shared::caller();
      // Avoid writing the shared control block from every contender. Only
      // the successful caller needs a lifetime pin across arbitrary code.
      // Avoid a contended read-modify-write while a callback is active.
      if (owner->running.load() || !owner->try_enter(self)) {
        if (owner->running.load() == self)
          return false;
        std::unique_lock lock(owner->serial);
        ++owner->waiting;
        detail::ScopeExit unregister{[this] {
          --owner->waiting;
          if (owner->waiting == 0)
            owner->needsWake.store(false);
        }};
        bool entered = false;
        owner->available.wait(lock, [&] {
          if (cancelled())
            return true;
          // Arm before testing running. If another caller wins the race,
          // its release must wake us. Keep the signal armed for other
          // sleepers when we enter. Cancellation always wakes everyone.
          owner->needsWake.store(true);
          entered = owner->try_enter(self);
          return entered;
        });
        if (!entered)
          return false;
      }
      auto shared = owner;
      detail::ScopeExit release{[&shared] {
        shared->leave();
      }};
      if (cancelled())
        return false;
      fn(*this);
      return true;
    }
  };
  DialogOwner() = default;
  DialogOwner(const DialogOwner&) = delete;
  DialogOwner& operator=(const DialogOwner&) = delete;
  DialogOwner(DialogOwner&&) = delete;
  DialogOwner& operator=(DialogOwner&&) = delete;
  ~DialogOwner() { close(); }
  Request request() const {
    Request r;
    r.owner = state;
    return r;
  }
  void close() {
    if (state->stop.request_stop())
      state->interrupt();
  }
  bool idle() const { return state->running.load() == nullptr; }
};
// Deterministic service adapters for apps using the headless frame recorder.
struct TestHost : TestSession {
  TestHost() = default;
  TestHost(const TestHost&) = delete;
  TestHost& operator=(const TestHost&) = delete;
  TestHost(TestHost&&) = delete;
  TestHost& operator=(TestHost&&) = delete;
  using Paths = std::optional<std::vector<std::string>>;
  std::queue<std::promise<Paths>> prompts;
  std::future<Paths> prompt() { return prompts.emplace().get_future(); }
  void answer(Paths value) {
    if (prompts.empty())
      throw std::logic_error("no path prompt");
    prompts.front().set_value(std::move(value));
    prompts.pop();
  }
  std::string identity;
  std::map<std::string, std::string> notifications;
  std::function<void(std::string, std::string)> response;
  void notify(std::string tag, std::string body) {
    if (identity.empty() || tag.empty())
      throw std::invalid_argument("notification identity");
    notifications[std::move(tag)] = std::move(body);
  }
  bool respond(std::string tag, std::string action = {}) {
    if (!notifications.erase(tag))
      return false;
    if (auto handler = response)
      handler(std::move(tag), std::move(action));
    return true;
  }
  struct Open {
    std::optional<Id> result;
    std::string error;
  };
  std::map<Id, std::shared_ptr<View>> windows;
  Id next = 1;
  bool quitting = false;
  std::vector<Job> shutdown;
  std::shared_ptr<Open> open(std::shared_ptr<View> view) {
    auto request = std::make_shared<Open>();
    if (!view)
      throw std::invalid_argument("null view");
    if (quitting) {
      request->error = "app is quitting";
      return request;
    }
    app.defer([this, view = std::move(view), weak = std::weak_ptr(request)] {
      if (auto r = weak.lock()) {
        if (quitting) {
          r->error = "app is quitting";
          return;
        }
        auto id = next++;
        windows.emplace(id, view);
        r->result = id;
      }
    });
    return request;
  }
  void quit() {
    if (quitting)
      return;
    quitting = true;
    windows.clear();
    auto jobs = std::move(shutdown);
    for (auto& job : jobs)
      job();
  }
  ~TestHost() {
    try {
      quit();
    } catch (...) { /* use explicit quit() to propagate callback exceptions */
    }
  }
};
struct FrameSchedule {
  std::optional<Tick> deadline, last;
  bool dirty = false, inFlight = false;
  void request(Tick due) {
    dirty = true;
    deadline = std::min(deadline.value_or(due), due);
  }
  bool begin(Tick now, Tick minimum = {}) {
    if (inFlight || !dirty || now < deadline.value_or(now) || (last && now - *last < minimum))
      return false;
    inFlight = true;
    dirty = false;
    deadline.reset();
    return true;
  }
  void finish(Tick now, bool success) {
    if (!inFlight)
      throw std::logic_error("frame not started");
    inFlight = false;
    if (success)
      last = now;
    else
      request(now);
  }
};
}  // namespace gpui
