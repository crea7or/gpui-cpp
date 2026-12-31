#include <gpui/text_frames.h>

#include "suite.h"
namespace g4 {
TextSystem& fonts() {
  static auto system = windows_text();
  return *system;
}
auto shape(std::string s, float w = 300) {
  return fonts().shape(s, w, true);
}
PORT(3) {
  TextClient c(fonts(), 300, "a😀z");
  c.select({1, 5});
  REQUIRE(c.length_utf16() == 4 && c.selected_utf16() == TextRange{1, 3} && c.selected_text() == "😀");
}
PORT(4) {
  TextClient c(fonts(), 300, "abcd");
  c.replace_and_mark(TextRange{2, 3}, "é😀x", {1, 3});
  REQUIRE(c.marked_utf16() == TextRange{2, 6} && c.selected_utf16() == TextRange{3, 5});
}
PORT(5) {
  TextClient c(fonts(), 20000, std::string(500, 'a'));
  REQUIRE(c.selection_bounds({0, 500}).size() == 1);
}
PORT(13) {
  auto shared = std::make_shared<SharedInput>();
  auto editor = shared;
  editor->type("hello");
  REQUIRE(shared->value == "hello" && shared->cursor == 5);

  TextClient c(fonts(), 100);
  c.commit("hi");
  c.commit("!");
  REQUIRE(c.text() == "hi!");
}
PORT(14) {
  TextClient a(fonts(), 100), b(fonts(), 100);
  a.commit("one");
  b.commit("two");
  REQUIRE(a.text() == "one" && b.text() == "two");
}
PORT(15) {
  SharedInput shared{"abcdefgh", 4};
  shared.replace("abc😀");
  REQUIRE(shared.cursor == 3);
  shared.replace("a");
  REQUIRE(shared.cursor == 1);

  TextClient c(fonts(), 100, "abcdefgh");
  c.select({8, 8});
  c.replace_utf16({0, 8}, "a");
  REQUIRE(c.selection() == TextRange{1, 1});
}
PORT(16) {
  TextClient c(fonts(), 200, "A😀B");
  c.select({5, 5});
  c.move_caret(false);
  REQUIRE(c.selection().first == 1);
  c.move_caret(true);
  REQUIRE(c.selection().first == 5);
}
PORT(288) {
  auto s = clamp_text(fonts(), "a\nb\nc", 100, 2);
  REQUIRE(shape(s, 100)->lines().size() == 2 && s.find("c") == s.npos);
}
PORT(289) {
  auto s = truncate_text(fonts(), "hello world", 50);
  REQUIRE(s.ends_with("…") && shape(s, 50)->lines().size() == 1);
}
PORT(291) {
  auto t = shape("é\n中\nz");
  auto l = t->lines();
  REQUIRE(l.size() == 3 && l[1].first == 3 && l[2].first == 7 && t->hit(0, l[1].top + 1) == 3);
}
PORT(292) {
  auto t = shape("مرحبا بالعالم", 36);
  auto l = t->lines();
  REQUIRE(l.size() > 1 && l.front().first == 0);
  for (size_t i = 1; i < l.size(); i++)
    REQUIRE(l[i].first == l[i - 1].next);
}
PORT(298) {
  auto a = shape("abc def", 40);
  auto b = shape("abc def", 40);
  REQUIRE(a->stops() == b->stops() && a->bounds().w == b->bounds().w && a->bounds().h == b->bounds().h);
}
PORT(628) {
  std::array<Highlight, 2> h{{{{0, 2}, true, {}, {}, {}, {}}, {{1, 3}, {}, true, {}, {}, {}}}};
  auto r = combine_highlights("abc", h);
  REQUIRE(r.size() == 3 && r[1].bold && r[1].italic && !r[0].italic && !r[2].bold);
}
PORT(629) {
  std::array<Highlight, 2> h{{{{0, 3}, true, {}, {}, {}, {}}, {{1, 2}, false, {}, {}, {}, {}}}};
  auto r = combine_highlights("abc", h);
  REQUIRE(r.size() == 3 && r[0].bold && !r[1].bold && r[2].bold);
}
PORT(715) {
  TextFrames cache(fonts());
  auto entry = cache.get("kept", 100);
  std::weak_ptr<TextLayout> dropped = entry.layout;
  cache.finish();
  cache.finish();
  REQUIRE(!dropped.expired() && entry.layout->stops().back() == 4);
  entry.layout.reset();
  REQUIRE(dropped.expired());

  auto a = shape("held");
  for (int i = 0; i < 12; i++)
    shape(std::to_string(i));
  REQUIRE(a->stops().back() == 4 && a->caret(4).x > 0);
}
PORT(716) {
  TextFrames cache(fonts());
  for (int i = 0; i < 15; ++i) {
    for (auto word : {"abc", "abc def", "x😀"}) {
      auto current = cache.get(word, float(40 + i % 2));
      auto fresh = fonts().shape(word, float(40 + i % 2), true, 16);
      REQUIRE(current.layout->stops() == fresh->stops() && current.layout->bounds() == fresh->bounds());
    }
    cache.finish();
  }

  for (auto s : {"hello", "a😀b", "سلام"})
    for (float w : {30.f, 120.f}) {
      auto a = shape(s, w);
      auto b = shape(s, w);
      REQUIRE(a->lines().size() == b->lines().size() && a->stops() == b->stops());
    }
}
PORT(718) {
  auto t = shape("abc");
  REQUIRE(t->hit(290, 1) == 3);
}
PORT(719) {
  auto t = shape("hello");
  auto c = t->caret(5);
  REQUIRE(t->hit(c.x, c.y + 1) == 5);
}
PORT(720) {
  auto t = shape("éb");
  REQUIRE(t->hit(.1f, 1) == 0 && t->stops()[1] == 3);
}
PORT(721) {
  auto t = shape("abcd efgh", 42);
  for (auto l : t->lines())
    REQUIRE(t->hit(0, l.top + 1) == l.first);
}
PORT(723) {
  auto t = shape("a\nb");
  auto y = t->lines()[1].top;
  REQUIRE(t->hit(0, y - .1f) == 0 && t->hit(0, y + .1f) == 2);
}
PORT(724) {
  auto lines = shape("ab\ncd");
  auto fragments = lines->selection(0, 5);
  REQUIRE(fragments.size() == 2 && lines->hit(0, lines->lines()[1].top) == 3);

  auto t = shape("hello\nworld");
  auto r = t->selection(1, 9);
  REQUIRE(r.size() == 2 && r.front().y < r.back().y);
}
PORT(725) {
  auto layout = shape("hello");
  for (auto i : layout->stops())
    REQUIRE(layout->hit(layout->caret(i).x, 1) == i);

  auto t = shape("abc");
  REQUIRE(near(t->bounds().w, t->caret(3).x, .1));
}
PORT(726) {
  auto t = shape("a abcdefghijklmnopqrstuvwxyz", 44);
  REQUIRE(t->lines().size() > 3 && t->bounds().w <= 44.1f);
}
PORT(728) {
  for (float size : {12.25f, 14.5f, 15.75f}) {
    auto layout = fonts().shape("a\nb\nc", 100, true, size);
    for (auto& row : layout->lines())
      REQUIRE(layout->hit(0, row.top) == row.first);
  }

  auto t = fonts().shape("a\nb", 99, true, 15.5f);
  float y = t->lines()[1].top;
  REQUIRE(t->hit(0, y) == 2);
}
void clusters(std::string unit, float w) {
  std::string text = unit + unit + unit + unit;
  auto t = shape(text, w);
  REQUIRE(t->lines().size() > 1);
  for (auto l : t->lines())
    REQUIRE(l.first % unit.size() == 0 && l.next % unit.size() == 0);
}
PORT(731) {
  clusters("é", 12);
}
PORT(732) {
  auto t = shape("a😀é");
  REQUIRE(t->stops() == std::vector<size_t>{0, 1, 5, 8});
}
PORT(733) {
  clusters("😀", 18);
}
PORT(734) {
  clusters("á̈", 14);
}
PORT(735) {
  auto t = fonts().shape("שלום עולם", 40, true, 16, true);
  auto r = t->runs();
  REQUIRE(t->lines().size() > 1 && std::any_of(r.begin(), r.end(), [](auto& x) {
            return x.rtl;
          }));
}
PORT(736) {
  clusters("é", 1);
}
PORT(738) {
  auto p = shape("x́");
  REQUIRE(fixed_cells("x́", *p, 8) == std::vector<float>{0, 0});

  auto t = shape("x́");
  REQUIRE(t->stops() == std::vector<size_t>{0, 3});
}
PORT(739) {
  auto p = shape("x́y");
  REQUIRE(fixed_cells("x́y", *p, 8) == std::vector<float>{0, 0, 8});

  auto t = shape("x́y");
  REQUIRE(t->caret(3).x > 0 && t->caret(4).x > t->caret(3).x);
}
PORT(740) {
  auto p = shape("x́̈z");
  REQUIRE(fixed_cells("x́̈z", *p, 8) == std::vector<float>{0, 0, 0, 8});

  auto t = shape("x́̈z");
  REQUIRE(t->stops() == std::vector<size_t>{0, 5, 6});
}
PORT(748) {
  StyledText styled{"x́ýź", {{0, 3, 16, true}, {3, 9, 16, false, true}}};
  auto label = shape(styled.text);
  constexpr std::array<float, 3> widths{10, 10, 10};
  auto result = styled.truncate(label->stops(), widths, 20, "…", 10, TruncateFrom::end);
  REQUIRE(result.text == "x́…" && result.runs.size() == 2 && result.runs[1].first == 3);

  auto s = truncate_text(fonts(), "éééééé", 38);
  REQUIRE(s.ends_with("…") && s.size() % 3 == 0);
}
PORT(749) {
  auto s = "hello world hello";
  auto r = wrap_paragraph(fonts(), s, 53);
  auto lines = shape(s, 53)->lines();
  REQUIRE(r.size() == lines.size());
  for (size_t i = 0; i < r.size(); i++)
    REQUIRE(r[i].first == lines[i].first);
}
void clamp_case(std::string input, float w, size_t n) {
  auto s = clamp_text(fonts(), input, w, n);
  REQUIRE(s.ends_with("…") && shape(s, w)->lines().size() == n);
}
PORT(750) {
  clamp_case("a\nhello world world world", 52, 2);
}
PORT(751) {
  clamp_case("this line wraps several times", 60, 2);
}
PORT(752) {
  REQUIRE(clamp_text(fonts(), "one\ntwo", 120, 1) == "one…");
}
PORT(753) {
  clusters("é", 4);
}
PORT(754) {
  auto w = shape("mm")->bounds().w;
  auto t = shape("mmmm", w + .01f);
  REQUIRE(t->lines().size() == 2 && t->lines()[1].first == 2);
}
PORT(756) {
  auto r = wrap_paragraph(fonts(), "one two three", 45);
  REQUIRE(r.size() == 3 && r.front().first == 0 && r.back().last == 13);
}
PORT(757) {
  auto r = wrap_paragraph(fonts(), "one two", 40);
  REQUIRE(r.size() == 2 && r.back().first == 4);
}
PORT(758) {
  auto s = truncate_text(fonts(), "😀😀😀😀", 43);
  REQUIRE(s.ends_with("…") && (s.size() - 3) % 4 == 0);
}
PORT(759) {
  auto s = clamp_text(fonts(), "😀😀😀😀😀😀", 35, 2);
  REQUIRE(s.ends_with("…") && (s.size() - 3) % 4 == 0);
}
PORT(760) {
  auto s = truncate_text(fonts(), "abcdefghijk", 48);
  REQUIRE(s.starts_with("a") && s.ends_with("…") && shape(s, 48)->lines().size() == 1);
}
PORT(761) {
  auto s = truncate_text(fonts(), "abcdefghijk", 48, TruncateFrom::start);
  REQUIRE(s.starts_with("…") && s.ends_with("k"));
}
PORT(765) {
  auto t = shape("abc def ghi", 40);
  REQUIRE(t->lines().size() == 3 && t->stops().back() == 11);
}
PORT(766) {
  for (auto input : {"one two three four five six", "aa bbbbbb cccccc dddddd eeee ffff"}) {
    auto result = clamp_text(fonts(), input, 58, 2);
    REQUIRE(result.ends_with("…"));
    REQUIRE(shape(result, 58)->lines().size() <= 2);
  }
}
PORT(767) {
  REQUIRE(clamp_text(fonts(), "abc", 100, 2) == "abc");
}
PORT(768) {
  clamp_case("a\nb\nc\nd", 100, 3);
}
PORT(769) {
  REQUIRE(clamp_text(fonts(), "a\n\nb\nc", 100, 3) == "a\n\nb…");
}
PORT(770) {
  REQUIRE(clamp_text(fonts(), "one\ntwo\nthree", 100, 2) == "one\ntwo…");
}
PORT(771) {
  REQUIRE(clamp_text(fonts(), "one\ntwo\n", 100, 2) == "one\ntwo…");
}
PORT(772) {
  auto s = truncate_text(fonts(), "abcdefghijk", 64, TruncateFrom::middle);
  REQUIRE(s.starts_with("a") && s.ends_with("k") && s.find("…") != s.npos);
}
PORT(773) {
  REQUIRE(clamp_text(fonts(), "a\n", 100, 1) == "a…");
}
PORT(774) {
  REQUIRE(clamp_text(fonts(), "a\n", 100, 2) == "a\n");
}
PORT(950) {
  EmptyLine line{{"éabc", {}, {}}};
  LineCursor cursor(line.line);
  REQUIRE(cursor.take_until(2).text == "é" && cursor.take_until(5).text == "abc" && line.x(2) == 0 &&
          line.closest(1) == 5);

  auto blank = shape("");
  REQUIRE(blank->hit(1, 1) == 0);

  auto t = shape("aé😀");
  REQUIRE(t->stops() == std::vector<size_t>{0, 1, 3, 7});
}
PORT(955) {
  FontCatalog catalog;
  std::vector<std::string> choices{"Segoe UI Emoji"};
  auto fallback = catalog.fallback(0x1f600, choices);
  REQUIRE(fallback && !catalog.fallback(0x1f600, {}));

  auto t = shape("😀");
  auto runs = t->runs();
  REQUIRE(!runs.empty() && !runs[0].glyphs.empty() && runs[0].glyphs.front().index != 0);
}
PORT(959) {
  auto t = shape("aéb");
  auto r = t->runs();
  std::vector<size_t> c;
  for (auto& run : r)
    for (auto& g : run.glyphs)
      c.push_back(g.cluster);
  REQUIRE(c == std::vector<size_t>{0, 1, 3});
}
PORT(962) {
  auto rtl = shape("אבג");
  auto runs = rtl->runs();
  REQUIRE(runs.front().rtl && near(rtl->caret(0).x, rtl->bounds().w, .5));

  auto t = shape("אבג");
  REQUIRE(t->caret(0).x > t->caret(2).x && t->caret(2).x > t->caret(4).x);
}
PORT(963) {
  auto t = shape("אבג");
  auto r = t->runs();
  REQUIRE(r.size() == 1 && r[0].rtl);
  for (auto& g : r[0].glyphs)
    REQUIRE(g.cluster < 6 && g.cluster % 2 == 0);
}
PORT(964) {
  TextClient c(fonts(), 200, "a😀א");
  REQUIRE(c.from_utf16({4, 4}).first == 7 && c.from_utf16({3, 3}).first == 5 && c.from_utf16({1, 1}).first == 1);
}
}  // namespace g4

namespace g4 {
PORT(1048) {
  TextClient input(fonts(), 300, "");
  input.replace_and_mark({}, "i", {1, 1});
  auto first = input.range_bounds({0, 1});
  input.replace_and_mark({}, "WW", {2, 2});
  auto second = input.range_bounds({0, 2});
  REQUIRE(input.marked_utf16() == TextRange{0, 2} && second.w > first.w);
  REQUIRE(input.caret().x > first.x + first.w);
}
PORT(1432) {
  auto text = shape("English שלום\nعربي English");
  bool rtl = false, ltr = false;
  for (auto& run : text->runs()) {
    rtl |= run.rtl;
    ltr |= !run.rtl;
  }
  REQUIRE(rtl && ltr && text->lines().size() == 2);
}
PORT(1434) {
  const std::string sample = "שלום\nabc";
  auto text = shape(sample);
  auto rows = text->lines();
  REQUIRE(rows.size() == 2 && rows.front().first == 0 && rows[1].first == sample.find('a'));
  REQUIRE(text->caret(rows[1].first).y > text->caret(0).y);
}
PORT(1436) {
  std::string content = "السلام عليكم ورحمة الله وبركاته";
  auto layout = shape(content, 65);
  auto rows = layout->lines();
  REQUIRE(rows.size() > 1);
  for (size_t i = 0; i < rows.size(); ++i) {
    REQUIRE(rows[i].first <= rows[i].last && rows[i].last <= content.size());
    if (i)
      REQUIRE(rows[i].first == rows[i - 1].next && rows[i].top > rows[i - 1].top);
  }
}
PORT(1438) {
  auto text = shape("\na\n");
  auto rows = text->lines();
  REQUIRE(rows.size() == 3 && rows.front().first == 0 && rows[1].first == 1 && rows.back().first == 3);
}
PORT(1439) {
  std::string value = "abc\nשלום\nعربي";
  auto text = shape(value);
  auto stops = text->stops();
  REQUIRE(stops.front() == 0 && stops.back() == value.size() && std::is_sorted(stops.begin(), stops.end()));
  float last = -1;
  for (auto pos : stops) {
    auto point = text->caret(pos);
    REQUIRE(point.y >= last);
    last = point.y;
  }
}
PORT(1445) {
  std::string value = "a\xcc\x81😀b";
  auto text = shape(value);
  REQUIRE(text->stops() == std::vector<size_t>{0, 3, 7, 8});
  for (auto pos : text->stops())
    REQUIRE(pos == value.size() || !is_utf8_continuation(value[pos]));
}
PORT(1446) {
  std::string value = "aשé😀";
  auto text = shape(value);
  auto runs = text->runs();
  REQUIRE(runs.size() > 1);
  for (auto& run : runs)
    for (auto& glyph : run.glyphs)
      REQUIRE(glyph.cluster < value.size() && !is_utf8_continuation(value[glyph.cluster]));
}
}  // namespace g4
