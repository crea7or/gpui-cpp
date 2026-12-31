#include <gpui/assets.h>
#include <gpui/layout_cache.h>
#include <gpui/render_contracts.h>

#include <array>

#include "suite.h"
namespace g4 {
PORT(96) {
  reject<std::invalid_argument>([] {
    rasterize_svg(R"(<svg xmlns="http://www.w3.org/2000/svg"><image href="file:///fake.png"/></svg>)", 8, 8);
  });
}
PORT(643) {
  auto image = rasterize_svg(
      R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"><image href="data:image/gif;base64,R0lGODlhAQABAIAAAAAAAP///ywAAAAAAQABAAACAUwAOw==" width="10" height="10"/></svg>)svg",
      10,
      10);
  REQUIRE(image && image->width == 10);
  reject([] {
    rasterize_svg(R"(<svg><image href="C:/file.png"/></svg>)", 8, 8);
  });

  reject([] {
    rasterize_svg(
        R"(<svg xmlns="http://www.w3.org/2000/svg"><image href="https://example.invalid/a.png"/></svg>)", 8, 8);
  });
}
PORT(218) {
  ScrollAxis a;
  TestSession t;
  TestView v;
  a.filter(4, 1, {});
  t.draw(v);
  REQUIRE(a.filter(2, 1, Tick(2)).second == 0 && a.filter(1, 8, Tick(3)).first == 1);
}
PORT(447) {
  std::array<PathCommand, 3> path{
      {{PathCommand::Op::move, {0, 0}}, {PathCommand::Op::line, {NAN, 2}}, {PathCommand::Op::close}}};
  reject<std::invalid_argument>([&] {
    rasterize_path(path, 8, 8, 0xffffff);
  });
}
PORT(433) {
  ActionRegistry reg;
  for (char c = 'A'; c <= 'N'; ++c) {
    std::string name = "test.";
    name += c;
    reg.bind(name, [] {});
    REQUIRE(reg.build(name).name == name && reg.invoke(name));
  }
  REQUIRE(reg.names().size() == 14);

  ActionRegistry a;
  a.bind("editor.save", [] {});
  REQUIRE(a.build("editor.save").name == "editor.save");
  reject([&] {
    a.build("unknown");
  });
}
PORT(630) {
  Cascade c;
  StylePatch first, second;
  first.fontSize = 22.f;
  first.foreground = 42;
  second.fontSize = 16.f;
  c.set(1, first);
  c.set(2, second);
  auto result = c.resolve(button());
  REQUIRE(result.fontSize == 16 && result.foreground == 42u);
}
PORT(838) {
  ActionStack stack;
  std::vector<int> calls;
  stack.handlers.push_back([&] {
    calls.push_back(1);
    return true;
  });
  stack.handlers.push_back([&] {
    calls.push_back(2);
    stack.handlers.push_back([&] {
      calls.push_back(3);
      return true;
    });
    return stack.handlers.size() == 3;
  });
  stack.dispatch();
  REQUIRE(calls == std::vector<int>{2, 1});
  calls.clear();
  stack.dispatch();
  REQUIRE(calls == std::vector<int>{3, 2});

  ActionRegistry a;
  int n = 0;
  a.bind("save", [&] {
    ++n;
  });
  REQUIRE(a.invoke("save") && n == 1);
}
PORT(839) {
  ActionRegistry a;
  a.bind("save", [] {});
  REQUIRE(a.names() == std::vector<std::string>{"save"});
  a.unbind("save");
  REQUIRE(a.names().empty());
}
PORT(859) {
  InspectionSession inspector;
  Scene sample;
  sample.add(button());
  inspector.open(1);
  inspector.record(2, sample);
  REQUIRE(!inspector.hits.capacity());
  inspector.record(1, sample);
  REQUIRE(inspector.hits.size() == 1);
  inspector.open(0);
  REQUIRE(!inspector.hits.capacity());

  Scene a, b;
  a.add(button());
  b.add(button(2));
  REQUIRE(inspect(a, 1, 1).hit == 1 && inspect(b, 1, 1).hit == 2);
}
PORT(97) {
  std::istringstream stream("123456789");
  reject([&] {
    read_limited(stream, 4);
  });
  REQUIRE(stream.tellg() == 5);
}
PORT(320) {
  auto path = std::filesystem::path(__FILE__);
  auto n = std::filesystem::file_size(path);
  REQUIRE(read_asset(path, n).size() == n);
  reject([&] {
    read_asset(path, n - 1);
  });
}
PORT(321) {
  reject<std::invalid_argument>([] {
    read_asset(std::filesystem::current_path(), 20);
  });
}
PORT(322) {
  std::istringstream stream(std::string(9000, 'x'));
  reject([&] {
    read_limited(stream, 8200);
  });
  REQUIRE(stream.tellg() == 8201);
}
PORT(323) {
  Window w;
  w.scene.add(button());
  auto f = w.handle(1);
  w.request_focus(f);
  w.commit({});
  REQUIRE(!w.focus && !f.valid() && !w.request_focus(f));
}
PORT(370) {
  ImageAssets a;
  a.reader = [](auto, auto) {
    return std::vector<unsigned char>{1};
  };
  for (unsigned char value : std::array<unsigned char, 2>{1, 2})
    a.decoder.extensions["image/x" + std::to_string(value)] = [value](auto, auto, auto) {
      return std::make_shared<Image>(1, 1, std::vector<unsigned char>{value, 0, 0, 255});
    };
  BackgroundExecutor pool;
  ResourceCache<Bitmap> cache;
  for (int i : {1, 2, 1}) {
    a.mime = "image/x" + std::to_string(i);
    REQUIRE(a.load("asset://same")->bgra[0] == i && a.request(pool, cache, "asset://same").result.get()->bgra[0] == i);
  }
}
struct Link {
  std::unique_ptr<TextSystem> f = windows_text();
  std::unique_ptr<TextLayout> layout = f->shape("hello world\nnext", 50, true);
  InlineActions links{{{{0, 16}, 5}}};
  Id send(Kind k, float x = 1, float y = 1) { return links.dispatch(*layout, {k, x, y}); }
};
PORT(293) {
  Link l;
  auto rows = l.layout->lines();
  REQUIRE(rows.size() >= 3);
  for (auto line : rows) {
    l.send(Kind::down, 1, line.top + 1);
    REQUIRE(l.send(Kind::up, 1, line.top + 1) == 5);
  }
}
PORT(294) {
  Link l;
  l.send(Kind::move);
  REQUIRE(l.links.hovered == 5);
  l.send(Kind::move, 100, 1);
  REQUIRE(!l.links.hovered);
  l.send(Kind::move);
  REQUIRE(l.links.hovered == 5);
}
PORT(295) {
  Link l;
  l.send(Kind::down);
  REQUIRE(l.send(Kind::up) == 5);
  l.send(Kind::down);
  l.layout = l.f->shape("hello world\nnext", 50, true);
  REQUIRE(l.send(Kind::up) == 5);
}
PORT(296) {
  Link l;
  l.send(Kind::down);
  REQUIRE(!l.send(Kind::up, 100, 100) && !l.send(Kind::up));
}
PORT(297) {
  Link l;
  l.send(Kind::mouse_press);
  REQUIRE(!l.send(Kind::mouse_release) && !l.links.pressed);
}
PORT(221) {
  Window w;
  auto n = button();
  n.pressedColor = 7;
  w.scene.add(n);
  w.dispatch({Kind::down, 1, 1});
  Scene next = w.scene;
  w.refine(next);
  REQUIRE(next.nodes[0].color == 7);
}
PORT(659) {
  Layout l;
  l.style.height = 40;
  l.compute(100);
  l.compute(50);
  REQUIRE(l.bounds.w == 50 && l.bounds.h == 40);
}
PORT(660) {
  Layout parent;
  parent.padding = 5;
  parent.display = Display::block;
  parent.children.resize(1);
  parent.compute(90);
  auto detached = std::move(parent.children[0]);
  parent.children.clear();
  detached.bounds = {};
  window_layout(detached, {200, 300});
  REQUIRE(detached.bounds.x == 0 && detached.bounds.y == 0 && detached.bounds.w == 200);

  Layout p;
  p.display = Display::block;
  p.children.resize(1);
  p.padding = 5;
  p.compute(60);
  auto c = std::move(p.children[0]);
  c.compute(100);
  REQUIRE(c.bounds.w == 100);
}
PORT(664) {
  LayoutRegistry r;
  auto key = r.insert({});
  r.erase(key);
  auto next = r.insert({});
  r.get(next).style.height = 42;
  reject([&] {
    r.get(key);
  });
  REQUIRE(r.get(next).style.height == 42);
}
PORT(666) {
  float deviceWidth = 101;
  float width = measurement_limit(101, 1.2f);
  Layout leaf;
  leaf.measure = [](float) {
    return Metrics{40, 20};
  };
  leaf.compute(width);
  REQUIRE(std::ceil(leaf.bounds.w * 1.2f) == deviceWidth && leaf.bounds.h == 40);

  auto f = windows_text();
  auto t = f->shape("Fractional", 300, false, 15.5);
  REQUIRE(f->shape("Fractional", t->bounds().w + .01f, true, 15.5)->lines().size() == 1);
}
PORT(668) {
  Layout l;
  float scale = 1;
  l.measure = [&](float) {
    return Metrics{20 * scale, 12 * scale};
  };
  l.compute(100);
  REQUIRE(l.bounds.h == 20);
  scale = 1.5;
  l.compute(100);
  REQUIRE(l.bounds.h == 30);
}
PORT(670) {
  LayoutRegistry r;
  std::weak_ptr<int> probe;
  for (int i = 0; i < 40; ++i) {
    Layout l;
    auto token = std::make_shared<int>();
    probe = token;
    l.measure = [token](float) {
      return Metrics{1, 1};
    };
    auto id = r.insert(std::move(l));
    r.erase(id);
  }
  REQUIRE(probe.expired());
}
PORT(671) {
  Layout p;
  p.display = Display::row;
  p.baseline = true;
  for (float ascent : {12.f, 18.f}) {
    Layout c;
    c.style.width = 40;
    c.measure = [=](float) {
      return Metrics{20, ascent};
    };
    p.children.push_back(c);
  }
  p.compute(120);
  auto& a = p.children[0];
  auto& b = p.children[1];
  REQUIRE(a.bounds.y + a.ascent == b.bounds.y + b.ascent && a.bounds.y > b.bounds.y);
}
PORT(814) {
  Layout l;
  l.compute(640);
  REQUIRE(l.bounds.w == 640);
}
PORT(815) {
  Layout root;
  root.style.width = 300;
  root.style.height = 200;
  REQUIRE(window_layout(root, {900, 800}) == Rect{0, 0, 300, 200});

  Layout l;
  l.style.height = 40;
  l.compute(150);
  REQUIRE(l.bounds.w == 150 && l.bounds.h == 40);
}
}  // namespace g4
