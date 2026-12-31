#include <gpui/observers.h>
#include <gpui/scheduler.h>

#include "suite.h"
namespace g4 {
PORT(70) {
  App app;
  AssetObservers observers(app);
  Entity<int> a(app, 1), b(app, 2);
  int x = 0, y = 0;
  auto one = a.observe(app, [&] {
    ++x;
  });
  auto two = b.observe(app, [&] {
    ++y;
  });
  for (int i = 0; i < 3; i++) {
    observers.watch("asset", a);
    observers.watch("asset", b);
  }
  observers.resolve("asset");
  app.pump();
  REQUIRE(x == 1 && y == 1);
  observers.resolve("asset");
  REQUIRE(!app.pump());
}
PORT(73) {
  App app;
  AssetObservers observers(app);
  Entity<int> a(app, 1);
  int n = 0;
  auto one = a.observe(app, [&] {
    ++n;
  });
  BackgroundExecutor b;
  ResourceCache<int> cache;
  std::promise<void> unblock;
  auto r = cache.request(b, "asset", [f = unblock.get_future()](std::stop_token) mutable {
    f.wait();
    return 1;
  });
  observers.watch("asset", a);
  observers.remove(cache, "asset");
  unblock.set_value();
  app.pump();
  REQUIRE(n == 1 && r.cancellation.stop_requested());
}
PORT(632) {
  App app;
  SingleEvent<int> a(app), b(app);
  int n = 0;
  auto child = b.subscribe([&](int) {
    ++n;
  });
  auto parent = a.subscribe([p = std::move(child)](int) {});
  b.emit(1);
  app.pump();
  REQUIRE(n == 1);
  b.emit(2);
  parent.reset();
  app.pump();
  REQUIRE(n == 1);
}
PORT(634) {
  App app;
  SingleEvent<int> a(app), b(app);
  int n = 0;
  auto child = b.subscribe([&](int) {
    ++n;
  });
  auto parent = a.subscribe([&](int) {
    child.reset();
  });
  b.emit(1);
  app.pump();
  REQUIRE(n == 1);
  a.emit(1);
  b.emit(1);
  app.pump();
  REQUIRE(!child && n == 1);
}
PORT(636) {
  App app;
  SingleEvent<int> a(app);
  int n = 0;
  std::shared_ptr<void> second;
  auto first = a.subscribe([&](int v) {
    n += v;
    second = a.subscribe([&](int d) {
      n += d * 10;
    });
  });
  a.emit(2);
  app.pump();
  REQUIRE(n == 2);
  a.emit(3);
  app.pump();
  REQUIRE(n == 32);
}
PORT(638) {
  App app;
  SingleEvent<int> a(app);
  int n = 0;
  int delivered = 0;
  auto first = a.subscribe([&](int value) {
    delivered += value;
    auto sub = a.subscribe([&](int) {
      ++n;
    });
    a.emit(1);
  });
  a.emit(1);
  app.pump();
  REQUIRE(delivered == 1 && !n);
}
PORT(476) {
  BlockingPool pool;
  std::promise<void> gate, enter;
  auto wait = gate.get_future();
  std::stop_source cancellation;
  auto result = pool.submit([&] {
    enter.set_value();
    wait.wait();
    return cancellation.stop_requested();
  });
  enter.get_future().wait();
  cancellation.request_stop();
  bool busy = !pool.idle();
  gate.set_value();
  REQUIRE(busy && result.get() && pool.idle());

  BackgroundExecutor b;
  std::promise<void> started;
  std::stop_source stop;
  auto f = b.submit([&] {
    started.set_value();
    while (!stop.stop_requested())
      std::this_thread::yield();
    return 7;
  });
  started.get_future().wait();
  stop.request_stop();
  REQUIRE(f.get() == 7);
}
PORT(494) {
  std::atomic<bool> wrote = false;
  std::promise<void> entered;
  {
    std::jthread dedicatedWorker([&](std::stop_token stop) {
      std::mutex mutex;
      std::unique_lock guard(mutex);
      std::condition_variable_any event;
      entered.set_value();
      event.wait(guard, stop, [] {
        return false;
      });
      if (!stop.stop_requested())
        wrote = true;
    });
    entered.get_future().wait();
  }
  REQUIRE(!wrote);

  App a;
  bool done = false;
  {
    Task t;
    t.start(
        a,
        [](std::stop_token) {
          return 1;
        },
        [&](int) {
          done = true;
        });
    t.wait();
  }
  a.pump();
  REQUIRE(!done);
}
}  // namespace g4
