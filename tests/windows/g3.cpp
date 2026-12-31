#include <array>
#include <span>
#define NOMINMAX
#include <gpui/desktop.h>
#include <gpui/frame.h>
#include <gpui/layout.h>
#include <gpui/text.h>
#include <gpui/windows_graphics.h>
#include <windows.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "render_compare.h"
using namespace gpui;
namespace {
void check(bool ok, const char* what) {
  if (!ok)
    throw std::runtime_error(what);
}
template <class E, class F>
void rejects(F fn) {
  try {
    fn();
  } catch (const E&) {
    return;
  }
  throw std::runtime_error("expected rejection");
}
void layout() {
  Layout node;
  node.minContent = [] {
    return 80.f;
  };
  node.maxContent = [] {
    return 90.f;
  };
  LayoutRegistry registry, other;
  auto id = registry.insert(node);
  using K = AvailableSpace::Kind;
  check(registry.compute(id, {K::minContent}).w == 80 && registry.compute(id, {K::maxContent}).w == 90 &&
            registry.compute(id, {K::definite, 100}).w == 100,
        "intrinsic space");
  rejects<std::out_of_range>([&] {
    other.get(id);
  });
  registry.erase(id);
  rejects<std::out_of_range>([&] {
    registry.get(id);
  });
  Layout g;
  g.display = Display::grid;
  g.children = {node, Layout{}};
  g.columnTemplate = GridRefinement{uint16_t{2}, {}}.resolve({1, GridMinimum::minContent});
  g.compute(100);
  check(g.children[0].bounds.w == 80 && g.children[1].bounds.w == 20, "min tracks");
  g.columnTemplate = GridRefinement{{}, GridMinimum::maxContent}.resolve(*g.columnTemplate);
  g.compute(100);
  check(g.children[1].bounds.x == 90, "max tracks");
  g.columnTemplate = GridTemplate{2};
  g.compute(100);
  check(g.children[1].bounds.x == 50, "zero tracks");
  rejects<std::invalid_argument>([] {
    GridTemplate{0}.expand();
  });
}
void editing() {
  auto system = windows_text();
  TextClient client(*system, 180, "A🙂Z");
  client.replace_and_mark(TextRange{1, 3}, "é🙂", {1, 3});
  check(client.text() == "Aé🙂Z" && client.selection() == TextRange{3, 7} && client.composition() == TextRange{1, 7},
        "utf16 composition");
  client.replace_and_mark({}, "漢", {1, 1});
  check(client.selection() == TextRange{4, 4}, "replacement caret");
  client.replace_and_mark({}, "", {0, 0});
  check(client.text() == "AZ" && !client.composition(), "empty composition");
  client.move_caret(false);
  client.delete_forward();
  check(client.text() == "Z", "delete");
  std::string paragraph = "    long words split over multiple lines of content";
  auto plain = wrap_paragraph(*system, paragraph, 100, IndentAdjustment::none);
  auto same = wrap_paragraph(*system, paragraph, 100);
  auto extra = wrap_paragraph(*system, paragraph, 100, IndentAdjustment::extra, 2);
  check(plain.at(1).indent == 0 && same.at(1).indent > 0 && extra.at(1).indent > same.at(1).indent &&
            extra.back().last == paragraph.size(),
        "wrap indent");
}
void lifecycle() {
  TestSession session;
  bool invalid = false;
  auto owner = std::make_shared<int>(0);
  std::weak_ptr<int> weak = owner;
  Component view(
      [&](float w, float h, Id) {
        RenderOnce make([&] {
          return ElementTree{{1, {0, 0, w, h}, "root"}, {{{2, {0, 0, 30, 30}, "item"}}}};
        });
        Scene result;
        make.render().paint(result);
        rejects<std::logic_error>([&] {
          make.render();
        });
        if (invalid)
          result.nodes.back().parent = 99;
        return result;
      },
      [owner](auto&, Id) {
        ++*owner;
      });
  owner.reset();
  check(session.draw(view) && session.renderer.last.nodes.back().parent == 1, "first frame");
  view.event({Kind::activate}, 2);
  check(*weak.lock() == 1, "listener");
  invalid = true;
  session.frame.invalidate();
  rejects<std::logic_error>([&] {
    session.draw(view);
  });
  check(session.frame.needs_frame() && session.renderer.last.nodes.back().parent == 1 &&
            session.frame.window.scene.nodes.back().parent == 1,
        "rollback");
  view.handle = {};
  check(weak.expired(), "listener release");
  AccessibleSubtree tree({1, {}, "app", Role::application});
  tree.add({2, {}, "list", Role::list});
  tree.add({3, {}, "child", Role::row}, 2);
  rejects<std::invalid_argument>([&] {
    tree.add({3, {}, "duplicate"});
  });
  Scene s;
  std::move(tree).append_to(s.nodes);
  check(s.nodes[2].parent == 2, "nested subtree");
  TouchScroll scroll;
  Event e{Kind::down, 20, 20, "", Pointer::touch, 1};
  scroll.feed(e, Tick(0));
  e.kind = Kind::move;
  e.y = 40;
  auto begin = scroll.feed(e, Tick(16));
  check(begin && begin->phase == GesturePhase::begin && begin->scroll->precise, "pan");
  e.kind = Kind::up;
  scroll.feed(e, Tick(24));
  auto a = scroll.advance(Tick(40)), b = scroll.advance(Tick(56));
  check(a && b && a->scroll->originY == 20 && std::abs(a->scroll->dy) > std::abs(b->scroll->dy), "coast");
  check(scroll.feed({Kind::cancel}, Tick(57)) && !scroll.moving(), "cancel coast");
}
void native() {
  struct Root : View {
    DesktopWindow window;
    std::function<void()> ready;
    void opened(DesktopWindow& w) override {
      window = w;
      if (ready)
        ready();
    }
    Scene render(float w, float h, Id) override {
      Scene s;
      s.add({1, {0, 0, w, h}, "button"});
      return s;
    }
    void event(const Event&, Id) override {}
  };
  App app;
  auto host = windows(false, true);
  host->initial_windowing(WindowingMode::hidden);
  auto a = std::make_shared<Root>(), b = std::make_shared<Root>(), c = std::make_shared<Root>();
  std::weak_ptr<Root> weak = a;
  std::function<bool()> wake;
  bool done = false;
  Rect saved{};
  app.defer([&] {
    auto w = a->window;
    wake = w.frame_waker(app);
    auto hwnd = static_cast<HWND>(w.native_handle());
    w.title("Window Ω");
    w.bounds({80, 90, 540, 430});
    for (bool title : {false, true}) {
      w.titlebar(title);
      for (int width : {500, 620, 560}) {
        w.resize(width, 410);
        auto state = w.snapshot();
        check(state.outer.w == static_cast<float>(width) && state.outer.h == 410 && state.title == "Window Ω",
              "resize");
        saved = state.outer;
      }
    }
    std::vector<Event> events;
    w.set_input_handler([&](const Event& event) {
      events.push_back(event);
      return false;
    });
    auto send = [&](UINT msg, WPARAM wp, LPARAM lp) {
      SendMessageW(hwnd, msg, wp, lp);
    };
    send(WM_PAINT, 0, 0);
    send(WM_KEYDOWN, VK_F8, 1);
    send(WM_KEYUP, VK_F8, 0xc0000001);
    send(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(64, 80));
    check(GetCapture() == hwnd, "drag capture");
    send(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(160, 120));
    send(WM_LBUTTONUP, 0, MAKELPARAM(160, 120));
    check(GetCapture() != hwnd, "release");
    POINT point{64, 80};
    ClientToScreen(hwnd, &point);
    for (UINT msg : {WM_MOUSEWHEEL, WM_MOUSEHWHEEL})
      send(msg, MAKEWPARAM(MK_SHIFT, 60), MAKELPARAM(point.x, point.y));
    send(WM_IME_CHAR, 0xe9, 0);
    w.take_input_handler();
    auto has = [&](Kind kind) {
      return std::any_of(events.begin(), events.end(), [&](auto& e) {
        return e.kind == kind;
      });
    };
    check(has(Kind::down) && has(Kind::move) && has(Kind::up), "drag route");
    check(has(Kind::key_down) && has(Kind::key_up), "F8");
    check(std::any_of(events.begin(),
                      events.end(),
                      [](auto& e) {
                        return e.kind == Kind::input && e.text == "é";
                      }),
          "IME char");
    for (auto kind : {Kind::wheel, Kind::horizontal_wheel})
      check(std::any_of(events.begin(),
                        events.end(),
                        [&](auto& e) {
                          return e.kind == kind && e.shift && e.scroll && e.scroll->precise &&
                                 std::abs(e.scroll->originX * w.snapshot().scale - 64) < .1f &&
                                 (kind == Kind::wheel ? e.scroll->dy : e.scroll->dx) == .5f;
                        }),
            "wheel origin");
    send(WM_CLOSE, 0, 0);
    check(!w.valid() && b->window.valid() && !wake(), "sibling close");
    b->window.schedule_frame();
    c->ready = [&] {
      c->window.bounds(saved);
      auto restored = c->window.snapshot().outer;
      check(restored.x == saved.x && restored.y == saved.y && restored.w == saved.w && restored.h == saved.h,
            "restored bounds");
      b->window.close();
      c->window.close();
      done = true;
    };
    host->open(c);
  });
  check(host->run(app, {a, b}, Mode::warp) == 0 && done && !b->window.valid() && !c->window.valid(), "serial fixture");
  a.reset();
  check(weak.expired() && !wake(), "teardown");
}
void media() {
  ImageDecoder decoder;
  auto ppm = std::to_array<unsigned char>({'P', '6', '\n', '1', ' ', '1', '\n', '2', '5', '5', '\n', 255, 0, 0});
  auto pixel = decoder.decode(ppm);
  auto webp = std::to_array<unsigned char>({82, 73, 70, 70, 26, 0, 0, 0,  87, 69, 66, 80, 86,  80,  56,  76, 13,
                                            0,  0,  0,  47, 0,  0, 0, 16, 7,  16, 17, 17, 136, 136, 254, 7,  0});
  if (decoder.supports_webp()) {
    auto image = decoder.decode(webp);
    check(image && image->width == 1 && image->height == 1, "WIC WebP");
    std::cout << "WIC WebP available\n";
  } else
    std::cout << "WIC WebP absent\n";
  decoder.extensions["image/webp"] = [&](auto, auto, auto) {
    return pixel;
  };
  check(decoder.supports_webp() && decoder.decode(webp) == pixel, "signature dispatch");
  check(pixel && pixel->width == 1 && pixel->bgra[2] == 255, "default decoder");
  decoder.extensions["image/example"] = [&](auto bytes, auto, auto) {
    return bytes.size() == ppm.size() ? pixel : Bitmap{};
  };
  check(decoder.decode(ppm, " Image/Example; variant=test") == pixel, "MIME route");
  rejects<std::length_error>([&] {
    decoder.decode(ppm, "image/example", {}, {100, 0, 1});
  });
  std::stop_source stop;
  stop.request_stop();
  check(!decoder.decode(ppm, "image/example", stop.get_token()), "cancel");
  ParsedSvg svg(
      R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 40"><text x="4" y="28" fill="#ff0000" font-family="Example" font-size="20">A&amp;B</text></svg>)",
      [](const ParsedSvg::FontRequest& request) {
        check(request.family == L"Example" && request.size == 20, "font request");
        return std::make_shared<WindowsFont>("Segoe UI");
      });
  check(svg.labels.size() == 1 && svg.labels.front().value == L"A&B", "XML text");
  auto bitmap = svg.render(200, 80);
  check(std::any_of(bitmap->bgra.begin(),
                    bitmap->bgra.end(),
                    [](auto v) {
                      return v != 0;
                    }),
        "SVG letters");
}
void render(Mode mode) {
  SpriteAtlas atlas(16);
  auto make = [] {
    return std::make_shared<Image>(8, 8, std::vector<unsigned char>(256, 255));
  };
  auto tile = atlas.insert("tile", TextureKind::color, make);
  for (int i = 0; i < 12; i++) {
    auto old = tile;
    check(atlas.remove("tile"), "remove");
    tile = atlas.insert("tile", TextureKind::color, make);
    check(!atlas.valid(old) && atlas.valid(tile) && atlas.extract(tile)->bgra == make()->bgra, "atlas reuse");
  }
  auto size = atlas.texture_bytes();
  auto big = atlas.insert("big", TextureKind::color, [] {
    return std::make_shared<Image>(32, 8, std::vector<unsigned char>(1024, 80));
  });
  check(atlas.extract(big)->width == 32 && atlas.texture_bytes() == size + 1024 && atlas.remove("big") &&
            atlas.texture_bytes() == size,
        "oversize");
  SpriteBatch batch;
  batch.items = {{tile, {4, 4, 8, 8}, 0xffffff, 0, 1}, {tile, {40, 4, 8, 8}, 0xffffff, 0, 2}};
  batch.animations[1] = {Tick{}, Tween{0, 1, Tick(100), Ease::linear}, {}, {1, 0, 0, 1, 24, 0}};
  auto draw = [&](Tick t) {
    Scene s;
    Element rect{0, {0, 0, 64, 32}, "", Role::label, 0xff0000, 0};
    rect.gradient = 0x0000ff;
    s.add(rect);
    batch.paint_at(s, atlas, t);
    check(s.nodes.back().bounds.x == 40, "independent sprite");
    return render_bgra(s, 64, 32, 1, mode);
  };
  auto first = draw(Tick{}), mid = draw(Tick(50));
  check(first.size() == 8192 && first == draw(Tick{}) && first != mid, "repeatable frames");
  auto sample = [](const auto& data, int x, int y) {
    return std::span(data).subspan((y * 64 + x) * 4, 4);
  };
  for (int y = 5; y < 11; y++)
    for (int x = 5; x < 11; x++)
      check(std::ranges::equal(sample(first, x, y), sample(mid, x + 12, y)), "translated pixels");
  atlas.clear();
  batch.items[0].tile = batch.items[1].tile = atlas.insert("new", TextureKind::color, make);
  check(first == draw(Tick{}), "fresh tiles vs cached");
  for (int y = 0; y < 32; y++)
    for (int x = 0; x < 64; x++) {
      size_t k = (y * 64 + x) * 4;
      if (y >= 12 || y < 4 || x < 4 || x >= 24)
        check(std::ranges::equal(std::span(first).subspan(k, 4), std::span(mid).subspan(k, 4)), "bounded damage");
    }
}
int fonts(std::filesystem::path root, std::filesystem::path cjk) {
  if (!std::filesystem::exists(root / "GpuiVisualTofu.ttf") || !std::filesystem::exists(cjk))
    return 77;
  auto inspect = [](std::filesystem::path file, std::u32string_view points) {
    std::ifstream stream(file, std::ios::binary);
    std::vector<unsigned char> data(std::istreambuf_iterator<char>(stream), {});
    WindowsFont face(data);
    for (auto point : points)
      check(face.glyph(point, 16, false).index != 0, "fixture glyph");
  };
  inspect(root / "GpuiVisualTofu.ttf", U"A\u16A0\uE000\U00010000\U00010001\U000F0000🙂");
  inspect(root / "noto/NotoSansArabic-Regular.ttf", U"ع");
  inspect(root / "noto/NotoSansHebrew-Regular.ttf", U"א");
  inspect(root / "noto/NotoSansDevanagari-Regular.ttf", U"अ");
  inspect(cjk, U"汉あ한");
  return 0;
}

void comparison() {
  auto make = [](unsigned n) {
    std::vector<unsigned char> bytes(400, 255);
    std::fill_n(bytes.begin(), 4 * n, static_cast<unsigned char>(0));
    return std::make_shared<Image>(100, 1, std::move(bytes));
  };
  reference::Set a{{"gpu", {{"scene", make(10)}, {"same", make(0)}}},
                   {"cpu", {{"scene", make(11)}, {"same", make(0)}}}};
  auto run = [&](const auto& base, const auto& now, double margin = .02) {
    return reference::compare(base, now, margin, "comparison");
  };
  auto same = run(a, a);
  check(same.size() == 2 && !same[0].failed && !same[1].failed, "pair coverage");
  check(run(reference::Set{}, a).size() == 2 && run(a, reference::Set{}).front().failed, "platform changes");
  auto b = a;
  b["gpu"]["scene"] = make(13);
  auto pair = [](auto findings) {
    for (auto& f : findings)
      if (f.kind == "pair" && f.name.ends_with("/scene"))
        return f;
    throw std::logic_error("missing pair");
  };
  check(!pair(run(a, b)).failed, "margin");
  b["gpu"]["scene"] = make(60);
  check(!pair(run(b, a)).failed && pair(run(a, b)).failed, "growing difference");
  b["gpu"].erase("same");
  b["gpu"]["new"] = make(0);
  auto result = run(a, b);
  int count = 0;
  for (size_t i = 0; i < result.size(); ++i) {
    auto& f = result[i];
    if (f.kind == "added" || f.kind == "removed")
      count += !f.failed;
    if (f.kind == "changed")
      count += f.failed && std::filesystem::exists("comparison/" + std::to_string(i + 1) + "-after.pam");
  }
  std::ifstream file("comparison/report.json");
  std::string json(std::istreambuf_iterator<char>(file), {});
  check(count == 3 && json.find("\"failed\":true") != json.npos && json.find("\"failed\":false") != json.npos,
        "report");
}
}  // namespace
int main(int argc, char** argv) try {
  const std::span args(argv, static_cast<size_t>(argc));
  if (argc != 4)
    return 2;
  std::string name = args[1];
  if (name == "layout")
    layout();
  else if (name == "text")
    editing();
  else if (name == "lifecycle")
    lifecycle();
  else if (name == "native")
    native();
  else if (name == "media")
    media();
  else if (name == "compare")
    comparison();
  else if (name == "hardware" || name == "warp")
    render(name == "warp" ? Mode::warp : Mode::hardware);
  else if (name == "fonts")
    return fonts(args[2], args[3]);
  else
    return 2;
  return 0;
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
