#include <gpui/scheduler.h>

#include "suite.h"
namespace g4 {
int read_value(App& a, Entity<int> e) {
  int n = 0;
  e.read(a, [&](int v) {
    n = v;
  });
  return n;
}
PORT(6) {
  App a;
  Entity<int> n(a, 0);
  n.update(a, [](int& x) {
    ++x;
  });
  REQUIRE(read_value(a, n) == 1);
}
PORT(7) {
  struct Counter : TestView {
    int count = 0;
    void event(const Event& e, Id id) override {
      if (id == 1 && e.kind == Kind::up)
        ++count;
    }
  } c;
  TestSession ui;
  c.scene.add(button());
  ui.draw(c);
  ui.click(c, 5, 5);
  REQUIRE(c.count == 1 && ui.frame.window.focus == 1);

  TestSession t;
  TestView v;
  v.scene.add(button());
  t.draw(v);
  t.click(v, 5, 5);
  REQUIRE(!v.events.empty() && v.events.back().second == 1);
}
PORT(8) {
  TestSession t;
  Entity<int> n(t.app, 0);
  Task worker;
  worker.start_for(
      t.app,
      n,
      [](std::stop_token) {
        return 42;
      },
      [](int& i, int x) {
        i = x;
      });
  worker.wait();
  t.advance({});
  REQUIRE(read_value(t.app, n) == 42);
}
PORT(9) {
  PriorityChannel<int> messages;
  auto waiting = std::async(std::launch::async, [&] {
    return messages.receive();
  });
  messages.send(42);
  REQUIRE(waiting.get() == 42);

  App a;
  Dispatcher d(a);
  std::promise<int> p;
  auto f = p.get_future();
  std::jthread w([&] {
    d.post([&] {
      p.set_value(1);
    });
  });
  w.join();
  a.pump();
  REQUIRE(f.get() == 1);
}
PORT(10) {
  App a;
  constexpr unsigned replaySeed = 10;
  std::mt19937 gen(replaySeed);
  Entity<int> e(a, 0);
  int model = 0;
  for (int i = 0; i < 100; i++) {
    int d = gen() % 2 ? 1 : -1;
    model += d;
    e.update(a, [&](int& x) {
      x += d;
    });
    REQUIRE(read_value(a, e) == model);
  }
}
PORT(11) {
  App host;
  Entity<int> value(host, 0);
  host.defer([&] {
    value.update(host, [](int& v) {
      v = 42;
    });
  });
  host.pump();
  REQUIRE(read_value(host, value) == 42);

  App a;
  Entity<int> e(a, 5);
  auto b = e;
  b.update(a, [](int& n) {
    n *= 2;
  });
  REQUIRE(read_value(a, e) == 10);
}
PORT(12) {
  TestScheduler sched;
  auto first = sched.session(), second = sched.session();
  constexpr unsigned shuffleSeed = 444;
  std::mt19937 rng(shuffleSeed);
  int x = 0, y = 0;
  for (int j = 0; j < 100; ++j) {
    first.post(
        [&] {
          ++x;
        },
        Tick(rng() % 50));
    second.post(
        [&] {
          ++y;
        },
        Tick(rng() % 50));
  }
  sched.advance(Tick(50));
  REQUIRE(x == 100 && x == y);

  TestSession t;
  constexpr unsigned replaySeed = 12;
  std::mt19937 g(replaySeed);
  int n = 0;
  for (int i = 0; i < 100; i++)
    t.app.defer(
        [&] {
          ++n;
        },
        Tick(g() % 20));
  t.advance(Tick(20));
  REQUIRE(n == 100);
}
PORT(23) {
  App host;
  Entity<int> value(host, 1);
  unsigned line = 0;
  value.read(host, [&](int) {
    line = host.borrow_origin()->line();
    value.read(host, [&](int) {
      REQUIRE(host.borrow_origin()->line() == line);
    });
  });
  REQUIRE(line && !host.borrow_origin());
  value.update(host, [&](int&) {
    REQUIRE(host.borrow_origin()->line() > line);
  });

  App a;
  Entity<int> e(a, 1);
  e.read(a, [&](int) {
    reject([&] {
      e.update(a, [](int&) {});
    });
  });
}
PORT(26) {
  App a;
  Entity<int> e(a, 0);
  auto weak = e.weak();
  bool called = false;
  auto sub = e.observe(a, [&] {
    called = true;
  });
  Task t;
  t.start_for(
      a,
      e,
      [](std::stop_token) {
        return 42;
      },
      [&](int&, int) {
        called = true;
      });
  e.notify(a);
  e = {};
  t.wait();
  a.pump();
  REQUIRE(!weak.lock() && !called);
}
PORT(27) {
  App host;
  int seen = 0;
  Entity<int> value(host, 1);
  auto sub = value.observe(host, [&] {
    ++seen;
  });
  for (int i = 0; i < 2; ++i) {
    value.update(host, [](int& n) {
      ++n;
    });
    host.pump();
  }
  REQUIRE(seen == 2);

  App a, b;
  Entity<int> e(a, 2);
  reject([&] {
    read_value(b, e);
  });
  e.update(a, [&](int&) {
    reject([&] {
      read_value(a, e);
    });
  });
  REQUIRE(read_value(a, e) == 2);
}
PORT(39) {
  App host;
  Entity<int> first(host, 1), second(host, 2);
  std::vector<EntityId> inside;
  auto outside = host.accessed([&] {
    read_value(host, first);
    inside = host.accessed([&] {
      read_value(host, second);
    });
    read_value(host, first);
  });
  REQUIRE(outside == std::vector<EntityId>{first.id()} && inside == std::vector<EntityId>{second.id()});

  App a;
  Entity<int> e(a, 7);
  e.read(a, [&](int) {
    REQUIRE(read_value(a, e) == 7);
  });
  e.update(a, [](int& x) {
    ++x;
  });
  REQUIRE(read_value(a, e) == 8);
}
PORT(40) {
  App a;
  Entity<int> e(a, 1);
  auto id = e.id();
  e = {};
  Entity<int> f(a, 2);
  REQUIRE(f.id() != id);
}
PORT(41) {
  App a;
  Entity<int> e(a, 1);
  auto w = e.weak();
  e = {};
  REQUIRE(!w.lock());
}
PORT(42) {
  App a;
  auto before = a.live_snapshot();
  { Entity<int> e(a, 3); }
  REQUIRE(before == a.live_snapshot());
}
PORT(43) {
  App a;
  Entity<int> baseline(a, 3);
  auto before = a.leak_detector_snapshot();
  Entity<int> retained;
  reject<std::logic_error>([&] {
    a.assert_no_new_leaks([&](App& owner) {
      retained = Entity<int>(owner, 4);
    });
  });
  REQUIRE(a.live_snapshot().back() == retained.id());
  retained = {};
  a.assert_no_new_leaks([](App& owner) {
    Entity<int> temporary(owner, 5);
  });
  REQUIRE(a.leak_detector_snapshot() == before);
}
PORT(44) {
  TestSession t;
  bool done = false;
  t.app.defer([&] {
    done = true;
  });
  t.advance({});
  REQUIRE(done);
}
PORT(47) {
  TestSession t;
  Entity<int> e(t.app, 47);
  REQUIRE(t.app.live_entities() == 1 && read_value(t.app, e) == 47);
}
PORT(48) {
  TestSession t;
  auto& a = t.app;
  a.set_global(42);
  REQUIRE(a.global<int>() == 42 && a.remove_global<int>() && !a.has_global<int>());
}
PORT(49) {
  BackgroundExecutor b;
  std::promise<int> p;
  auto f = b.submit([r = p.get_future()]() mutable {
    return r.get();
  });
  p.set_value(3);
  REQUIRE(f.get() == 3);
}
struct Cache {
  BackgroundExecutor b;
  ResourceCache<int> c;
  int runs = 0;
  auto get(std::string k, int value) {
    return c.request(b, k, [this, value](std::stop_token) {
      ++runs;
      if (value < 0)
        throw std::runtime_error("error");
      return value;
    });
  }
};
PORT(68) {
  Cache c;
  REQUIRE(c.get("ok", 1).result.get() == 1 && c.get("ok", 2).result.get() == 1);
  reject([&] {
    c.get("err", -1).result.get();
  });
  reject([&] {
    c.get("err", 1).result.get();
  });
  REQUIRE(c.runs == 2);
}
PORT(69) {
  Cache c;
  c.get("asset", 4).result.wait();
  REQUIRE(c.get("asset", 5).result.get() == 4 && c.runs == 1);
}
PORT(71) {
  Cache c;
  std::promise<void> gate;
  auto r = c.c.request(c.b, "k", [f = gate.get_future()](std::stop_token) mutable {
    f.wait();
    return 2;
  });
  c.c.invalidate("k");
  gate.set_value();
  REQUIRE(r.cancellation.stop_requested() && r.result.get() == 2 && c.get("k", 3).result.get() == 3);
}
PORT(72) {
  Cache c;
  c.get("asset", 3).result.wait();
  c.c.invalidate("asset");
  REQUIRE(c.get("asset", 4).result.get() == 4 && c.runs == 2);
}
PORT(312) {
  TestSession t;
  Timer timer;
  int n = 0;
  timer.schedule(t.app, Tick(50), [&] {
    ++n;
  });
  t.advance(Tick(49));
  REQUIRE(!n);
  t.advance(Tick(1));
  REQUIRE(n == 1);
}
PORT(313) {
  TestScheduler clock;
  clock.advance(Tick(1234));
  REQUIRE(clock.utc().time_since_epoch() == Tick(1234) && clock.now == Tick(1234));

  TestSession t;
  t.advance(Tick(5));
  t.advance(Tick(7));
  REQUIRE(t.now == Tick(12));
  reject([&] {
    t.advance(Tick(-1));
  });
}
PORT(318) {
  App a;
  Dispatcher d(a);
  bool main = false;
  DedicatedExecutor b;
  REQUIRE(b.submit([&] {
             return d.post([&] {
               main = a.is_main_thread();
             });
           }).get());
  a.pump();
  REQUIRE(main);
}
PORT(319) {
  TestScheduler driver;
  auto session = driver.foreground();
  auto task = executor::LocalExecutor(session).spawn([&] {
    return session.foreground();
  });
  REQUIRE(!task.is_ready());
  driver.run();
  REQUIRE(task.is_ready() && task.get() && !driver.has_pending_tasks());
  BackgroundExecutor b;
  REQUIRE(b.submit([] {
             return 7;
           }).get() == 7);
}
PORT(477) {
  App host;
  host.defer([] {}, Tick(50));
  REQUIRE(host.idle() && !host.idle(Tick(50)));
  host.defer([] {});
  REQUIRE(!host.idle());
  host.pump();
  REQUIRE(host.idle());

  App a;
  a.defer([] {}, Tick(5));
  REQUIRE(!a.pump() && a.pump(Tick(5)) && !a.pump(Tick(5)));
}
PORT(478) {
  App a;
  BackgroundExecutor b;
  std::promise<void> p;
  auto f = b.submit([r = p.get_future()]() mutable {
    r.wait();
  });
  bool ran = a.pump();
  p.set_value();
  f.get();
  REQUIRE(!ran);
}
PORT(479) {
  App host;
  Dispatcher queue(host);
  BlockingPool pool;
  bool completed = false;
  pool.submit([&] {
        queue.post([&] {
          completed = true;
        });
      })
      .get();
  REQUIRE(!host.idle() && host.run_until([&] {
    return completed;
  }) && host.idle() &&
          pool.idle());

  TestSession t;
  Dispatcher d(t.app);
  BackgroundExecutor b;
  int n = 0;
  b.submit([&] {
     d.post([&] {
       ++n;
     });
   }).get();
  t.advance({});
  REQUIRE(n == 1);
}
PORT(481) {
  App host;
  int rounds = 0;
  std::function<void()> repeat = [&] {
    if (++rounds < 100)
      host.defer(repeat);
  };
  host.defer(repeat);
  REQUIRE(host.run_until([&] {
    return rounds == 2;
  }) && rounds == 2 &&
          !host.idle());
  host.pump({}, 100);

  App a;
  int n = 0;
  std::function<void()> job = [&] {
    if (++n < 8)
      a.defer(job);
  };
  a.defer(job);
  a.pump({}, 3);
  REQUIRE(n == 3);
  a.pump();
  REQUIRE(n == 8);
}
PORT(482) {
  App a;
  int n = 0;
  a.defer([&] {
    ++n;
    a.defer([&] {
      ++n;
    });
  });
  a.pump({}, 1);
  REQUIRE(n == 1);
  a.pump({}, 1);
  REQUIRE(n == 2);
}
PORT(484) {
  TestScheduler clock;
  auto s = clock.session();
  std::promise<void> p;
  auto waiter = p.get_future();
  s.post(
      [promise = std::move(p)]() mutable {
        promise.set_value();
      },
      Tick(1000));
  REQUIRE(clock.cancel_timers() == 1 && waiter.wait_for(Tick{}) == std::future_status::ready &&
          clock.cancel_timers() == 0);
  reject([&] {
    waiter.get();
  });

  TestSession t;
  Timer timer;
  bool fired = false;
  timer.schedule(t.app, Tick(100), [&] {
    fired = true;
  });
  timer.cancel();
  t.advance(Tick(100));
  REQUIRE(!fired);
}
PORT(489) {
  DedicatedExecutor d;
  auto id = []() {
    return std::this_thread::get_id();
  };
  auto first = d.submit(id).get();
  REQUIRE(first == d.submit(id).get());
}
PORT(490) {
  DedicatedExecutor d;
  REQUIRE(std::this_thread::get_id() != d.submit([] {
                                           return std::this_thread::get_id();
                                         }).get());
}
PORT(493) {
  DedicatedExecutor executor;
  auto origin = std::this_thread::get_id();
  auto transfer = executor.submit([origin] {
    if (origin == std::this_thread::get_id())
      throw std::logic_error("inline execution");
    return std::make_unique<int>(3);
  });
  REQUIRE(*transfer.get() == 3);

  DedicatedExecutor d;
  REQUIRE(*d.submit([] {
              return std::make_unique<int>(3);
            }).get() == 3);
}
PORT(495) {
  std::weak_ptr<int> weak;
  {
    DedicatedExecutor d;
    d.submit([&] {
       thread_local auto p = std::make_shared<int>(1);
       weak = p;
     }).get();
    REQUIRE(!weak.expired());
  }
  REQUIRE(weak.expired());
}
PORT(496) {
  DedicatedExecutor d;
  std::promise<int> p;
  auto f = p.get_future();
  d.submit([&] {
     d.submit([&] {
       p.set_value(4);
     });
   }).get();
  REQUIRE(f.get() == 4);
}
PORT(571) {
  auto pipe = std::make_shared<PriorityChannel<int>>();
  {
    ChannelSender<int> sender(pipe);
    sender.channel->send(7);
    sender.channel->send(8);
  }
  REQUIRE(pipe->receive() == 7 && pipe->receive() == 8 && !pipe->receive());

  PriorityChannel<int> q;
  DedicatedExecutor d;
  auto f = d.submit([&] {
    return q.receive();
  });
  q.close();
  REQUIRE(!f.get());
}
PORT(572) {
  PriorityChannel<int> q;
  for (int i = 0; i < 30; i++)
    q.send(i, i % 3);
  q.close();
  std::vector<int> v;
  while (auto n = q.receive())
    v.push_back(*n);
  std::sort(v.begin(), v.end());
  REQUIRE(v.size() == 30);
  for (int i = 0; i < 30; i++)
    REQUIRE(v[i] == i);
}
PORT(573) {
  PriorityChannel<int> q;
  q.send(1);
  q.send(2);
  q.send(3, 10);
  REQUIRE(q.receive() == 3 && q.receive() == 1);
}
struct Bus {
  App a;
  Events<int> events{a};
  std::shared_ptr<std::function<void(const int&)>> one, two, three;
  int n = 0;
  void fire() {
    events.emit(a, 1);
    a.pump();
  }
};
PORT(631) {
  Bus b;
  b.two = b.events.subscribe(b.a, [&](int) {
    ++b.n;
  });
  b.one = b.events.subscribe(b.a, [p = std::move(b.two)](int) {});
  b.one.reset();
  b.fire();
  REQUIRE(!b.n);
}
PORT(633) {
  Bus b;
  b.one = b.events.subscribe(b.a, [&](int) {
    ++b.n;
  });
  b.two = b.events.subscribe(b.a, [&](int) {
    b.one.reset();
  });
  b.fire();
  b.fire();
  REQUIRE(b.n == 1);
}
PORT(635) {
  Bus b;
  b.one = b.events.subscribe(b.a, [&](int) {
    if (!b.two)
      b.two = b.events.subscribe(b.a, [&](int) {
        ++b.n;
      });
  });
  b.fire();
  REQUIRE(!b.n);
  b.fire();
  REQUIRE(b.n == 1);
}
PORT(637) {
  Bus temp;
  temp.one = temp.events.subscribe(temp.a, [&](int) {
    ++temp.n;
    auto pending = temp.events.subscribe(temp.a, [&](int) {
      temp.n += 10;
    });
    pending.reset();
  });
  temp.fire();
  temp.fire();
  REQUIRE(temp.n == 2);

  Bus b;
  b.one = b.events.subscribe(b.a, [&](int) {
    auto p = b.events.subscribe(b.a, [&](int) {
      ++b.n;
    });
  });
  b.fire();
  b.fire();
  REQUIRE(!b.n);
}
PORT(639) {
  Bus b;
  b.one = b.events.subscribe(b.a, [&](int) {
    b.one.reset();
    b.two = b.events.subscribe(b.a, [&](int) {
      ++b.n;
    });
  });
  b.fire();
  REQUIRE(!b.n);
  b.fire();
  REQUIRE(b.n == 1);
}
PORT(640) {
  Bus b;
  b.one = b.events.subscribe(b.a, [&](int) {
    b.two.reset();
  });
  b.two = b.events.subscribe(b.a, [&](int) {
    ++b.n;
  });
  b.fire();
  REQUIRE(!b.n);
}
PORT(641) {
  Bus b;
  b.one = b.events.subscribe(b.a, [&](int) {
    b.one.reset();
    ++b.n;
  });
  b.fire();
  b.fire();
  REQUIRE(b.n == 1);
}
PORT(642) {
  Bus b;
  b.one = b.events.subscribe(b.a, [&](int) {
    ++b.n;
  });
  b.fire();
  b.one.reset();
  b.fire();
  REQUIRE(b.n == 1);
}
}  // namespace g4
