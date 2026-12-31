#include <gpui/animation_clock.h>
#include <gpui/session.h>
#include <gpui/testing.h>

#include "suite.h"
namespace g4 {
PORT(21) {
  TestHost h;
  h.quit();
  auto r = h.open(std::make_shared<TestView>());
  REQUIRE(r->error == "app is quitting" && h.windows.empty());
}
PORT(22) {
  TestHost h;
  auto r = h.open(std::make_shared<TestView>());
  h.quit();
  h.advance({});
  REQUIRE(r->error == "app is quitting" && !r->result && h.windows.empty());
}
PORT(50) {
  int n = 0;
  {
    TestHost h;
    h.shutdown.emplace_back([&] {
      ++n;
    });
  }
  REQUIRE(n == 1);
}
PORT(51) {
  int ran = 0;
  {
    TestHost host;
    auto& borrowed = host;
    borrowed.shutdown.emplace_back([&] {
      ++ran;
    });
  }
  REQUIRE(ran == 1);

  TestHost h;
  int n = 0;
  h.shutdown.emplace_back([&] {
    REQUIRE(h.app.is_main_thread());
    ++n;
  });
  h.quit();
  h.quit();
  REQUIRE(n == 1);
}
PORT(54) {
  TestHost host;
  Events<int> warnings(host.app);
  int delivered = 0;
  auto token = warnings.subscribe(host.app, [&](int) {
    ++delivered;
  });
  for (int i = 0; i < 3; ++i) {
    if (i == 2)
      token.reset();
    warnings.emit(host.app, 1);
    host.advance({});
  }
  REQUIRE(delivered == 2);

  TestSession t;
  struct Target : Recorder {
    int trims = 0;
    void trim() override { ++trims; }
  } target;
  t.frame.memory_warning(target);
  REQUIRE(target.trims == 1 && t.frame.needs_frame());
}
PORT(55) {
  TestHost h;
  reject([&] {
    h.notify("tag", "one");
  });
  h.identity = "id";
  h.notify("tag", "one");
  h.notify("tag", "two");
  REQUIRE(h.notifications.size() == 1 && h.notifications.at("tag") == "two");
  REQUIRE(h.respond("tag") && h.notifications.empty());
}
PORT(56) {
  TestHost h;
  h.identity = "id";
  std::vector<std::string> responses;
  h.response = [&](auto tag, auto action) {
    responses.push_back(tag + action);
  };
  h.notify("x", "body");
  h.respond("x");
  h.notify("y", "body");
  h.respond("y", "open");
  REQUIRE(responses == std::vector<std::string>{"x", "yopen"});
}
PORT(57) {
  TestHost h;
  h.identity = "id";
  int n = 0;
  h.response = [&](auto, auto) {
    n = 1;
  };
  h.notify("t", "ok");
  h.response = [&](auto, auto) {
    n = 2;
  };
  h.respond("t");
  REQUIRE(n == 2);
}
PORT(58) {
  TestHost h;
  h.identity = "id";
  h.response = [&](auto tag, auto) {
    h.notify(tag, "replacement");
    h.response = {};
  };
  h.notify("t", "ok");
  h.respond("t");
  REQUIRE(h.notifications.at("t") == "replacement");
}
PORT(59) {
  TestPlatform platform;
  REQUIRE(!platform.did_prompt_for_paths());
  auto first = platform.prompt_for_paths_in("/projects");
  auto next = platform.prompt_for_paths();
  REQUIRE(platform.did_prompt_for_paths() && platform.pending_path_directory() == "/projects");
  platform.simulate_path_prompt_response(std::vector<std::string>{"/projects/file"});
  REQUIRE(first.get().value() == std::vector<std::string>{"/projects/file"});
  REQUIRE(platform.did_prompt_for_paths() && !platform.pending_path_directory());
  platform.simulate_path_prompt_response(std::nullopt);
  REQUIRE(!platform.did_prompt_for_paths() && !next.get());
  reject<std::logic_error>([&] {
    platform.simulate_path_prompt_response(std::nullopt);
  });
  TestHost h;
  auto f = h.prompt();
  REQUIRE(!h.prompts.empty());
  h.answer(std::vector<std::string>{"one", "two"});
  REQUIRE(h.prompts.empty() && f.get().value().at(1) == "two");
}
PORT(60) {
  TestHost h;
  auto f = h.prompt();
  h.answer({});
  REQUIRE(!f.get() && h.prompts.empty());
}
PORT(139) {
  AnimationClock clock{{{Tick(200), Tick(50)}}};
  REQUIRE(clock.poll({}) == 0 && !clock.poll(Tick(49)) && clock.poll(Tick(50)) == .25f && !clock.poll(Tick(51)));

  FrameSchedule f;
  f.request({});
  REQUIRE(f.begin({}));
  f.finish({}, true);
  f.request({});
  REQUIRE(!f.begin(Tick(19), Tick(20)) && f.begin(Tick(20), Tick(20)));
}
PORT(140) {
  AnimationClock clock{{{Tick(50), Tick(100)}, {Tick(20), {}}}};
  REQUIRE(clock.poll({}) == 0 && clock.poll(Tick(50)) == 1 && clock.poll(Tick(50)) == 0 && clock.poll(Tick(60)) == .5f);

  FrameSchedule f;
  f.request({});
  REQUIRE(f.begin({}, Tick(40)));
  f.finish({}, true);
  f.request({});
  REQUIRE(f.begin(Tick(1)));
}
PORT(141) {
  FrameSchedule f;
  f.request(Tick(40));
  f.request(Tick(20));
  REQUIRE(!f.begin(Tick(19)) && f.begin(Tick(20)));
}
PORT(142) {
  AnimationClock clock{{{Tick(100), Tick(25)}}};
  std::vector<float> steps;
  for (int n = 0; n < 200; ++n)
    if (auto p = clock.poll(Tick(n)))
      steps.push_back(*p);
  REQUIRE(steps == std::vector<float>{0, .25f, .5f, .75f, 1});

  FrameSchedule f;
  for (int i = 0; i < 10; i++) {
    auto t = Tick(i * 20);
    f.request(t);
    REQUIRE(f.begin(t));
    f.finish(t, true);
    REQUIRE(!f.begin(t));
  }
}
PORT(144) {
  FrameSchedule f;
  f.request(Tick(50));
  f.request(Tick(5));
  f.request(Tick(60));
  REQUIRE(f.deadline == Tick(5));
}
PORT(147) {
  AnimationClock clock{{{Tick{}, {}}, {Tick(10), {}}}};
  REQUIRE(clock.poll({}) == 1 && clock.poll({}) == 0 && clock.poll(Tick(5)) == .5f);

  Animation<float> a{0, {0, 1, Tick{}}, [](float& n, float v) {
                       n = v;
                     }};
  REQUIRE(a.phase({}) == AnimationPhase::finished && a.sample({}) == 1);
}
PORT(148) {
  AnimationClock x{{{Tick(100), {}, true}}};
  x.poll({});
  AnimationClock y{{{Tick(100), {}, true}}};
  REQUIRE(x.poll(Tick(125)) == .25f && y.poll(Tick(125)) == .25f);

  TestSession t;
  Tween a{0, 1, Tick(20), Ease::linear, true}, b = a;
  t.advance(Tick(11));
  REQUIRE(a.sample(t.now) == b.sample(t.now) && near(a.sample(t.now), .55));
}
PORT(286) {
  REQUIRE(AnimationClock::period({Tick(100), Tick(50)}) == Tick(50) &&
          AnimationClock::period({Tick(50), Tick{}}) == Tick{});

  FrameSchedule s;
  s.request(Tick(33));
  s.request(Tick(16));
  REQUIRE(s.begin(Tick(16)));
}
PORT(453) {
  FrameSchedule f;
  for (auto n : {9, 2, 4, 3})
    f.request(Tick(n));
  REQUIRE(f.deadline == Tick(2) && f.begin(Tick(2)) && !f.deadline);
}
PORT(794) {
  FramePacer pacer;
  pacer.request({});
  REQUIRE(pacer.wake({}, Tick(16)));
  pacer.end({}, true, true);
  pacer.request({});
  REQUIRE(!pacer.wake(Tick(8), Tick(16)) && pacer.wake(Tick(8), Tick(8)));

  FrameSchedule f;
  f.request({});
  REQUIRE(f.begin({}));
  f.finish({}, true);
  f.request(Tick(1));
  REQUIRE(!f.begin(Tick(9), Tick(16)) && f.begin(Tick(9), Tick(8)));
}
PORT(795) {
  FrameSchedule f;
  f.request({});
  REQUIRE(f.begin({}));
  f.finish({}, true);
  f.request(Tick(16));
  REQUIRE(f.begin(Tick(90), Tick(16)));
  f.finish(Tick(90), true);
  f.request(Tick(91));
  REQUIRE(!f.begin(Tick(92), Tick(16)) && f.begin(Tick(106), Tick(16)));
}
PORT(799) {
  TestHost h;
  TestView v;
  std::shared_ptr<TestHost::Open> r;
  v.during = [&] {
    r = h.open(std::make_shared<TestView>());
  };
  h.draw(v);
  REQUIRE(h.windows.empty());
  h.advance({});
  REQUIRE(r->result && h.windows.size() == 1);
}
PORT(802) {
  TestHost h;
  h.open(std::make_shared<TestView>());
  h.advance({});
  REQUIRE(h.windows.empty());
}
PORT(803) {
  TestHost h;
  auto r = h.open(std::make_shared<TestView>());
  h.advance({});
  r.reset();
  REQUIRE(h.windows.size() == 1);
}
PORT(804) {
  TestHost h;
  auto v = std::make_shared<TestView>();
  auto r = h.open(v);
  REQUIRE(!r->result);
  h.advance({});
  REQUIRE(r->result && h.windows.at(*r->result) == v);
}
PORT(808) {
  FrameSchedule inactive;
  inactive.request({});
  REQUIRE(inactive.begin({}));
  inactive.request(Tick{1});
  inactive.finish({}, true);
  REQUIRE(!inactive.begin(Tick{59999}, Tick{60000}) && inactive.dirty);
  REQUIRE(inactive.begin(Tick{60000}, Tick{60000}));
  FrameSchedule s;
  s.request({});
  REQUIRE(s.begin({}));
  s.request(Tick(1));
  s.finish({}, true);
  REQUIRE(s.begin(Tick(1)));
}
PORT(944) {
  DialogOwner::Request r;
  REQUIRE(!r.allow_cancel(false) && r.allow_cancel(true));
  r.cancel();
  REQUIRE(r.allow_cancel(false));
}
PORT(945) {
  DialogOwner owner;
  auto x = owner.request(), y = owner.request();
  owner.close();
  REQUIRE(x.cancelled() && y.cancelled() && owner.request().cancelled());
}
PORT(946) {
  DialogOwner owner;
  auto a = owner.request(), b = owner.request();
  std::promise<void> ready, go;
  auto f = std::async(std::launch::async, [&] {
    return a.run([&](auto& r) {
      ready.set_value();
      go.get_future().wait();
      REQUIRE(r.cancelled());
    });
  });
  ready.get_future().wait();
  owner.close();
  bool busy = !owner.idle();
  go.set_value();
  REQUIRE(f.get() && busy && owner.idle() && !b.run([](auto&) {}));
}
PORT(947) {
  DialogOwner owner;
  auto a = owner.request(), b = owner.request();
  a.cancel();
  REQUIRE(a.cancelled() && !b.cancelled() && !owner.request().cancelled());
}
PORT(948) {
  DialogOwner a, b;
  auto q = a.request();
  REQUIRE(q.run([&](auto&) {
    REQUIRE(std::async(std::launch::async, [&] {
              return !a.idle() && b.idle();
            }).get());
  }));
  REQUIRE(a.idle());
}
PORT(949) {
  DialogOwner::Request r;
  REQUIRE(!r.cancelled());
  r.cancel();
  REQUIRE(r.cancelled());
}
PORT(971) {
  std::future<TestHost::Paths> dialog;
  {
    TestHost host;
    dialog = host.prompt();
    host.quit();
  }
  REQUIRE(dialog.wait_for(Tick{}) == std::future_status::ready);
  reject([&] {
    dialog.get();
  });

  TestHost h;
  auto r = h.open(std::make_shared<TestView>());
  h.advance({});
  auto w = std::weak_ptr(h.windows.at(*r->result));
  h.quit();
  REQUIRE(w.expired());
}
PORT(993) {
  FramePacer pacer;
  pacer.request({});
  REQUIRE(pacer.wake({}, {}));
  pacer.end({}, true, false);
  REQUIRE(pacer.wake(Tick(1), {}));
  pacer.end(Tick(1), true, false);
  REQUIRE(!pacer.wake(Tick(2), {}));

  FrameSchedule f;
  f.request({});
  REQUIRE(f.begin({}));
  f.finish({}, false);
  REQUIRE(f.begin(Tick(1)));
}
PORT(994) {
  FrameSchedule f;
  f.request({});
  REQUIRE(f.begin({}));
  f.finish({}, false);
  REQUIRE(f.dirty && f.begin(Tick(16)));
  f.finish(Tick(16), true);
  REQUIRE(!f.dirty);
}
PORT(995) {
  FrameSchedule f;
  f.request({});
  REQUIRE(f.begin({}));
  f.request({});
  REQUIRE(!f.begin({}));
  f.finish({}, true);
  REQUIRE(f.begin(Tick(16)));
}
}  // namespace g4
