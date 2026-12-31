#include <gpui/desktop.h>
#include <gpui/interaction.h>
#include <gpui/scheduler.h>
#include <gpui/session.h>

#include <latch>

using namespace gpui;
template <class T>
constexpr bool unique_owner = !std::is_move_constructible_v<T> && !std::is_move_assignable_v<T> &&
                              !std::is_copy_assignable_v<T> && !std::is_copy_constructible_v<T>;
static_assert(unique_owner<Timer> && unique_owner<DialogOwner> && unique_owner<ChannelSender<int>>);
#ifdef GPUI_HAS_WINDOWS
static_assert(unique_owner<ScopedPriority> && unique_owner<TimerResolution>);
#endif
void check(bool ok) {
  if (!ok)
    throw std::logic_error("guidelines regression");
}
struct Message {
  int id;
  explicit Message(int n) : id(n) {}
  ~Message() = default;
  Message(const Message&) = delete;
  Message& operator=(const Message&) = delete;
  Message& operator=(Message&&) = delete;
  Message(Message&& other) noexcept(false) : id(other.id) {
    if (id < 0)
      throw std::runtime_error("failed move");
  }
};
int main() {
  {
    App owner, other;
    auto slot = Entity<int>::reserve(owner);
    const auto key = slot.id();
    bool rejected = false;
    try {
      Entity<int> foreign(other, std::move(slot), 1);
    } catch (const std::logic_error&) {
      rejected = true;
    }
    check(rejected && slot.id() == key);
    Entity<int> valid(owner, std::move(slot), 2);
    check(valid.id() == key);
    rejected = false;
    try {
      (void)slot.id();
    } catch (const std::logic_error&) {
      rejected = true;
    }
    check(rejected);
  }
  int cleanupCalls = 0;
  try {
    detail::ScopeExit guard{[&cleanupCalls] {
      ++cleanupCalls;
    }};
    static_assert(unique_owner<decltype(guard)>);
    throw std::runtime_error("unwind");
  } catch (const std::runtime_error&) {}
  check(cleanupCalls == 1);
  DialogOwner owner;
  auto request = owner.request();
  check(request.run([&](auto&) {
    check(!owner.idle());
    check(!owner.request().run([](auto&) {}));
  }));
  try {
    request.run([](auto&) {
      throw std::runtime_error("callback");
    });
    return 1;
  } catch (const std::runtime_error&) {}
  check(owner.idle() && request.run([](auto&) {}));
  std::promise<void> started, release;
  auto worker = std::async(std::launch::async, [&] {
    request.run([&](auto&) {
      started.set_value();
      release.get_future().wait();
    });
  });
  started.get_future().wait();
  auto blocked = std::async(std::launch::async, [&] {
    return owner.request().run([](auto&) {});
  });
  auto single = owner.request();
  std::promise<void> starting;
  auto cancelled = std::async(std::launch::async, [&] {
    starting.set_value();
    return single.run([](auto&) {});
  });
  starting.get_future().wait();
  single.cancel();
  auto cancelledStatus = cancelled.wait_for(std::chrono::seconds(3));
  DialogOwner independent;
  const auto independentOk = independent.request().run([](auto&) {});
  owner.close();
  auto status = blocked.wait_for(std::chrono::seconds(3));
  release.set_value();
  worker.get();
  check(!blocked.get() && status == std::future_status::ready);
  check(!cancelled.get() && cancelledStatus == std::future_status::ready && independentOk);
  constexpr int callersCount = 4, callsPerThread = 1000;
  DialogOwner serial;
  std::atomic<unsigned> active{}, completed{};
  std::atomic<bool> overlap{};
  {
    std::vector<std::jthread> callers;
    for (int j = 0; j < callersCount; ++j)
      callers.emplace_back([&] {
        auto call = serial.request();
        for (int i = 0; i < callsPerThread; ++i)
          call.run([&](auto&) {
            if (++active != 1)
              overlap.store(true);
            ++completed;
            --active;
          });
      });
  }
  check(!overlap && completed == callersCount * callsPerThread && serial.idle());
  // One cancellation must leave the other waiters able to acquire the owner.
  DialogOwner competing;
  auto held = competing.request();
  auto abandoned = competing.request();
  std::promise<void> releaseDialog;
  std::promise<void> dialogStarted;
  auto activeDialog = std::async(std::launch::async, [&] {
    return held.run([&](auto&) {
      dialogStarted.set_value();
      releaseDialog.get_future().wait();
    });
  });
  dialogStarted.get_future().wait();
  std::vector<std::future<bool>> queued;
  std::latch ready(callersCount);
  for (int i = 0; i < callersCount; ++i) {
    auto next = i == 0 ? abandoned : competing.request();
    queued.push_back(std::async(std::launch::async, [next, &ready] {
      ready.count_down();
      return next.run([](auto&) {});
    }));
  }
  ready.wait();
  abandoned.cancel();
  const bool cancelledEarly = queued.front().wait_for(std::chrono::seconds(3)) == std::future_status::ready;
  releaseDialog.set_value();
  check(activeDialog.get() && cancelledEarly);
  for (size_t i = 0; i < queued.size(); ++i)
    check(queued.at(i).get() == (i != 0));
  check(competing.idle());

  PriorityChannel<Message> queue;
  check(queue.send(Message(1)));
  for (int priority : {1, 0}) {
    try {
      queue.send(Message(-1), priority);
      return 2;
    } catch (const std::runtime_error&) {}
  }
  check(queue.receive()->id == 1);
  check(queue.send(Message(2), 1));
  queue.close();
  check(queue.receive()->id == 2 && !queue.receive());
  Tween t;
  check(t.sample(Tick(0)) == 0 && t.sample(Tick(10)) == 0);
  App app;
  int calls = 0;
  struct Reenter {
    explicit Reenter(App& a) : app(a) {}
    Reenter(const Reenter&) = delete;
    Reenter& operator=(const Reenter&) = delete;
    Reenter(Reenter&&) = delete;
    Reenter& operator=(Reenter&&) = delete;
    App& app;
    ~Reenter() {
      app.defer([] {});
    }
  };
  app.set_waker([item = std::make_shared<Reenter>(app)] {});
  app.set_waker([&] {
    ++calls;
  });
  check(calls == 1 && app.pump() && app.idle());
  app.set_waker({});

  // Expired subscriptions and reused entity slots must never resurrect
  // queued callbacks. Preserve registration order after the first expires.
  Entity<int> item(app, 1);
  std::vector<int> order;
  auto first = item.observe(app, [&] {
    order.push_back(1);
  });
  auto second = item.observe(app, [&] {
    order.push_back(2);
  });
  item.notify(app);
  first.reset();
  auto third = item.observe(app, [&] {
    order.push_back(3);
  });
  item.notify(app);
  app.pump();
  check(order == std::vector<int>({2, 2, 3}));
  item.notify(app);
  item = {};
  Entity<int> replacement(app, 2);
  app.pump();
  check(order.size() == 3);

  PriorityChannel<int> pending;
  std::stop_source cancel;
  auto blockedRead = std::async(std::launch::async, [&] {
    return pending.receive(cancel.get_token());
  });
  cancel.request_stop();
  check(!blockedRead.get());
  auto left = std::async(std::launch::async, [&] {
    return pending.receive();
  });
  auto right = std::async(std::launch::async, [&] {
    return pending.receive();
  });
  check(pending.send(1) && pending.send(2));
  check(left.get().value() + right.get().value() == 3);
  pending.close();
  check(!pending.receive() && !pending.send(1));
}
