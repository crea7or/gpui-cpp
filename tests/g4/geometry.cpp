#include <gpui/font_tables.h>
#include <gpui/render_contracts.h>
#include <gpui/text_frames.h>
#include <gpui/text_geometry.h>

#include <array>

#include "suite.h"
namespace g4 {
static constexpr int labelWidth = 240, unwrappedWidth = 20000;
struct Label {
  std::unique_ptr<TextSystem> fonts = windows_text();
  std::unique_ptr<TextLayout> text;
  explicit Label(std::string s = "abc", float width = labelWidth, float size = 16)
      : text(fonts->shape(s, width, true, size)) {}
};
PORT(287) {
  Label l;
  for (auto align : {TextAlign::center, TextAlign::trailing}) {
    RowGeometry g(*l.text, labelWidth, align);
    auto dx = g.origin(l.text->lines()[0]);
    REQUIRE(dx > 0 && !g.hit(dx - 1, 2) && g.hit(dx + 1, 2) == 0);
  }
}
PORT(679) {
  FontReports reports;
  reports.capacity = 2;
  for (auto s : {"a", "b", "c"})
    reports.report({s, false});
  REQUIRE(reports.reports.size() == 2 && reports.reports.front().grapheme == "b");
}
PORT(681) {
  FontReports reports;
  reports.report({"á", true});
  reports.report({"á", true});
  reports.report({"á", false});
  REQUIRE(reports.reports.size() == 2);
}
PORT(692) {
  auto parsed = feature_object(R"({"calt":false,"cal-":true,"ss01":2})");
  REQUIRE(feature_json(parsed) == R"({"calt":0,"ss01":2})");

  std::array<FontFeature, 3> input{{{"calt", 0}, {"ss01", 2}, {"abc", 3}}};
  auto good = valid_features(input);
  REQUIRE(good.size() == 2 && good[0].value == 0 && good[1].value == 2);

  std::array<FontFeature, 4> f{{{"liga"}, {"a b!"}, {"longer"}, {"ss01"}}};
  auto valid = valid_features(f);
  REQUIRE(valid.size() == 2 && valid[0].tag == "liga" && valid[1].tag == "ss01");
}
PORT(693) {
  Label sample;
  std::vector<Rect> seen;
  auto normal = draw_underlines(*sample.text, labelWidth, {0, 3}, 1);
  draw_underlines(*sample.text, labelWidth, {0, 3}, 1, [&](auto box) {
    seen.push_back(box);
  });
  REQUIRE(normal == seen && seen.size() == 1);

  Label l;
  auto r = RowGeometry(*l.text, labelWidth).underline({0, 3});
  REQUIRE(r.size() == 1 && near(r[0].w, l.text->bounds().w) && r[0].y > l.text->baseline());
}
PORT(695) {
  Label sample("abc def", 35);
  std::vector<Rect> seen;
  auto normal = draw_underlines(*sample.text, 35, {0, 7}, 1, [&](auto box) {
    seen.push_back(box);
  });
  REQUIRE(seen == normal && seen.size() == 2 && seen.front().y < seen.back().y);

  Label l("abc def", 35);
  auto r = RowGeometry(*l.text, 35).underline({0, 7});
  REQUIRE(r.size() == 2 && r[0].y < r[1].y);
}
PORT(696) {
  Label sample("abc\ndef\nghi", 120, 15.5f);
  auto boxes = draw_underlines(*sample.text, 120, {0, 11}, .5f);
  auto rows = sample.text->lines();
  for (size_t i = 0; i < boxes.size(); ++i)
    REQUIRE(near(boxes[i].y, rows.at(i).top + rows.at(i).baseline + .5));

  Label l("a\nb\nc", labelWidth, 15.5f);
  auto r = RowGeometry(*l.text, labelWidth).underline({0, 5}, .5f);
  auto lines = l.text->lines();
  REQUIRE(r.size() == 3);
  for (size_t i = 0; i < 3; i++)
    REQUIRE(near(r[i].y, lines[i].top + lines[i].baseline + .5));
}
PORT(697) {
  Label l("hello\nx");
  auto r = RowGeometry(*l.text, labelWidth, TextAlign::trailing).underline({0, 7});
  REQUIRE(r.size() == 2 && r[0].x < r[1].x && near(r[0].x + r[0].w, labelWidth) && near(r[1].x + r[1].w, labelWidth));
}
PORT(698) {
  Label l("אבג");
  RowGeometry g(*l.text, labelWidth);
  auto left = g.underline({4, 6});
  auto right = g.underline({0, 2});
  REQUIRE(left.at(0).x < right.at(0).x);
}
PORT(702) {
  Label l(std::string(1000, 'a'), unwrappedWidth);
  auto r = RowGeometry(*l.text, unwrappedWidth).underline({998, 999});
  REQUIRE(r.size() == 1 && near(r[0].x, l.text->caret(998).x, .1));
}
PORT(727) {
  Label l;
  RowGeometry g(*l.text, labelWidth, TextAlign::center);
  auto r = g.underline({0, 3})[0];
  REQUIRE(g.hit(r.x, 2) && !g.hit(r.x + r.w, 2));
}
PORT(730) {
  constexpr unsigned replaySeed = 730;
  std::mt19937 random(replaySeed);
  for (size_t count = 1; count <= 25; ++count)
    for (size_t cols = 1; cols <= 10; ++cols) {
      FlatRows rows{{}, cols, 0, .5f};
      for (size_t i = 0; i < count; ++i) {
        rows.order.push_back(rows.end);
        rows.end += 1 + random() % 2;
      }
      std::shuffle(rows.order.begin(), rows.order.end(), random);
      for (size_t i = 0; i < count; ++i) {
        auto [x, y] = rows.position(rows.order[i]).value();
        REQUIRE(rows.closest(x + 4, y + 1) == rows.order[i] &&
                rows.closest(x + 5, y + 1) == (i + 1 < count ? rows.order[i + 1] : rows.end));
      }
      REQUIRE(!rows.position(rows.end + 1));
    }

  Label sample("אבג\nabc");
  auto rows = sample.text->lines();
  REQUIRE(rows.size() == 2 && sample.text->caret(0).x > sample.text->caret(2).x);

  Label l("abc\nאבג");
  auto r = RowGeometry(*l.text, labelWidth).underline({0, 10});
  REQUIRE(r.size() >= 2 && r.front().y < r.back().y);
}
ShapedRun cells() {
  return {16, false, {{1, 0, 0, 0, 10}, {2, 1, 10, 0, 10}, {3, 2, 20, 0, 10}}, "Test"};
}
PORT(737) {
  auto r = cells();
  force_width(r, 10);
  REQUIRE(r.glyphs[0].x == 0 && r.glyphs[1].x == 10 && r.glyphs[2].x == 20);
}
PORT(741) {
  auto r = cells();
  r.glyphs[1].x = 11;
  r.glyphs[2].x = 21.5f;
  force_width(r, 10);
  REQUIRE(r.glyphs[1].x == 10 && r.glyphs[2].x == 20);
}
PORT(742) {
  auto r = cells();
  r.glyphs[1].advance = 0;
  r.glyphs[1].x = 3;
  force_width(r, 10);
  REQUIRE(r.glyphs[1].x == 3 && r.glyphs[2].x == 10);
}
PORT(775) {
  Label l;
  reject<std::invalid_argument>([&] {
    wrap_paragraph(*l.fonts, "x", 40, IndentAdjustment::extra, UINT_MAX);
  });
}
PORT(957) {
  auto r = merge_ranges({{10, 17}, {2, 5}, {4, 9}, {1, 2}, {10, 12}, {18, 20}});
  REQUIRE(r == std::vector<TextRange>{{1, 9}, {10, 17}, {18, 20}});
}
}  // namespace g4

namespace g4 {
PORT(197) {
  Scene scene;
  scene.add(button().accessibility_id("publish"));
  scene.prepare();
  REQUIRE(scene.nodes.at(0).automationId == "publish");
}
PORT(198) {
  Scene scene;
  scene.add(button().aria_disabled());
  scene.prepare();
  REQUIRE(scene.nodes.at(0).ariaDisabled && scene.nodes.at(0).hitTest);
}
PORT(200) {
  Scene scene;
  scene.add(button().position_in_set(2, 3));
  scene.prepare();
  auto& item = scene.nodes.at(0);
  REQUIRE(item.setPosition == 2 && item.setSize == 3);
  reject([&] {
    item.position_in_set(4, 3);
  });
}
}  // namespace g4

#include <gpui/motion.h>
namespace g4 {
PORT(339) {
  PredictedPan pan;
  float total = pan.sample(-12, -16, Tick(10));
  total += pan.sample(-24, -28, Tick(20));
  total += pan.release();
  REQUIRE(total == -24 && pan.displayed == -24);

  PredictedPan p;
  REQUIRE(p.sample(10, 14, Tick(10)) == 14 && p.release() == -4 && p.displayed == 10);
}
PORT(340) {
  PredictedPan pan;
  pan.sample(-10, -20, Tick(1));
  REQUIRE(pan.sample(-12, -14, Tick(2)) == 0 && pan.sample(-21, -32, Tick(3)) == -12);

  PredictedPan p;
  p.sample(10, 20, Tick(10));
  REQUIRE(p.sample(11, 15, Tick(20)) == 0 && p.sample(28, 32, Tick(30)) == 12);
}
PORT(341) {
  for (float speed : {30.f, 60.f, 120.f}) {
    PredictedPan pan;
    auto initial = pan.sample(-10, -20, Tick(1));
    auto remaining = pan.release(-speed);
    REQUIRE(remaining < 0 && near(initial + remaining, -10 - speed));
  }

  PredictedPan a, b;
  auto first = a.sample(10, 20, Tick(1)), second = b.sample(10, 10, Tick(1));
  float remaining = a.release(25);
  REQUIRE(remaining > 0 && near(first + remaining, second + b.release(25)));
}
PORT(350) {
  for (int i = 0; i <= 100; ++i) {
    double u = i / 100., v = 1 - u;
    double t = 3 * u * v * (.175 * v + .35 * u) + u * u * u;
    REQUIRE(near(fling_spline(float(t)), 3 * u * v * (.5 * v + u) + u * u * u, .001));
  }
}
PORT(351) {
  for (float decay : {3.f, 7.f}) {
    ScrollPhysics slow, fast;
    slow.position = fast.position = 1;
    slow.velocity = 500;
    fast.velocity = 1000;
    slow.drag = fast.drag = decay;
    for (int i = 0; i < 200; ++i) {
      auto previousPosition = fast.position;
      slow.advance(Tick(16), 10000);
      fast.advance(Tick(16), 10000);
      REQUIRE(fast.position >= previousPosition);
    }
    REQUIRE(fast.position > slow.position);
  }

  float previous = 0;
  for (int i = 0; i <= 100; ++i) {
    auto y = fling_spline(static_cast<float>(i) * .01f);
    REQUIRE(y >= previous && y <= 1);
    previous = y;
  }
  REQUIRE(near(previous, 1));
}
PORT(354) {
  PredictedPan pan;
  for (int i = 0; i < 6; ++i)
    pan.sample(-16.f * static_cast<float>(i), -16.f * static_cast<float>(i), Tick(16 * i));
  pan.sample(-200, -200, Tick(12));
  REQUIRE(near(pan.velocity, -1000));

  PredictedPan p;
  for (int i = 0; i <= 5; ++i)
    p.sample(static_cast<float>(i) * 16.f, static_cast<float>(i) * 16.f, Tick(16 * i));
  REQUIRE(near(p.velocity, 1000));
}
PORT(444) {
  PathBuilder square;
  square.move(100, 40).line(900, 40).line(900, 600).line(100, 600).close();
  auto corners = square.commands();
  auto grid = PathTiles::bin(corners[0].end.x, corners[0].end.y, corners[2].end.x, corners[2].end.y, 1.25f);
  REQUIRE(grid.visible({0, 0, 1200, 900}) == 9);

  auto tiles = PathTiles::bin(100, 40, 900, 600, 1.25f);
  REQUIRE(tiles.cols * tiles.rows == 9);
}
PORT(445) {
  constexpr int tileExtent = 20000;
  auto grid = PathTiles::bin(-tileExtent, -tileExtent, tileExtent, tileExtent, 1.5f);
  REQUIRE(!grid.visible({31000, 31000, 100, 100}) && grid.visible({-5, -5, 10, 10}) == 4);

  auto tiles = PathTiles::bin(-tileExtent, -tileExtent, tileExtent, tileExtent, 1.5f);
  auto n = tiles.visible({0, 0, 1280, 720});
  REQUIRE(tiles.cols * tiles.rows < 10000 && n > 0 && n < 20);
}
PORT(446) {
  float r = FLT_MAX / 4;
  REQUIRE(PathTiles::bin(-r, -r, r, r, 1).rows && !PathTiles::bin(-r, -r, r, r, 4).rows);
  r = FLT_MAX * .75f;
  REQUIRE(!PathTiles::bin(-r, -r, r, r, 1).rows);
}
PORT(617) {
  REQUIRE(spring_target(LogicalPixel{12}) == 12 && spring_output(LogicalPixel{12}, 14).value == 14 &&
          spring_target(12.f) == 12 && !spring_target(false) && spring_target(true) == 1);

  REQUIRE(spring_output(false, 0).value == 0 && spring_output(true, 1).value == 1);

  REQUIRE(spring_output(12.f, 14) == 14 && spring_output(true, 1.25f).value == 1.25f);
}
PORT(619) {
  auto c = Hsla{.9f, .5f, .5f, 1}.toward({.1f, 1, .75f, .5f}, .5f);
  REQUIRE((near(c.h, 0) || near(c.h, 1)) && near(c.s, .75) && near(c.l, .625) && near(c.a, .75));
}
PORT(622) {
  auto s = ramp({-.48f, 3, 0, 100, 16, 1}, 3, Tick(250));
  REQUIRE(near(s.position, .27) && near(s.velocity, 3));
}
PORT(624) {
  for (float d : {4.f, 20.f, 40.f}) {
    Spring s{-2, 4, 3, 100, d, 1};
    auto t = settle_time(s, .001f);
    for (int i = 0; i < 500; i += 7) {
      auto p = s;
      p.advance(t + Tick(i), 1e-10f);
      REQUIRE(p.settled(.001f));
    }
  }
}
PORT(625) {
  Spring s{1.125f, 1.25f, 1, 100, 2, 1};
  REQUIRE(s.settled(.125f));
  auto t = settle_time(s, .125f);
  REQUIRE(t.count() > 0);
  s.advance(t, 1e-10f);
  REQUIRE(s.settled(.125f));
}
}  // namespace g4
