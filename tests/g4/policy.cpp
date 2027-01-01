#include "../../src/core/caught.h"
#include <gpui/frame_policy.h>
#include <gpui/image_request.h>
#include <gpui/scheduler.h>

#include "suite.h"
namespace g4 {
PORT(99) {
  ImageRequest::check_size(16777216);
  reject<std::length_error>([] {
    ImageRequest::check_size(16777217);
  });
}
PORT(100) {
  try {
    ImageRequest::check_status(404, "not here\r\nprivate line");
  } catch (const std::runtime_error&) {
    const auto& e = gpui::detail::caught<std::runtime_error>();
    REQUIRE(std::string(e.what()) == "image response status 404 not here");
    return;
  }
  REQUIRE(false);
}
PORT(101) {
  static_assert(ImageRequest::timeoutMs > 0 && ImageRequest::timeoutMs <= 30000);
  // Verify the HTTP timeout response independently of a live network.
  ImageRequest::check_status(200, "ok");
  try {
    ImageRequest::check_status(408, "Request Timeout");
  } catch (const std::runtime_error&) {
    const auto& e = gpui::detail::caught<std::runtime_error>();
    REQUIRE(std::string_view(e.what()) == "image response status 408 Request Timeout");
    return;
  }
  REQUIRE(false);
}
PORT(166) {
  REQUIRE(image_size({100, 100}, 200.f, {}, 2.f).height == 100 && image_size({100, 100}, {}, 100.f, 2.f).width == 200);
}
PORT(167) {
  REQUIRE(image_size({20, 100}, 60.f, {}, 3.f).height == 20 && image_size({20, 100}, 60.f, 30.f, 3.f).height == 30);
}
Bitmap sample_pixel() {
  return std::make_shared<Image>(1, 1, std::vector<unsigned char>{1, 1, 1, 255});
}
PORT(170) {
  ImageSequence seq;
  seq.frames = {{sample_pixel(), Tick(1)}, {sample_pixel(), Tick(1)}};
  seq.current = 1;
  auto first = seq.frames[0].image;
  seq.frames.resize(1);
  REQUIRE(seq.image() == first);
  seq.frames.clear();
  REQUIRE(!seq.image());
}
PORT(222) {
  Layout root;
  root.display = Display::grid;
  root.columnTemplate = GridTemplate{2, GridMinimum::maxContent};
  root.children.resize(2);
  root.children[0].maxContent = [] {
    return 80.f;
  };
  root.compute(100);
  REQUIRE(root.children[0].bounds.w == 80 && root.children[1].bounds.x == 80);
}
PORT(311) {
  TestScheduler scheduler;
  auto bg = scheduler.session();
  int result = 0;
  bg.post([&] {
    REQUIRE(bg.foreground());
    result = 42;
  });
  REQUIRE(!result);
  scheduler.advance({});
  REQUIRE(result == 42);

  TestSession t;
  Dispatcher d(t.app);
  int runs = 0;
  d.post(
      [&] {
        ++runs;
      },
      Tick(4));
  t.advance(Tick(3));
  REQUIRE(!runs);
  t.advance(Tick(1));
  REQUIRE(runs == 1);
}
PORT(314) {
  TestScheduler scheduler;
  auto source = scheduler.session();
  auto copySession = source;
  int calls = 0;
  copySession.post([&] {
    ++calls;
    REQUIRE(source.foreground());
  });
  REQUIRE(calls == 0);
  scheduler.advance({});
  REQUIRE(calls == 1 && copySession.id == source.id && copySession.scheduler == source.scheduler);

  TestSession a, b;
  Dispatcher first(a.app);
  auto copy = first;
  bool hit = false;
  copy.post([&] {
    hit = true;
  });
  b.advance({});
  REQUIRE(!hit);
  a.advance({});
  REQUIRE(hit);
}
PORT(316) {
  TestScheduler clock;
  auto session = clock.session();
  bool worked = false;
  session.post(
      [&] {
        worked = true;
      },
      Tick(10));
  REQUIRE(session.remaining() == Tick(10));
  clock.blocked[session.id] = true;
  clock.advance(Tick(10));
  REQUIRE(!worked && !session.remaining());
  clock.blocked.clear();
  clock.advance({});
  REQUIRE(worked);

  TestSession t;
  bool idle = false;
  t.app.when_idle([&] {
    idle = true;
  });
  t.app.defer([&] {
    REQUIRE(!idle);
  });
  t.advance({});
  REQUIRE(idle);
}
PORT(317) {
  TestScheduler scheduler;
  auto ui = scheduler.session(), worker = scheduler.session();
  int result = 0;
  worker.post([&] {
    REQUIRE(!ui.foreground());
    ui.post([&] {
      REQUIRE(ui.foreground());
      result = 42;
    });
  });
  scheduler.advance({});
  REQUIRE(result == 42);

  TestSession s;
  Dispatcher d(s.app);
  int total = 0;
  d.post([&] {
    ++total;
    s.app.defer([&] {
      ++total;
    });
  });
  s.advance({});
  REQUIRE(total == 2);
}
PORT(480) {
  App host;
  Dispatcher queue(host);
  std::promise<void> ready;
  auto event = ready.get_future();
  host.set_waker([&] {
    ready.set_value();
  });
  bool hit = false;
  std::jthread external([&] {
    queue.post([&] {
      hit = true;
    });
  });
  event.wait();
  REQUIRE(host.run_until([&] {
    return hit;
  }));

  App a;
  std::promise<void> signal;
  auto f = signal.get_future();
  a.set_waker([&] {
    signal.set_value();
  });
  Dispatcher d(a);
  std::jthread worker([&] {
    d.post([] {});
  });
  f.get();
  REQUIRE(a.pump());
}
PORT(483) {
  App a;
  Timer timer;
  bool fired = false;
  auto time = std::chrono::steady_clock::now();
  timer.schedule(a, Tick(1), [&] {
    fired = true;
  });
  a.pump();
  REQUIRE(!fired);
  std::this_thread::sleep_for(Tick(2));
  a.pump(std::chrono::duration_cast<Tick>(std::chrono::steady_clock::now() - time));
  REQUIRE(fired);
}
PORT(485) {
  App a;
  a.defer([] {}, Tick(65));
  for (auto t : {10, 35, 60})
    REQUIRE(a.timeout(Tick(t)) == Tick(65 - t) && a.idle_budget(Tick(t)) == Tick(65 - t));
}
PORT(487) {
  BlockingPool pool;
  BackgroundExecutor mainPool(1);
  std::promise<void> go;
  auto released = go.get_future();
  auto occupied = mainPool.submit([&] {
    released.wait();
  });
  auto output = pool.submit([] {
    return 42;
  });
  constexpr std::chrono::seconds workerTimeout{5};
  auto status = output.wait_for(workerTimeout);
  go.set_value();
  REQUIRE(status == std::future_status::ready && output.get() == 42);

  BackgroundExecutor b(1);
  DedicatedExecutor d;
  REQUIRE(b.submit([] {
             return std::this_thread::get_id();
           }).get() !=
          d.submit([] {
             return std::this_thread::get_id();
           }).get());
}
PORT(488) {
  TestScheduler scheduler;
  auto mainSession = scheduler.session(), background = scheduler.session();
  REQUIRE(mainSession.scheduler == background.scheduler && mainSession.id != background.id);

  App a;
  Dispatcher d(a), e(a);
  int n = 0;
  d.post([&] {
    ++n;
  });
  e.post([&] {
    ++n;
  });
  a.pump();
  REQUIRE(n == 2);
}
PORT(593) {
  ChildPlacement p;
  p.append(1, {0, 0, 30, 30});
  p.append(2, {0, 0, 10, 10}, false);
  REQUIRE(p.hit(5, 5) == 0 && p.hit(20, 20) == 1);
}
PORT(594) {
  ChildPlacement p;
  REQUIRE(p.append(1, {0, 0, 10, 10}) && !p.append(1, {10, 0, 10, 10}) && p.items.size() == 1);
}
PORT(796) {
  REQUIRE(FrameDemand::interval(Tick(50), Tick(16), Tick(30)) == Tick(50) &&
          FrameDemand::interval(Tick(50), Tick(16)) == Tick(50));
}
PORT(797) {
  REQUIRE(FrameDemand::interval({}, Tick(8)) == Tick(8) && FrameDemand::interval(Tick(10), {}, Tick(20)) == Tick(20) &&
          FrameDemand::interval({}, {}) == Tick{});
}
PORT(812) {
  FrameDemand demand;
  FrameSchedule retry;
  auto observed = demand.scan();
  REQUIRE(demand.next(observed, false) == FrameDemand::Next::park);
  retry.request({});
  REQUIRE(retry.begin({}));
  retry.finish({}, false);
  if (retry.dirty)
    demand.wake();
  REQUIRE(demand.next(observed, false) == FrameDemand::Next::rescan);

  App a;
  FrameSchedule s;
  int wakes = 0;
  a.set_waker([&] {
    ++wakes;
  });
  a.defer([&] {
    s.request({});
  });
  REQUIRE(wakes == 1 && a.pump() && s.dirty);
}
struct Images : FrameImages {
  int loads = 0;
  Bitmap draw(bool clipped = false) {
    return paint(1, {0, 0, 1, 1}, {clipped ? 2.f : 0.f, 0, 1, 1}, [&] {
      ++loads;
      return sample_pixel();
    });
  }
};
PORT(885) {
  Images c;
  auto p = c.draw();
  c.end();
  REQUIRE(c.contains(1));
  p.reset();
  c.end();
  REQUIRE(!c.contains(1));
}
PORT(886) {
  Images c;
  auto p = c.draw();
  c.request_drop(1);
  c.end();
  c.begin();
  REQUIRE(c.draw() == p);
  c.end();
  REQUIRE(c.contains(1));
  c.begin();
  c.end();
  REQUIRE(!c.contains(1));
}
PORT(887) {
  Images active;
  auto image = active.draw();
  active.begin();
  active.request_drop(1);
  active.draw();
  active.end();
  REQUIRE(active.contains(1));
  active.begin();
  active.end();
  REQUIRE(!active.contains(1) && image);

  Images c;
  auto p = c.draw();
  c.begin();
  c.request_drop(1);
  REQUIRE(c.draw() == p && c.loads == 1);
  c.end();
  REQUIRE(c.contains(1));
}
PORT(894) {
  Images images;
  auto hold = images.draw();
  images.begin();
  images.request_drop(1);
  REQUIRE(!images.draw(true));
  images.end();
  REQUIRE(hold && !images.contains(1) && images.draw() && images.loads == 2);

  Images c;
  REQUIRE(!c.draw(true) && !c.loads);
  auto p = c.draw();
  c.begin();
  c.request_drop(1);
  REQUIRE(!c.draw(true));
  c.end();
  REQUIRE(!c.contains(1) && c.loads == 1);
}
PORT(895) {
  Images c;
  REQUIRE(!c.paint(1, {0, 0, 1, 1}, {0, 0, 1, 1}, [] {
    return Bitmap{};
  }) && !c.contains(1));
}
PORT(904) {
  ChildPlacement p;
  p.append(2, {0, 0, 20, 20});
  p.append(2, {30, 0, 20, 20});
  REQUIRE(p.hit(1, 1) == 2 && !p.hit(31, 1));
}
PORT(905) {
  ChildPlacement layers;
  REQUIRE(layers.append(1, {0, 0, 20, 20}));
  REQUIRE(!layers.append(1, {30, 30, 20, 20}));
  REQUIRE(layers.hit(10, 10) == 1 && !layers.hit(40, 40));

  ChildPlacement p;
  p.append(3, {0, 0, 40, 40}, false);
  p.append(1, {0, 0, 20, 20});
  p.append(1, {5, 5, 20, 20});
  REQUIRE(p.hit(5, 5) == 1);
}
PORT(906) {
  ChildPlacement p;
  p.append(1, {});
  p.append(1, {0, 0, 20, 20});
  REQUIRE(p.hit(5, 5) == 1);
}
PORT(907) {
  int presses = 0;
  for (bool earlier : {true, false, true}) {
    ChildPlacement frame;
    if (earlier)
      frame.append(1, {0, 0, 10, 10});
    frame.append(1, {30, 30, 20, 20});
    presses += frame.hit(40, 40) == 1;
  }
  REQUIRE(presses == 1);

  ChildPlacement p;
  p.append(1, {0, 0, 20, 20});
  p.append(1, {30, 0, 20, 20});
  REQUIRE(!p.hit(35, 1));
  p.items.clear();
  p.append(1, {30, 0, 20, 20});
  REQUIRE(p.hit(35, 1) == 1);
}
PORT(983) {
  FrameDemand f;
  bool called = false;
  auto signal = f.wait(
      f.scan(),
      [] {
        return true;
      },
      [&] {
        called = true;
      });
  REQUIRE(!called && signal == FrameDemand::Signal::compositor);
}
PORT(984) {
  FrameDemand f;
  int local = 0;
  for (int i = 0; i < 8; i++)
    REQUIRE(f.wait(
                f.scan(),
                [] {
                  return false;
                },
                [&] {
                  ++local;
                }) == FrameDemand::Signal::local);
  REQUIRE(local == 8);
}
using Next = FrameDemand::Next;
PORT(985) {
  FrameDemand f;
  auto t = f.scan();
  f.wake();
  REQUIRE(f.next(t, true) == Next::rescan && f.next(f.scan(), true) == Next::wait);
}
PORT(986) {
  FrameDemand f;
  auto t = f.scan();
  std::jthread w([&] {
    f.wake();
  });
  w.join();
  REQUIRE(f.next(t, false) == Next::rescan);
}
PORT(987) {
  FrameDemand f;
  auto t = f.scan();
  f.wake();
  REQUIRE(f.next(t, false) == Next::rescan && f.next(f.scan(), false) == Next::park);
}
PORT(988) {
  FrameDemand f;
  auto t = f.scan();
  f.stop();
  f.wake();
  REQUIRE(f.next(t, true) == Next::stop && f.next(f.scan(), false) == Next::stop);
}
}  // namespace g4
