#include <gpui/animation_clock.h>
#include <gpui/frame_geometry.h>
#include <gpui/image_request.h>

#include "suite.h"
namespace g4 {
PORT(1) {
  TestSession app;
  TestView view;
  view.scene.add(button());
  app.draw(view);
  Spring phase;
  app.click(view, 4, 4);
  for (auto [kind, id] : view.events)
    if (id == 1 && kind == Kind::up)
      phase.target = 1;
  phase.advance(Tick(2000));
  REQUIRE(phase.position == 1);

  Spring s;
  s.target = 10;
  s.advance(Tick(30));
  auto before = s.position;
  s.target = -10;
  s.advance(Tick(300));
  REQUIRE(s.position < before);
}
PORT(24) {
  TestSession app;
  TestView view;
  int rendered = 0;
  view.during = [&] {
    ++rendered;
  };
  app.draw(view);
  app.app.defer([&] {
    app.frame.invalidate();
  });
  app.advance({});
  if (app.frame.needs_frame())
    app.draw(view);
  REQUIRE(rendered == 2);

  TestSession t;
  TestView v;
  t.draw(v);
  t.app.defer([&] {
    t.frame.invalidate();
  });
  t.advance({});
  REQUIRE(t.frame.needs_frame());
}
PORT(46) {
  TestSession app;
  TestView view;
  auto bounds = app.surface.content();
  for (float scale : {1.f, 1.25f, 2.f}) {
    app.surface.scale = scale;
    app.draw(view);
    REQUIRE(app.surface.content() == bounds && app.renderer.last.nodes.empty());
  }

  TestSession t;
  TestView v;
  v.scene.add(button());
  t.draw(v);
  t.surface.scale = 2;
  t.draw(v);
  REQUIRE(t.renderer.last.nodes.at(0).bounds.w == 40);
}
PORT(124) {
  AnchorOptions a;
  Rect area{0, 0, 100, 100}, parent{8, 15, 10, 10};
  REQUIRE(a.place(1, 2, 5, 5, area, parent).y == 2);
  a.local = true;
  REQUIRE(a.place(1, 2, 5, 5, area, parent).y == 17);
}
PORT(125) {
  auto r = AnchorOptions{}.place(99, -1, 20, 15, {0, 0, 100, 100});
  REQUIRE(r.x == 80 && r.y == 0);
}
PORT(126) {
  AnchorOptions a;
  a.local = a.flip = true;
  auto r = a.place(10, 10, 20, 20, {0, 0, 100, 100}, {85, 80, 10, 10});
  REQUIRE(r.x == 75 && r.y == 70);
}
PORT(127) {
  auto r = anchored({10, 90, 10, 10}, 30, 40, {0, 0, 100, 100});
  REQUIRE(r.y == 50);
}
PORT(128) {
  AnchorOptions a;
  a.flip = true;
  for (auto corner : {Anchor::topLeft, Anchor::topRight, Anchor::bottomLeft, Anchor::bottomRight}) {
    a.corner = corner;
    for (float x : {1.f, 50.f, 99.f}) {
      auto r = a.place(x, x, 20, 20, {0, 0, 100, 100});
      REQUIRE(r.x >= 0 && r.x <= 80 && r.y >= 0 && r.y <= 80);
    }
  }
}
PORT(129) {
  AnchorOptions opt;
  opt.flip = true;
  for (float x : {5.f, 95.f})
    for (float y : {5.f, 95.f}) {
      auto pos = attached_menu(opt, {0, 0, 100, 100}, {x, y}, {2, 3}, {20, 20});
      REQUIRE(pos.x == (x == 5 ? 7 : 73) && pos.y == (y == 5 ? 8 : 72));
    }

  AnchorOptions a;
  a.flip = true;
  auto r = a.place(25, 95, 20, 20, {0, 0, 100, 100});
  REQUIRE(r.x == 25 && r.y == 75);
}
PORT(130) {
  AnchorOptions opt;
  opt.margins = {1, 2, 3, 4};
  REQUIRE(attached_menu(opt, {0, 0, 100, 100}, {90, 90}, {0, 0}, {200, 300}, 5) == Rect{6, 7, 200, 300});
  REQUIRE(attached_menu(opt, {0, 0, 100, 100}, {90, 90}, {0, 0}, {10, 10}, 5) == Rect{82, 81, 10, 10});

  AnchorOptions a;
  a.margins = {3, 4, 5, 6};
  auto r = a.place(100, 100, 10, 10, {0, 0, 100, 100});
  REQUIRE(r.x == 85 && r.y == 84);
}
PORT(131) {
  Animation<float> a{10, {0, 1, Tick(100), Ease::linear}, [](float& n, float x) {
                       n += 20 * x;
                     }};
  REQUIRE(a.sample(Tick(50)) == 20 && a.sample(Tick(100)) == 30);
}
PORT(132) {
  SpringAnimation a({0, 0, 10});
  a.step(Tick(50));
  REQUIRE(a.current().position > 0 && a.current().position < 10);
}
PORT(133) {
  SpringAnimation a({0, 0, 1});
  a.step(Tick(10));
  auto v = a.current().velocity;
  a.retarget(3);
  REQUIRE(a.current().velocity == v && v > 0);
}
PORT(134) {
  SpringAnimation a({0, 0, 1});
  a.step(Tick(50));
  auto v = a.current().velocity;
  a.pause();
  REQUIRE(!a.step(Tick(100)));
  a.resume();
  REQUIRE(a.current().velocity == v && v != 0 && a.step(Tick(1)));
}
PORT(135) {
  SpringAnimation a({0, 0, 1});
  a.step(Tick(50));
  a.stop();
  a.resume();
  REQUIRE(a.current().velocity == 0 && a.step(Tick(10)));
}
PORT(136) {
  SpringAnimation a({2, 0, 5}), b({2, 0, 5});
  a.step(Tick(50));
  a.cancel();
  b.complete();
  REQUIRE(a.current().position == 2 && b.current().position == 5 && !a.step(Tick(20)) && !b.step(Tick(20)));
}
PORT(137) {
  SpringAnimation a({0, 0, 1});
  REQUIRE(!a.step(Tick(1), true) && a.current().position == 1 && !a.current().velocity);
}
PORT(138) {
  AnimationClock loop{{{Tick(100), Tick(20), true}}};
  int frames = 0;
  for (int i = 0; i < 400; ++i)
    if (loop.poll(Tick(i)))
      ++frames;
  REQUIRE(frames == 20);

  Animation<float> a{0, {0, 1, Tick(100), Ease::linear, true}, [](float& n, float x) {
                       n = x;
                     }};
  REQUIRE(a.phase(Tick(500)) == AnimationPhase::running && near(a.sample(Tick(550)), .5));
}
PORT(149) {
  Animation<float> a{0, {0, 1, Tick(100), Ease::linear, true}, [](float& n, float x) {
                       n = x;
                     }};
  REQUIRE(a.sample({}, true) == 1 && a.sample(Tick(123), true) == 1);
}
PORT(143) {
  AnimationClock once{{{Tick{1000}, Tick{250}}}};
  AnimationClock repeating{{{Tick{1000}, Tick{250}, true}}};
  for (int step = 0; step <= 6; ++step) {
    Tick time{step * 250};
    REQUIRE(repeating.poll(time) == (step % 4) * .25f);
    auto progress = once.poll(time);
    if (step <= 4)
      REQUIRE(progress == step * .25f);
    else
      REQUIRE(!progress);
  }
  AnimationClock loop{{{Tick(50), {}}, {Tick(100), {}, true}}};
  REQUIRE(loop.poll(Tick(50)) == 1 && loop.poll(Tick(50)) == 0 && loop.poll(Tick(200)) == .5f);

  Tween t{1, 4, Tick(100), Ease::linear, true};
  REQUIRE(t.sample(Tick(100)) == 4 && t.sample(Tick(200)) == 1);
}
PORT(146) {
  AnimationClock loop{{{Tick{}, {}, true}}};
  REQUIRE(loop.poll({}) == 1 && !loop.poll({}) && !loop.poll(Tick(10)));

  Tween t{1, 4, Tick(0)};
  REQUIRE(t.sample(Tick{}) == 4);
}
PORT(152) {
  Scene s;
  s.add(button());
  auto child = button(2);
  child.clip = Rect{0, 0, 10, 10};
  s.defer(child);
  s.prepare();
  REQUIRE(s.hit(5, 5) == 2 && s.hit(20, 5) == 1);
}
PORT(153) {
  Scene s;
  s.defer(button(3), 3);
  s.defer(button(2), 2);
  s.add(button());
  s.prepare();
  REQUIRE(s.hit(1, 1) == 3);
}
PORT(154) {
  TestSession ui;
  TestView menu;
  menu.scene.add(button());
  auto inside = button(3);
  inside.parent = 1;
  menu.scene.defer(inside, 3);
  menu.scene.defer(button(2), 1);
  for (int i = 0; i < 3; ++i) {
    ui.draw(menu);
    ui.click(menu, 1, 1);
    REQUIRE(menu.events.back().second == 3);
  }

  TestSession t;
  TestView v;
  v.scene.defer(button(2), 20);
  v.scene.add(button());
  for (int i = 0; i < 3; i++) {
    t.draw(v);
    REQUIRE(t.frame.window.scene.hit(5, 5) == 2);
  }
}
PORT(156) {
  ImageSequence empty;
  TestSession ui;
  TestView image;
  auto node = button();
  node.image = empty.image();
  image.scene.add(node);
  REQUIRE(ui.draw(image) && !ui.renderer.last.nodes[0].image);

  TestView v;
  TestSession t;
  v.scene.add(button());
  REQUIRE(t.draw(v));
}
PORT(176) {
  HoverTracker group;
  int transitions = 0;
  group.change = [&](bool) {
    ++transitions;
  };
  for (auto id : {1, 1, 1, 0, 0})
    group.set(id);
  REQUIRE(transitions == 2);

  TestSession t;
  TestView v;
  auto a = button(), b = button(2, 60);
  a.group = b.group = 10;
  b.groupHoverColor = 42;
  v.scene.add(a);
  v.scene.add(b);
  t.draw(v);
  t.input(v, {Kind::move, 2, 2});
  t.draw(v);
  REQUIRE(t.renderer.last.nodes[1].color == 42);
  t.input(v, {Kind::leave});
  t.draw(v);
  REQUIRE(t.renderer.last.nodes[1].color == b.color);
}
PORT(177) {
  TestSession t;
  TestView v;
  v.scene.add(button());
  t.draw(v);
  t.input(v, {Kind::move, 1, 1});
  REQUIRE(t.frame.window.hover == 1);
  v.scene.nodes[0].bounds.x = 80;
  t.draw(v);
  REQUIRE(!t.frame.window.hover);
}
PORT(179) {
  HoverTracker listener;
  listener.independent = true;
  std::vector<bool> log;
  listener.change = [&](bool value) {
    log.push_back(value);
  };
  listener.set(1);
  listener.key();
  REQUIRE(log.size() == 1);
  listener.set(0);
  listener.set(1);
  listener.set(0);
  REQUIRE(log == std::vector<bool>{true, false, true, false});

  Window w;
  w.scene.add(button());
  w.dispatch({Kind::move, 1, 1});
  w.dispatch({Kind::key_down});
  REQUIRE(w.hover == 1);
}
PORT(180) {
  Window w;
  w.scene.add(button());
  w.dispatch({Kind::move, 1, 1});
  w.dispatch({Kind::down, 1, 1});
  REQUIRE(w.hover == 1 && w.pressed == 1);
}
struct Tip : TooltipState {
  Scene scene;
  Tip() {
    scene.add(button());
    pointer(scene, {Kind::move, 5, 5}, {});
  }
  Id at(int ms) { return visible(scene, 5, 5, Tick(ms)); }
};
PORT(186) {
  Tip t;
  t.touch(1);
  REQUIRE(t.at(1) == 1);
  t.pointer(t.scene, {Kind::up}, Tick(10));
  REQUIRE(!t.at(20));
}
PORT(187) {
  Tip t;
  t.scene.nodes.clear();
  REQUIRE(!t.at(10));
  t.scene.add(button());
  REQUIRE(!t.at(600));
}
PORT(188) {
  Tip t;
  t.cancel();
  t.delay = Tick(20);
  t.pointer(t.scene, {Kind::move, 5, 5}, Tick(10));
  REQUIRE(!t.at(29) && t.at(30) == 1);
}
PORT(189) {
  Tip t;
  REQUIRE(t.at(500) == 1);
  t.scene.nodes.clear();
  REQUIRE(!t.at(501));
}
PORT(190) {
  Tip t;
  t.pointer(t.scene, {Kind::wheel}, Tick(100));
  REQUIRE(!t.at(501));
}
PORT(191) {
  Tip t;
  REQUIRE(t.at(500) == 1);
  t.scene.nodes[0].clip = Rect{0, 0, 2, 2};
  REQUIRE(!t.at(501));
}
PORT(192) {
  Tip t;
  t.scene.nodes[0].bounds.x = 60;
  REQUIRE(!t.at(500));
}
PORT(193) {
  Tip t;
  REQUIRE(t.at(500) == 1);
  t.pointer(t.scene, {Kind::leave}, Tick(510));
  REQUIRE(!t.at(511));
}
PORT(201) {
  Window w;
  w.scene.add(button());
  w.dispatch({Kind::down, 2, 2});
  w.dispatch({Kind::key_down});
  REQUIRE(w.dispatch({Kind::up, 2, 2}) == 1);
}
PORT(368) {
  TestSession t;
  TestView v;
  v.scene.add(button());
  t.draw(v);
  t.frame.window.state<int>(1) = 9;
  t.frame.invalidate();
  t.draw(v);
  REQUIRE(t.frame.window.state<int>(1) == 9);
}
PORT(374) {
  TestSession ui;
  TestView view;
  view.scene.add(button());
  ui.draw(view);
  ui.click(view, 4, 4);
  ui.input(view, {Kind::activate});
  REQUIRE(std::any_of(view.events.begin(), view.events.end(), [](auto& e) {
    return e.first == Kind::activate && e.second == 1;
  }));

  TestView v;
  TestSession t;
  v.scene.add(button());
  t.draw(v);
  t.click(v, 2, 2);
  REQUIRE(v.events.front().first == Kind::down && v.events.back().first == Kind::up);
}
PORT(575) {
  auto a = test_seeds(45, 20);
  REQUIRE(a == test_seeds(45, 20) && a != test_seeds(44, 20));
}
void compare_frames(uint32_t seed, bool nested, bool change) {
  TestView v;
  TestSession t;
  std::mt19937 gen(seed);
  for (Id i = 1; i <= 20; i++) {
    auto n = button(i, float(i) * 20);
    if (nested && i > 1)
      n.parent = i / 2;
    v.scene.add(n);
  }
  for (int turn = 0; turn < 8; ++turn) {
    if (change)
      v.scene.nodes[gen() % 20].color = gen() & 0xffffff;
    t.draw(v);
    TestSession fresh;
    fresh.draw(v);
    auto& a = t.renderer.last;
    auto& b = fresh.renderer.last;
    REQUIRE(a.nodes.size() == 20 && a.nodes.size() == b.nodes.size());
    for (size_t i = 0; i < a.nodes.size(); i++)
      REQUIRE(a.nodes[i].id == b.nodes[i].id && a.nodes[i].parent == b.nodes[i].parent &&
              a.nodes[i].color == b.nodes[i].color);
  }
}
PORT(577) {
  constexpr unsigned replaySeed = 577;
  std::mt19937 rng(replaySeed);
  Scene original;
  std::unordered_set<Id> unique;
  for (Id i = 1; i <= 100; ++i) {
    Id id = (Id(rng()) << 32) | i;
    original.add(button(id));
    REQUIRE(unique.insert(id).second);
  }
  original.prepare();
  for (auto& n : original.nodes)
    REQUIRE(unique.erase(n.id));
  REQUIRE(unique.empty());
  compare_frames(577, true, false);
}
PORT(579) {
  for (unsigned seed = 1; seed <= 4; ++seed)
    compare_frames(seed, seed % 2 != 0, true);
  compare_frames(579, false, true);
}
PORT(580) {
  TestSession ui;
  TestView controls;
  int rendered = 0;
  controls.during = [&] {
    ++rendered;
  };
  for (Id id = 1; id <= 4; ++id)
    controls.scene.add(button(id, float(id) * 50));
  ui.draw(controls);
  for (int i = 1; i <= 4; ++i) {
    ui.click(controls, static_cast<float>(i) * 50.f + 1, 1);
    ui.draw(controls);
    REQUIRE(ui.frame.window.focus == Id(i));
  }
  REQUIRE(rendered == 5);

  TestSession t;
  TestView v;
  v.scene.add(button());
  t.draw(v);
  t.click(v, 3, 3);
  REQUIRE(t.frame.window.focus == 1 && t.renderer.last.nodes[0].id == 1);
}
PORT(583) {
  for (auto seed : test_seeds(583, 5))
    compare_frames(seed, true, true);
  compare_frames(583, true, true);
}
PORT(591) {
  TestSession t;
  TestView v;
  v.scene.add(button());
  t.draw(v);
  v.scene.add(button());
  reject([&] {
    t.draw(v);
  });
  REQUIRE(t.renderer.last.nodes.size() == 1 && t.frame.window.scene.nodes.size() == 1);
}
PORT(595) {
  Scene s;
  s.add(button());
  s.defer(button(2));
  s.prepare();
  REQUIRE(s.nodes.back().id == 2 && s.hit(1, 1) == 2);
}
PORT(596) {
  Scene layers;
  layers.defer(button(8));
  layers.add(button(7));
  LayerJournal j;
  j.append(layers);
  REQUIRE(j.commands.front().id == 7 && j.commands.back().id == 8 && j.batches() == 2);

  Scene s;
  s.add(button());
  auto e = button(2);
  e.parent = 1;
  s.defer(e);
  s.prepare();
  REQUIRE(s.hit(1, 1) == 2);
}
PORT(616) {
  REQUIRE(iteration_seeds(5, {1, 4, 9}) == std::vector<uint32_t>{1, 4, 9});
  auto list = iteration_seeds(4, {}, 33);
  REQUIRE(list.front() == 33 && std::count(list.begin(), list.end(), 33u) == 1);

  auto seeds = test_seeds(123, 3);
  REQUIRE(seeds.size() == 3 && seeds.front() == 123 && test_seeds(123, 0).empty());
}
PORT(618) {
  Tween t{-7, 5, Tick(100), Ease::linear};
  REQUIRE(t.sample(Tick(50)) == -1 && t.sample(Tick(100)) == 5);
}
PORT(661) {
  TestSession ui;
  TestView view;
  view.scene.add(button());
  for (bool visible : {true, false, true}) {
    view.scene.nodes[0].visible = visible;
    view.scene.nodes[0].bounds.x = 50;
    ui.draw(view);
    REQUIRE(bool(ui.frame.window.scene.hit(52, 2)) == visible);
  }

  TestSession t;
  TestView v;
  v.scene.add(button());
  v.scene.nodes[0].visible = false;
  t.draw(v);
  REQUIRE(!t.frame.window.scene.hit(1, 1));
  v.scene.nodes[0].visible = true;
  t.draw(v);
  REQUIRE(t.frame.window.scene.hit(1, 1) == 1);
}
PORT(779) {
  std::promise<int> p;
  auto f = p.get_future();
  REQUIRE(!ready_within(f, Tick{}));
  p.set_value(5);
  REQUIRE(ready_within(f, Tick{}) && f.get() == 5);
}
PORT(780) {
  Window w;
  w.scene.add(button());
  w.state<int>(1) = 42;
  auto& n = w.state<int>(1);
  ++n;
  REQUIRE(w.state<int>(1) == 43);
}
PORT(782) {
  Window a, b;
  for (auto p : {&a, &b}) {
    p->scene.add(button());
    REQUIRE(p->request_focus(p->handle(1)));
  }
  auto h = a.handle(1);
  a.commit({});
  REQUIRE(!h.valid() && !a.focus && b.focus == 1);
}
PORT(785) {
  FramePacer pace;
  pace.request({});
  REQUIRE(pace.wake({}, {}));
  pace.end({}, true, true);
  pace.request(Tick(1));
  REQUIRE(!pace.wake(Tick(2), Tick(16)) && pace.wake(Tick(16), Tick(16)));

  TestSession t;
  TestView v;
  t.surface.visible = false;
  REQUIRE(!t.draw(v) && t.frame.needs_frame());
  t.surface.visible = true;
  REQUIRE(t.draw(v) && !t.frame.needs_frame());
}
PORT(789) {
  TestSession t;
  TestView v;
  t.surface.visible = false;
  REQUIRE(!t.draw(v));
  t.surface.visible = true;
  REQUIRE(t.draw(v));
}
PORT(793) {
  Surface s{640, 480, 1, {}, {}};
  auto b = s.content();
  REQUIRE(!b.x && !b.y && b.w == 640 && b.h == 480);
}
PORT(805) {
  TestSession ui;
  TestView view;
  auto previous = ui.surface.content();
  ui.surface.scale = 2;
  ui.draw(view);
  REQUIRE(ui.surface.content() == previous);
  ui.surface.width = 550;
  ui.draw(view);
  REQUIRE(ui.surface.content().w == 550 && ui.surface.scale == 2);

  TestSession t;
  TestView v;
  v.scene.add(button());
  t.draw(v);
  t.surface.scale = 1.5;
  t.surface.width = 800;
  t.draw(v);
  REQUIRE(t.renderer.last.nodes[0].bounds.w == 40 && t.surface.scale == 1.5);
}
PORT(813) {
  TestSession t;
  TestView v;
  v.during = [&] {
    t.frame.invalidate();
  };
  t.draw(v);
  REQUIRE(t.frame.needs_frame());
  v.during = {};
  t.draw(v);
  REQUIRE(!t.frame.needs_frame());
}
PORT(820) {
  Window w;
  for (Id i = 1; i <= 3; i++)
    w.scene.add(button(i));
  w.request_focus(w.handle(1));
  w.focusOut = [&](Id id) {
    if (id == 1)
      w.request_focus(w.handle(3));
  };
  w.request_focus(w.handle(2));
  REQUIRE(w.focus == 3);
}
PORT(851) {
  TestSession t;
  TestView v;
  v.scene.add(button());
  t.draw(v);
  v.scene.nodes[0].id = 2;
  v.during = [&] {
    REQUIRE(t.frame.window.scene.hit(1, 1) == 1);
  };
  t.draw(v);
  REQUIRE(t.frame.window.scene.hit(1, 1) == 2);
}
PORT(853) {
  TestSession ui;
  TestView view;
  view.scene.add(button());
  ui.draw(view);
  ui.click(view, 2, 2);
  view.during = [] {
    throw std::logic_error("retry");
  };
  reject([&] {
    ui.draw(view);
  });
  view.during = {};
  ui.draw(view);
  REQUIRE(ui.frame.window.focus == 1 && ui.frame.window.scene.hit(2, 2) == 1);

  TestSession t;
  TestView v;
  v.scene.add(button());
  t.draw(v);
  t.click(v, 1, 1);
  v.during = []() {
    throw std::runtime_error("rollback");
  };
  reject([&] {
    t.draw(v);
  });
  REQUIRE(t.frame.window.focus == 1 && t.frame.needs_frame());
}
struct Tree : AccessibleSubtree {
  Tree() : AccessibleSubtree(button()) {
    add(button(2));
    add(button(3), 2);
    add(button(4));
  }
  Scene finish() {
    Scene s;
    std::move(*this).append_to(s.nodes);
    return s;
  }
};
PORT(861) {
  Tree t;
  t.activate(1, 2);
  REQUIRE(t.finish().accessible_focus(1) == 2);
}
PORT(862) {
  Tree t;
  t.activate(1, 3);
  REQUIRE(t.finish().accessible_focus(1) == 3);
}
PORT(863) {
  Tree t;
  t.activate(2, 3);
  REQUIRE(t.finish().accessible_focus(4) == 4);
}
PORT(864) {
  Tree t;
  t.activate(1, 3);
  REQUIRE(t.finish().accessible_focus(0) == 0);
}
PORT(865) {
  Tree t;
  REQUIRE(t.finish().accessible_focus(2) == 2);
}
PORT(866) {
  Tree t;
  auto s = t.finish();
  REQUIRE(s.ancestor(1, 3) && !s.ancestor(1, 1) && !s.ancestor(4, 3));
}
PORT(867) {
  Tree t;
  t.activate(1, 2);
  reject<std::invalid_argument>([&] {
    t.activate(1, 3);
  });
  REQUIRE(t.finish().accessible_focus(1) == 2);
}
PORT(868) {
  Tree t;
  t.focus(2);
  reject<std::invalid_argument>([&] {
    t.focus(3);
  });
  REQUIRE(t.focus() == 2);
}
PORT(869) {
  Tree tree;
  tree.focus(3);
  REQUIRE(tree.focus() == 3 && tree.finish().nodes.size() == 4);

  Tree t;
  reject([&] {
    t.focus(5);
  });
}
PORT(870) {
  Tree t;
  reject<std::invalid_argument>([&] {
    t.activate(1, 1);
  });
  REQUIRE(t.finish().accessible_focus(1) == 1);
}
PORT(871) {
  Tree t;
  t.activate(1, 2);
  reject<std::invalid_argument>([&] {
    t.activate(1, 4);
  });
  REQUIRE(t.finish().accessible_focus(1) == 2);
}
PORT(872) {
  Tree t;
  t.activate(2, 3);
  REQUIRE(t.finish().accessible_focus(1) == 1);
}
PORT(873) {
  Tree t;
  t.transaction([](auto& x) {
    x.add(button(5), 2);
    return false;
  });
  t.add(button(6), 2);
  auto s = t.finish();
  REQUIRE(s.nodes.size() == 5 && s.ancestor(2, 6) && !s.ancestor(2, 5));
}
PORT(874) {
  Tree t;
  t.activate(1, 2);
  t.transaction([](auto& x) {
    x.activate(2, 3);
    return false;
  });
  auto s = t.finish();
  REQUIRE(s.accessible_focus(1) == 2 && s.accessible_focus(2) == 2);
}
PORT(875) {
  Tree t;
  reject([&] {
    t.add(button(2, 200));
  });
  REQUIRE(t.finish().nodes[1].bounds.x == 0);
}
PORT(876) {
  Tree t;
  t.transaction([](auto& x) {
    x.transaction([](auto& y) {
      y.add(button(5));
      y.focus(5);
      return true;
    });
    return false;
  });
  REQUIRE(t.focus() == 0 && t.finish().nodes.size() == 4);
}
PORT(877) {
  Tree t;
  t.transaction([](auto& x) {
    x.transaction([](auto& y) {
      y.focus(2);
      return false;
    });
    x.focus(3);
    return false;
  });
  t.focus(1);
  REQUIRE(t.focus() == 1);
}
struct Tabs : Window {
  void add(Id id, int order = 0, std::vector<int> path = {}, bool enabled = true) {
    auto e = button(id);
    e.tabStop = enabled;
    e.tabIndex = order;
    e.tabGroup = path;
    scene.add(e);
  }
  void sequence(std::initializer_list<Id> ids) {
    for (auto id : ids) {
      dispatch({Kind::next});
      REQUIRE(focus == id);
    }
  }
};
PORT(209) {
  Tabs t;
  t.add(1, 1);
  t.add(2, 1, {1});
  t.add(3, 2);
  t.sequence({1, 2, 3});
}
PORT(210) {
  Tabs tab;
  tab.add(1, 5);
  tab.add(2, 2);
  tab.add(3, 1, {}, false);
  tab.sequence({2, 1, 2});

  Tabs t;
  t.add(1, 4);
  t.add(2, 1);
  t.sequence({2, 1});
}
PORT(912) {
  Tabs t;
  t.add(1);
  t.add(2);
  t.sequence({1, 2, 1});
  t.dispatch({Kind::previous});
  REQUIRE(t.focus == 2);
}
PORT(913) {
  Tabs t;
  t.add(1, 0, {}, false);
  t.add(2);
  t.sequence({2, 2});
}
PORT(914) {
  Tabs with;
  with.add(1, 1);
  with.add(2, 1, {}, false);
  with.add(3, 1);
  with.sequence({1, 3, 1});

  Tabs t;
  t.add(2, 1);
  t.add(1, 1);
  t.sequence({2, 1, 2});
}
PORT(915) {
  Tabs t;
  t.add(1, 2);
  t.add(2, 5);
  t.sequence({1});
  t.add(3, 3);
  t.sequence({3, 2});
}
PORT(916) {
  Tabs t;
  t.add(1);
  t.add(2, 1, {}, false);
  t.add(3, 2);
  t.sequence({1, 3, 1});
}
PORT(917) {
  Tabs t;
  t.add(1, 0, {}, false);
  t.add(2, 0, {}, false);
  t.sequence({0});
}
PORT(918) {
  Tabs t;
  t.add(1, 4);
  t.add(2, 9, {2});
  t.sequence({2, 1});
}
PORT(919) {
  Tabs t;
  t.add(1, 0, {2});
  t.add(2, 0, {1});
  t.sequence({2, 1});
}
PORT(920) {
  Tabs t;
  t.add(1, 2, {1});
  t.add(2, 5, {1, 1});
  t.sequence({2, 1});
}
PORT(921) {
  Tabs t;
  t.add(1, 1, {2, 1});
  t.add(2, 2, {2, 2});
  t.sequence({1, 2});
}
PORT(922) {
  Tabs t;
  t.add(1, 4, {3, 2});
  t.add(2, 1, {3, 1});
  t.add(3, 1, {3, 2});
  t.sequence({2, 3, 1});
}
PORT(990) {
  TestSession t;
  TestView v;
  t.surface.visible = false;
  int calls = 0;
  v.during = [&] {
    ++calls;
  };
  t.draw(v);
  REQUIRE(calls == 0);
}
PORT(992) {
  FrameSchedule s;
  REQUIRE(!s.begin({}));
  s.request({});
  REQUIRE(s.begin({}));
  s.finish({}, true);
  REQUIRE(!s.begin(Tick(1)));

  TestSession t;
  TestView v;
  t.draw(v);
  REQUIRE(!t.frame.needs_frame());
  t.frame.invalidate();
  REQUIRE(t.frame.needs_frame());
}
PORT(996) {
  FrameSchedule s;
  s.request({});
  REQUIRE(s.begin({}));
  s.request(Tick(1));
  s.finish({}, true);
  REQUIRE(s.begin(Tick(1)));

  TestSession t;
  TestView v;
  v.during = [&] {
    t.frame.invalidate();
  };
  REQUIRE(t.draw(v) && t.frame.needs_frame());
}
PORT(997) {
  FrameSchedule s;
  s.request({});
  REQUIRE(s.begin({}));
  s.finish({}, false);
  REQUIRE(s.begin(Tick(1)));
  s.finish(Tick(1), true);
  REQUIRE(!s.begin(Tick(2)));

  TestSession t;
  TestView v;
  t.surface.attached = false;
  REQUIRE(!t.draw(v) && t.frame.needs_frame());
  t.surface.attached = true;
  REQUIRE(t.draw(v));
}
PORT(1047) {
  TestSession t;
  TestView v;
  v.scene.add(button());
  REQUIRE(t.draw(v) && t.renderer.last.nodes.size() == 1);
}
}  // namespace g4
