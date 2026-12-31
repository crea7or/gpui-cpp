#include <gpui/shaped_line.h>

#include "suite.h"
namespace g4 {
ShapedLine line6(bool rtl = false) {
  ShapedLine s{
      "abcdef", {{16, rtl, {}, "face"}}, {{0, 2, 16, true}, {2, 5, 16, false, true}, {5, 6, 16, false, false, true}}};
  for (unsigned i = 0; i < 6; i++)
    s.runs.back().glyphs.push_back({uint16_t(i + 10), rtl ? 5 - i : i, float(i) * 10, 1, 10});
  return s;
}
PORT(699) {
  auto l = line6();
  for (size_t i = 0; i <= 6; i++) {
    auto [a, b] = l.split_at(i);
    REQUIRE(a.text + b.text == l.text && a.width() + b.width() == 60 && a.runs.empty() == (i == 0) &&
            b.runs.empty() == (i == 6));
  }
}
ShapedLine fallback() {
  auto s = line6();
  auto& g = s.runs.front().glyphs;
  ShapedRun b{18, false, {g.begin() + 3, g.end()}, "other"};
  g.resize(3);
  s.runs.push_back(b);
  return s;
}
PORT(700) {
  auto l = fallback();
  auto [a, b] = l.split_at(2);
  auto [c, d] = b.split_at(2);
  REQUIRE(c.runs.size() == 2 && c.runs[1].glyphs[0].cluster == 1 && d.runs[0].glyphs[0].x == 0 &&
          a.width() + c.width() + d.width() == 60);
}
PORT(701) {
  auto [a, b] = line6().split_at(3);
  REQUIRE(a.styles.size() == 2 && b.styles.size() == 2 && a.styles.back().last == 3 && b.styles.front().italic &&
          b.styles.front().first == 0 && b.styles.front().last == 2);
}
PORT(704) {
  auto s = fallback();
  LineCursor c(s);
  c.take_until(3);
  auto part = c.take_until(6);
  auto& r = part.runs.at(0);
  REQUIRE(r.family == "other" && r.size == 18 && r.glyphs[0].index == 13 && r.glyphs[0].x == 0 && r.glyphs[0].y == 1);
}
PORT(705) {
  auto l = line6(true);
  for (size_t i = 0; i <= 6; i++) {
    auto [a, b] = l.split_at(i);
    REQUIRE(a.width() + b.width() == 60);
    for (auto* s : {&a, &b})
      if (!s->text.empty()) {
        auto& g = s->runs.at(0).glyphs;
        REQUIRE(g.size() == s->text.size() && g.front().cluster == g.size() - 1 && g.back().cluster == 0);
      }
  }
}
PORT(706) {
  auto s = line6();
  auto& g = s.runs[0].glyphs;
  std::swap(g[0].cluster, g[4].cluster);
  LineCursor c(s);
  auto p = c.take_until(3);
  auto& v = p.runs[0].glyphs;
  REQUIRE(v.size() == 3 && v[0].cluster == 1 && v[1].cluster == 2 && v[2].cluster == 0 && v[2].x == 20);
}
PORT(707) {
  auto s = line6();
  s.styles = {{0, 6, 16, true}};
  LineCursor c(s);
  for (auto n : {2, 4, 6}) {
    auto p = c.take_until(n);
    REQUIRE(p.styles.size() == 1 && p.styles[0].bold && p.styles[0].last == 2 && p.styles[0].first == 0);
  }
}
PORT(708) {
  auto l = line6();
  for (unsigned mask = 0; mask < 32; ++mask) {
    auto tail = l;
    LineCursor c(l);
    size_t start = 0;
    for (size_t i = 1; i <= 6; i++)
      if (i == 6 || (mask & (1u << i))) {
        auto [a, b] = tail.split_at(i - start);
        auto p = c.take_until(i);
        REQUIRE(a.text == p.text && a.width() == p.width() && a.styles == p.styles);
        tail = std::move(b);
        start = i;
      }
  }
}
PORT(709) {
  constexpr unsigned replaySeed = 709;
  std::mt19937 rng(replaySeed);
  for (int trial = 0; trial < 64; trial++) {
    auto l = line6();
    for (auto& g : l.runs[0].glyphs)
      g.cluster = rng() % 6;
    LineCursor c(l);
    for (size_t i = 0; i < 6; ++i) {
      auto p = c.take_until(i + 1);
      float width = 0;
      for (auto& g : l.runs[0].glyphs)
        if (g.cluster == i) {
          auto& glyph = p.runs.at(0).glyphs.at(size_t(width / 10));
          REQUIRE(glyph.index == g.index && glyph.cluster == 0 && glyph.x == width);
          width += 10;
        }
      REQUIRE(p.width() == width);
    }
  }
}
PORT(710) {
  auto l = line6();
  LineCursor c(l);
  REQUIRE(c.take_until(0).runs.empty());
  c.take_until(2);
  REQUIRE(c.take_until(2).width() == 0 && c.take_until(6).text == "cdef");
}
PORT(711) {
  ShapedLine l{"é", {}, {}};
  LineCursor c(l);
  reject([&] {
    c.take_until(1);
  });
  c.take_until(2);
  reject([&] {
    c.take_until(0);
  });
  reject([&] {
    c.take_until(3);
  });
}
PORT(717) {
  auto l = fallback();
  for (auto& r : l.runs)
    for (auto& g : r.glyphs)
      g.cluster %= 2;
  auto [a, b] = l.split_at(1);
  REQUIRE(a.runs.size() == 2 && b.runs.size() == 2 && a.runs[1].glyphs.front().index == 14 &&
          b.runs[0].glyphs.front().index == 11);
}
PORT(722) {
  auto l = line6(true).slice(0, 3);
  auto [a, b] = l.split_at(1);
  REQUIRE(a.width() == 10 && a.runs[0].glyphs[0].x == 0 && b.runs[0].glyphs[0].x == 0 && b.runs[0].glyphs[1].x == 10);
}
PORT(960) {
  auto l = line6(true);
  auto [a, b] = l.split_at(3);
  REQUIRE(a.runs[0].rtl && b.runs[0].rtl && a.runs[0].glyphs[0].index == 13 && b.runs[0].glyphs[0].index == 10);
}
StyledText styled() {
  return {"abcdefghijkl", {{0, 4, 16, true}, {4, 8, 16, false, true}, {8, 12, 16, false, false, true}}};
}
PORT(290) {
  auto line = styled();
  std::vector<size_t> stops(13);
  std::iota(stops.begin(), stops.end(), 0);
  std::vector<float> widths(12, 10);
  auto clamped = line.truncate(stops, widths, 70, "…", 10, TruncateFrom::end);
  REQUIRE(clamped.text == "abcdef…" && clamped.runs[0].bold && clamped.runs[1].italic && clamped.runs[1].last == 9);

  auto s = styled().replace({6, 12}, "…", TruncateFrom::end);
  REQUIRE(s.text == "abcdef…" && s.runs.back().italic && s.runs.back().last == 9);
}
static void truncation_cases(TruncateFrom direction) {
  bool end = direction == TruncateFrom::end;
  std::vector<size_t> stops(13);
  std::iota(stops.begin(), stops.end(), 0);
  std::vector<float> widths(12, 10);
  for (int n : {4, 6, 8}) {
    auto s = styled();
    if (n == 4)
      s.runs = {{0, 12, 16, true}};
    auto t = s.truncate(stops, widths, float((n + 1) * 10), "…", 10, direction);
    REQUIRE(t.text == (end ? s.text.substr(0, n) + "…" : "…" + s.text.substr(12 - n)));
    std::vector<size_t> lens;
    for (auto& r : t.runs)
      lens.push_back(r.last - r.first);
    std::vector<size_t> expected = n == 4   ? std::vector<size_t>{7}
                                   : n == 6 ? std::vector<size_t>{4, 5}
                                            : std::vector<size_t>{4, 4, 3};
    if (!end)
      std::reverse(expected.begin(), expected.end());
    REQUIRE(lens == expected);
  }
}
PORT(762) {
  truncation_cases(TruncateFrom::end);
  auto s = styled().replace({8, 12}, "…", TruncateFrom::end);
  REQUIRE(s.text == "abcdefgh…" && s.runs.size() == 3 && s.runs[2].strike && s.runs[2].last == 11);
}
PORT(763) {
  truncation_cases(TruncateFrom::start);
  auto s = styled().replace({0, 4}, "…", TruncateFrom::start);
  REQUIRE(s.text == "…efghijkl" && s.runs.size() == 3 && s.runs[0].bold && s.runs[1].first == 3);
}
PORT(764) {
  auto s = styled();
  auto a = s.replace({6, 12}, "…", TruncateFrom::end);
  REQUIRE(a.runs.size() == 2 && a.runs[1].italic && a.runs[1].last == 9);
  auto b = s.replace({0, 12}, "…", TruncateFrom::middle);
  REQUIRE(b.runs.size() == 1 && b.runs[0].bold && b.runs[0].last == 3);
}
}  // namespace g4
