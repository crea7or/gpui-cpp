#include <gpui/assets.h>
#include <gpui/font_tables.h>
#include <gpui/text_frames.h>

#include <array>

#include "suite.h"
namespace g4 {
PORT(25) {
  WindowsFont f("Segoe UI");
  int n = 0;
  auto token = f.observe_missing([&](char32_t cp) {
    REQUIRE(cp == 0x10ffff);
    ++n;
  });
  f.glyph(0x10ffff, 16, false);
  token.reset();
  f.glyph(0x10ffff, 16, false);
  REQUIRE(n == 1);
}
PORT(112) {
  WindowsFont digits("Segoe UI");
  for (char32_t ch : std::u32string_view(U"FPS 60.00 1% 0.1% 16.67ms 999999+"))
    REQUIRE(digits.glyph(ch, 14, false).index);

  WindowsFont f("Segoe UI");
  for (char32_t cp : std::u32string_view(U"0123456789FPS ms./-"))
    REQUIRE(f.glyph(cp, 14, false).index);
}
PORT(654) {
  std::string_view xml =
      R"(<svg xmlns="http://www.w3.org/2000/svg" width="100" height="50"><text y="25" font-family="Segoe UI">A</text></svg>)";
  auto resolve = [](auto&) {
    return std::make_shared<WindowsFont>("Segoe UI");
  };
  ParsedSvg one(xml, resolve), two(xml, resolve);
  REQUIRE(one.labels.at(0).face != two.labels.at(0).face);

  FontMeasurements fonts;
  auto id = fonts.resolve("Segoe UI");
  REQUIRE(fonts.resolve("Segoe UI") == id && fonts.catalog.size() == 1);

  ParsedSvg svg(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 80 25"></svg>)");
  auto f = std::make_shared<WindowsFont>("Segoe UI");
  svg.labels.push_back({L"Test", f, {0, 0, 80, 25}, 16, 0xffffff});
  REQUIRE(svg.render(80, 25)->bgra == svg.render(80, 25)->bgra);
}
PORT(656) {
  for (auto family : {GenericFont::sans, GenericFont::serif, GenericFont::monospace, GenericFont::emoji}) {
    auto name = generic_font(family);
    REQUIRE(!name.empty() && !WindowsFont(name).family().empty());
  }

  REQUIRE(generic_font(GenericFont::sans) == "Segoe UI" &&
          WindowsFont(generic_font(GenericFont::monospace)).info().monospaced);
}
PORT(658) {
  auto layout = windows_text()->shape("é😀אב", 120, true, 16);
  REQUIRE(layout->runs().size() >= 2 && layout->stops().at(1) == 3);

  ParsedSvg svg(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 90 25"></svg>)");
  svg.labels.push_back({L"é😀אב", std::make_shared<WindowsFont>("Segoe UI"), {0, 0, 90, 25}, 16, 0xffffff});
  auto image = svg.render(90, 25);
  REQUIRE(std::any_of(image->bgra.begin(), image->bgra.end(), [](auto c) {
    return c != 0;
  }));
}
PORT(665) {
  auto system = windows_text();
  TextFrames cache(*system);
  auto first = cache.get("one", 100);
  cache.finish();
  REQUIRE(first.layout == cache.get("one", 100).layout && cache.measurements == 1);
  cache.get("two", 100);
  REQUIRE(cache.measurements == 2 && first.layout->stops().back() == 3);

  auto f = windows_text();
  LayoutCache c(*f);
  auto x = c.shape("one", 100);
  REQUIRE(c.shape("one", 100) == x && c.shape("two", 100) != x);
}
PORT(669) {
  auto system = windows_text();
  TextFrames cache(*system);
  for (int i = 0; i < 5; ++i) {
    if (i == 2)
      cache.fonts_changed();
    cache.get("same", 50);
    cache.finish();
    REQUIRE(cache.measurements == (i < 2 ? 1u : 2u));
  }

  auto f = windows_text();
  LayoutCache c(*f);
  auto x = c.shape("one", 100);
  c.clear();
  REQUIRE(c.shape("one", 100) != x);
}
PORT(673) {
  FontCatalog c;
  std::array<std::string, 2> choices{{"Segoe UI", "Consolas"}};
  auto first = c.fallback('X', choices);
  REQUIRE(first && c.fallback('X', choices) == first && c.size() == 1);
}
PORT(674) {
  FontMeasurements fonts;
  auto id = fonts.resolve("Segoe UI");
  fonts.resolve("Segoe UI");
  REQUIRE(fonts.reverse.at(id.index) == "Segoe UI");
  fonts.fonts_changed();
  REQUIRE(fonts.reverse.empty());

  FontCatalog c;
  auto a = c.resolve("Segoe UI");
  c.resolve("Segoe UI", 700);
  REQUIRE(c.resolve("Segoe UI") == a);
}
PORT(675) {
  FontMeasurements cache;
  auto id = cache.resolve("Segoe UI");
  for (float size : {12.f, 14.f, 16.f, 12.f, 14.f})
    REQUIRE(cache.measure(id, size).ascent > 0);
  REQUIRE(cache.metrics.size() == 3 && cache.catalog.size() == 1);

  FontCatalog c;
  auto x = c.resolve("Segoe UI");
  auto a = c.get(x).metrics(16);
  REQUIRE(a.ascent == c.get(c.resolve("Segoe UI")).metrics(16).ascent && c.size() == 1);
}
PORT(676) {
  WrapperPool pool;
  pool.limit = 3;
  for (float size : {1.f, 2.f, 3.f, 1.f, 4.f})
    pool.put(pool.take(1, size));
  REQUIRE(pool.idle.size() == 3 && pool.idle.front().size == 3 && pool.idle.back().size == 4);

  auto f = windows_text();
  LayoutCache c(*f, 2);
  auto a = c.shape("a", 60);
  auto b = c.shape("a", 60, true, 22);
  c.shape("a", 60);
  c.shape("a", 60, true, 23);
  REQUIRE(a == c.shape("a", 60) && b != c.shape("a", 60, true, 22));
}
PORT(677) {
  WrapperPool pool;
  for (int i = 0; i < 100; ++i)
    pool.put(pool.take(1, float(i + 1)));
  REQUIRE(pool.idle.size() == pool.limit);

  auto f = windows_text();
  LayoutCache c(*f, 4);
  for (int i = 1; i <= 20; i++)
    c.shape("a", 100, true, float(i));
  REQUIRE(c.size() == 4);
}
PORT(680) {
  auto reports = std::make_shared<FontReports>();
  reports->report({"bad", false});
  std::weak_ptr<FontReports> sender = reports;
  reports.reset();
  REQUIRE(sender.expired());

  WindowsFont f("Segoe UI");
  auto token = f.observe_missing([](char32_t) {
    REQUIRE(false);
  });
  token.reset();
  f.glyph(0x10ffff, 16, false);
}
PORT(684) {
  WindowsFont colors("Segoe UI Emoji");
  REQUIRE(colors.color_glyph(0x1f600) && !colors.color_glyph('m'));

  WindowsFont emoji("Segoe UI Emoji");
  REQUIRE(emoji.info().color && emoji.color_glyph(0x1f600));
}
PORT(686) {
  std::vector<unsigned char> cbdt(33);
  cbdt[8] = 24;
  cbdt[9] = 137;
  cbdt[10] = 80;
  cbdt[11] = 78;
  cbdt[12] = 71;
  FontTable table{cbdt};
  REQUIRE(!table.bitmap17(0, 0) && table.bitmap17(0, 33) && !table.bitmap17(0, 32));

  WindowsFont colors("Segoe UI Emoji");
  REQUIRE(!colors.color_glyph(U' ') && colors.color_glyph(0x1f600));

  WindowsFont emoji("Segoe UI Emoji");
  REQUIRE(!emoji.color_glyph(0x10ffff));
}
PORT(690) {
  FontCatalog c;
  std::array<std::string, 2> choices{{"Segoe UI", "Consolas"}};
  auto mono = c.fallback('A', choices, FallbackClass::monospace);
  auto prop = c.fallback('A', choices, FallbackClass::proportional);
  REQUIRE(mono && prop && c.get(*mono).info().monospaced && !c.get(*prop).info().monospaced);
}
PORT(713) {
  auto system = windows_text();
  TextFrames cache(*system);
  auto text = std::make_shared<const std::string>("a long enough text to exceed small string optimization");
  auto entry = cache.get(text, 70);
  REQUIRE(entry.text->data() == text->data());

  auto f = windows_text();
  LayoutCache c(*f);
  auto a = c.shape("cache", 100);
  REQUIRE(a == c.shape(std::string("cache"), 100) && c.size() == 1);
}
PORT(714) {
  auto system = windows_text();
  TextFrames cache(*system);
  std::weak_ptr<TextLayout> saved = cache.get("retained", 100).layout;
  cache.get("other", 100);
  cache.finish();
  cache.get("retained", 100);
  cache.finish();
  REQUIRE(!saved.expired());
  cache.finish();
  REQUIRE(saved.expired());

  auto f = windows_text();
  LayoutCache c(*f);
  auto a = c.shape("held", 90);
  c.shape("other", 90);
  REQUIRE(c.shape("held", 90) == a);
}
PORT(729) {
  constexpr unsigned replaySeed = 729;
  std::mt19937 rng(replaySeed);
  for (int t = 0; t < 96; ++t) {
    std::string s;
    std::vector<float> widths;
    for (unsigned j = 0, n = 1 + rng() % 6; j < n; ++j) {
      if (j) {
        s += ' ';
        widths.push_back(1);
      }
      for (unsigned k = 0, m = 1 + rng() % 6; k < m; k++) {
        s += 'a';
        widths.push_back(float(1 + rng() % 12));
      }
    }
    for (unsigned w : {1u, 5u, 17u, 32u, 48u})
      for (size_t limit : {1u, 3u, 64u}) {
        std::vector<size_t> expected;
        size_t start = 0;
        while (start < s.size() && expected.size() + 1 < limit) {
          size_t fit = s.size();
          while (fit > start + 1 && std::accumulate(widths.begin() + static_cast<std::ptrdiff_t>(start),
                                                    widths.begin() + static_cast<std::ptrdiff_t>(fit),
                                                    0.f) > float(w))
            --fit;
          if (fit == s.size())
            break;
          auto p = s.rfind(' ', fit - 1);
          start = p != s.npos && p >= start ? p + 1 : fit;
          expected.push_back(start);
        }
        REQUIRE(word_breaks(s, widths, float(w), limit) == expected);
      }
  }

  auto system = windows_text();
  for (int count = 1; count <= 3; ++count) {
    std::string words = "aaa";
    for (int i = 1; i < count; ++i)
      words += " aaa";
    float limit = system->shape(words, 400, false)->bounds().w + 1;
    auto layout = system->shape("aaa aaa aaa aaa", limit, true);
    REQUIRE(layout->lines().size() >= 2 && layout->lines()[1].first == size_t(count * 4));
  }

  auto f = windows_text();
  auto w = f->shape("abc def", 200, false)->bounds().w;
  auto t = f->shape("abc def ghi", w + 1, true);
  REQUIRE(t->lines().size() == 2 && t->lines().back().first == 8);
}
PORT(744) {
  auto system = windows_text();
  TextFrames cache(*system);
  auto entry = cache.get("a bb c", 30);
  REQUIRE(!cache.plans_ready());
  auto plan = cache.plan(entry);
  cache.finish();
  REQUIRE(cache.plan(cache.get("a bb c", 100)) == plan);

  auto f = windows_text();
  LayoutCache c(*f);
  auto a = c.shape("first second", 40);
  auto b = c.shape("first second", 160);
  REQUIRE(a->lines().size() > b->lines().size() && c.shape("first second", 40) == a);
}
PORT(746) {
  WrapperPool pool;
  auto active = pool.take(1, 16);
  pool.put(pool.take(2, 14));
  pool.fonts_changed();
  pool.put(std::move(active));
  REQUIRE(pool.idle.empty());

  auto f = windows_text();
  LayoutCache c(*f);
  c.shape("before", 100);
  c.clear();
  REQUIRE(c.size() == 0);
}
PORT(747) {
  WrapperPool pool;
  pool.widthLimit = 2;
  auto live = pool.take(2, 14);
  for (char32_t cp : {U'a', U'b', U'c'})
    live.widths[cp] = 8;
  REQUIRE(live.widths.size() == 3);
  pool.put(std::move(live));
  REQUIRE(pool.idle.empty());

  auto f = windows_text();
  LayoutCache c(*f, 1);
  std::weak_ptr<const TextLayout> p = c.shape("old", 100);
  c.shape("new", 100);
  REQUIRE(p.expired());
}
PORT(951) {
  auto bytes = read_asset(G4_PIN "/../../assets/fonts/lilex/Lilex-Italic.ttf", 16777216);
  WindowsFont fallback(bytes);
  auto line = windows_text(fallback)->shape("\xee\x82\xb0\xee\x82\xb2", 200, false);
  size_t compared = 0;
  for (auto& run : line->runs())
    for (auto& glyph : run.glyphs) {
      REQUIRE(glyph.index && glyph.index == fallback.glyph(glyph.cluster == 0 ? 0xe0b0 : 0xe0b2, 16, false).index);
      ++compared;
    }
  REQUIRE(compared == 2);

  WindowsFont italic("Segoe UI", 400, true);
  auto shaped = windows_text(italic)->shape("x😀", 200, false);
  auto runs = shaped->runs();
  REQUIRE(!runs.empty() && runs.front().glyphs.front().index);

  WindowsFont f("Segoe UI", 400, true);
  REQUIRE(f.info().italic && f.glyph(U'A', 16, false).index);
}
PORT(952) {
  auto data = WindowsFont("Segoe UI").data();
  auto n = data.size();
  WindowsFont f(data);
  data.clear();
  data.shrink_to_fit();
  REQUIRE(f.data().size() == n && f.glyph('A', 12, false).index);
}
PORT(954) {
  FontCatalog fonts4;
  std::array<std::string, 2> names{{"Consolas", "Segoe UI"}};
  auto id = fonts4.fallback('W', names, FallbackClass::proportional);
  REQUIRE(id && fonts4.get(*id).family() == "Segoe UI");

  FontCatalog c;
  std::array<std::string, 3> fonts{{"MissingXYZ123", "Consolas", "Segoe UI"}};
  auto preferred = c.fallback('X', fonts);
  REQUIRE(preferred && c.get(*preferred).family() == "Consolas");
  auto second = c.fallback('X', std::span(fonts).subspan(2));
  REQUIRE(second && *second != *preferred);
}
PORT(958) {
  auto names = WindowsFont::families();
  auto wws = WindowsFont::families(false);
  REQUIRE(!names.empty());
  for (auto& name : names)
    if (std::find(wws.begin(), wws.end(), name) == wws.end())
      for (unsigned weight : {400u, 700u})
        REQUIRE(!WindowsFont(name, weight).family().empty());

  for (auto family : {"Segoe UI", "Consolas"})
    REQUIRE(WindowsFont(family).info().family == family);

  WindowsFont f("Segoe UI");
  REQUIRE(WindowsFont(f.family()).family() == f.family());
}
PORT(961) {
  auto times = windows_text(WindowsFont("Times New Roman"));
  auto glyphs = times->shape("ءٔ", 200, false, 16, true)->runs();
  REQUIRE(!glyphs.empty() && glyphs.front().glyphs.size() == 2);
  auto baseId = times->shape("ء", 200, false, 16, true)->runs().at(0).glyphs.at(0).index;
  auto pair = glyphs.front().glyphs;
  if (pair[0].index != baseId)
    std::swap(pair[0], pair[1]);
  REQUIRE(pair[0].index == baseId && pair[1].index != baseId && near(pair[1].x - pair[0].x, 1.0625, .1));

  auto system = windows_text();
  auto base = system->shape("ب", 100, false, 18, true);
  auto marked = system->shape("بَ", 100, false, 18, true);
  REQUIRE(near(base->bounds().w, marked->bounds().w, .1));

  auto f = windows_text();
  auto a = f->shape("بَ", 100, false, 18, true);
  REQUIRE(a->stops().front() == 0 && a->stops().back() == 4);
  for (auto& run : a->runs())
    for (auto& g : run.glyphs)
      REQUIRE(std::isfinite(g.x) && std::isfinite(g.y));
}
PORT(966) {
  WindowsFont f("Segoe UI Emoji");
  REQUIRE(f.color_glyph(0x1f600) && !f.color_glyph(U' '));
}
PORT(967) {
  WindowsFont face("Segoe UI Emoji");
  for (auto cp : {0x1f600, 0x1f603})
    REQUIRE(face.color_glyph(cp) && face.glyph(cp, 16, false).index);

  WindowsFont f("Segoe UI Emoji");
  auto s = windows_text(f);
  auto t = s->shape("😀", 90, false);
  REQUIRE(!t->runs().empty() && f.color_glyph(0x1f600));
}
}  // namespace g4
