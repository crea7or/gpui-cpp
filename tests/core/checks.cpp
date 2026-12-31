#include <gpui/ui.h>

#include <cmath>
#include <fstream>
#include <iostream>
#include <span>
using namespace gpui;
#define REQUIRE(x) ((x) ? void() : throw std::runtime_error(#x))
int main(int argc, char** argv) try {
  const std::span args(argv, static_cast<size_t>(argc));
  REQUIRE(argc == 2);
  std::ifstream f(args[1]);
  int mode{};
  float width{};
  for (int row = 0; row < 30; ++row) {
    REQUIRE(f >> mode >> width);
    REQUIRE(mode >= 0 && mode <= 5 && width > 0 && std::isfinite(width));
    std::vector<Style> items;
    for (int i = 1; i <= 3; i++)
      items.push_back({mode == 1 ? .25f : 40.f,
                       10,
                       mode == 0 ? float(i) : 0,
                       mode == 4 ? 0.f : 1.f,
                       mode == 3 ? 30.f : 0.f,
                       mode == 1});
    auto flow = mode == 5 ? Flow::block : mode == 2 ? Flow::wrap : Flow::row;
    auto results = layout(width, flow, items);
    REQUIRE(results.size() == items.size());
    for (const auto& r : results) {
      float x{}, y{}, w{};
      REQUIRE(f >> x >> y >> w);
      REQUIRE(std::abs(x - r.x) < .001 && std::abs(y - r.y) < .001 && std::abs(w - r.w) < .001);
    }
  }
  REQUIRE((f >> std::ws).eof());
  Style limited{10, 10, 1};
  limited.maxWidth = 25;
  auto boxes = layout(100, Flow::row, {limited, Style{10, 10, 1}});
  REQUIRE(boxes[0].w == 25 && boxes[1].x == 25 && boxes[1].w == 75);
  App a, b;
  Entity<int> n(a, 0);
  auto weak = n.weak();
  int calls = 0;
  auto sub = n.observe(a, [&] {
    calls++;
  });
  n.update(a, [](int& v) {
    v++;
  });
  REQUIRE(!calls);
  a.pump();
  REQUIRE(calls == 1);
  try {
    n.update(a, [&](int&) {
      n.read(a, [](int) {});
    });
    REQUIRE(false);
  } catch (const std::logic_error&) {}
  try {
    n.read(b, [](int) {});
    REQUIRE(false);
  } catch (const std::logic_error&) {}
  n.read(a, [](int v) {
    REQUIRE(v == 1);
  });
  n.update(a, [](int&) {});
  sub.reset();
  a.pump();
  REQUIRE(calls == 1);
  a.defer(
      [&] {
        REQUIRE(!weak.lock());
        calls++;
      },
      Tick(5));
  n = {};
  a.pump();
  REQUIRE(calls == 1);
  a.pump(Tick(5));
  REQUIRE(calls == 2);
  Task task;
  for (int i = 0; i < 100; i++) {
    task.start(
        a,
        [](std::stop_token) {
          return 5;
        },
        [&](int value) {
          calls += value;
        });
    task.wait();
    task.cancel();
    a.pump();
    REQUIRE(calls == 2);
  }
  task.start(
      a,
      [](std::stop_token) {
        return 3;
      },
      [&](int value) {
        calls += value;
      });
  task.wait();
  a.pump();
  REQUIRE(calls == 5);
  Scene s;
  s.add({1, {0, 0, 20, 10}, "one"});
  s.add({2, {10, 0, 10, 10}, "two"});
  Window w;
  w.commit(s);
  w.dispatch({Kind::down, 15, 5});
  w.dispatch({Kind::cancel});
  REQUIRE(!w.dispatch({Kind::up, 15, 5}));
  w.dispatch({Kind::next});
  REQUIRE(w.dispatch({Kind::activate}) == 1);
  w.commit({});
  REQUIRE(!w.focus);
  Rows rows;
  for (int i = 0; i < 10000; i++)
    rows.append(i % 2 ? 30.f : 20.f);
  REQUIRE(rows.first(250000) == 10000 && rows.first(249999) == 9999 && rows.first(20) == 1);
  std::cout << "30 Taffy fixtures, runtime, dispatch and rows passed\n";
  return 0;
} catch (const std::exception& e) {
  std::cerr << e.what() << "\n";
  return 1;
}
