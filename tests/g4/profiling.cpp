#include <gpui/layout_cache.h>
#include <gpui/profiling.h>
#include <gpui/scene_cache.h>

#include "cost.h"
#include "suite.h"
namespace g4 {
namespace profile_cases {
constexpr std::chrono::milliseconds measuredDelay{60};
constexpr int minimumMeasuredMs = 55;
constexpr Id pathCount = 4096;
constexpr int gpuSample = 4096;
using namespace gpui::profiling;
using K = gpui::profiling::Kind;
constexpr Trace::Stats drawSample{1, 120, gpuSample};
PORT(30) {
  Counter c;
  c.add(36);
  REQUIRE(c.per_iteration(4) == 9);
}
PORT(31) {
  Counter c;
  for (int i = 0; i < 8; ++i)
    c.add(3);
  REQUIRE(c.per_iteration(4) == 6);
}
PORT(32) {
  Trace run;
  {
    Trace::Scope scope(run);
    run.timed_task([] {
      std::this_thread::sleep_for(measuredDelay);
    });
  }
  REQUIRE(run.work.percentile(1) >= minimumMeasuredMs && run.log.size() == 1 && run.log.front().depth == 1);

  Trace t;
  Trace::Scope scope(t);
  t.append({0, 110, K::task});
  REQUIRE(t.work.percentile(1) == 110 && t.log.size() == 1);
}
PORT(33) {
  Trace run;
  run.timed_task([] {});
  REQUIRE(run.log.empty());
  {
    Trace::Scope scope(run);
    run.timed_task([] {});
  }
  REQUIRE(run.log.size() == 1 && run.work.values.size() == 1);

  Trace t;
  t.append({0, 200, K::task});
  Trace::Scope scope(t);
  t.append({200, 250, K::task});
  REQUIRE(t.work.percentile(1) == 50);
}
PORT(34) {
  Trace run;
  App app;
  app.defer([&] {
    run.timed_task([] {
      std::this_thread::sleep_for(measuredDelay);
    });
  });
  {
    Trace::Scope trial(run);
    app.pump();
  }
  REQUIRE(run.work.percentile(1) >= minimumMeasuredMs);

  Trace t;
  Trace::Scope scope(t);
  t.poll([&] {
    t.append({0, 100, K::task});
  });
  REQUIRE(t.work.percentile(1) == 100);
}
PORT(35) {
  Trace frames;
  frames.frame(0, 500, Trace::Stats{500, 999, 999});
  {
    Trace::Scope scope(frames);
    for (int i = 0; i < 5; ++i)
      frames.frame(500 + i, 501 + i, drawSample);
  }
  REQUIRE(frames.frameTimes.values.size() == 5 && frames.frameTimes.percentile(1) == 1 &&
          frames.vertices.percentile(1) == 120 && frames.gpu.percentile(1) == 4096);

  Trace t;
  t.append({0, 4, K::draw}, 9999);
  Trace::Scope scope(t);
  t.append({5, 10, K::draw}, gpuSample);
  REQUIRE(t.gpu.percentile(1) == 4096);
}
PORT(36) {
  Trace frames;
  frames.frame(0, 500, Trace::Stats{500, 600, 20000});
  bool closed = false;
  {
    Trace::Scope trial(frames);
    gpui::detail::ScopeExit guard{[&] {
      closed = !frames.gpu.values.empty();
    }};
    frames.frame(500, 501, drawSample);
  }
  REQUIRE(closed && frames.frameTimes.percentile(1) < 50 && frames.vertices.percentile(1) == 120 &&
          frames.gpu.percentile(1) == 4096);

  Trace t;
  {
    Trace::Scope scope(t);
    t.append({0, 4, K::draw}, gpuSample);
  }
  REQUIRE(t.gpu.values == std::vector<Time>{4096});
}
PORT(37) {
  Trace frames;
  {
    Trace::Scope trial(frames);
    frames.frame(0, 2, {});
  }
  REQUIRE(frames.vertices.values.empty() && frames.frameTimes.values.empty() && frames.gpu.values.empty() &&
          frames.work.values.size() == 1);

  Trace t;
  Trace::Scope scope(t);
  t.append({0, 4, K::draw});
  REQUIRE(t.gpu.values.empty() && t.work.values.size() == 1);
}
PORT(38) {
  App a;
  std::unique_ptr<int> output;
  a.defer([&] {
    output = std::make_unique<int>(42);
  });
  a.pump();
  REQUIRE(output && *output == 42);
}
PORT(113) {
  Overlay o;
  o.visible = true;
  for (int i = 1; i <= 100; ++i)
    o.record(i);
  REQUIRE(o.last == 100 && o.durations.percentile(.99) == 99 && o.durations.percentile(.9) == 90 &&
          o.durations.percentile(1) == 100 && o.label(3) == "FRAMES 100");
}
PORT(114) {
  Overlay o;
  o.visible = true;
  for (int i = 1; i <= 11; ++i)
    o.record(i);
  o.reset();
  REQUIRE(o.frames == 11 && o.durations.values.empty());
}
PORT(115) {
  Overlay o;
  for (int i = 0; i < 5; ++i) {
    o.visible = !o.visible;
    o.record(2);
  }
  REQUIRE(o.frames == 5 && o.durations.values.size() == 3);
}
PORT(116) {
  Overlay o;
  o.record(1);
  REQUIRE(o.label(3) == "FRAMES   1");
  o.frames = UINT64_MAX;
  o.record(1);
  REQUIRE(o.frames == UINT64_MAX && o.label(3) == "FRAMES LOTS");
}
PORT(117) {
  Overlay o;
  o.record(10);
  o.visible = true;
  REQUIRE(o.last == 10);
}
PORT(119) {
  for (auto [items, depth] : {std::pair{500u, 4u}, {500u, 12u}, {2000u, 12u}}) {
    auto tree = g4_cost::tree(items, depth);
    REQUIRE(tree.nodes.size() == items * (depth + 2) && tree.nodes.back().parent == tree.nodes.size() - 1);
  }
  Scene scene;
  for (Id i = 1; i <= 512; ++i)
    scene.add(button(i));
  for (int i = 0; i < 8; ++i) {
    scene.prepare();
    REQUIRE(scene.hit(1, 1) == 512);
  }
}
PORT(120) {
  std::vector<Id> ids(12);
  std::iota(ids.begin(), ids.end(), 7);
  ElementPath key(ids);
  REQUIRE(ElementPath::Hash{}(key) == ElementPath::hash_parts(ids));
  std::unordered_map<ElementPath, Id, ElementPath::Hash> map;
  for (Id i = 0; i < pathCount; ++i)
    map.emplace(ElementPath({1, 2, 3, i}), i);
  for (Id i = 0; i < pathCount; ++i)
    REQUIRE(map.at(ElementPath({1, 2, 3, i})) == i);
}
PORT(454) {
  Trace t;
  t.append({0, 1, K::task});
  REQUIRE(t.log.empty() && t.work.values.empty());
}
PORT(497) {
  Trace t;
  Trace::Scope scope(t);
  auto site = std::source_location::current();
  t.append({0, 7, K::blocking, 0, site});
  REQUIRE(t.log[0].kind == K::blocking && t.log[0].site.line() == site.line());
}
PORT(498) {
  Trace stats;
  Trace::Scope trial(stats);
  stats.append({0, 111, K::blocking});
  stats.append({112, 120, K::task});
  REQUIRE(stats.longest(false).at(0).kind == K::blocking && stats.longest(true).size() == 1 &&
          stats.longest(true)[0].kind == K::task);

  Trace t;
  Trace::Scope scope(t);
  t.append({10, 200, K::blocking});
  REQUIRE(t.work.values.size() == 1 && t.log.front().kind != K::task);
}
PORT(499) {
  Trace t;
  Trace::Scope scope(t);
  t.poll([&] {
    t.poll([&] {
      t.append({2, 3, K::task});
    });
    t.append({1, 4, K::task});
  });
  REQUIRE(t.log[0].depth == 2 && t.log[1].depth == 1 && !t.depth);
}
PORT(500) {
  WindowTiming turns;
  turns.present(0, 1, 2, 4, true, true, 0);
  turns.present(4, 5, 6, 7, true, true, 4, true);
  turns.present(7, 8, 9, 10, true, false, 7);
  turns.present(10, 11, 12, 13, true, true, 10);
  REQUIRE(turns.latencies.values == std::vector<Time>{4, 3} && turns.dirty.values.size() == 2 &&
          turns.presents.values.empty());

  WindowTiming t;
  t.present(0, 1, 2, 3, true, true, 0, true);
  t.present(3, 4, 5, 6, true, false, 3);
  REQUIRE(t.latencies.values.empty() && t.draws.values.size() == 2);
}
PORT(501) {
  Timeline t;
  t.record({1, 2, K::view});
  t.record({2, 4, K::view});
  REQUIRE(t.live.events.size() == 1 && t.live.events[0].start == 2);
}
PORT(502) {
  REQUIRE(WindowTiming::missed(0, 20, 40, 10) == 1 && WindowTiming::missed(20, 0, 40, 10) == 1);
}
PORT(503) {
  RefreshStats stats;
  stats.frame(16, 1, 16);
  stats.frame(16, 4, 33);
  stats.frame(8, 3, 16);
  stats.frame(0, 3, 55);
  auto before = stats.intervals;
  REQUIRE(before[16].drawn == 2 && before[16].late == 1 && before[16].onTime == 1 && before[16].missed == 2 &&
          before[8].missed == 1 && before[0].missed == 0);
  auto delta = stats.intervals.at(16).since(before.at(16));
  REQUIRE(!delta.drawn && !delta.late && !delta.onTime && delta.durations.values.empty());

  REQUIRE(WindowTiming::missed(0, 0, 16, 16) == 0 && WindowTiming::missed(0, 0, 16, 8) == 1);
}
PORT(504) {
  Trace t;
  t.append({0, 1, K::draw});
  {
    Trace::Scope s(t);
    t.append({1, 3, K::draw});
  }
  t.append({3, 5, K::draw});
  REQUIRE(t.log.size() == 1 && t.log[0].start == 1);
}
PORT(505) {
  WindowTiming t;
  t.present(0, 1, 2, 3, true, true);
  t.present(10, 11, 12, 13, true, true);
  REQUIRE(t.presents.values == std::vector<Time>{10});
}
PORT(506) {
  Trace t;
  Trace::Scope s(t);
  std::jthread worker([&] {
    t.append({0, 1, K::draw});
  });
  worker.join();
  t.append({1, 2, K::draw});
  REQUIRE(t.log.size() == 1 && t.log[0].start == 1);
}
PORT(507) {
  Trace t;
  {
    Trace::Scope s(t);
    t.append({0, 1, K::draw});
  }
  t.reset();
  REQUIRE(t.log.empty() && t.work.values.empty());
}
PORT(508) {
  WindowTiming t;
  for (int i = 0; i < 6; ++i)
    t.present(i, i, i, i + 1, i % 2 == 0, true);
  REQUIRE(t.presents.values == std::vector<Time>{2, 2});
}
PORT(509) {
  WindowTiming t;
  t.present(0, 1, 2, 3, true, true);
  t.present(64, 65, 66, 67, true, true);
  REQUIRE(t.presents.values.front() == 64);
}
PORT(510) {
  WindowTiming t;
  t.present(0, 1, 2, 3, true, true);
  t.present(3, 3, 3, 5, false, true);
  REQUIRE(t.presents.values.empty() && t.draws.values.size() == 1);
}
PORT(511) {
  WindowTiming t;
  for (int i = 1; i <= 5; ++i)
    t.present(i, i, i, i, true, true);
  REQUIRE(t.presents.values.size() == 4 && t.draws.values.empty());
}
PORT(512) {
  WindowTiming t;
  for (int i = 1; i <= 4; ++i)
    t.present(i, i, i, i, true, i != 2);
  REQUIRE(t.presents.values.size() == 1);
}
PORT(513) {
  WindowTiming t;
  t.present(5, 8, 10, 15, false, true);
  REQUIRE(t.dirty.values.front() == 10);
}
PORT(514) {
  WindowTiming t;
  t.present(0, 1, 41, 43, false, true);
  REQUIRE(t.draws.percentile(1) == 40);
}
PORT(515) {
  WindowTiming t;
  t.present(0, 5, 6, 10, false, true, 2);
  REQUIRE(t.latencies.values[0] == 8 && !t.dropped);
}
PORT(516) {
  WindowTiming t;
  t.present(0, 5, 9, 10, false, true, 7);
  REQUIRE(t.latencies.values.empty() && t.dropped == 1);
}
PORT(517) {
  Trace t;
  {
    Trace::Scope a(t);
    {
      Trace::Scope b(t);
      REQUIRE(t.scopes == 2);
    }
    REQUIRE(t.scopes == 1);
  }
  REQUIRE(!t.scopes);
}
PORT(518) {
  for (size_t lost : {0u, 1u}) {
    Snapshot s{{{10, 60, K::task}}, 60, "skip", lost};
    auto report = Incident::from(s, 8);
    REQUIRE(report.active == 50 && report.lost == lost &&
            report.json().find(R"("sealed_by":"frame_skipped")") != std::string::npos &&
            report.json().find(R"("dirty_to_present_ms":null)") != std::string::npos);
  }

  Timeline t;
  t.record({0, 150, K::task});
  t.skip(160);
  REQUIRE(t.sealed[0].incident(100, 16) && t.sealed[0].boundary == "skip");
}
PORT(519) {
  Timeline t;
  t.record({0, 0, K::signal});
  t.idle(500);
  REQUIRE(t.sealed.empty());
}
PORT(520) {
  Timeline frames;
  frames.request(1, 16);
  frames.record({2, 130, K::task});
  frames.present(1, 140);
  REQUIRE(frames.sealed.size() == 1 && frames.sealed.front().blocking(16).front().end == 130 && frames.pending.empty());

  Timeline t;
  t.request(1, 16);
  t.record({1, 120, K::task});
  t.present(1, 122);
  REQUIRE(t.sealed[0].boundary == "present" && t.sealed[0].incident(100, 16));
}
PORT(521) {
  Snapshot frame{{{150, 300, K::task}, {160, 165, K::input, 1}, {300, 320, K::draw}}, 320, "present", 0};
  auto r = Incident::from(frame, 1, 140);
  REQUIRE(r.dirty == 180 && r.elided == 2 && r.contributors.size() == 1 && r.contributors.front().start == 150 &&
          r.stall == 150 && r.json().find(R"("sealed_by":"presented")") != std::string::npos);

  Timeline t;
  t.request(1, 20);
  t.record({150, 300, K::draw});
  t.present(1, 320);
  REQUIRE(t.sealed.front().events[0].length() == 150 && t.sealed.front().end == 320);
}
PORT(522) {
  std::promise<void> tick;
  auto ready = tick.get_future();
  bool received = false;
  int flushes = 0;
  {
    Monitor monitor(
        [&](bool flush) {
          if (flush)
            ++flushes;
          else if (!received) {
            received = true;
            tick.set_value();
          }
        },
        std::chrono::milliseconds(10));
    REQUIRE(ready.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
    monitor.flush();
  }
  REQUIRE(flushes == 1);

  std::vector<bool> log;
  Detector d;
  d.start([&](bool flush) {
    log.push_back(flush);
  });
  d.poll(99);
  d.poll(100);
  d.stop();
  REQUIRE(log == std::vector<bool>{false, true});
}
PORT(523) {
  bool flush = false;
  {
    Detector d;
    d.start([&](bool f) {
      flush = f;
    });
  }
  REQUIRE(flush);
}
PORT(524) {
  Detector d;
  int flushes = 0;
  d.start([&](bool flush) {
    if (flush)
      ++flushes;
  });
  reject<std::logic_error>([&] {
    d.start([](bool) {});
  });
  d.stop();
  REQUIRE(flushes == 1);
}
PORT(525) {
  Snapshot idle{{{200, 260, K::task}}, 260, "idle", 0};
  auto report = Incident::from(idle, 8);
  REQUIRE(!report.dirty && report.start == 200 && report.active == 60 && report.stall == 60 && report.busy == 1 &&
          report.json().find(R"("sealed_by":"idle")") != std::string::npos);

  Timeline t;
  t.record({0, 20, K::task});
  t.idle(20);
  REQUIRE(t.sealed.at(0).busy() == 1 && t.sealed.at(0).boundary == "idle");
}
PORT(526) {
  Detector d;
  REQUIRE(!d.firstPresent);
  d.presented(100);
  REQUIRE(d.firstPresent == 100);
}
PORT(527) {
  Detector d;
  d.presented(80);
  d.presented(40);
  REQUIRE(d.firstPresent == 80);
}
PORT(528) {
  Snapshot active{{{0, 5, K::fold}, {10, 20, K::task}, {25, 35, K::fold}}, 30, {}, 0};
  REQUIRE(active.busy(20) == .5 && active.occupancy(20) == 5);

  Snapshot s{{{0, 10, K::fold}, {20, 30, K::task}}, 40, {}, 0};
  REQUIRE(s.busy(20) == .5);
}
PORT(529) {
  Timeline t;
  for (int i = 0; i < 20; ++i)
    t.record({i, i + 1, K::task});
  t.present(1, 24);
  REQUIRE(t.sealed.front().incident(100, 16));
}
PORT(530) {
  Snapshot s{{{0, 30, K::task}}, 40, {}, 1};
  REQUIRE(!s.incident(100, 16) && s.incident(30, 16));
}
PORT(531) {
  Snapshot s{{{0, 3, K::task}}, 150, {}, 0};
  REQUIRE(!s.incident(100, 16));
}
PORT(532) {
  Detector d;
  d.input = 5000;
  REQUIRE(d.active(64000) && !d.active(66000));
}
PORT(533) {
  Snapshot s{{{0, 10, K::task}, {10, 27, K::task}}, 30, {}, 0};
  REQUIRE(s.blocking(16).size() == 1);
}
PORT(534) {
  for (Time budget : {3, 8, 16}) {
    Snapshot frame{{{0, 9, K::draw}}, 9, "present", 0};
    REQUIRE(frame.incident(100, budget) == (budget < 9));
  }

  Snapshot s{{{0, 9, K::task}}, 10, {}, 0};
  REQUIRE(s.incident(100, 3) && !s.incident(100, 16));
}
PORT(535) {
  Snapshot nested{{{2, 18, K::draw, 1}, {0, 40, K::input}, {41, 45, K::task}}, 45, "idle", 0};
  auto r = Incident::from(nested, 8);
  REQUIRE(r.stall == 40 && r.contributors.at(0).kind == K::input && r.contributors.at(1).depth == 1 &&
          r.contributors.at(2).kind == K::task && r.json().find(R"("depth":1)") != std::string::npos);

  Snapshot s{{{5, 15, K::task, 2}, {0, 40, K::task, 1}}, 40, {}, 0};
  auto tasks = s.blocking(5);
  REQUIRE(tasks[0].depth == 1 && tasks[1].depth == 2 && s.occupancy() == 40);
}
PORT(536) {
  for (Time n : {15, 16, 17, 99, 100, 101}) {
    Snapshot s{{{0, n, K::task}}, 250, {}, 0};
    REQUIRE(s.incident(100, 16) == (n >= 100));
  }
}
PORT(537) {
  constexpr unsigned replaySeed = 537;
  std::mt19937 rng(replaySeed);
  for (int i = 0; i < 100; ++i) {
    Time start = rng() % 500;
    Snapshot s{{{start, start + 110, K::task}}, 700, {}, 0};
    REQUIRE(s.incident(100, 16) && s.blocking(16).front().start == start);
  }
}
PORT(538) {
  Timeline views;
  views.view(0, 50, 49);
  views.view(2, 48, 30);
  REQUIRE(views.live.events.size() == 1 && views.live.events.at(0).length() == 16);

  Timeline t;
  t.record({4, 24, K::view});
  REQUIRE(t.live.events[0].length() == 20);
}
PORT(539) {
  Timeline signal;
  signal.record({0, 0, K::signal});
  signal.record({5, 15, K::input});
  REQUIRE(signal.sealed.empty());
  signal.idle(15);
  auto report = Incident::from(signal.sealed.at(0), 8);
  REQUIRE(report.start == 5 && report.active == 10 && report.contributors.size() == 1 &&
          signal.sealed[0].occupancy() == 10);

  Timeline t;
  t.record({0, 5, K::signal});
  t.record({6, 9, K::task});
  t.idle(10);
  REQUIRE(t.sealed.front().occupancy() == 3);
}
PORT(540) {
  Timeline t;
  t.request(1, 20);
  t.record({0, 5, K::task});
  t.skip(6);
  t.idle(7);
  REQUIRE(t.sealed.size() == 1 && t.pending.contains(1));
}
PORT(541) {
  Timeline t;
  t.request(2, 20);
  t.idle(5);
  REQUIRE(t.sealed.empty());
}
PORT(542) {
  Timeline t;
  t.depth = 1;
  t.record({0, 20, K::draw});
  t.skip(10);
  REQUIRE(t.sealed.empty());
  t.present(1, 20);
  REQUIRE(t.sealed.front().occupancy() == 20);
}
PORT(543) {
  Timeline windows;
  bool shown = true;
  windows.wake([&] {
    return shown;
  });
  shown = false;
  REQUIRE(windows.visible);
  windows.wake([&] {
    return shown;
  });
  REQUIRE(!windows.visible);

  Timeline t;
  t.request(1, 50);
  t.visibility(false);
  REQUIRE(!t.visible && t.pending.empty());
}
PORT(544) {
  Timeline t;
  t.record({0, 1, K::task}, true);
  REQUIRE(!t.small && t.live.events.empty());
}
PORT(545) {
  Timeline t;
  t.record({0, 5000, K::task}, false, 4000);
  REQUIRE(t.live.events.empty());
}
PORT(546) {
  Timeline clock;
  clock.record({0, 10, K::task}, false, 1);
  clock.record({11, 12, K::signal}, true);
  clock.record({13, 14, K::signal}, true);
  REQUIRE(clock.transitions == 2 && clock.live.events.size() == 1);

  Timeline t;
  t.record({0, 50, K::task}, false, 1);
  REQUIRE(t.live.events.size() == 1);
}
PORT(547) {
  Timeline t;
  t.request(1, 99);
  t.record({0, 20, K::task}, true);
  REQUIRE(t.pending.empty());
}
PORT(548) {
  Timeline t;
  t.request(1, 16);
  t.record({0, 10, K::draw});
  t.idle(10);
  REQUIRE(t.sealed.empty());
  t.present(1, 11);
  REQUIRE(t.sealed[0].end == 11);
}
PORT(549) {
  Timeline t;
  t.record({0, 10, K::task});
  t.idle(10);
  REQUIRE(t.sealed.size() == 1 && t.sealed[0].end == 10);
}
PORT(550) {
  Timeline t;
  t.depth = 1;
  t.record({1, 4, K::input});
  t.idle(5);
  REQUIRE(t.sealed.empty());
  --t.depth;
  t.idle(7);
  REQUIRE(t.sealed[0].end == 7);
}
PORT(551) {
  Timeline t;
  t.runnable = true;
  t.record({0, 3, K::task});
  t.idle(3);
  t.runnable = false;
  t.record({3, 5, K::task});
  t.idle(5);
  REQUIRE(t.sealed.size() == 1 && t.sealed[0].events.size() == 2);
}
PORT(552) {
  Timeline t;
  t.request(1, 50);
  t.record({1, 6, K::task});
  t.idle(9);
  REQUIRE(t.sealed.empty());
  t.present(1, 13);
  REQUIRE(t.sealed.at(0).boundary == "present");
}
PORT(553) {
  Timeline t;
  t.request(1, 50);
  t.present(1, 8);
  REQUIRE(t.pending.empty());
}
PORT(554) {
  Timeline t;
  t.request(1, 16);
  t.record({0, 10, K::task});
  t.record({10, 40, K::draw});
  t.present(1, 45);
  REQUIRE(t.sealed.size() == 1 && t.sealed[0].events.size() == 2);
}
PORT(555) {
  Timeline t;
  t.request(1, 12);
  t.record({1, 5, K::task});
  t.idle(13);
  REQUIRE(t.sealed.size() == 1 && t.pending.empty());
}
PORT(556) {
  Timeline t;
  t.request(1, 50);
  t.pending.erase(1);
  t.record({1, 5, K::task});
  t.idle(5);
  REQUIRE(t.sealed.size() == 1);
}
PORT(557) {
  Timeline t;
  t.request(1, 50);
  t.request(2, 60);
  t.present(1, 10);
  t.record({10, 14, K::task});
  t.idle(15);
  REQUIRE(t.pending.contains(2) && t.sealed.empty());
}
PORT(558) {
  Timeline t;
  t.record({0, 1, K::task});
  t.record({1, 2, K::task});
  t.record({3, 5, K::input});
  REQUIRE(t.live.events.size() == 2 && t.live.events.at(0).end == 2);
}
PORT(559) {
  Timeline t;
  t.record({1, 2, K::task});
  t.request(1, 10);
  REQUIRE(!t.small && t.live.events[0].kind == K::fold);
}
PORT(560) {
  Timeline t;
  t.record({0, 1, K::task});
  t.idle(20);
  REQUIRE(t.sealed.empty());
}
PORT(561) {
  Timeline t;
  t.live.lost = 5;
  t.idle(1);
  t.record({2, 5, K::task});
  t.idle(6);
  REQUIRE(t.sealed[0].lost == 5 && t.sealed[1].lost == 0);
}
PORT(562) {
  Timeline t;
  t.live.lost = 2;
  t.idle(1);
  REQUIRE(t.sealed.size() == 1 && t.sealed[0].events.empty());
}
PORT(563) {
  Timeline t;
  t.capacity = 2;
  for (int i = 0; i < 7; ++i)
    t.record({i, i + 3, K::task});
  t.idle(10);
  REQUIRE(t.sealed[0].lost == 5);
}
PORT(564) {
  Journal j;
  size_t cursor = 0;
  for (int i = 0; i < 20; ++i)
    j.append({i, i + 1, K::task});
  auto batch = j.collect(cursor);
  REQUIRE(batch.events.size() == 20 && j.collect(cursor).events.empty());
  for (int i = 0; i < 20; ++i)
    REQUIRE(batch.events[i].start == i);
}
PORT(565) {
  Journal j(512);
  std::jthread w([&] {
    for (int i = 0; i < 512; ++i)
      j.append({i, i + 1, K::task});
  });
  size_t cursor = 0;
  auto first = j.collect(cursor);
  w.join();
  auto last = j.collect(cursor);
  REQUIRE(first.events.size() + last.events.size() == 512 && cursor == 512 && !last.lost);
}
PORT(566) {
  Journal j(8);
  size_t a = 0, b = 0;
  for (int i = 0; i < 100; ++i) {
    j.append({i, i + 1, K::task});
    REQUIRE(j.collect(a).events.at(0).start == i);
  }
  auto batch = j.collect(b);
  REQUIRE(batch.lost == 92 && batch.events.front().start == 92 && a == b);
}
PORT(567) {
  Timeline t;
  t.record({0, 4, K::draw});
  t.present(1, 100);
  t.present(1, 200);
  REQUIRE(t.sealed.size() == 1 && t.sealed[0].end == 100);
}
PORT(568) {
  constexpr unsigned replaySeed = 568;
  std::mt19937 random(replaySeed);
  for (int run = 0; run < 50; ++run) {
    Timeline batched;
    std::vector<size_t> expected;
    size_t tail = 0;
    Journal queue;
    size_t cursor = 0;
    for (int i = 0; i < 80; ++i) {
      bool end = random() % 5 == 0;
      queue.append({3 * i, 3 * i + 2, end ? K::skip : K::task});
      if (end) {
        if (tail)
          expected.push_back(tail);
        tail = 0;
      } else
        ++tail;
      if (i == 79 || random() % 4 == 0)
        for (auto& event : queue.collect(cursor).events) {
          if (event.kind == K::skip)
            batched.skip(event.end);
          else
            batched.record(event);
        }
    }
    REQUIRE(batched.live.events.size() == tail && batched.sealed.size() == expected.size());
    for (size_t i = 0; i < expected.size(); ++i)
      REQUIRE(batched.sealed[i].events.size() == expected[i]);
  }

  Journal j;
  size_t c = 0;
  std::vector<Time> output;
  for (int i = 1; i <= 100; ++i) {
    j.append({i - 1, i, K::task});
    if (i % 7 == 0 || i == 100)
      for (auto& e : j.collect(c).events)
        output.push_back(e.end);
  }
  for (int i = 0; i < 100; ++i)
    REQUIRE(output.at(i) == i + 1);
}
PORT(569) {
  constexpr unsigned replaySeed = 569;
  std::mt19937 rng(replaySeed);
  Snapshot s;
  s.end = 128;
  std::array<bool, 128> used{};
  for (int i = 0; i < 20; ++i) {
    int x = int(rng() % 120);
    s.events.push_back({x, x + 8, K::task});
    std::fill_n(used.begin() + x, 8, true);
    REQUIRE(s.occupancy() == std::count(used.begin(), used.end(), true));
  }
}
PORT(570) {
  Timeline turns;
  constexpr unsigned replaySeed = 570;
  std::mt19937 random(replaySeed);
  bool running = false;
  unsigned depth = 0;
  size_t seals = 0;
  bool pending = false;
  for (int i = 0; i < 500; ++i) {
    turns.record({3 * i, 3 * i + 2, K::task});
    switch (random() % 5) {
      case 0:
        running = !running;
        turns.runnable = running;
        break;
      case 1:
        pending = true;
        turns.request(1, 5000);
        break;
      case 2:
        pending = false;
        turns.present(1, 3 * i + 2);
        ++seals;
        continue;
      case 3:
        turns.depth = ++depth;
        break;
      case 4:
        if (depth)
          turns.depth = --depth;
        break;
    }
    turns.idle(3 * i + 2);
    if (!pending && !depth && !running)
      ++seals;
    REQUIRE(turns.sealed.size() == seals);
  }

  Timeline t;
  std::set<unsigned> model;
  std::mt19937 rng(replaySeed);
  for (int i = 0; i < 100; ++i) {
    unsigned id = rng() % 6;
    if (rng() % 2) {
      t.request(id, 200);
      model.insert(id);
    } else {
      t.present(id, i);
      model.erase(id);
    }
    REQUIRE(model.size() == t.pending.size());
  }
}
PORT(578) {
  SceneCache retained;
  constexpr unsigned replaySeed = 578;
  std::mt19937 random(replaySeed);
  std::array<unsigned, 32> colors{};
  unsigned work = 0;
  for (int frame = 0; frame < 64; ++frame) {
    auto changed = random() % colors.size();
    colors.at(changed) = random();
    retained.invalidate(changed + 1);
    for (unsigned i = 0; i < colors.size(); ++i) {
      auto scene = retained.draw(i + 1, {i + 1}, [&](Scene& target, auto&) {
        ++work;
        auto n = button(i + 1);
        n.color = colors.at(i);
        target.add(n);
      });
      REQUIRE(scene.nodes.front().color == colors.at(i));
    }
    retained.commit();
  }
  REQUIRE(work == 32 + 63);

  SceneCache cache;
  int calls = 0;
  for (int i = 0; i < 100; ++i) {
    if (i % 5 == 0)
      cache.invalidate(1);
    cache.draw(1, {1}, [&](auto& s, auto&) {
      ++calls;
      s.add(button());
    });
    cache.commit();
  }
  REQUIRE(calls == 20);
}
PORT(784) {
  Timeline journal;
  journal.frame_request(2, 4, 20);
  journal.no_render(2, 5);
  REQUIRE(journal.signals.size() == 2 && journal.signals[0].id == 2 && !journal.signals[0].skipped &&
          journal.signals[1].skipped && journal.signals[1].id == 2 && journal.signals[0].at < journal.signals[1].at &&
          journal.pending.empty());

  Timeline t;
  t.request(1, 16);
  t.record({0, 0, K::signal});
  t.record({2, 2, K::skip});
  t.skip(3);
  REQUIRE(t.sealed[0].events.at(0).kind == K::signal && t.sealed[0].events.at(1).kind == K::skip);
}
PORT(787) {
  WindowTiming window;
  window.present(0, 5, 6, 9, true, true, {});
  REQUIRE(window.latencies.values.empty());
  window.present(10, 11, 12, 13, true, true, 10);
  REQUIRE(window.latencies.values.size() == 1 && window.dirty.values.size() == 2);

  WindowTiming timing;
  timing.present(0, 20, 30, 35, false, true);
  REQUIRE(timing.latencies.values.empty() && timing.dirty.values.at(0) == 35);
}
}  // namespace profile_cases
}  // namespace g4
