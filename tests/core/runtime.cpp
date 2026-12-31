#include <gpui/runtime.h>
#include <gpui/ui.h>

#include <fstream>
#include <iostream>
#include <span>
using namespace gpui;
#define CHECK(x) ((x) ? void() : throw std::runtime_error(#x))

int main(int argc, char** argv) try {
  const std::span args(argv, static_cast<size_t>(argc));
  CHECK(argc == 2);
  App app;
  Events<std::string> events(app);
  std::string effect;
  auto active = events.subscribe(app, [&](auto& value) {
    effect += value;
  });
  auto removed = events.subscribe(app, [&](auto&) {
    effect += "!";
  });
  events.emit(app, "typed");
  removed.reset();
  int released = 0;
  Entity<int> ephemeral(app, 1);
  auto hook = ephemeral.on_release(app, [&]() noexcept {
    ++released;
  });
  ephemeral = {};
  CHECK(released == 1 && effect.empty());
  app.pump();
  CHECK(effect == "typed");
  Entity<int> first(app, 1);
  auto stale = first.weak();
  auto slot = first.id();
  first = {};
  Entity<int> second(app, 2);
  CHECK(second.id().slot == slot.slot && second.id().generation != slot.generation && !stale.lock());
  Entity<int> late;
  {
    App temporary;
    late = Entity<int>(temporary, 1);
  }
  CHECK(!late && !late.weak().lock());
  int cleanup = 0;
  auto deleter = [&](int* value) {
    ++cleanup;
    std::default_delete<int>{}(value);
  };
  using Owner = std::unique_ptr<int, decltype(deleter)>;
  Entity<Owner> owned(app, Owner(new int(7), deleter));
  owned.update(app, [&](Owner& p) {
    std::vector<Entity<int>> others;
    for (int i = 0; i < 2048; i++)
      others.emplace_back(app, i);
    owned = {};
    CHECK(!cleanup && *p == 7);
  });
  CHECK(cleanup == 1);
  bool blocked = false;
  second.read(app, [&](int) {
    try {
      second.update(app, [](int&) {});
    } catch (const std::logic_error&) {
      blocked = true;
    }
  });
  CHECK(blocked);
  try {
    second.update(app, [](int&) {
      throw 42;
    });
  } catch (int) {}
  second.update(app, [](int& n) {
    ++n;
  });
  std::string log;
  std::shared_ptr<Job> self, other;
  self = second.observe(app, [&] {
    log += 'a';
    self.reset();
    other.reset();
    Entity<int> extra(app, 11);
    app.defer([&, p = std::make_unique<char>('c')] {
      log += *p;
    });
  });
  other = second.observe(app, [&] {
    log += 'b';
  });
  auto last = second.observe(app, [&] {
    log += 'd';
  });
  second.update(app, [](int&) {});
  app.pump();
  CHECK(log == "adc");
  second.update(app, [](int&) {});
  app.pump();
  CHECK(log == "adcd");
  // Rebinding the caller's handle cannot retarget queued notifications.
  Entity<int> saved = second;
  second.update(app, [&](int&) {
    second = Entity<int>(app, 20);
  });
  second = {};
  app.pump();
  CHECK(log == "adcdd");
  saved.notify(app);
  CHECK(log == "adcdd");
  app.pump();
  CHECK(log == "adcddd");

  Task task;
  task.start(
      app,
      [](std::stop_token) {
        return 1;
      },
      [&](int) {
        log += '!';
      });
  task.wait();
  task.start(
      app,
      [](std::stop_token) {
        return 2;
      },
      [&, n = std::make_unique<int>(2)](int value) {
        app.check();
        if (*n == value)
          log += '2';
      });
  task.wait();
  app.pump();
  CHECK(log == "adcddd2");
  int wakeups = 0;
  app.set_waker([&] {
    ++wakeups;
  });
  app.defer([] {}, Tick(80));
  app.defer([] {}, Tick(40));
  CHECK(app.timeout(Tick(30)) == Tick(10) && wakeups == 2);
  app.pump(Tick(90));
  CHECK(app.timeout(Tick(90)) == Tick::max());
  app.set_waker({});
  Entity<int> owner(app, 0);
  task.start_for(
      app,
      owner,
      [](std::stop_token) {
        return 1;
      },
      [&](int&, int) {
        log += '!';
      });
  owner = {};
  task.wait();
  app.pump();
  CHECK(log == "adcddd2");
  {
    App closing;
    task.start(
        closing,
        [](std::stop_token) {
          return 7;
        },
        [&](int) {
          log += '!';
        });
    task.wait();
  }
  CHECK(log == "adcddd2");
  // Replay physical input against the upstream counter.
  Window window;
  Scene scene;
  scene.add({1, {8, 8, 64, 40}, "", Role::button});
  window.commit(scene);
  int count = 0, expected{};
  std::ifstream trace(args[1]);
  std::string action;
  float x{}, y{}, u{}, v{};
  for (int row = 0; row < 4; ++row) {
    CHECK(trace >> action >> x >> y >> u >> v >> expected);
    CHECK(action == "click");
    window.dispatch({Kind::down, x, y});
    if (window.dispatch({Kind::up, u, v}))
      count++;
    CHECK(count == expected);
  }
  CHECK((trace >> std::ws).eof());
  Entity<int> counter(app, count);
  auto redraw = counter.observe(app, [&] {
    counter.read(app, [&](int n) {
      count = n;
    });
  });
  task.start_for(
      app,
      counter,
      [](std::stop_token) {
        return 1;
      },
      [](int& n, int step) {
        n += step;
      });
  task.wait();
  CHECK(count == 2);
  CHECK(app.pump({}, 1) && count == 2);
  CHECK(app.pump({}, 1) && count == 3);
  auto weakCounter = counter.weak();
  task.start_for(
      app,
      counter,
      [](std::stop_token) {
        return 1;
      },
      [&](int&, int) {
        ++count;
      });
  task.wait();
  counter = {};
  app.pump();
  CHECK(!weakCounter.lock() && count == 3);
  std::cout << "generation, leases, effects, cancellation and GPUI click trace "
               "passed\n";
  return 0;
} catch (const std::exception& e) {
  std::cerr << e.what() << "\n";
  return 1;
}
