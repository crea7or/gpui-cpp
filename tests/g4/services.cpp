#include <gpui/assets.h>
#include <gpui/font_tables.h>
#include <gpui/frame_policy.h>
#include <gpui/host_services.h>
#include <gpui/image_frames.h>
#include <gpui/render_contracts.h>
#include <gpui/scene_cache.h>
#include <gpui/session.h>
#include <gpui/shortcut_scope.h>
#include <gpui/text_frames.h>

#include "suite.h"
namespace g4 {
PORT(52) {
  TestShell shell;
  shell.open("my-file");
  shell.register_scheme("gpui-test-platform");
  REQUIRE(shell.opened.at(0).filename() == "my-file" && shell.schemes.at(0) == "gpui-test-platform");
}
PORT(155) {
  InputLayers overlays;
  int clicks = 0, scrolls = 0;
  Rect rect{0, 0, 80, 80};
  overlays.add({1, rect, [&] {
                  ++clicks;
                  return true;
                }});
  overlays.add({2,
                rect,
                [&] {
                  ++scrolls;
                  return true;
                },
                true});
  overlays.add({3, rect, [] {
                  return true;
                }});
  overlays.dispatch(40, 40);
  overlays.dispatch(40, 40, true);
  overlays.add({4,
                rect,
                [] {
                  return true;
                },
                true});
  overlays.dispatch(40, 40, true);
  REQUIRE(!clicks && scrolls == 1);

  InputLayers layers;
  int hits = 0;
  Rect r{0, 0, 8, 8};
  layers.add({1,
              r,
              [&] {
                ++hits;
                return true;
              },
              true});
  layers.add({2, r, [] {
                return true;
              }});
  layers.dispatch(1, 1);
  layers.dispatch(1, 1, true);
  layers.add({3,
              r,
              [] {
                return true;
              },
              true});
  layers.dispatch(1, 1, true);
  REQUIRE(hits == 1);
}
PORT(157) {
  FrameImages embedded;
  Rect area{0, 0, 10, 10};
  int loads = 0;
  auto loader = [&] {
    ++loads;
    return rasterize_svg(
        R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"><image href="data:image/gif;base64,R0lGODlhAQABAIAAAAAAAP///ywAAAAAAQABAAACAUwAOw==" width="10" height="10"/></svg>)svg",
        10,
        10);
  };
  auto first = embedded.paint(1, area, area, loader);
  embedded.end();
  embedded.begin();
  auto second = embedded.paint(1, area, area, loader);
  REQUIRE(first == second && loads == 1);

  FrameImages images;
  int count = 0;
  auto make = [&] {
    ++count;
    return rasterize_svg(
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1 1"><rect width="1" height="1" fill="red"/></svg>)",
        4,
        4);
  };
  Rect r{0, 0, 4, 4};
  auto a = images.paint(1, r, r, make);
  REQUIRE(a && images.paint(1, r, r, make) == a && count == 1);
}
PORT(173) {
  InputLayers l;
  l.add({1, {}, {}});
  REQUIRE(!l.size());
  l.add({2, {}, [] {
           return false;
         }});
  REQUIRE(l.size() == 1);
}
PORT(175) {
  InputLayers layers;
  std::vector<int> trace;
  layers.capture = [&](Id id) {
    trace.push_back(int(id));
    layers.clear();
  };
  for (int id : {1, 2})
    layers.add({Id(id), {0, 0, 20, 20}, [&, id] {
                  trace.push_back(-id);
                  return false;
                }});
  layers.dispatch(5, 5);
  REQUIRE(trace == std::vector<int>{1, 2, -2, -1});

  InputLayers l;
  std::vector<int> order;
  for (int n : {1, 2, 3})
    l.add({Id(n), {0, 0, 10, 10}, [&, n] {
             l.clear();
             order.push_back(n);
             return false;
           }});
  l.dispatch(1, 1);
  REQUIRE(order == std::vector<int>{3, 2, 1} && !l.size());
}
PORT(178) {
  InputLayers hover;
  hover.add({2, {0, 0, 30, 30}, [] {
               return true;
             }});
  for (int i = 0; i < 2; ++i) {
    hover.dispatch(3, 4);
    REQUIRE(hover.hovered == 2);
    hover.key();
    REQUIRE(!hover.hovered);
  }

  InputLayers l;
  l.add({1, {0, 0, 10, 10}, [] {
           return true;
         }});
  l.dispatch(1, 1);
  REQUIRE(l.hovered == 1);
  l.key();
  REQUIRE(!l.hovered);
}
PORT(194) {
  InputLayers l;
  int count = 0;
  l.add({1, {0, 0, 10, 10}, [&] {
           ++count;
           return false;
         }});
  l.dispatch(20, 20, false, true);
  l.prompting = true;
  l.dispatch(20, 20, false, true);
  REQUIRE(count == 1);
}
PORT(228) {
  ListViewport viewport;
  viewport.uniform(25, 50, 150);
  viewport.prepaint({0, 0, 100, 150});
  viewport.pending = {{15, VirtualList::Align::start}};
  auto frame = viewport.prepaint({0, 0, 100, 150});
  Scene scene;
  frame.decorate(scene, [](auto& s, auto& item) {
    s.add(button(item.key).position_in_set(int(item.index + 1), 25));
  });
  REQUIRE(scene.nodes.size() == 3 && scene.nodes.front().setPosition == 15 && scene.nodes.back().setPosition == 17);

  ListViewport v;
  v.uniform(20, 50, 100);
  auto draw = [&] {
    Scene s;
    v.prepaint({0, 0, 100, 100}).decorate(s, [](Scene& out, const ListViewport::Item& i) {
      out.add(button(i.index + 1).position_in_set(int(i.index + 1), 20));
    });
    return s;
  };
  auto first = draw();
  v.list.scroll = 200;
  auto next = draw();
  REQUIRE(first.nodes.front().setPosition == 1 && next.nodes.front().setPosition == 5 && next.nodes.size() == 2);
}
PORT(371) {
  ClipboardFormats f;
  f.preferences = {"png", "tiff"};
  f.add("jxl", {42});
  REQUIRE(f.preferred() == "jxl" && f.rank("tiff") == 1 && f.rank("png") < f.rank("jxl"));
}
PORT(372) {
  TextNotifications n;
  using C = TextNotifications::Change;
  n.focus(1, "text");
  n.focus(1, "text");
  n.focus(1, "url");
  n.focus(0);
  REQUIRE(n.log == std::vector<C>{C::gain, C::configuration, C::configuration, C::loss});
}
PORT(373) {
  TextNotifications n;
  using C = TextNotifications::Change;
  n.changed(1, C::content);
  REQUIRE(n.log.empty());
  n.focus(1);
  n.focus(2);
  n.log.clear();
  n.changed(1, C::selection);
  n.changed(2, C::content);
  REQUIRE(n.log == std::vector<C>{C::content});
}
PORT(682) {
  RasterCache<int, Rect> cache(128);
  for (int i = 0; i < 500; ++i) {
    cache.get(i, [] {
      return Rect{};
    });
    REQUIRE(cache.size() <= 128);
  }
  REQUIRE(cache.size() == 128);
}
PORT(683) {
  RasterCache<int, Rect> bounds(2);
  bounds.get(1, [] {
    return Rect{1, 1, 1, 1};
  });
  bounds.fonts_changed();
  REQUIRE(!bounds.size() && bounds.get(1, [] {
                                    return Rect{2, 2, 2, 2};
                                  }).x == 2);

  RasterCache<int, Rect> c(8);
  int calls = 0;
  auto fn = [&] {
    ++calls;
    return Rect{};
  };
  c.get(1, fn);
  c.get(1, fn);
  c.fonts_changed();
  c.get(1, fn);
  REQUIRE(calls == 2);
}
PORT(786) {
  PresentQueue q;
  int draws = 0;
  auto render = [&] {
    ++draws;
  };
  REQUIRE(!q.tick(render,
                  [] {
                    return false;
                  }) &&
          q.pending && q.submitted == 0);
  REQUIRE(q.tick(render,
                 [] {
                   return true;
                 }) &&
          q.submitted == 1 && draws == 1 && !q.pending);
}
PORT(817) {
  FileDrag empty;
  empty.start(1, {std::filesystem::path{}});
  REQUIRE(!empty.promote() && empty.paths.empty());

  FileDrag d;
  d.start(1, {"file.txt", "folder/file.png"});
  REQUIRE(d.paths.size() == 2 && d.paths[0].is_absolute() && d.paths[1].is_absolute());
}
PORT(818) {
  FileDrag drag;
  drag.start(9, {"test"});
  REQUIRE(drag.promote() && !drag.promote() && drag.finish() == 9 && !drag.finish() && drag.paths.empty());

  FileDrag d;
  d.start(7, {"file.txt"});
  REQUIRE(d.promote() && !d.promote() && d.finish() == 7 && !d.promoted);
}
PORT(819) {
  FileDrag drag;
  InputLayers keyboard;
  drag.start(2, {"sample.txt"});
  keyboard.key();
  REQUIRE(drag.promote() && drag.finish() == 2 && !drag.promoted);

  FileDrag d;
  InputLayers l;
  d.start(3, {"file.txt"});
  l.key();
  REQUIRE(d.promote() && d.paths.at(0).filename() == "file.txt");
}
PORT(822) {
  ActionStack back;
  int outer = 0, inner = 0;
  back.handlers.push_back([&] {
    ++outer;
    return false;
  });
  back.handlers.push_back([&] {
    ++inner;
    return false;
  });
  back.dispatch();
  REQUIRE(inner == 1 && !outer);

  InputLayers l;
  Id handled = 0;
  for (Id i : {1, 2})
    l.add({i, {0, 0, 10, 10}, [&, i] {
             handled = i;
             return true;
           }});
  REQUIRE(l.dispatch(3, 3) && handled == 2);
}
PORT(834) {
  REQUIRE(!ShadowGeometry::outer({0, 0, 0, 10}, 3) && !ShadowGeometry::outer({0, 0, 10, 0}, 3) &&
          ShadowGeometry::outer({0, 0, 1, 1}, 3)->w == 7);
}
PORT(835) {
  auto r = ShadowGeometry::hole({.2f, .1f, 5, 8}, 4, 2);
  REQUIRE(!r.w && !r.h && near(r.x, 2.5) && near(r.y, 4));
}
PORT(850) {
  LayoutRegistry registry;
  std::optional<LayoutId> node;
  SceneCache retained;
  int built = 0;
  auto build = [&](Scene& scene, auto&) {
    node = registry.insert(Layout{});
    ++built;
    registry.get(*node).compute(125);
    scene.add(button());
  };
  retained.draw(4, {4}, build);
  auto id = node->value;
  retained.commit();
  retained.draw(4, {4}, build);
  REQUIRE(node->value == id && registry.get(*node).bounds.w == 125 && built == 1);

  SceneCache c;
  int calls = 0;
  auto draw = [&](Scene& s, auto&) {
    ++calls;
    Layout l;
    l.compute(120);
    auto item = button();
    item.bounds.w = l.bounds.w;
    s.add(item);
  };
  auto a = c.draw(1, {1}, draw);
  c.commit();
  auto b = c.draw(1, {1}, draw);
  REQUIRE(calls == 1 && a.nodes.at(0).bounds == b.nodes.at(0).bounds);
}
PORT(852) {
  int calls = 0;
  std::weak_ptr<std::function<void()>> ping;

  SceneCache views;
  views.draw(1, {1}, [](Scene& s, auto&) {
    s.add(button());
  });
  views.commit();
  views.commit();
  REQUIRE(!views.size());

  SceneCache c;
  FrameImages f;
  Rect r{0, 0, 2, 2};
  int loads = 0;
  auto render = [&](Scene& s, auto& subscriptions) {
    auto action = std::make_shared<std::function<void()>>([&] {
      ++calls;
    });
    ping = action;
    subscriptions.push_back(action);
    auto b = button();
    b.image = f.paint(2, r, r, [&] {
      ++loads;
      return std::make_shared<Image>(1, 1, std::vector<unsigned char>{1, 1, 1, 255});
    });
    s.add(b);
  };
  c.draw(1, {1}, render);
  c.commit();
  REQUIRE(!ping.expired());
  (*ping.lock())();
  c.commit();
  REQUIRE(ping.expired() && calls == 1);
  f.end();
  REQUIRE(!f.contains(2) && !c.size());
  c.draw(1, {1}, render);
  REQUIRE(!ping.expired());
  (*ping.lock())();
  REQUIRE(calls == 2);
  REQUIRE(loads == 2);
}
PORT(858) {
  Scene tooltip;
  auto tipNode = button(10);
  tipNode.role = Role::label;
  tooltip.defer(tipNode, 5);
  auto overlay = button(11);
  overlay.parent = 10;
  tooltip.defer(overlay, 6);
  tooltip.prepare();
  REQUIRE(tooltip.hit(2, 2) == 11);

  Scene scene;
  auto tip = button();
  tip.role = Role::label;
  scene.defer(tip);
  scene.defer(button(2), 2);
  scene.prepare();
  REQUIRE(scene.nodes.size() == 2 && scene.nodes.back().id == 2);
}
PORT(939) {
  ClipboardFormats f;
  f.add("broken", {0});
  f.add("ok", {2, 3});
  f.provide_png([](auto& entry) {
    return entry.first == "ok" ? entry.second : ClipboardFormats::Data{};
  });
  REQUIRE(f.native.back().first == "image/png" && f.native.back().second == ClipboardFormats::Data{2, 3});
}
PORT(941) {
  ClipboardFormats f;
  f.add("image/png", {4, 5});
  f.provide_png([](auto&) {
    return ClipboardFormats::Data{9};
  });
  REQUIRE(f.native.size() == 1 && f.native[0].second == ClipboardFormats::Data{4, 5});
}
PORT(942) {
  ClipboardFormats f;
  f.add("image/png", {1});
  f.add("image/custom", {2});
  REQUIRE(f.preferred() == "image/png");
  f.preferences = {"image/custom"};
  REQUIRE(f.preferred() == "image/custom");
}
PORT(956) {
  FontSamples f;
  int n = 0;
  auto make = [&] {
    return float(++n);
  };
  REQUIRE(f.interval(1, 12, make) == 1 && f.interval(1, 12, make) == 1 && f.interval(2, 12, make) == 2 &&
          f.interval(1, 14, make) == 3);
}
PORT(965) {
  std::array<std::pair<std::string, std::string>, 2> names{{{"zh", "first"}, {"en", "second"}}};
  REQUIRE(FontSamples::name(names, "de") == "first" && FontSamples::name(names, "en") == "second");
}
}  // namespace g4

namespace g4 {
PORT(145) {
  Tween link{0, 1, Tick(1000), Ease::linear};
  AnimationChain a{{link, link}};
  a.step(Tick(1000));
  a.links.resize(1);
  REQUIRE(near(a.step(Tick(1250)), .25));
}
PORT(440) {
  REQUIRE(ContextTerm::parse("editor").covers(ContextTerm::parse("editor")) == true);
  REQUIRE(ContextTerm::parse("editor").covers(ContextTerm::parse("workspace")) == false);
  REQUIRE(ContextTerm::parse("editor").covers(ContextTerm::parse("editor && vim_mode")) == true);
  REQUIRE(ContextTerm::parse("editor").covers(ContextTerm::parse("mode == full && editor")) == true);
  REQUIRE(ContextTerm::parse("editor && mode == full").covers(ContextTerm::parse("editor")) == false);
  REQUIRE(ContextTerm::parse("editor").covers(ContextTerm::parse("something > editor")) == true);
  REQUIRE(ContextTerm::parse("editor").covers(ContextTerm::parse("editor > menu")) == false);
  REQUIRE(ContextTerm::parse("foo || bar || baz").covers(ContextTerm::parse("bar")) == true);
  REQUIRE(ContextTerm::parse("foo || bar || baz").covers(ContextTerm::parse("quux")) == false);

  REQUIRE(matches_context("editor", "editor") && !matches_context("editor", "workspace") &&
          matches_context("editor", "editor focused"));
}
PORT(443) {
  for (auto expression : {"(a > b) && c", "a || (b > c)", "a > b > c", "a > (b > c)"}) {
    auto term = ContextTerm::parse(expression);
    REQUIRE(term.display() == expression && ContextTerm::parse(term.display()) == term);
  }
  REQUIRE(ContextTerm::parse("(a > b) > c").display() == "a > b > c");
  for (auto s : {"a",
                 "a == b",
                 "a != b",
                 "a > b",
                 "!a",
                 "!(a && b)",
                 "!(a || b)",
                 "a && b && c",
                 "a || b || c",
                 "a || (b && c)",
                 "a && b == c && !(d > e) && f == g",
                 "a && (b || c) && d",
                 "a || (b && c) || d"}) {
    auto t = ContextTerm::parse(s);
    REQUIRE(t.display() == s && ContextTerm::parse(t.display()) == t);
  }

  Keymap map;
  map.bind("editor && focused", {{'A'}}, 5);
  REQUIRE(map.bindings.front().context == "editor && focused" &&
          matches_context(map.bindings.front().context, "editor focused"));
}
PORT(448) {
  auto balance = [](const PathBuilder& shape, PathStyle style) {
    std::map<std::pair<float, float>, int> net;
    for (auto& contour : path_contours(shape.commands(), style)) {
      for (size_t i = 1; i < contour.size(); ++i) {
        auto a = contour[i - 1], z = contour[i];
        ++net[{a.x, a.y}];
        --net[{z.x, z.y}];
      }
    }
    REQUIRE(!net.empty());
    for (auto entry : net)
      REQUIRE(entry.second == 0);
  };
  PathBuilder fill, stroke, dashed;
  fill.move(450.3f, 280.7f)
      .quadratic({450.3f, 230.7f}, {530.3f, 230.7f})
      .cubic({530.3f, 247.27f}, {543.73f, 260.7f}, {560.3f, 260.7f})
      .cubic({576.87f, 260.7f}, {590.3f, 247.27f}, {590.3f, 230.7f})
      .close();
  balance(fill, {});
  PathStyle pen;
  pen.stroke = 2;
  stroke.move(80.3f, 500.7f).cubic({900, 250}, {300, 50}, {700, 800});
  balance(stroke, pen);
  pen.stroke = 3;
  pen.dashes = {3, 4.f / 3};
  dashed.move(50.3f, 10.7f).cubic({72.39f, 10.7f}, {90.3f, 28.61f}, {90.3f, 50.7f});
  balance(dashed, pen);
  PathBuilder b;
  b.move(10, 10).quadratic({50, 0}, {90, 10}).line(50, 60).close();
  auto p = rasterize_path(b.commands(), 100, 80, 0xffffff, PathStyle{});
  REQUIRE(p && p->bgra[4 * (30 * 100 + 50) + 3] && p->bgra[3] == 0);
}
PORT(653) {
  WindowsFont face("Segoe UI");
  float expected = 0, actual = 0;
  for (auto ch : std::u32string_view(U"Hello world")) {
    expected += face.glyph(ch, 18, false).advance;
    actual += face.glyph(ch, 18, true).advance;
  }
  REQUIRE(near(expected, actual));

  WindowsFont f("Segoe UI");
  auto g = f.glyph(U'W', 24);
  auto m = f.glyph(U'W', 24, false);
  REQUIRE(g.coverage && near(g.advance, m.advance) && m.advance > 0);
}
PORT(655) {
  FontMeasurements faces;
  auto resolved = faces.resolve("GPUI unknown", 700, true);
  auto info4 = faces.catalog.get(resolved).info();
  REQUIRE(info4.weight == 700 && info4.italic);

  FontCatalog c;
  FontId id{};
  try {
    id = c.resolve("__missing_font__", 700, true);
  } catch (const std::invalid_argument&) {
    id = c.resolve("Segoe UI", 700, true);
  }
  auto info = c.get(id).info();
  REQUIRE(info.italic && info.weight == 700);
}
PORT(678) {
  WrapperPool pool;
  {
    std::shared_ptr<TextSystem> fonts4 = windows_text();
    auto wrapper = pool.take(1, 16);
    wrapper.widths['a'] = fonts4->shape("a", 100, false)->bounds().w;
    pool.put(std::move(wrapper));
  }
  REQUIRE(pool.idle.front().widths.at('a') > 0);

  std::shared_ptr<TextSystem> system = windows_text();
  std::weak_ptr<TextSystem> weak = system;
  auto layout = system->shape("wrap wrap", 20, true, 14);
  system.reset();
  REQUIRE(weak.expired() && layout->lines().size() > 1);
}
PORT(685) {
  auto data4 = read_asset(G4_PIN "/test_fonts/GpuiTestColorV1.ttf", 4194304);
  FontTable face{data4};
  auto palette = face.find(0x4350414c);
  auto color = face.find(0x434f4c52);
  auto glyph = WindowsFont(data4).glyph('A', 16, false).index;
  REQUIRE(!color.color(glyph, palette, false) && color.color(glyph, palette, true));

  GlyphLayers g;
  g.colors = {255};
  g.glyphs[1] = {true, {}, 0};
  g.glyphs[2] = {false, {}, 0};
  REQUIRE(g.color(1) && !g.color(2));
}
PORT(687) {
  std::vector<unsigned char> strike{0, 16, 0,   72,  0,   0,   0,   20,  0,   0,   0,   52, 0,   0,   0,   62,  0,  0,
                                    0, 72, 0,   0,   0,   0,   'p', 'n', 'g', ' ', 137, 80, 78,  71,  13,  10,  26, 10,
                                    0, 0,  0,   13,  73,  72,  68,  82,  0,   0,   0,   1,  0,   0,   0,   1,   0,  0,
                                    0, 0,  'd', 'u', 'p', 'e', 0,   0,   0,   0,   0,   0,  'd', 'u', 'p', 'e', 0,  2};
  FontTable table{strike};
  REQUIRE(table.sbix(0, 3) && table.sbix(1, 3) && !table.sbix(2, 3));

  GlyphLayers g;
  g.glyphs[1] = {false, 2, {}};
  g.glyphs[2] = {true, {}, {}};
  REQUIRE(g.color(1));
  g.glyphs[2].bitmapAlias = 1;
  REQUIRE(!g.color(1));
}
PORT(688) {
  auto data4 = read_asset(G4_PIN "/test_fonts/GpuiTestColor.ttf", 4194304);
  FontTable face{data4};
  auto palette = face.find(0x4350414c);
  auto color = face.find(0x434f4c52);
  auto glyph = WindowsFont(data4).glyph('A', 16, false).index;
  REQUIRE(color.color(glyph, palette, false) && !color.color(glyph, {}, false));

  GlyphLayers g;
  g.glyphs[1] = {true, {}, 0};
  g.glyphs[2] = {true, {}, {}};
  REQUIRE(!g.color(1) && !g.color(2, false) && g.color(2));
}
PORT(689) {
  auto data4 = read_asset(G4_PIN "/test_fonts/GpuiTestColor.ttf", 4194304);
  FontTable face{data4};
  auto palette = face.find(0x4350414c);
  auto color = face.find(0x434f4c52);
  auto glyph = WindowsFont(data4).glyph('A', 16, false).index;
  auto copy = std::vector<unsigned char>(palette.bytes.begin(), palette.bytes.end());
  REQUIRE(color.color(glyph, palette, false));
  for (size_t len : {size_t(0), size_t(12), copy.size() - 1})
    REQUIRE(!color.color(glyph, palette.slice(0, len), false));
  copy[12] = copy[13] = 255;
  REQUIRE(!color.color(glyph, FontTable{copy}, false));
  copy[2] = copy[3] = 0;
  REQUIRE(!FontTable{copy}.palette());

  GlyphLayers g;
  g.colors = {0};
  g.glyphs[1] = {true, {}, 0};
  g.glyphs[2] = {true, {}, 1};
  REQUIRE(!g.color(1) && !g.color(2));
}
PORT(694) {
  auto layout = windows_text()->shape(
      "a\xe2\x80\x8b"
      "b",
      100,
      false,
      14);
  auto boxes = draw_underlines(*layout, 100, {1, 4}, 1);
  REQUIRE(!boxes.empty() && boxes.front().w == 0);

  auto l = windows_text()->shape(
      "a\xe2\x80\x8b"
      "b",
      100,
      false,
      14);
  REQUIRE(near(l->caret(1).x, l->caret(4).x));
}
PORT(712) {
  std::vector<Rect> b(12000);
  reset_layout_buffer(b, 128);
  REQUIRE(b.empty() && b.capacity() >= 128 && b.capacity() <= 1024);
}
PORT(755) {
  auto emergency = windows_text()->shape("áb́ć", 1, true, 16);
  for (auto& row : emergency->lines())
    REQUIRE(row.first % 3 == 0);

  auto l = windows_text()->shape(
      "a\xcc\x81"
      "bc",
      3,
      true,
      18);
  REQUIRE(l->lines().size() >= 2 && std::find(l->stops().begin(), l->stops().end(), 1) == l->stops().end());
}
PORT(800) {
  TestHost host;
  auto original = host.open(std::make_shared<TestView>());
  host.advance({});
  auto nextWindow = host.open(std::make_shared<TestView>());
  REQUIRE(host.windows.size() == 1);
  host.advance({});
  REQUIRE(original->result && nextWindow->result && host.windows.size() == 2);

  TestHost h;
  auto first = std::make_shared<TestView>();
  auto r = h.open(first);
  h.advance({});
  std::shared_ptr<TestHost::Open> next;
  first->during = [&] {
    next = h.open(std::make_shared<TestView>());
  };
  first->render(1, 1, 0);
  REQUIRE(h.windows.size() == 1);
  h.advance({});
  REQUIRE(h.windows.size() == 2 && next->result && r->result);
}
PORT(801) {
  TestHost host;
  Rect active{};
  host.app.defer([&] {
    active = {10, 20, 300, 200};
  });
  Rect second{};
  host.app.defer([&] {
    second = cascade(active, {0, 0, 1000, 900});
  });
  host.advance({});
  REQUIRE(second == Rect{35, 45, 300, 200});

  REQUIRE(cascade({10, 20, 250, 150}, {0, 0, 900, 600}) == Rect{35, 45, 250, 150});
}
PORT(828) {
  for (float scale : {1.f, 1.5f, 2.f, 2.625f})
    for (float thickness : {.5f, 1.f, 3.f})
      REQUIRE(near(wave_amplitude(thickness, scale), .8f * thickness * scale));

  for (float scale : {1.f, 1.25f, 1.5f, 2.f})
    REQUIRE(near(wave_amplitude(2, scale) / scale, 1.6));
}
PORT(900) {
  NativeInput input;
  input.reserved.insert(3);
  input.activate(1);
  REQUIRE(!input.before(1, 2, false) && input.before(1, 3, false) && input.before(1, 2, true) &&
          !input.before(2, 3, false));
}
PORT(911) {
  NativeInput platform;
  platform.activate(1);
  platform.composing = true;
  platform.activate(1);
  REQUIRE(platform.composing);
  platform.activate(2);
  REQUIRE(!platform.composing && platform.focus == 2);

  NativeInput input;
  input.activate(1);
  input.composing = true;
  input.activate(2);
  REQUIRE(!input.composing);
}
PORT(953) {
  auto ttc = std::filesystem::path("C:/Windows") / "Fonts" / "cambria.ttc";
  if (std::filesystem::exists(ttc)) {
    auto blob = read_asset(ttc, 67108864);
    WindowsFont second(blob, 1);
    REQUIRE(second.face_index() == 1);
    auto backing = second.data();
    WindowsFont restored(backing, second.face_index());
    REQUIRE(restored.face_index() == 1 && restored.family() == second.family());
    reject([&] {
      WindowsFont invalid(blob, 9999);
    });
  } else {
    WindowsFont face("Segoe UI");
    auto blob = face.data();
    reject([&] {
      WindowsFont invalid(blob, 9999);
    });
  }

  WindowsFont f("Segoe UI");
  auto data = f.data();
  WindowsFont copy(data);
  REQUIRE(copy.family() == f.family() && copy.glyph(U'M', 16, false).index == f.glyph(U'M', 16, false).index);
}
}  // namespace g4
