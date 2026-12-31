#include <gpui/frame.h>
#include <gpui/layout.h>

#include <iostream>
#include <random>

#include "../../src/core/keys.h"
using namespace gpui;
#define CHECK(x) ((x) ? void() : throw std::runtime_error(#x))
struct Redraw : Renderer {
  Frame* owner = nullptr;
  void draw(const Scene&, float) override { owner->invalidate(); }
};
struct Counter : View {
  Scene render(float w, float h, Id) override {
    Layout parent;
    parent.display = Display::block;
    parent.padding = 4;
    parent.foreground = 0x33aaff;
    parent.element = Element{1, {}, "panel", Role::button};
    parent.element->opacity = .75f;
    parent.children.resize(1);
    parent.children[0].style.height = 32;
    parent.children[0].element = Element{2, {}, "tap"};
    return parent.compose(w, h);
  }
  void event(const Event&, Id) override {}
};
int main() {
  Shortcuts keys;
  auto ctrl = [&](unsigned code, int ms) {
    return keys.key(code, true, false, false, false, false, Tick(ms));
  };
  CHECK(ctrl('F', 0) == Command::search);
  CHECK(ctrl('O', 1) == Command::pass);
  CHECK(keys.key('O', true, false, false, false, false, Tick(2), true) == Command::open);
  CHECK(keys.key('O', true, false, false, false, false, Tick(3), true, true) == Command::cancel);
  Window order;
  order.scene.add({7, {0, 0, 10, 10}, "first"});
  order.scene.add({8, {0, 10, 10, 10}, "skip", Role::label});
  order.scene.add({9, {0, 20, 10, 10}, "field", Role::edit});
  order.scene.add({10, {0, 30, 10, 10}, "last"});
  for (Id expected : {7, 9, 10, 7}) {
    order.dispatch({Kind::next});
    CHECK(order.focus == expected);
  }
  for (Id expected : {10, 9, 7, 10}) {
    order.dispatch({Kind::previous});
    CHECK(order.focus == expected);
  }
  CHECK(ctrl('K', 10) == Command::prefix && ctrl('R', 1009) == Command::refresh);
  CHECK(ctrl('K', 1100) == Command::prefix && ctrl('R', 2100) == Command::pass);
  CHECK(ctrl('K', 2110) == Command::prefix);
  CHECK(keys.key('K', true, false, false, false, false, Tick(2190), false, true) == Command::cancel);
  CHECK(keys.deadline == Tick(3110));
  keys.reset();
  CHECK(ctrl('K', 2200) == Command::prefix && ctrl(27, 2201) == Command::cancel);
  CHECK(ctrl('R', 2300) == Command::pass);
  CHECK(keys.key('F', true, false, true, false, false, Tick(2400)) == Command::pass);
  CHECK(keys.key('K', true, false, false, true, false, Tick(2500)) == Command::pass);
  CHECK(keys.key('K', true, false, false, false, true, Tick(2600)) == Command::pass);
  CHECK(keys.key('F', true, true, false, false, false, Tick(2700)) == Command::pass);
  Frame f;
  Counter v;
  Redraw r;
  r.owner = &f;
  CHECK(f.present(v, r, {100, 30, 1, {}, {}}));
  CHECK(f.needs_frame());
  auto& win = f.window;
  CHECK(win.scene.nodes[1].opacity == .75f);
  CHECK(win.scene.nodes[1].foreground == 0x33aaffu);
  CHECK(!win.scene.hit(20, 31));
  std::string trace;
  auto route = [&](Id id, Phase phase, const Event&) {
    trace += std::to_string(id);
    return phase == Phase::target && trace.size() > 4;
  };
  win.route({Kind::down, 12, 11}, route);
  CHECK(trace == "121");
  CHECK(!win.route({Kind::up, 12, 11}, route));
  CHECK(trace == "12112" && !win.pressed);
  win.dispatch({Kind::down, 12, 11, {}, Pointer::touch, 4});
  CHECK(!win.dispatch({Kind::up, 12, 11, {}, Pointer::touch, 5}) && win.pressed == 2);
  win.dispatch({Kind::cancel});
  CHECK(!win.dispatch({Kind::up, 12, 11, {}, Pointer::touch, 4}));
  win.dispatch({Kind::down, 11, 11});
  CHECK(!win.dispatch({Kind::up, 0, 0}));
  win.dispatch({Kind::down, 11, 11});
  CHECK(win.dispatch({Kind::up, 11, 11}) == 2);
  Window keyed;
  Scene siblings;
  siblings.add({1, {0, 0, 20, 20}, "one"});
  siblings.add({2, {30, 0, 20, 20}, "two"});
  siblings.nodes[1].hoverColor = 0x111111;
  siblings.nodes[1].pressedColor = 0x222222;
  keyed.commit(siblings);
  keyed.state<int>(2) = 77;
  keyed.dispatch({Kind::previous});
  CHECK(keyed.focus == 2);
  CHECK(keyed.dispatch({Kind::move, 35, 10}) == 2);
  keyed.refine(siblings);
  CHECK(siblings.nodes[1].color == 0x111111);
  keyed.dispatch({Kind::down, 35, 10});
  keyed.refine(siblings);
  CHECK(siblings.nodes[1].color == 0x222222);
  std::reverse(siblings.nodes.begin(), siblings.nodes.end());
  keyed.commit(siblings);
  CHECK(keyed.state<int>(2) == 77 && keyed.hover == 2 && keyed.focus == 2);
  keyed.dispatch({Kind::leave});
  CHECK(!keyed.hover && keyed.pressed == 2);
  siblings.nodes.erase(siblings.nodes.begin());
  keyed.commit(siblings);
  CHECK(!keyed.focus && !keyed.pressed && keyed.retained.empty());
  CHECK(!keyed.dispatch({Kind::up, 35, 10}));
  keyed.dispatch({Kind::down, 10, 10, {}, Pointer::touch, 7});
  CHECK(keyed.dispatch({Kind::up, 10, 10, {}, Pointer::touch, 7}) == 1);
  keyed.state<int>(1) = 5;
  siblings.add({3, {0, 0, 50, 50}, "container"});
  siblings.nodes[0].parent = 3;
  keyed.commit(siblings);
  CHECK(keyed.state<int>(1) == 0 && !keyed.focus);
  VirtualList list;
  std::vector<Id> ids;
  for (Id id = 1; id <= 10000; id++)
    ids.push_back(id);
  list.replace(ids, [](Id) {
    return 25.f;
  });
  list.scroll = 125005;
  auto [first, end] = list.visible(250);
  CHECK(first == 5000 && end - first == 11);
  ids.insert(ids.begin(), 10001);
  list.replace(ids, [](Id id) {
    return id % 2 ? 17.f : 33.f;
  });
  auto anchor = list.visible(250).first;
  CHECK(list.keys[anchor] == 5001 && list.scroll - list.rows.offsets[anchor] == 5);
  list.reveal(10000, 100);
  CHECK(list.visible(100).second == ids.size());
  list.replace({10000}, [](Id) {
    return 20.f;
  });
  list.constrain(100);
  CHECK(list.scroll == 0 && list.visible(100).second == 1);
  list.replace({}, [](Id) {
    return 20.f;
  });
  CHECK(list.visible(100).second == 0);
  list.replace({3, 1, 2}, [](Id) {
    return 12.f;
  });
  for (auto invalid : {std::vector<Id>{1, 2, 2}, std::vector<Id>{2, 1, 2}, std::vector<Id>{0, 1}}) {
    bool rejected = false;
    try {
      list.replace(invalid, [](Id) {
        return 12.f;
      });
    } catch (const std::invalid_argument&) {
      rejected = true;
    }
    CHECK(rejected && list.keys == std::vector<Id>({3, 1, 2}) && list.rows.offsets.back() == 36);
  }
  for (unsigned seed : {20261228u, 0u, 42u, 0xffffffffu}) {
    std::cout << "event seed=" << seed << std::endl;
    std::mt19937 random(seed);
    Window replay;
    for (unsigned step = 0; step < 1000; ++step) {
      Scene next;
      const auto count = 3 + random() % 16;
      for (unsigned i = 0; i < count; ++i) {
        Element item{i + 1, {float(random() % 100), float(random() % 100), 30, 30}, ""};
        item.parent = i ? random() % (i + 1) : 0;
        next.add(item);
      }
      std::shuffle(next.nodes.begin(), next.nodes.end(), random);
      replay.commit(next);
      const float x = float(random() % 120), y = float(random() % 120);
      Id expectedHit = 0;
      for (const auto& item : next.nodes)
        if (item.bounds.contains(x, y))
          expectedHit = item.id;
      replay.dispatch({Kind::down, x, y});
      CHECK(replay.pressed == expectedHit);
      if (step % 3 == 0) {
        replay.dispatch({Kind::cancel});
        expectedHit = 0;
      } else if (step % 3 == 1) {
        replay.commit({});
        expectedHit = 0;
      }
      CHECK(replay.dispatch({Kind::up, x, y}) == expectedHit && !replay.pressed);
    }
  }
  std::cout << "capture, clipping, redraw and variable-height anchoring passed\n";
}
