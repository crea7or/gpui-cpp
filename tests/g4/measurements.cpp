#include <gpui/layout_cache.h>

#include "suite.h"
namespace g4 {
PORT(118) {
  std::vector<Id> ids(8, 1);
  ElementPath a(ids), b(ids);
  std::unordered_map<ElementPath, int, ElementPath::Hash> map;
  map[a] = 9;
  ids.back() = 2;
  REQUIRE(map.at(b) == 9 && !map.contains(ElementPath(ids)));
  ids.pop_back();
  REQUIRE(!map.contains(ElementPath(ids)));
}
PORT(211) {
  // Padding is a fraction of containing width, even for a different height.
  PaddedViewport p{125, 80, .02f};
  REQUIRE(p.top() == 2.5f);
  REQUIRE(p.overflow(77) == 0);
  REQUIRE(p.overflow(77.5f) == 0);
  REQUIRE(p.overflow(77.75f) == .25f);
  REQUIRE(p.overflow(80) == 2.5f);
}
PORT(212) {
  for (float height : {100.f, 300.f}) {
    PaddedViewport box{400, height, .1f};
    REQUIRE(box.overflow(height) == 40 && box.top() == 40);
  }

  PaddedViewport p{400, 200, .1f};
  REQUIRE(p.top() == 40 && p.overflow(200) == 40);
}
PORT(213) {
  PaddedViewport viewport{400, 200, .1f};
  REQUIRE(viewport.overflow(30 + 50 + 120) == 40 && viewport.overflow(4 * 50) == 40);

  ListViewport list;
  list.uniform(4, 50, 200);
  PaddedViewport p{400, 200, .1f};
  auto items = list.arrange({0, p.top(), 100, 200});
  REQUIRE(items.front().bounds.y == 40 && p.overflow(items.back().bounds.y + items.back().bounds.h - p.top()) == 40);
}
PORT(224) {
  RowMeasurements m(10, 100);
  m.scroll_to(0, 50);
  for (float h : {150.f, 300.f, 200.f}) {
    m.measure(0, h);
    REQUIRE(m.offset() == h / 2);
  }

  RowMeasurements a(4, 100);
  a.scroll_to(0, 50);
  a.measure(0, 200);
  REQUIRE(a.scroll() == 100);
}
PORT(245) {
  for (float estimate : {20.f, 150.f, 300.f}) {
    RowMeasurements rows(12, 100);
    rows.scroll_to(5, 40);
    rows.measure(5, estimate, false);
    rows.measure(5, 200);
    REQUIRE(rows.offset() == 80 && rows.scroll() == 580);
  }

  for (auto estimate : {80.f, 120.f}) {
    RowMeasurements a(8, 100);
    a.scroll_to(5, 25);
    a.measure(5, estimate, false);
    a.measure(5, 200);
    REQUIRE(a.offset() == 50 && a.scroll() == 550);
  }
}
PORT(247) {
  RowMeasurements rows(3, 100);
  rows.scroll_to(1, 80);
  rows.measure(1, 500, false);
  rows.measure(0, 150);
  rows.measure(1, 500);
  REQUIRE(rows.offset() == 400 && rows.scroll() == 550);

  RowMeasurements a(3, 100);
  a.scroll_to(1, 80);
  a.measure(0, 25, false);
  a.measure(1, 500);
  REQUIRE(a.offset() == 400 && a.scroll() == 425);
}
PORT(248) {
  RowMeasurements a(12, 100);
  std::vector<size_t> seen;
  a.overscan(2, [&](size_t i) -> std::optional<float> {
    seen.push_back(i);
    if (i == 3)
      return {};
    return 80.f;
  });
  REQUIRE(seen == std::vector<size_t>{2, 3});
}
PORT(662) {
  LeafMeasurements cache;
  std::vector<bool> measured;
  for (unsigned r : {1, 1, 1, 2, 2, 3}) {
    bool called = false;
    cache.get({7, 100, 16, r}, [&](auto) {
      called = true;
      return Metrics{20, 10};
    });
    measured.push_back(called);
  }
  REQUIRE(measured == std::vector<bool>{true, false, false, true, false, true});

  LeafMeasurements a;
  int calls = 0;
  auto read = [&](auto key) {
    ++calls;
    return Metrics{key.width, 0};
  };
  for (unsigned rev : {1, 1, 2, 2, 3})
    a.get({1, 30, 16, rev}, read);
  REQUIRE(calls == 3);
}
PORT(663) {
  LeafMeasurements cache;
  for (float rem : {16.f, 24.f, 16.f}) {
    auto metrics = cache.get({1, 100, rem, 1}, [](auto key) {
      return Metrics{key.rem * 3, key.rem};
    });
    REQUIRE(metrics.height == 3 * rem);
  }

  LeafMeasurements a;
  auto fn = [](auto k) {
    return Metrics{2 * k.rem, 0};
  };
  REQUIRE(a.get({1, 30, 12, 1}, fn).height == 24 && a.get({1, 30, 16, 1}, fn).height == 32);
}
PORT(667) {
  for (float scale : {1.f, 1.2f, 1.25f, 1.3f, 1.5f, 1.75f, 2.f})
    for (unsigned i = 1; i <= 4096; ++i) {
      auto limit = measurement_limit(i, scale);
      REQUIRE(std::ceil(limit * scale) == i && std::nextafter(limit, INFINITY) * scale > i);
    }
}
PORT(672) {
  REQUIRE(stroke_width(0, 2) == 0 && stroke_width(.4f, 2) == .5f && stroke_width(1, 2) == 1 && stroke_width(2, 2) == 2);

  REQUIRE(stroke_width(0, 1) == 0 && stroke_width(.4f, 1) == 1 && stroke_width(1.9f, 1) == 2);
}
PORT(743) {
  WrapCache<int> c;
  int count = 0;
  auto create = [&](auto) {
    return ++count;
  };
  REQUIRE(c.get({"x", 0.f, 1}, create) == 1 && c.get({"x", -0.f, 1}, create) == 1 && count == 1);
}
PORT(745) {
  WrapCache<size_t> c;
  auto create = [](auto k) {
    return k.maxLines;
  };
  REQUIRE(c.get({"a b", 10, 1}, create) == 1 && c.get({"a b", 10, 2}, create) == 2);
}
}  // namespace g4
