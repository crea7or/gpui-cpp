#include <gpui/scroll_view.h>

#include "suite.h"
namespace g4 {
static constexpr Rect area{0, 0, 100, 200};
static constexpr float itemHeight = 50, tallItem = 100;
static constexpr int stabilityIterations = 20, defaultRows = 10;
static constexpr Rect insetArea{10, 20, area.w, area.h};
static ScrollView viewport4() {
  ScrollView s;
  s.outer = area;
  constexpr int scrollRows = 30;
  s.reset(scrollRows, itemHeight);
  return s;
}
using Align = VirtualList::Align;
static ListViewport list(int n = defaultRows, float h = itemHeight) {
  ListViewport v;
  v.uniform(n, h, area.h);
  return v;
}
static Rect row(Id, float w) {
  return {0, 0, w, itemHeight};
}
PORT(181) {
  auto v = list();
  v.list.scroll = itemHeight;
  auto items = v.arrange(area);
  REQUIRE(items.size() == 4 && items.front().index == 1 && items.back().index == 4);
}
PORT(183) {
  auto v = list();
  v.list.seek(7, area.h, Align::center);
  REQUIRE(v.list.scroll == 275);
  v.uniform(3, itemHeight, area.h);
  REQUIRE(v.list.scroll == 0);
}
PORT(184) {
  {
    auto panel = viewport4();
    for (int i = 0; i < stabilityIterations; ++i) {
      panel.reveal(6, 10);
      auto items = panel.paint();
      REQUIRE(items.front().index == 6 && items.front().bounds.y + 10 == panel.inner().y);
    }
  }

  auto v = list();
  v.list.seek(5, area.h, Align::center);
  auto first = v.arrange(insetArea);
  for (int i = 0; i < stabilityIterations; i++) {
    v.list.seek(5, area.h, Align::center);
    REQUIRE(first.front().bounds == v.arrange(insetArea).front().bounds);
  }
}
PORT(185) {
  auto v = list(5, 300);
  v.list.reveal(2, area.h);
  REQUIRE(v.list.scroll == 600);
}
PORT(215) {
  auto v = list();
  v.pending = {{8, Align::start}};
  auto a = v.arrange(area);
  REQUIRE(a.front().index == 6 && !v.pending);
}
PORT(216) {
  auto v = list();
  v.scroll_by(500, area.h);
  REQUIRE(v.list.scroll == 300);
  v.scroll_by(-600, area.h);
  REQUIRE(v.list.scroll == 0);
}
PORT(217) {
  for (bool horizontal : {false, true}) {
    auto panel = viewport4();
    panel.outer.h = 100;
    panel.contentWidth = 300;
    panel.allowX = horizontal;
    panel.allowY = !horizontal;
    ScrollDelta pages{ScrollDelta::Unit::pages, {1, 1}};
    auto remainder = panel.scroll(pages.pixel_delta(16, {100, 100}));
    REQUIRE(remainder == (horizontal ? Point{0, 100} : Point{100, 0}));
    REQUIRE(panel.rows.horizontal == (horizontal ? 100 : 0));
    REQUIRE(panel.rows.list.scroll == (horizontal ? 0 : 100));
  }
  {
    auto panel = viewport4();
    panel.contentWidth = 150;
    panel.allowX = true;
    panel.allowY = false;
    auto rem = panel.scroll({15, 30});
    REQUIRE(rem.x == 0 && rem.y == 30 && panel.rows.horizontal == 15 && !panel.rows.list.scroll);
  }

  auto v = list();
  v.horizontal = 20;
  v.arrange(area);
  REQUIRE(!v.horizontal);
  v.overflowX = true;
  v.horizontal = 25;
  v.arrange(area, [](Id, float) {
    return Rect{0, 0, 130, 50};
  });
  REQUIRE(v.horizontal == 25);
}
PORT(219) {
  {
    auto panel = viewport4();
    auto outer = viewport4();
    panel.end();
    auto rest = panel.scroll({0, itemHeight});
    outer.scroll(rest);
    REQUIRE(outer.rows.list.scroll == 50);
  }

  auto v = list(), parent = list();
  v.scroll_to(300, area.h);
  auto before = v.list.scroll;
  v.scroll_by(itemHeight, area.h);
  parent.scroll_by(itemHeight - (v.list.scroll - before), area.h);
  REQUIRE(parent.list.scroll == 50);
}
PORT(220) {
  auto v = list();
  v.pending = {{8, Align::start}};
  v.horizontal = 30;
  v.overflowX = true;
  v.arrange(area, [](Id, float) {
    return Rect{0, 0, 150, 50};
  });
  REQUIRE(v.list.scroll == 300 && v.horizontal == 30);
}
PORT(223) {
  {
    auto panel = viewport4();
    panel.end();
    panel.rows.uniform(40, 75, area.h);
    auto items = panel.paint();
    REQUIRE(panel.rows.following() && items.back().index == 39);
  }

  auto v = list();
  v.follow_end(area.h);
  v.arrange(
      area,
      [](Id, float) {
        return Rect{0, 0, 100, 80};
      },
      true);
  REQUIRE(v.list.scroll == 600);
}
PORT(225) {
  auto v = list(defaultRows, tallItem);
  v.scroll_to(250, area.h);
  v.arrange(area);
  v.invalidate();
  v.reveal_child(3, 40, area.h);
  v.arrange(
      area,
      [](Id, float) {
        return Rect{0, 0, area.w, area.h};
      },
      true);
  REQUIRE(v.list.scroll == 440);
}
PORT(226) {
  {
    auto panel = viewport4();
    panel.end();
    panel.reveal(15, 20);
    auto a = panel.paint();
    REQUIRE(!panel.rows.following() && a.front().index == 15 && a.front().bounds.y == -20);
  }

  auto v = list();
  v.follow_end(area.h);
  v.pending = {{2, Align::start}};
  v.arrange(area);
  REQUIRE(!v.following());
}
PORT(227) {
  {
    auto panel = viewport4();
    panel.reveal(10, -40);
    REQUIRE(panel.paint().front().index == 9 && panel.paint().front().bounds.y == -10);
  }

  auto v = list();
  v.scroll_to(250, area.h);
  v.pending = {{2, Align::nearest}};
  REQUIRE(v.arrange(area).front().index == 1);
}
PORT(229) {
  {
    auto panel = viewport4();
    panel.paint();
    panel.reveal(6);
    panel.reset(3, itemHeight);
    panel.scroll({0, 20});
    REQUIRE(panel.paint().front().index == 0 && !panel.rows.list.scroll);
  }

  auto v = list();
  v.arrange(area, row);
  v.uniform(0, itemHeight, area.h);
  v.scroll_by(itemHeight, area.h);
  REQUIRE(v.arrange(area).empty() && !v.list.scroll);
}
PORT(230) {
  auto v = list();
  v.scroll_by(75, area.h);
  REQUIRE(v.list.anchor()->first == 2 && v.list.anchor()->second == 25);
  v.scroll_by(-100, area.h);
  v.scroll_by(0, area.h);
  REQUIRE(v.list.anchor()->first == 1 && !v.list.anchor()->second);
}
PORT(231) {
  auto v = list();
  v.scroll_by(1000, area.h);
  v.scroll_by(-itemHeight, area.h);
  REQUIRE(v.arrange(area).front().index == 5);
}
PORT(232) {
  auto v = list();
  v.follow_end(area.h);
  v.scroll_by(itemHeight, area.h);
  v.scroll_by(-1, area.h);
  v.arrange(area);
  REQUIRE(!v.following() && v.list.scroll == 299);
}
PORT(233) {
  Window w;
  Scene s;
  s.add(button());
  w.commit(s);
  Event e{Kind::wheel};
  e.scroll = Event::Scroll{10, 10, 0, 1, true};
  REQUIRE(!w.route(e, [](Id, Phase p, const Event&) {
    return p == Phase::target;
  }));
}
PORT(234) {
  auto v = list(5, 10);
  REQUIRE(!v.above(0).has_value() && !v.below(0).has_value());
}
static ListViewport query(float offset = 0, float height = 20) {
  auto v = list(5, 20);
  v.list.scroll = 40 + offset;
  v.arrange({0, 0, area.w, height});
  return v;
}
PORT(235) {
  auto v = query();
  REQUIRE(v.above(1) == true && v.below(1) == false);
}
PORT(236) {
  auto v = query();
  REQUIRE(v.above(2) == false && v.below(2) == false);
}
PORT(237) {
  auto v = query(20);
  REQUIRE(v.above(2) == true && v.below(2) == false);
}
PORT(238) {
  auto v = query();
  REQUIRE(v.above(3) == false && v.below(3) == true);
}
PORT(239) {
  auto v = query(0, 0);
  REQUIRE(v.above(1) == true && v.below(1) == false && v.above(3) == false && v.below(3) == true);
}
PORT(240) {
  {
    auto panel = viewport4();
    panel.paint();
    panel.end();
    REQUIRE(panel.rows.above(0) == true && panel.rows.below(29) == false);
  }

  auto v = list();
  v.arrange(area);
  v.follow_end(area.h);
  REQUIRE(v.above(0) == true && v.below(0) == false);
}
PORT(241) {
  auto v = list();
  int n = 0;
  auto m = [&](Id k, float w) {
    ++n;
    return row(k, w);
  };
  v.arrange(area, m, true);
  v.arrange(area, m, true);
  REQUIRE(n == 10);
  v.arrange({0, 0, 110, 200}, m, true);
  REQUIRE(n == 20);
}
PORT(242) {
  auto v = list();
  v.arrange(area, row);
  v.invalidate();
  v.arrange(area, [](Id, float) {
    return Rect{0, 0, 80, 40};
  });
  REQUIRE(v.arrange(area).size() == 5);
}
PORT(243) {
  auto v = list(defaultRows, tallItem);
  v.list.scroll = 540;
  v.list.remeasure(3, 150, area.h);
  REQUIRE(v.list.anchor()->first == 6 && v.list.anchor()->second == 40);
}
PORT(244) {
  {
    auto panel = viewport4();
    panel.reset(20, 100);
    panel.reveal(10, 40);
    auto items = panel.paint();
    REQUIRE(items[0].bounds.y == -40 && items[1].bounds.y == 60 && items[2].bounds.y == 160);
  }

  auto v = list();
  v.list.scroll = 220;
  v.arrange(
      area,
      [](Id, float) {
        return Rect{0, 0, 100, 60};
      },
      true);
  REQUIRE(v.list.anchor()->first == 5 && v.list.anchor()->second == 20);
}
PORT(246) {
  {
    auto panel = viewport4();
    panel.reset(10, 150);
    panel.rows.pending = {{8, Align::start}};
    panel.reveal(1, 80);
    auto items = panel.paint();
    REQUIRE(items.front().index == 1 && items.front().bounds.y == -80 && items.at(1).bounds.y == 70);
  }

  auto v = list();
  v.pending = {{2, Align::start}};
  v.pending = {{6, Align::start}};
  REQUIRE(v.arrange(area, row).front().index == 5);
}
PORT(249) {
  {
    auto panel = viewport4();
    panel.reveal(5, 35);
    panel.reset(20, itemHeight);
    auto items = panel.paint();
    REQUIRE(items[0].index == 0 && items[0].bounds.y == 0 && items[0].bounds.h == 50);
  }

  auto v = list();
  v.pending = {{5, Align::start}};
  v.scroll_to(0, area.h);
  v.uniform(defaultRows, itemHeight, area.h);
  REQUIRE(!v.arrange(area).front().index);
}
PORT(250) {
  auto v = list(12, tallItem);
  v.list.scroll = 540;
  v.reset({20, 21, 22, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, tallItem, area.h);
  auto a = v.arrange(area);
  REQUIRE(a.front().index == 8 && a.front().bounds.y == -40);
  v.reset({1, 2, 3}, tallItem, area.h);
  REQUIRE(!v.list.scroll);
}
PORT(251) {
  auto v = list();
  REQUIRE(v.arrange(area)[2].bounds.h == 50);
  REQUIRE(v.arrange({0, 0, 10, 200})[2].bounds.h == 50);
}
PORT(252) {
  {
    auto panel = viewport4();
    panel.rows.reset({1, 6, 7, 8, 2, 3}, itemHeight, area.h);
    REQUIRE(panel.rows.list.rows.offsets.back() == 300 && panel.paint().at(2).bounds.h == 50);
  }

  auto v = list();
  v.reset({1, 12, 2, 3}, itemHeight, area.h);
  REQUIRE(v.arrange(area)[1].bounds.h == 50);
}
PORT(253) {
  {
    auto panel = viewport4();
    panel.reset(0, itemHeight);
    REQUIRE(panel.paint().empty() && panel.rows.list.rows.offsets.back() == 0);
  }

  auto v = list();
  v.reset({1, 2}, 10, area.h);
  REQUIRE(v.arrange(area, row).front().bounds.h == 50);
}
PORT(254) {
  {
    auto panel = viewport4();
    panel.rows.pending = {{26, Align::start}};
    panel.reveal(3);
    auto items = panel.paint();
    REQUIRE(items.front().index == 3 && items.back().bounds.y + items.back().bounds.h == 200);
  }

  auto v = list();
  v.scroll_to(100, area.h);
  v.pending = {{10, Align::nearest}};
  v.arrange(area);
  REQUIRE(v.list.scroll == 300);
}
PORT(255) {
  auto v = list();
  v.list.scroll = 150;
  v.list.remeasure(1, 80, area.h);
  v.scroll_by(40, area.h);
  v.arrange(area);
  REQUIRE(v.list.scroll == 220);
}
PORT(256) {
  auto v = list();
  v.list.scroll = 145;
  v.list.remeasure(2, 15, area.h);
  REQUIRE(v.list.anchor()->first == 3 && v.list.anchor()->second < 15);
}
PORT(257) {
  auto v = list();
  v.follow_end(area.h);
  v.uniform(defaultRows, 80, area.h);
  REQUIRE(v.following() && v.list.anchor()->first == 8 && v.list.anchor()->second == 40);
}
PORT(258) {
  auto v = list();
  v.follow_end(area.h);
  v.pause_following();
  REQUIRE(!v.following());
  v.arrange(area);
  REQUIRE(v.following());
}
PORT(259) {
  auto v = list();
  v.follow_end(area.h);
  v.scroll_to(40, area.h);
  v.pause_following();
  v.arrange(area);
  REQUIRE(!v.following() && v.list.scroll == 40);
  v.scroll_to(300, area.h);
  REQUIRE(v.following());
}
PORT(260) {
  auto v = list();
  v.follow_end(area.h);
  v.scroll_by(-100, area.h);
  REQUIRE(!v.following());
}
PORT(261) {
  auto v = list();
  v.follow_end(area.h);
  v.scroll_to(40, area.h);
  REQUIRE(!v.following());
}
PORT(262) {
  auto v = list();
  v.follow_end(area.h);
  v.scroll_to(120, area.h);
  v.uniform(15, itemHeight, area.h);
  REQUIRE(v.list.scroll == 120 && !v.following());
}
PORT(263) {
  auto v = list();
  v.follow_end(area.h);
  REQUIRE(v.list.anchor()->first == 7 && !v.list.anchor()->second && v.following());
}
PORT(264) {
  auto v = list();
  v.bottom = true;
  v.follow_end(area.h);
  auto r = v.arrange(area);
  REQUIRE(v.list.scroll == 300 && r.back().bounds.y == 150);
}
PORT(265) {
  auto v = list();
  v.follow_end(area.h);
  v.scroll_by(-100, area.h);
  v.scroll_by(100, area.h);
  REQUIRE(v.following());
}
PORT(266) {
  {
    auto panel = viewport4();
    panel.end();
    panel.reveal(15);
    panel.rows.uniform(31, itemHeight, area.h);
    panel.paint();
    REQUIRE(!panel.rows.following());
  }

  auto v = list();
  v.follow_end(area.h);
  v.scroll_to(150, area.h);
  v.uniform(12, itemHeight, area.h);
  v.arrange(area);
  REQUIRE(!v.following());
}
PORT(267) {
  auto v = list();
  v.follow_end(area.h);
  v.scroll_to(25, area.h);
  v.scroll_to(300, area.h);
  REQUIRE(v.following());
}
PORT(268) {
  auto v = list();
  v.follow_end(area.h);
  v.scroll_to(100, area.h);
  v.uniform(12, itemHeight, area.h);
  v.scroll_to(400, area.h);
  v.uniform(13, itemHeight, area.h);
  REQUIRE(v.following() && v.list.scroll == 450);
}
PORT(269) {
  auto v = list();
  REQUIRE(v.arrange({12, 0, 76, 200})[0].bounds == Rect{12, 0, 76, 50});
}
PORT(270) {
  {
    auto panel = viewport4();
    panel.padding.left = panel.padding.right = 25;
    REQUIRE(panel.paint().front().bounds.w == 50 && panel.inner().w + 50 == 100);
  }

  auto v = list();
  v.overflowX = true;
  auto a = v.arrange({8, 0, 84, 200}, [](Id, float) {
    return Rect{0, 0, 150, 50};
  });
  REQUIRE(a[0].bounds.w + 16 == 166);
}
PORT(271) {
  {
    auto panel = viewport4();
    panel.padding.left = panel.padding.right = 8;
    panel.reveal(12);
    panel.reveal(0);
    REQUIRE(panel.paint().front().bounds == Rect{8, 0, 84, 50});
  }

  auto v = list();
  v.scroll_to(200, area.h);
  v.pending = {{1, Align::nearest}};
  REQUIRE(v.arrange({8, 0, 84, 200})[0].bounds == Rect{8, 0, 84, 50});
}
PORT(272) {
  auto v = list();
  int count = 0;
  auto f = [&](Id id, float w) {
    ++count;
    return row(id, w);
  };
  v.arrange(area, f);
  v.arrange({10, 0, 80, 200}, f);
  REQUIRE(count == 8);
}
PORT(273) {
  {
    auto panel = viewport4();
    panel.padding.left = panel.padding.right = 12;
    panel.border = 8;
    REQUIRE(panel.paint().front().bounds == Rect{20, 8, 60, 50});
  }

  auto v = list();
  auto a = v.arrange({12, 14, 76, 172});
  REQUIRE(a[0].bounds == Rect{12, 14, 76, 50});
}
PORT(274) {
  auto v = list(100);
  v.pending = {{98, Align::nearest}};
  REQUIRE(v.arrange(area, row).back().index == 97);
}
PORT(275) {
  auto v = list(100);
  v.scroll_to(3000, area.h);
  v.list.reveal(65, area.h);
  REQUIRE(v.list.scroll == 3100);
}
PORT(276) {
  auto v = list();
  v.list.scroll = 54;
  v.list.reveal(3, area.h);
  REQUIRE(v.list.scroll == 54);
}
PORT(277) {
  {
    auto panel = viewport4();
    panel.padding.top = panel.padding.bottom = 10;
    panel.reset(100, 90);
    panel.reveal(60);
    REQUIRE(panel.paint()[0].bounds == Rect{0, 10, 100, 90});
  }

  auto v = list();
  v.pending = {{8, Align::nearest}};
  auto a = v.arrange({0, 10, 100, 180});
  REQUIRE(a.back().bounds.y == 140);
}
PORT(278) {
  auto v = list();
  v.list.reveal(4, area.h);
  REQUIRE(v.arrange(area, row).back().index == 4);
}
PORT(279) {
  auto v = list();
  v.follow_end(area.h);
  v.pending = {{1, Align::nearest}};
  v.arrange(area);
  REQUIRE(!v.following() && !v.list.scroll);
}
PORT(301) {
  {
    auto panel = viewport4();
    panel.outer = {6, 10, 100, 64};
    panel.padding.top = 2;
    panel.padding.left = 3;
    panel.reset(10, 20);
    panel.reveal(2, 6);
    REQUIRE(panel.paint().front().bounds == Rect{9, 6, 97, 20});
  }

  auto v = list(20, 20);
  auto a = v.arrange({5, 12, 100, 64});
  REQUIRE(a[2].bounds == Rect{5, 52, 100, 20});
}
PORT(302) {
  UniformRows r(1000, 20, 100);
  r.seek(800, Align::start);
  REQUIRE(r.visible().front().first == 800);
}
PORT(303) {
  UniformRows r(100, 20, 100);
  r.seek(50, Align::nearest, 2);
  REQUIRE(r.visible().back().first == 52);
}
PORT(304) {
  UniformRows r(50, 20, 100);
  r.scroll_by(100);
  REQUIRE(r.visible().front().first == 5 && r.visible().size() == 5);
}
PORT(305) {
  {
    auto panel = viewport4();
    panel.flipped = true;
    panel.scroll({0, -100});
    panel.end();
    auto items = panel.paint();
    REQUIRE(items.back().index == 0 && items.back().bounds.y == 150);
  }

  auto v = list();
  v.bottom = true;
  v.follow_end(area.h);
  REQUIRE(v.arrange(area).back().index == 9);
}
PORT(306) {
  auto v = list();
  v.scroll_to(300, area.h);
  v.arrange({0, 0, 100, 450});
  REQUIRE(v.list.scroll == 50);
  v.uniform(2, itemHeight, 450);
  REQUIRE(!v.list.scroll);
}
PORT(307) {
  UniformRows r(100, 20, 100);
  r.seek(5);
  REQUIRE(r.position() == 20);
  r.seek(4);
  REQUIRE(r.position() == 20);
  r.seek(0);
  REQUIRE(!r.position());
}
PORT(308) {
  UniformRows r(1000000, 32, 400);
  for (auto i : {300000, 524288, 600000, 999970, 100000})
    for (auto step : {1., .25}) {
      r.set(i * 32.);
      r.scroll_by(step);
      REQUIRE(r.visible()[0].second == -step);
      for (double x = step; x < 64; x += step)
        r.scroll_by(step);
      REQUIRE(r.position() == i * 32. + 64 && r.visible()[0].first == size_t(i + 2));
    }
}
PORT(309) {
  UniformRows r(10000001, 24, 199);
  r.seek(9000001, Align::start);
  REQUIRE(r.visible().front().first == 9000001);
  r.seek(10000000, Align::end);
  REQUIRE(r.at_end() && r.visible()[0].first == 9999992 && r.visible()[0].second == -17);
  r.scroll_by(-1);
  REQUIRE(!r.at_end() && r.visible()[0].second == -16);
  r.scroll_by(2);
  REQUIRE(r.at_end());
}
PORT(310) {
  UniformRows r(10000000, 24, 200);
  r.set(216000064);
  auto items = r.visible();
  REQUIRE(items.size() == 9);
  for (size_t i = 0; i < 9; ++i)
    REQUIRE(items[i].first == 9000002 + i && items[i].second == -16.f + 24 * float(i));
}
}  // namespace g4
