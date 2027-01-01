#include <span>

#include "../../src/timing.h"
#define NOMINMAX
#include <winsock2.h>

// Include Winsock 2 first to prevent windows.h from loading Winsock 1.
#include <windows.h>

// The following Windows SDK headers depend on windows.h.
#include <d3d11.h>
#include <gpui/collections.h>
#include <gpui/desktop.h>
#include <gpui/frame.h>
#include <gpui/graphics.h>
#include <gpui/layout.h>
#include <gpui/text.h>
#include <gpui/windows_graphics.h>
#include <wrl/client.h>

#include <array>
#include <cmath>
#include <iostream>
using namespace gpui;
namespace {
void expect(bool ok, const char* reason) {
  if (!ok)
    throw std::runtime_error(reason);
}
template <class F>
void invalid(F f) {
  try {
    f();
  } catch (const std::invalid_argument&) {
    return;
  }
  throw std::runtime_error("invalid input accepted");
}
void core() {
  App app;
  int order = 0;
  app.when_idle([&] {
    expect(order == 1, "idle ordering");
    ++order;
  });
  app.defer([&] {
    ++order;
  });
  app.pump();
  expect(order == 2, "idle delivery");
  app.set_global(42);
  expect(app.has_global<int>() && app.global<int>() == 42 && app.remove_global<int>(), "application state");
  auto weak = [&] {
    auto slot = Entity<int>::reserve(app);
    auto id = slot.id();
    Entity<int> v(app, std::move(slot), 2);
    expect(v.id() == id, "reservation identity");
    AnyEntity a(v);
    auto w = a.downgrade();
    expect(w.lock<int>().id() == v.id() && !w.lock<float>() && app.live_entities() == 1, "type erased handle");
    return w;
  }();
  expect(!weak.lock<int>() && !app.live_entities(), "weak release");
  PriorityChannel<int> q;
  q.send(1);
  q.send(2, 1);
  q.send(3, 1);
  q.close();
  expect(q.receive() == 2 && q.receive() == 3 && q.receive() == 1 && !q.receive() && !q.send(4), "priority and close");
  DedicatedExecutor worker;
  Dispatcher d(app);
  bool posted = false;
  expect(worker
             .submit([&] {
               return !app.is_main_thread() && d.post(
                                                   [&] {
                                                     posted = true;
                                                   },
                                                   Tick(4));
             })
             .get(),
         "cross thread post");
  app.pump(Tick(3));
  expect(!posted, "early dispatch");
  app.pump(Tick(4));
  expect(posted, "dispatch");
  ActionRegistry actions;
  int count = 0;
  actions.bind("run", [&] {
    ++count;
  });
  expect(actions.names().size() == 1 && actions.invoke("run") && count == 1 && actions.unbind("run") &&
             !actions.invoke("run"),
         "actions");
  Keymap map;
  auto key = parse_stroke("Ctrl+Shift+P");
  map.bindings.push_back({"editor&!locked|list", key, Stroke{'J'}, 3});
  expect(!map.press("editor locked", key, {}) && map.press("editor focused", key, {}) == 0 && map.pending() &&
             map.press("editor focused", {'J'}, Tick(1)) == 3 && display_stroke(key) == "Ctrl+Shift+P",
         "context");
  invalid([] {
    parse_stroke("Alt+Alt+K");
  });
  Layout l;
  l.display = Display::row;
  l.wrap = true;
  l.reverse = true;
  l.justify = Align::spaceBetween;
  l.align = Align::end;
  l.gap = 5;
  l.children.resize(3);
  for (auto& c : l.children)
    c.style = {40, 20};
  l.children[0].style.height = 10;
  l.compute(100);
  expect(l.children[0].bounds.x == 60 && l.children[0].bounds.y == 10 && l.children[1].bounds.x == 0 &&
             l.children[2].bounds.y == 25,
         "wrapped alignment");
  auto m = Matrix::rotate(.5f).then(Matrix::translate(3, 5));
  auto p = m.inverse().apply(m.apply({1, 2}));
  expect(std::abs(p.x - 1) < .001f && std::abs(p.y - 2) < .001f && rems(2).resolve(10) == 32 &&
             relative(.5f).resolve(30) == 15,
         "geometry");
  invalid([] {
    Matrix::scale(0, 1).inverse();
  });
  expect(Rgba::hsla(0, 1, .5f).packed() == 0xff0000ff && Rgba::unpack(0x12345678).packed() == 0x12345678, "color");
  std::array<ColorStop, 2> stops{{{0, black}, {1, white}}};
  auto ramp = linear_gradient(3, 1, stops);
  expect(ramp->bgra[4] == 128 && linear_gradient(3, 1, stops, 0, ColorSpace::linear)->bgra[4] == 188, "color spaces");
  expect(pattern(2, 2, 1, red, blue)->bgra[4] == 255 && pattern(2, 2, 2, red, blue, true)->bgra[12] == 255, "patterns");
  ImageCache cache(12);
  cache.get_or_insert("a", [&] {
    return ramp;
  });
  auto retained = cache.get_or_insert("a", [] {
    return Bitmap{};
  });
  cache.get_or_insert("b", [&] {
    return ramp;
  });
  expect(retained == ramp && !cache.contains("a") && cache.texture_bytes() == 12 && cache.remove("b") &&
             !cache.texture_bytes(),
         "eviction");
  expect(fitted_image(*ramp, 3, 3, ObjectFit::contain)->bgra[3] == 0, "fit margins");
  PathBuilder path;
  path.move(2, 3).line(27, 3).line(27, 25);
  PathStyle style;
  style.stroke = 3;
  style.cap = LineCap::round;
  style.join = LineJoin::bevel;
  style.dashes = {2, 2};
  auto pixels = rasterize_path(path.commands(), 32, 32, 0xffffff, style);
  expect(std::any_of(pixels->bgra.begin(),
                     pixels->bgra.end(),
                     [](auto b) {
                       return b != 0;
                     }),
         "stroke");
  Cascade cascade;
  StylePatch low, high;
  low.bold = true;
  low.radius = 1.f;
  high.radius = 2.f;
  cascade.set(1, low);
  cascade.set(2, high);
  auto element = cascade.resolve({1, {0, 0, 10, 10}, "a"});
  expect(element.bold && element.radius == 2, "cascade");
  Scene scene;
  scene.add(element);
  element.id = 2;
  element.zIndex = -1;
  scene.add(element);
  element.id = 3;
  element.visible = false;
  scene.add(element);
  element.id = 4;
  element.visible = true;
  element.parent = 3;
  scene.add(element);
  scene.prepare();
  expect(scene.nodes.size() == 2 && scene.hit(1, 1) == 1, "hidden subtree and z order");
  for (float damping : {10.f, 20.f, 30.f}) {
    Spring s{0, 0, 10, 100, damping};
    auto other = s;
    s.advance(Tick(50));
    s.advance(Tick(50));
    other.advance(Tick(100));
    expect(std::abs(s.position - other.position) < .001f && !s.advance(Tick(5000)) && s.position == 10,
           "spring integration");
  }
  ScrollPhysics scroll{9, 100};
  expect(!scroll.advance(Tick(100), 10) && scroll.position == 10, "scroll bound");
  std::array<std::string, 2> families{"Unknown GPUI face", generic_font(GenericFont::sans)};
  expect(fallback_family(U'A', families) == "Segoe UI", "font fallback");
  prewarm_fonts(std::span(families).last(1), 16);
  FontCatalog catalog;
  catalog.prewarm(std::span(families).last(1), 16);
  auto faceId = catalog.resolve("Segoe UI");
  auto info = catalog.get(faceId).info();
  expect(catalog.size() == 1 && info.family == "Segoe UI" && !info.monospaced && !info.italic && info.weight == 400 &&
             catalog.resolve("Segoe UI") == faceId,
         "face interning");
  expect(catalog.fallback(U'A', families, FallbackClass::proportional) == faceId &&
             !catalog.fallback(U'A', families, FallbackClass::monospace),
         "spacing class");
  expect(FontFeature{"liga", 0}.code() == 0x6167696cu, "OpenType tag packing");
  invalid([] {
    FontFeature{"bad"}.code();
  });
  invalid([] {
    FontFeature{"abc\t"}.code();
  });
  WindowsFont font("Segoe UI");
  auto bytes = font.data();
  WindowsFont loaded(bytes);
  bytes.clear();
  auto g = loaded.glyph(U'A', 24);
  expect(g.index && g.coverage && g.advance > 0 && loaded.metrics(24).ascent > 0 && loaded.family() == font.family(),
         "memory font");
  bool missing = false;
  loaded.missing([&](char32_t) {
    missing = true;
  });
  loaded.glyph(0x10ffff, 16, false);
  expect(missing, "missing glyph");
  auto system = windows_text();
  TextClient client(*system, 400, "First\r\nSecond");
  client.resize(100);
  expect(client.selection_bounds({0, 13}).size() >= 2, "multiline bounds");
  invalid([] {
    fetch_image("file:///test");
  });
  std::stop_source stop;
  stop.request_stop();
  expect(fetch_image("https://example.invalid/", stop.get_token()).empty(), "cancel before connection");
  expect(jump_action("--gpui-action=11") == 11u && !jump_action("--gpui-action=1a") && !jump_action("--gpui-action=0"),
         "shell argument");
  invalid([] {
    auxiliary_path("../file");
  });
  expect(windows_info().os == OperatingSystem::windows && windows_info().target == PlatformTarget::native,
         "native platform");
  expect(
      !windows_info().application.empty() && auxiliary_path("tool.exe").ends_with("tool.exe") && !key_name('A').empty(),
      "platform");
}
void placement() {
  Layout grid;
  grid.display = Display::grid;
  grid.columns = 3;
  grid.dense = true;
  grid.minimumHeight = 100;
  grid.alignContent = Align::spaceBetween;
  grid.children.resize(5);
  for (auto& c : grid.children)
    c.style = {20, 20};
  auto& fixed = grid.children[3];
  fixed.gridRow = 0;
  fixed.gridColumn = 1;
  fixed.rowSpan = 2;
  fixed.stretch = true;
  auto& wide = grid.children[0];
  wide.span = 2;
  auto& hole = grid.children[1];
  hole.justifySelf = Align::end;
  grid.children[4].absolute = Rect{4, 7, 33, 12};
  grid.compute(300);
  // Auto items fill row 0. The explicit span covers rows 0 and 1.
  // The wide item needs row 2, leaving 60 pixels for two 30-pixel gaps.
  expect(fixed.bounds.x == 100 && fixed.bounds.y == 0 && fixed.bounds.h == 50 && hole.bounds.x == 80 &&
             hole.bounds.y == 0 && wide.bounds.y == 80 && grid.children[4].bounds.y == 7,
         "dense explicit layout");
  grid.children[3].gridColumn = 4;
  try {
    grid.compute(300);
    throw std::runtime_error("column overflow");
  } catch (const std::out_of_range&) {}
  Layout intrinsic;
  intrinsic.display = Display::grid;
  intrinsic.columns = 2;
  intrinsic.children.resize(2);
  intrinsic.children[0].minContent = []() {
    return 60.f;
  };
  intrinsic.compute(100);
  expect(intrinsic.children[0].bounds.w == 80 && intrinsic.children[1].bounds.w == 20, "intrinsic grid");
  ListViewport view;
  view.uniform(30, 20, 60);
  view.pending = {{20, VirtualList::Align::center}};
  view.horizontal = 90;
  view.overflowX = true;
  int measured = 0, changed = 0;
  view.onScroll = [&](auto) {
    ++changed;
  };
  auto measure = [&](Id, float) {
    ++measured;
    return Rect{0, 0, 140, 20};
  };
  auto items = view.arrange({0, 0, 100, 60}, measure, false, 1);
  expect(items.size() == 5 && items[2].key == 20 && items[2].bounds.x == -40 && items[2].bounds.y == 20 &&
             measured == 5 && changed == 1,
         "deferred center");
  view.arrange({0, 0, 100, 60}, measure, true);
  expect(measured == 30 && changed == 1, "measured list");
  view.bottom = view.inferHeight = true;
  view.uniform(1, 20, 60);
  view.followTail = true;
  expect(view.arrange({0, 0, 100, 60})[0].bounds.y == 40 && view.height(60) == 20, "bottom alignment");
  view.uniform(8, 20, 60);
  expect(view.list.scroll == 100, "tail follow");
  AnchorOptions options;
  options.local = options.flip = true;
  auto box = options.place(75, 65, 30, 40, {0, 0, 100, 100}, {10, 15, 0, 0});
  expect(box.x == 55 && box.y == 40, "switch anchor");
  BoxPatch patch{2.f, 3.f, 4.f, 5.f};
  expect(patch.resolve(Rect{}).h == 5 && patch.resolve(Edges{}).bottom == 4 && patch.resolve(Corners{}).topLeft == 2 &&
             along(patch.resolve(Point{}), Axis::vertical) == 3 && along(patch.resolve(Size{}), Axis::horizontal) == 2,
         "geometry overrides");
}
void shaping() {
  auto engine = windows_text();
  TextClient c(*engine, 200, "A🚀B");
  expect(c.length_utf16() == 4 && c.text_utf16({1, 3}) == "🚀", "UTF-16 extraction");
  try {
    c.select_utf16({1, 2});
    throw std::runtime_error("split surrogate");
  } catch (const std::out_of_range&) {}
  c.select_utf16({1, 3});
  c.replace_utf16({1, 3}, "文", true);
  expect(c.marked_utf16() == TextRange{1, 2}, "marked range");
  c.replace_utf16({1, 2}, "文字", true);
  c.unmark();
  expect(!c.marked_utf16() && c.text() == "A文字B" && c.undo() && c.selected_utf16() == TextRange{1, 3},
         "single composition undo");
  c.replace_utf16({0, 1}, "First\r\n");
  auto lines = c.shaped().lines();
  expect(lines.size() == 2 && lines[0].last == 5 && lines[1].first == 7 && lines[1].top > 0 &&
             c.range_bounds({0, c.text().size()}).h > lines[0].height,
         "visual rows");
  auto runs = c.shaped().runs();
  bool rocket = false;
  for (auto& r : runs)
    for (auto& g : r.glyphs)
      if (g.cluster == 7)
        rocket = true;
  expect(rocket, "shaped cluster offsets");
  auto rtl = engine->shape("سلام", 160, true, 18, true)->runs();
  expect(!rtl.empty() && rtl.front().rtl && !rtl.front().family.empty() && !rtl.front().glyphs.empty(), "RTL glyphs");
  auto wrapped = engine->shape("word word word", 49, true)->lines();
  expect(wrapped.size() > 1 && wrapped[1].first == wrapped[0].next, "soft wrapping");
  std::array<Highlight, 2> layers{};
  layers[0].range = {0, 4};
  layers[0].bold = true;
  layers[1].range = {1, 5};
  layers[1].underline = true;
  auto mixed = combine_highlights("abcde", layers);
  expect(mixed.size() == 3 && mixed[1].bold && mixed[1].underline && !mixed.back().bold, "overlap");
  auto left = truncate_text(*engine, "abcdefghijk", 48, TruncateFrom::start);
  expect(left.starts_with("…") && left.ends_with("k") && truncate_text(*engine, "abcdefghijk", 48).ends_with("…"),
         "truncation");
  expect(underline_y_offset(20, 14, 4) > 15 && glyph_dilation_for_color(0) == 0 && subpixel_variants_x == 4 &&
             subpixel_variants_y == 1,
         "text constants");
  auto mode = recommended_rendering_mode();
  expect(mode == TextRenderingMode::grayscale || mode == TextRenderingMode::subpixel, "text policy");
}
void sessions() {
  TestSession session;
  Timer timer;
  int callbacks = 0;
  timer.schedule(session.app, Tick(2), [&] {
    callbacks += 10;
  });
  timer.schedule(session.app, Tick(3), [&] {
    ++callbacks;
  });
  session.advance(Tick(2));
  expect(!callbacks, "timer cancellation");
  session.advance(Tick(1));
  expect(callbacks == 1 && monotonic_now().count() > 0, "timer dispatch");
  auto seeds = test_seeds(35, 12);
  expect(seeds == test_seeds(35, 12) && seeds[0] != seeds[1], "seed reproduction");
  for (auto seed : seeds) {
    Id activated = 0;
    Component view(
        [&](float w, float h, Id) {
          RenderOnce make([&] {
            return ElementTree{{1, {0, 0, w, h}, "root"}, {{{Id(seed) + 2, {2, 2, 20, 20}, "child"}}}};
          });
          Scene scene;
          make.render().paint(scene);
          try {
            make.render();
            throw std::runtime_error("used render once twice");
          } catch (const std::logic_error&) {}
          return scene;
        },
        [&](auto& event, Id key) {
          if (event.kind == Kind::up)
            activated = key;
        });
    expect(session.draw(view) && session.renderer.last.nodes.back().parent == 1, "component");
    session.click(view, 10, 10);
    expect(activated == Id(seed) + 2, "randomized tree route");
    EmptyView blank;
    session.draw(blank);
    expect(!session.frame.window.focus, "unmounted focus");
  }
}
void input_revision() {
  sessions();
  expect(matches_context("window > editor && lang == cpp", "window > middle > editor lang=cpp") &&
             !matches_context("other > editor", "window > editor"),
         "ancestor context");
  Keymap keys;
  auto a = parse_stroke("ctrl-k"), b = parse_stroke("Shift+F12"), c = parse_stroke("Win+Left");
  expect(keys.bind("editor && (lang == cpp || lang == c) && !locked", {a, b, c}, 42) == 1 &&
             display_stroke(c) == "Win+Left",
         "binding version");
  expect(!keys.press("editor lang=cpp locked", a, {}), "context negation");
  for (auto stroke : {a, b})
    expect(keys.press("editor lang=c", stroke, {}) == 0, "chord prefix");
  expect(keys.expired(Tick(1000)) && keys.press("editor lang=c", c, Tick(999)) == 42 && keys.unbind(42) &&
             keys.version() == 2,
         "chord release");
  invalid([] {
    matches_context("(editor &&", "editor");
  });
  Window w;
  Scene s;
  Element item{1, {0, 0, 20, 20}, "first"};
  item.group = 3;
  s.add(item);
  item.id = 2;
  item.groupHoverColor = 7;
  s.add(item);
  w.commit(s);
  int blurred = 0;
  w.focusOut = [&](Id) {
    ++blurred;
  };
  auto f = w.handle(1);
  expect(w.request_focus(f), "focus request");
  w.dispatch({Kind::move, 2, 2});
  w.refine(s);
  expect(s.nodes[1].color == 7, "group color");
  auto data = inspect(s, 2, 2);
  data.overlay(s);
  expect(data.element && data.below.size() == 1 && s.hit(2, 2) == 2 && s.nodes.size() == 3, "inspector overlay");
  w.commit({});
  expect(!f.valid() && !w.request_focus(f) && blurred == 1, "focus expiry");
  Gestures gestures;
  gestures.enabled.tap = false;
  gestures.feed({Kind::down}, {});
  expect(!gestures.feed({Kind::up}, Tick(1)), "gesture filter");
  App app;
  BackgroundExecutor pool;
  expect(pool.submit([&] {
               return !app.is_main_thread();
             })
             .get(),
         "pool thread");
  bool failed = false;
  try {
    pool.submit([] {
          throw std::runtime_error("task");
        })
        .get();
  } catch (const std::runtime_error&) {
    failed = true;
  }
  expect(failed, "worker exception");
  {
    Entity<int> entity(app, 1);
    expect(app.live_snapshot() == std::vector<EntityId>{entity.id()}, "live identity");
  }
  expect(app.live_snapshot().empty(), "released identity");
}
void visual_math() {
  expect(eased(Ease::smooth, .25f) == .125f && eased(Ease::quadratic, .5f) == .25f &&
             eased(Ease::quint, .5f) == .96875f && eased(Ease::linear, .25f) == .25f,
         "polynomial curves");
  expect(eased(Ease::heartbeat, .2f) > .99f && pulsating_between(1, 3, .25f) == 3 &&
             bounce(.75f,
                    [](float x) {
                      return x * x;
                    }) == .25f,
         "pulse and bounce");
  auto curve = sampled_easing({});
  expect(curve.duration.count() > 0 && curve.sample(0) == 0 && curve.sample(1) == 1, "sampled motion");
  expect(quad_depth_scale(3) == .25f && quad_depth(2, .25f) == .75f && quad_depth_scale(4) == .125f, "quad depth");
  std::array<unsigned char, 4> pixel{64, 0, 128, 128};
  rgba_premultiplied_to_bgra(pixel);
  expect(pixel[0] == 255 && pixel[2] == 128 && gamma_correction(1)[0] == 0 && gamma_correction(2.2f)[0] > .2f,
         "color helpers");
  auto monitor = primary_display();
  expect(monitor.uuid.size() == 36 && monitor.uuid.at(14) == '5' && primary_display().uuid == monitor.uuid,
         "monitor identity");
  auto box = default_bounds(monitor);
  expect(monitor.primary && monitor.id && box.w <= 1536 && box.h <= 1095 && box.w <= monitor.bounds.w &&
             box.h <= monitor.bounds.h && refresh_interval(60)->count() == 1. / 60 && !refresh_interval(0),
         "display defaults");
}
void controls() {
  TreeTable table;
  table.widths = {140, 80};
  table.set_roots({{1, {"parent", "root"}, {{2, {"branch", "child"}, {{3, {"leaf", "value"}}}}}}});
  table.resize(1, 115);
  auto rendered = table.render({0, 0, 400, 120}, 30);
  expect(rendered.nodes.size() == 6 && rendered.nodes[4].bounds.x == 32 && rendered.nodes.back().bounds.w == 115,
         "tree columns");
  table.toggle(2);
  expect(table.visible().size() == 2, "branch collapse");
  Scene scene;
  Element parent{1, {0, 0, 100, 100}, "parent"};
  parent.hoverColor = 0xff0000;
  parent.hoverMode = HoverMode::descendants;
  Element child{2, {0, 0, 20, 20}, "child"};
  child.parent = 1;
  scene.defer(child);
  scene.add(parent);
  scene.prepare();
  Window window;
  window.cursor = {{1.f, 1.f}};
  window.refine(scene);
  auto inspected = inspect(scene, 1, 1);
  expect(scene.nodes.front().color == 0xff0000 && inspected.hit == 2 && inspected.below.front() == 1 &&
             inspected.element->source.line() > 0 &&
             std::string_view(inspected.element->source.file_name()) == "parity.cpp",
         "source and deferred hover");
  window.commit(scene);
  window.dispatch({Kind::down, 1, 1});
  window.dispatch({Kind::cancel});
  expect(!window.pressed && window.dispatch({Kind::up, 1, 1}) == 0, "lost capture");
  Scene buttons;
  auto tabs = std::to_array<int>({1, 2, 3, 0, 2});
  for (unsigned i = 0; i < 5; i++) {
    Element e{i + 1, {float(i * 32), 0, 30, 30}, "Click me"};
    e.hoverColor = 1;
    e.pressedColor = 2;
    e.keyboardFocusBorder = 3;
    e.tabIndex = tabs.at(i);
    e.tabStop = i != 3;
    buttons.add(e);
  }
  Window nav;
  nav.commit(buttons);
  for (Id id : {1, 2, 5, 3, 1}) {
    nav.dispatch({Kind::next});
    expect(nav.focus == id, "tab order");
  }
  nav.dispatch({Kind::previous});
  expect(nav.focus == 3 && nav.focusVisible, "reverse focus");
  auto focused = buttons;
  nav.refine(focused);
  expect(focused.nodes[2].borderColor == 3, "keyboard border");
  nav.dispatch({Kind::move, 5, 5});
  for (int i = 0; i < 4; ++i) {
    nav.dispatch({Kind::down, 5, 5});
    auto down = buttons;
    nav.refine(down);
    expect(down.nodes[0].color == 2 && !nav.focusVisible, "active color");
    nav.dispatch({Kind::up, 5, 5});
    auto up = buttons;
    nav.refine(up);
    expect(up.nodes[0].color == 1 && !nav.pressed, "release restores hover");
  }
  auto tree = seeded_scene(34, 60);
  auto shrunk = shrink_scene(tree, [](auto& s) {
    return std::any_of(s.nodes.begin(), s.nodes.end(), [](auto& n) {
      return n.id == 26;
    });
  });
  expect(shrunk.nodes.size() == 1 && !shrunk.nodes.front().parent, "tree shrink");
  Animation<Element> motion{child, {0, 1, Tick(100), Ease::linear}, [](auto& e, float t) {
                              e.bounds.x = t * 30;
                              e.opacity = t;
                            }};
  expect(motion.sample(Tick(50)).bounds.x == 15 && motion.phase(Tick(100)) == AnimationPhase::finished,
         "element animation");
  Layout root;
  root.children.resize(3);
  for (auto& c : root.children) {
    c.style.height = 18;
    c.stretch = true;
  }
  root.viewportHeight = 30.f;
  root.scrollTop = 200;
  root.minimumHeight = 90;
  StylePatch patch;
  patch.display = Display::grid;
  patch.columns = std::vector<Track>{{0, 1, 50, .2f}, {0, 1}};
  patch.rows = std::vector<Track>{{20, 1, 30}, {20, 1}};
  patch.gap = 10.f;
  patch.apply(root);
  root.compute(200);
  expect(root.children[0].bounds.w == 50 && root.children[1].bounds.w == 140 && root.children[2].bounds.h == 50 &&
             root.scrollTop == 60,
         "track freeze and viewport");
  Layout column;
  column.display = Display::column;
  column.reverse = true;
  column.minimumHeight = 120;
  column.children.resize(2);
  column.children[0].style = {10, 20, 1};
  column.children[1].style = {10, 20, 3};
  column.compute(60);
  expect(column.children[0].bounds.y == 80 && column.children[1].bounds.h == 80, "reverse flex column");
  ListViewport list;
  list.uniform(15, 20, 60);
  auto snapshot = list.prepaint({0, 0, 90, 60}, {}, 2);
  Scene decorations;
  snapshot.decorate(decorations, [](auto& s, auto& item) {
    s.add({item.key, item.bounds, "marker"});
  });
  expect(decorations.nodes.size() == 3, "viewport decoration");
  Keymap map;
  map.bind("editor", {{'A'}}, 9);
  map.bindings[0].metadata = "save";
  auto index = map.metadata("save").at(0);
  expect(map.lookup(index).action == 9, "metadata lookup");
  map.bindings.clear();
  try {
    map.lookup(index);
    throw std::runtime_error("stale index");
  } catch (const std::out_of_range&) {}
  ActionRegistry registry;
  registry.bind("echo", [] {});
  expect(registry.build("echo").name == "echo" && registry.build("NoAction").is_no_action() &&
             registry.build("Unbind").is_unbind(),
         "actions");
  invalid([&] {
    registry.build("unknown");
  });
  struct Dialog : ManagedView {
    Scene render(float, float, Id) override { return {}; }
    void event(const Event&, Id) override {}
  };
  Dialog dialog;
  int dismissed = 0;
  dialog.onDismiss = [&] {
    ++dismissed;
  };
  dialog.dismiss();
  dialog.closed();
  expect(dismissed == 1, "dismiss once");
}
void loopback() {
  WSADATA data{};
  expect(WSAStartup(MAKEWORD(2, 2), &data) == 0, "Winsock");
  struct Cleanup {
    Cleanup() = default;
    Cleanup(const Cleanup&) = delete;
    Cleanup& operator=(const Cleanup&) = delete;
    Cleanup(Cleanup&&) = delete;
    Cleanup& operator=(Cleanup&&) = delete;
    ~Cleanup() { WSACleanup(); }
  } cleanup;
  struct Socket {
    Socket(SOCKET handle) : s(handle) {}
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    Socket(Socket&&) = delete;
    Socket& operator=(Socket&&) = delete;
    SOCKET s;
    ~Socket() {
      if (s != INVALID_SOCKET)
        closesocket(s);
    }
  };
  Socket listener{socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)};
  sockaddr_in host{};
  host.sin_family = AF_INET;
  host.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int length = sizeof(host);
  expect(bind(listener.s, reinterpret_cast<sockaddr*>(&host), length) == 0 &&
             getsockname(listener.s, reinterpret_cast<sockaddr*>(&host), &length) == 0 && listen(listener.s, 1) == 0,
         "loopback bind");
  auto server = std::async(std::launch::async, [&] {
    fd_set read{};
    FD_SET(listener.s, &read);
    timeval timeout{8, 0};
    if (select(0, &read, nullptr, nullptr, &timeout) != 1)
      return false;
    Socket client{accept(listener.s, nullptr, nullptr)};
    DWORD limit = 5000;
    setsockopt(client.s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&limit), sizeof(limit));
    std::string request;
    while (request.find("\r\n\r\n") == request.npos && request.size() < 8192) {
      std::array<char, 1024> bytes{};
      int n = recv(client.s, bytes.data(), int(bytes.size()), 0);
      if (n <= 0)
        return false;
      request.append(bytes.data(), size_t(n));
    }
    std::string body = "P3\n1 1\n255\n20 40 80\n";
    auto response =
        "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
    for (size_t i = 0; i < response.size();) {
      auto n = send(client.s, std::string_view(response).substr(i).data(), int(response.size() - i), 0);
      if (n <= 0)
        return false;
      i += size_t(n);
    }
    return request.starts_with("GET /image ");
  });
  auto bytes = fetch_local_image(ntohs(host.sin_port));
  expect(server.get() && decode_image(bytes)->bgra[0] == 80, "loopback response");
}
void resources() {
  BackgroundExecutor workers;
  auto priority = workers.submit(
      [] {
        return GetThreadPriority(GetCurrentThread());
      },
      ThreadPriority::background);
  expect(priority.get() == THREAD_PRIORITY_BELOW_NORMAL, "worker priority");
  ResourceCache<int> cache;
  auto original = cache.request(workers, "parent", [](auto) {
    return 4;
  });
  auto same = cache.request(workers, "parent", [](auto) {
    return 7;
  });
  auto dependent = cache.request(workers,
                                 "child",
                                 [](auto) {
                                   return 9;
                                 },
                                 {"parent"});
  expect(original.result.get() == 4 && same.result.get() == 4 && original.ready() && cache.invalidate("parent") == 2 &&
             dependent.cancellation.stop_requested(),
         "resource dependencies");
  std::promise<void> waiting;
  auto future = waiting.get_future();
  expect(!ready_within(future, Tick(0)), "future timeout");
  waiting.set_value();
  expect(ready_within(future, Tick(0)), "future ready");
  auto text = windows_text();
  App app;
  std::optional<Entity<TextClient>> model;
  model.emplace(app, TextClient(*text, 120.f, "abc"));
  EntityInputHandler<TextClient> handler(*model, [](auto& input) -> TextClient& {
    return input;
  });
  expect(handler.replace(app, {0, 1}, "d"), "entity edit");
  model->read(app, [](auto& value) {
    expect(value.text() == "dbc", "entity edit value");
  });
  model.reset();
  expect(!handler.replace(app, {0, 1}, "z"), "retired entity input");
  TextClient editor(*text, 120, "[edit]");
  editor.editable(TextRange{1, 5});
  editor.select({1, 5});
  editor.commit("hi");
  expect(editor.text() == "[hi]" && editor.editable_range().last == 3 && editor.undo(), "editable range");
  editor.select({0, 1});
  try {
    editor.commit("x");
    throw std::runtime_error("protected prefix");
  } catch (const std::out_of_range&) {}
  auto bounds = editor.range_bounds({1, 2});
  InlineActions links;
  links.spans.push_back({{1, 2}, 21});
  expect(links.hit(editor.shaped(), bounds.x + bounds.w / 2, bounds.y + bounds.h / 2) == 21, "inline action");
  auto wrapped = text->shape("one two three four", 48, true);
  auto lines = wrapped->lines();
  expect(lines.size() > 1, "soft wrap");
  auto point = lines[1].first;
  auto before = caret_at(*wrapped, point, WrapAffinity::preceding);
  auto after = caret_at(*wrapped, point, WrapAffinity::following, 8);
  expect(before.y < after.y && after.x >= 8, "caret affinity");
  Scene scene;
  Element element{1, {0, 0, 150, 50}, " a   b\r\n c "};
  element.whiteSpace = WhiteSpace::preLine;
  scene.add(element);
  scene.prepare();
  expect(scene.nodes[0].text == "a b\nc" && scene.nodes[0].wrap, "collapsed whitespace");
  FontCatalog catalog;
  auto name = catalog.family_id({"Segoe UI", "Arial"});
  expect(name == catalog.family_id({"Segoe UI", "Arial"}) && name != catalog.family_id({"Arial", "Segoe UI"}),
         "family identity");
  auto face = std::make_shared<WindowsFont>(WindowsFont("Segoe UI").data());
  auto shaped = windows_text(*face)->shape("Memory", 160, true);
  expect(face->native_collection() && !shaped->runs().empty(), "memory font shaping");
  scene.nodes[0].runs = {{0, 1}};
  scene.nodes[0].runs[0].face = face;
  expect(!render_bgra(scene, 160, 60, 1, Mode::warp).empty(), "memory font scene");
  auto keyboard = KeyboardLayout::current();
  expect(keyboard.remap('A', keyboard) == 'A' && keyboard.translate(VK_SPACE) == " ", "layout translation");
  expect(image_mime(" Image/JPG ; q=1") == "image/jpeg" && image_mime("image/x-icon") == "image/ico" &&
             !image_mime("image/*"),
         "MIME normalization");
  ImageAssets images;
  images.reader = [](auto, auto) {
    return std::vector<unsigned char>{'P', '6', '\n', '1', ' ', '1', '\n', '2', '5', '5', '\n', 255, 0, 0};
  };
  SharedUri uri("asset");
  auto copy = uri;
  expect(uri == copy && &uri.str() == &copy.str() && images.load(copy)->bgra[2] == 255, "shared URI");
  ResourceCache<Bitmap> bitmaps;
  expect(images.request(workers, bitmaps, "asset").result.get()->bgra[2] == 255, "async PNM");
  loopback();
}
void textures() {
  using Microsoft::WRL::ComPtr;
  ComPtr<ID3D11Device> device;
  expect(SUCCEEDED(D3D11CreateDevice(nullptr,
                                     D3D_DRIVER_TYPE_WARP,
                                     nullptr,
                                     D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                     nullptr,
                                     0,
                                     D3D11_SDK_VERSION,
                                     &device,
                                     nullptr,
                                     nullptr)),
         "texture device");
  SpriteAtlas atlas(8), other(8);
  auto make = []() {
    return std::make_shared<Image>(1, 1, std::vector<unsigned char>{255, 0, 128, 255});
  };
  auto tile = atlas.insert("key", TextureKind::subpixel, make);
  other.insert("key", TextureKind::subpixel, make);
  expect(!other.valid(tile), "foreign tile");
  auto custom = atlas.svg_with("mask", 1, 1, [&](auto, auto) {
    return make();
  });
  expect(atlas.svg_with("mask", 1, 1, {}).id == custom.id, "SVG generation cache");
  using Op = PathCommand::Op;
  std::array<PathCommand, 4> triangle{{{Op::move, {0, 0}}, {Op::line, {4, 0}}, {Op::line, {0, 4}}, {Op::close}}};
  auto path = atlas.path("triangle", triangle, 4, 4);
  expect(atlas.extract(path)->bgra[3] > 0, "path tile");
  auto image = atlas.snapshot();
  auto texture = NativeTexture::upload(device.Get(), *image);
  auto read = NativeTexture(texture.get()).snapshot();
  expect(read->bgra == image->bgra && image_id(*read) == image_id(*image), "D3D texture round trip");
  SpriteBatch batch;
  batch.items.push_back({tile, {0, 0, 2, 2}, 0xffffff, 0, 42});
  Scene scene;
  batch.paint(scene, atlas);
  expect(scene.nodes.at(0).image->bgra == make()->bgra, "subpixel channels");
  ParsedSvg svg(
      R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1 1"><rect id="box" width="1" height="1" fill="red"/></svg>)");
  auto redImage = svg.render(8, 8);
  svg.fill(L"box", 0x0000ff);
  auto blueImage = svg.render(10, 10, .5f);
  auto background = svg.render(64, 32);
  svg.labels.push_back({L"Text", std::make_shared<WindowsFont>("Segoe UI"), {0, 0, 64, 32}, 16, 0xffffff});
  expect(svg.render(64, 32)->bgra != background->bgra, "SVG text overlay");
  expect(redImage->bgra[4 * 36 + 2] == 255 && blueImage->bgra[4 * 55] == 128 && blueImage->bgra[4 * 55 + 3] == 128,
         "SVG reuse and opacity");
}
struct Probe : View {
  int frames = 0;
  std::optional<KeyboardClick> click;
  int outcomes = 0;
  std::vector<GesturePhase> back;
  void back_gesture(GesturePhase p, bool forward) override {
    if (!forward)
      back.push_back(p);
  }
  void drawn(DrawOutcome result) override {
    if (result.attempts)
      ++outcomes;
  }
  WindowControl hit_control(float x, float y) const override {
    return x < 30 && y < 30 ? WindowControl::close : WindowControl::client;
  }
  uintptr_t monitor = 0;
  void frame_requested(Tick) override { ++frames; }
  void display_changed(uintptr_t id) override { monitor = id; }
  bool reopenedFlag = false;
  std::vector<std::string> urls;
  void open_urls(std::vector<std::string> input) override { urls = std::move(input); }
  void reopened() override { reopenedFlag = true; }
  DesktopWindow window;
  unsigned command = 0;
  int openedMenus = 0;
  void opened(DesktopWindow& w) override { window = w; }
  std::vector<MenuItem> menu() const override { return {{0, "File", true, false, {{1, "Action"}, {2, "Disabled"}}}}; }
  void menu_opening() override { ++openedMenus; }
  bool menu_enabled(unsigned id) const override { return id != 2; }
  void menu_selected(unsigned id) override { command = id; }
  void event(const Event& e, Id id) override {
    if (e.click)
      click = e.click;
    if (e.kind == Kind::mouse_press)
      secondary = id;
    if (e.kind == Kind::mouse_double)
      doubleClick = id == 1;
    if (e.kind == Kind::modifiers_changed)
      modifiers = true;
  }
  Id secondary = 0;
  bool doubleClick = false, modifiers = false;
  Scene render(float, float, Id) override {
    Scene s;
    Element n{1, {2, 2, 116, 48}, "Office typography"};
    n.runs = {{0, 6}};
    n.runs.front().features = {{"liga", 0}};
    n.runs.front().weight = 600;
    n.ellipsis = true;
    n.align = TextAlign::center;
    n.corners = Corners{1, 4, 8, 12};
    n.borderWidth = 3;
    n.borderStyle = BorderStyle::dotted;
    n.borderColor = 0xffffff;
    s.add(n);
    return s;
  }
};
void transfer(Mode mode) {
  struct Owner : View {
    DesktopWindow window;
    std::optional<Entity<int>> model;
    std::function<void()> ready;
    void opened(DesktopWindow& h) override {
      window = h;
      ready();
    }
    Scene render(float, float, Id) override {
      Scene s;
      s.add({1, {0, 0, 40, 40}, "Move"});
      return s;
    }
    void event(const Event&, Id) override {}
  };
  App app;
  auto host = windows(false, true);
  host->initial_windowing(WindowingMode::hidden);
  std::vector<Lifecycle> phases;
  host->lifecycle = [&](Lifecycle phase) {
    phases.push_back(phase);
  };
  bool cleanup = false;
  host->quitHandlers.push_back([&] {
    auto promise = std::make_shared<std::promise<void>>();
    app.defer([&, promise] {
      cleanup = true;
      promise->set_value();
    });
    return promise->get_future().share();
  });
  auto a = std::make_shared<Owner>(), b = std::make_shared<Owner>();
  a->model.emplace(app, 41);
  auto key = a->model->id();
  a->ready = [&] {
    host->request_windowing(WindowingMode::hidden);
    app.defer([&] {
      host->open(b);
    });
  };
  bool moved = false;
  host->quitMode = QuitMode::explicitRequest;
  app.defer([&] {
    if (!a->window.valid())
      throw std::runtime_error("initial window");
  });
  b->ready = [&] {
    b->model = std::exchange(a->model, {});
    expect(!a->model && b->model->id() == key && a->window.valid() && b->window.valid(), "entity move");
    b->model->update(app, [](int& n) {
      ++n;
    });
    b->model->read(app, [&](int n) {
      moved = n == 42;
    });
    a->window.close();
    b->window.close();
    app.defer([&] {
      host->quit();
    });
  };
  expect(host->run(app, {a}, mode) == 0 && moved && !a->window.valid() && !b->window.valid(), "dynamic sibling close");
  expect(
      cleanup && !host->shutdownExpired && phases.front() == Lifecycle::running && phases.back() == Lifecycle::stopping,
      "host lifecycle");
  try {
    host->open(a);
    throw std::runtime_error("inactive open");
  } catch (const std::logic_error&) {}
}
void native(Mode mode) {
  transfer(mode);
  App app;
  auto v = std::make_shared<Probe>();
  deliver_activation(*v, {});
  std::array<std::string, 1> links{"sample://open"};
  deliver_activation(*v, links);
  expect(v->reopenedFlag && v->urls.front() == links.front(), "activation");
  auto scene = v->render(128, 64, 0);
  auto a = render_bgra(scene, 128, 64, 1, mode);
  scene.nodes.front().borderStyle = BorderStyle::solid;
  expect(a != render_bgra(scene, 128, 64, 1, mode), "dotted border");
  std::function<bool()> wake;
  auto& w = v->window;
  app.defer([&] {
    auto hwnd = static_cast<HWND>(w.native_handle());
    expect(v->frames && v->monitor == w.snapshot().display, "frame and monitor callbacks");
    auto child = CreateWindowExW(
        0, L"STATIC", L"Child", WS_CHILD, 0, 0, 1, 1, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    expect(child != nullptr, "child creation");
    w.position_child(child, {10, 10, 30, 30}, true);
    RECT rect{};
    GetClientRect(child, &rect);
    expect(rect.right > 0 && rect.bottom > 0, "native child placement");
    DestroyWindow(child);
    expect(v->outcomes > 0 && w.supports_subpixel() && w.sprite_atlas().max_dimension() == 1024, "window sprite atlas");
    auto debug = w.debug_state(app);
    expect(debug.window.display == v->monitor && !debug.gpu.name.empty(), "host snapshot");
    int changes = 0;
    auto token = w.observe(WindowChange::appearance, [&](auto) {
      ++changes;
    });
    SendMessageW(hwnd, WM_THEMECHANGED, 0, 0);
    token.reset();
    SendMessageW(hwnd, WM_THEMECHANGED, 0, 0);
    expect(changes == 1, "observer removal");
    SendMessageW(hwnd, WM_XBUTTONDOWN, MAKEWPARAM(0, XBUTTON1), 0);
    SendMessageW(hwnd, WM_XBUTTONUP, MAKEWPARAM(0, XBUTTON1), 0);
    expect(v->back == std::vector<GesturePhase>{GesturePhase::begin, GesturePhase::end}, "back phases");
    {
      diagnostics::ReplayTab forward(false);
      SendMessageW(hwnd, WM_KEYDOWN, VK_TAB, 0);
    }
    SendMessageW(hwnd, WM_KEYDOWN, VK_SPACE, 0);
    SendMessageW(hwnd, WM_KEYUP, VK_SPACE, 0);
    expect(v->click && v->click->button == KeyboardButton::space && v->click->bounds.w == 116, "keyboard click");
    w.post_menu(1);
    MSG message{};
    expect(PeekMessageW(&message, hwnd, WM_COMMAND, WM_COMMAND, PM_REMOVE) != 0, "posted menu");
    DispatchMessageW(&message);
    expect(v->command == 1, "posted menu action");
    v->command = 0;
    POINT pt{10, 10};
    ClientToScreen(hwnd, &pt);
    expect(SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y)) == HTCLOSE, "caption hit");
    wake = w.frame_waker(app);
    expect(std::async(std::launch::async, wake).get(), "cross-thread waker");
    auto inset = w.client_insets();
    expect(inset.x + inset.w == w.snapshot().outer.w - w.snapshot().client.w, "window insets");
    bool filtered = false;
    w.set_input_handler([&](auto& e) {
      filtered = e.kind == Kind::mouse_press;
      return filtered;
    });
    SendMessageW(hwnd, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(20, 20));
    expect(filtered && !v->secondary && w.take_input_handler() && !w.take_input_handler(), "input ownership");
    auto stack = windows_stack();
    expect(std::find(stack.begin(), stack.end(), reinterpret_cast<uintptr_t>(hwnd)) != stack.end(), "stack");
    auto gpu = w.gpu();
    expect(gpu.software == (mode == Mode::warp) && !gpu.name.empty(), "adapter");
    w.set_title("temporary");
    expect(w.get_title() == "temporary" && w.get_raw_handle() == hwnd, "native title");
    w.set_window_title("Parity window");
    w.resize(520, 410);
    auto state = w.snapshot();
    expect(state.title == "Parity window" && state.outer.w == 520 && state.outer.h == 410 && state.display &&
               state.scale > 0,
           "window snapshot");
    auto controls = w.window_controls();
    auto style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    expect(controls.minimize == bool(style & WS_MINIMIZEBOX) && controls.maximize == bool(style & WS_MAXIMIZEBOX) &&
               controls.window_menu == bool(style & WS_SYSMENU) && controls.fullscreen &&
               w.is_minimizable() == controls.minimize && w.is_resizable() == bool(style & WS_THICKFRAME),
           "window capabilities");
    expect(w.display() == state.display && w.scale_factor() == state.scale &&
               w.window_bounds() == state.outer.scale(1.f / state.scale) &&
               w.inner_window_bounds() == state.client.scale(1.f / state.scale) &&
               w.visual_viewport_bounds() == w.inner_window_bounds() && w.window_title() == state.title &&
               w.content_size() == Size{w.inner_window_bounds().w, w.inner_window_bounds().h} &&
               w.native_window_state().outer == state.outer && w.gpu_specs().name == gpu.name &&
               w.is_subpixel_rendering_supported(),
           "native logical snapshot");
    auto saved = w.window_decorations();
    w.set_native_titlebar_visibility(false);
    expect(w.window_decorations() == Decorations::client, "client decorations");
    w.set_native_titlebar_visibility(saved == Decorations::system);
    expect(w.window_decorations() == saved, "restore decorations");
    expect(w.background_appearance() == w.backdrop().value_or(Backdrop::none), "backdrop query");
    auto previous = w.window_bounds();
    w.toggle_fullscreen();
    auto full = w.window_bounds();
    w.set_bounds({0, 0, 100, 100});
    expect(w.is_fullscreen() && w.window_bounds() == full, "fullscreen ignores bounds");
    w.toggle_fullscreen();
    expect(!w.is_fullscreen() && previous.w == w.window_bounds().w, "fullscreen restoration");
    int observed = 0;
    auto changed = [&](WindowChange) {
      ++observed;
    };
    auto displayToken = w.observe_window_display(changed);
    auto visibilityToken = w.observe_window_visibility(changed);
    auto activeToken = w.observe_window_activation(changed);
    auto appearanceToken = w.observe_window_appearance(changed);
    auto resizeToken = w.on_resize(changed);
    auto moveToken = w.on_moved(changed);
    auto hoverToken = w.on_hover_status_change(changed);
    for (auto change : {WindowChange::display,
                        WindowChange::shown,
                        WindowChange::activated,
                        WindowChange::appearance,
                        WindowChange::resized,
                        WindowChange::moved,
                        WindowChange::hover})
      w.notify(change);
    expect(observed == 7, "native observer routes");
    displayToken.clear();
    w.notify(WindowChange::display);
    expect(observed == 7, "display observer released");
    auto menu = GetMenu(hwnd);
    expect(menu && w.menu().size() == 1, "menu");
    invalid([&] {
      w.install_menu({{1, "a"}, {1, "b"}});
    });
    expect(GetMenu(hwnd) == menu, "menu rollback");
    SendMessageW(hwnd, WM_INITMENUPOPUP, reinterpret_cast<WPARAM>(GetSubMenu(menu, 0)), 0);
    SendMessageW(hwnd, WM_COMMAND, 1, 0);
    SendMessageW(hwnd, WM_COMMAND, 2, 0);
    SendMessageW(hwnd, WM_COMMAND, 3, 0);
    expect(v->openedMenus && v->command == 1, "menu state");
    SendMessageW(hwnd, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(20, 20));
    SendMessageW(hwnd, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM(20, 20));
    SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(20, 20));
    SendMessageW(hwnd, WM_KEYUP, VK_SHIFT, 0);
    expect(v->secondary == 1 && v->doubleClick && v->modifiers, "native pointer and modifiers");
    w.schedule_frame();
    w.close();
  });
  expect(windows(false, true)->run(app, {v}, mode) == 0 && !w.valid(), "window expiry");
  expect(wake && !wake(), "expired frame waker");
}
}  // namespace
int main(int argc, char** argv) try {
  const std::span args(argv, static_cast<size_t>(argc));
  if (argc != 2)
    return 2;
  if (std::string_view(args[1]) == "core")
    core();
  else if (std::string_view(args[1]) == "placement")
    placement();
  else if (std::string_view(args[1]) == "shaping")
    shaping();
  else if (std::string_view(args[1]) == "input")
    input_revision();
  else if (std::string_view(args[1]) == "controls")
    controls();
  else if (std::string_view(args[1]) == "resources")
    resources();
  else if (std::string_view(args[1]) == "textures")
    textures();
  else if (std::string_view(args[1]) == "visual")
    visual_math();
  else
    native(std::string_view(args[1]) == "warp" ? Mode::warp : Mode::hardware);
  return 0;
} catch (const std::exception& error) {
  std::cerr << error.what() << '\n';
  return 1;
}
