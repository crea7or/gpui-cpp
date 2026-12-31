#include <gpui/shortcut_scope.h>

#include "suite.h"
namespace g4 {
Event key(bool down = true, unsigned code = 32) {
  Event e{down ? Kind::key_down : Kind::key_up};
  e.code = code;
  return e;
}
PORT(202) {
  KeyboardActivation a;
  REQUIRE(!a.feed(key(), 1) && a.feed(key(false), 1) && !a.feed(key(false), 1));
}
PORT(203) {
  KeyboardActivation a;
  a.feed(key(), 1);
  REQUIRE(!a.feed(key(false), 2));
}
PORT(204) {
  KeyboardActivation a;
  a.feed(key(), 1);
  a.focus_changed();
  REQUIRE(!a.feed(key(false), 1));
}
PORT(205) {
  KeyboardActivation a;
  a.feed(key(), 1);
  REQUIRE(!a.feed(key(false, 'A'), 1) && !a.feed(key(false), 1));
}
PORT(206) {
  KeyboardActivation a;
  a.feed(key(), 1);
  REQUIRE(a.feed(key(false, 13), 1));
}
PORT(207) {
  KeyboardActivation a;
  a.feed(key(), 1);
  a.feed(key(true, 'A'), 1);
  REQUIRE(!a.feed(key(false), 1));
}
PORT(208) {
  KeyboardActivation a;
  for (int i = 0; i < 3; i++) {
    auto e = key();
    e.shift = i == 0;
    e.control = i == 1;
    e.alt = i == 2;
    a.feed(e, 1);
    REQUIRE(!a.feed(key(false), 1));
  }
}
using XY = std::pair<float, float>;
PORT(328) {
  ScrollAxis a;
  REQUIRE(a.filter(10, 2, {}) == XY(10.f, 0.f) && a.filter(3, 2, Tick(1)) == XY(3.f, 0.f));
}
PORT(329) {
  ScrollAxis a;
  a.filter(10, 2, {});
  REQUIRE(a.filter(2, 10, Tick(1)) == XY(2.f, 10.f));
}
PORT(330) {
  ScrollAxis a;
  a.filter(10, 2, {});
  REQUIRE(a.filter(2, 10, Tick(28)) == XY(0.f, 10.f));
}
PORT(331) {
  ScrollAxis a;
  a.filter(10, 2, {});
  a.filter(0, 0, Tick(1), GesturePhase::end);
  REQUIRE(a.filter(2, 3, Tick(2)) == XY(0.f, 3.f));
}
PORT(332) {
  ScrollAxis a;
  a.filter(10, 2, {});
  a.filter(0, 0, Tick(27));
  REQUIRE(a.filter(2, 10, Tick(28)) == XY(0.f, 10.f));
}
PORT(333) {
  ScrollAxis a;
  REQUIRE(a.filter(10, 2, {}) == XY(10.f, 0.f));
}
Event touch(Kind k, float x = 0, float y = 0, unsigned id = 1) {
  return {k, x, y, {}, Pointer::touch, id};
}
struct Pan : TouchScroll {
  Pan() { feed(touch(Kind::down), {}); }
  auto move(float px, float py, int t = 10) { return feed(touch(Kind::move, px, py), Tick(t)); }
  void release(int t = 15) { feed(touch(Kind::up), Tick(t)); }
  void fling() {
    move(1, 20);
    release();
    REQUIRE(moving());
  }
};
PORT(334) {
  Gestures g;
  g.feed(touch(Kind::down), {});
  g.feed(touch(Kind::move, 1, 1), Tick(10));
  auto r = g.feed(touch(Kind::up, 1, 1), Tick(20));
  REQUIRE(r && r->type == Gesture::Type::tap);
}
PORT(336) {
  Pan motion;
  auto first = motion.move(0, 20, 10);
  REQUIRE(first && first->scroll && first->scroll->dy == 12 && first->scroll->dx == 0);
  auto next = motion.move(0, 35, 20);
  REQUIRE(next && next->scroll && next->scroll->dy == 15 && next->scroll->dx == 0);
  Pan p;
  REQUIRE(!p.move(1, 1) && p.move(1, 10, 15)->phase == GesturePhase::begin && p.dragging());
}
PORT(337) {
  Pan p;
  p.move(1, 12);
  auto r = p.move(40, 13, 20);
  REQUIRE(r && r->scroll->dx == 0 && r->scroll->dy == 1);
}
PORT(338) {
  Pan p;
  auto r = p.move(12, 1);
  // At 8033604e the first pan consumes eight pixels of threshold travel.
  REQUIRE(r && r->scroll->dx == 4 && r->scroll->dy == 0);
}
PORT(342) {
  Pan p;
  p.fling();
  float prev = 1000;
  for (int t = 31; t < 5000 && p.moving(); t += 16) {
    float d = p.advance(Tick(t))->scroll->dy;
    REQUIRE(d > 0 && d < prev);
    prev = d;
  }
  REQUIRE(!p.moving());
}
PORT(343) {
  Pan p;
  p.move(30, 20);
  p.release();
  auto r = p.advance(Tick(30));
  REQUIRE(r && r->scroll->dy == 0 && r->scroll->dx > 0);
}
PORT(344) {
  Pan p;
  p.move(0, 8, 500);
  p.release(505);
  REQUIRE(!p.moving());
}
PORT(345) {
  Pan p;
  p.fling();
  auto r = p.feed(touch(Kind::down), Tick(20));
  REQUIRE(r && r->phase == GesturePhase::end && !p.advance(Tick(30)));
}
PORT(346) {
  Pan caught;
  caught.fling();
  caught.feed(touch(Kind::down), Tick(30));
  auto first = caught.move(0, 1, 31);
  REQUIRE(first && caught.dragging());
  caught.release(32);
  REQUIRE(!caught.dragging());

  Pan p;
  p.fling();
  p.feed(touch(Kind::down), Tick(20));
  REQUIRE(p.move(1, 0, 22) && p.dragging());
}
PORT(347) {
  Pan p;
  p.fling();
  p.feed(touch(Kind::down), Tick(20));
  REQUIRE(p.move(2, 1, 22)->scroll->dx == 2);
}
PORT(348) {
  Pan cancelled;
  cancelled.move(0, 20);
  auto end = cancelled.feed(touch(Kind::cancel), Tick(22));
  REQUIRE(end && end->phase == GesturePhase::cancelled && !cancelled.feed(touch(Kind::up), Tick(23)));

  Pan p;
  p.move(0, 10);
  auto r = p.feed(touch(Kind::cancel), Tick(15));
  p.release();
  REQUIRE(r && r->phase == GesturePhase::cancelled && !p.moving());
}
PORT(349) {
  Pan p;
  p.feed(touch(Kind::down, 5, 5, 2), Tick(2));
  REQUIRE(!p.feed(touch(Kind::move, 20, 0, 2), Tick(3)) && p.move(0, 12)->scroll->dy == 4);
}
PORT(352) {
  Pan a, b;
  a.fling();
  b.fling();
  double sum = 0;
  for (int i = 1; i <= 20; i++)
    sum += a.advance(Tick(15 + i * 10))->scroll->dy;
  REQUIRE(near(sum, b.advance(Tick(215))->scroll->dy, .001));
}
PORT(353) {
  Pan p;
  p.move(0, 10, 100);
  p.move(0, 40, 110);
  p.release(112);
  REQUIRE(p.advance(Tick(122))->scroll->dy > 20);
}
PORT(355) {
  Pan p;
  p.move(0, 10);
  REQUIRE(!p.move(0, 0, 8));
  p.release();
  REQUIRE(p.moving());
}
PORT(356) {
  Pan p;
  p.move(0, 10);
  p.release(250);
  REQUIRE(!p.moving());
}
PORT(365) {
  Pan p;
  for (auto k : {Kind::up, Kind::cancel})
    REQUIRE(!p.feed(touch(k, 0, 0, 2), Tick(3)));
  REQUIRE(p.move(0, 10));
}
Keymap chords() {
  Keymap k;
  k.bind("a", {{'K'}, {'L'}}, 2);
  k.bind("a", {{'K'}, {'L'}, {'M'}}, 3);
  return k;
}
PORT(380) {
  auto map = chords();
  auto a = ShortcutQuery(map, "a", {{'K'}}), b = ShortcutQuery(map, "a", {{'K'}, {'L'}});
  REQUIRE(a.exact.empty() && a.longer.size() == 2 && b.exact == std::vector<Id>{2} && b.longer == std::vector<Id>{3});

  auto k = chords();
  k.press("a", {'K'}, {});
  REQUIRE(k.pending());
  k.press("a", {'L'}, Tick(10));
  REQUIRE(k.pending() && k.expire(Tick(1010)) == 2);
}
PORT(398) {
  auto k = chords();
  k.bind("a", {{'K'}}, 1);
  REQUIRE(k.press("a", {'K'}, {}) == 0 && !k.expire(Tick(999)) && k.expire(Tick(1000)) == 1 && !k.pending());
}
PORT(399) {
  auto k = chords();
  k.press("a", {'K'}, {});
  k.press("a", {'L'}, Tick(800));
  REQUIRE(!k.expired(Tick(1000)) && k.expire(Tick(1800)) == 2);
}
PORT(400) {
  auto map = chords();
  map.press("a", {'K'}, {});
  map.press("a", {'L'}, Tick(999));
  REQUIRE(!map.expire(Tick(1998)) && map.press("a", {'M'}, Tick(1998)) == 3);

  auto k = chords();
  k.press("a", {'K'}, {});
  k.press("a", {'L'}, Tick(200));
  REQUIRE(!k.expire(Tick(1000)) && k.expire(Tick(1200)) == 2);
}
PORT(402) {
  auto k = chords();
  k.press("a", {'K'}, {});
  k.pause(Tick(500));
  REQUIRE(!k.expired(Tick(3000)));
  k.resume(Tick(3000));
  REQUIRE(!k.expired(Tick(3499)) && k.expired(Tick(3500)));
}
PORT(404) {
  auto k = chords();
  k.press("a", {'K'}, {});
  k.pause(Tick(500));
  k.press("a", {'L'}, Tick(1500));
  k.resume(Tick(2000));
  REQUIRE(!k.expired(Tick(2999)) && k.expire(Tick(3000)) == 2);
}
PORT(405) {
  auto k = chords();
  k.press("a", {'K'}, {});
  k.pause(Tick(20));
  k.reset();
  k.press("a", {'K'}, Tick(30));
  k.resume(Tick(100));
  REQUIRE(k.expired(Tick(1030)));
}
PORT(409) {
  Keymap map;
  map.bind("editor && mode == full", {{'A', true}}, 1);
  REQUIRE(map.available("editor").empty() && map.available("editor mode=full").size() == 1);

  auto k = chords();
  REQUIRE(!k.press("b", {'K'}, {}));
  for (unsigned c : {'K', 'L'})
    REQUIRE(k.press("a", {c}, {}) == 0);
  REQUIRE(k.press("a", {'M'}, {}) == 3);
}
PORT(411) {
  Keymap map;
  map.bind("", {{'A', true}}, 1);
  map.bind("editor", {{'A', true}}, 0);
  REQUIRE(map.available("editor mode=full").empty() && map.available("other").size() == 1);

  Keymap k;
  k.bind("a", {{'Z'}}, 3);
  REQUIRE(k.unbind(3) && !k.press("a", {'Z'}, {}));
}
PORT(412) {
  Keymap map;
  map.bind("editor", {{32}, {65}}, 1);
  map.bind("editor", {{32}, {66}}, 2);
  map.bind("editor", {{32}, {65}}, 0);
  auto q = ShortcutQuery(map, "editor", {{32}});
  REQUIRE(q.exact.empty() && q.longer == std::vector<Id>{2});

  auto k = chords();
  k.unbind(3);
  k.press("a", {'K'}, {});
  REQUIRE(k.press("a", {'L'}, {}) == 2 && !k.pending());
}
PORT(413) {
  auto k = chords();
  k.bind("a", {{'K'}, {'L'}, {'M'}}, 13);
  for (unsigned c : {'K', 'L'})
    k.press("a", {c}, {});
  REQUIRE(k.press("a", {'M'}, {}) == 13);
}
PORT(414) {
  Keymap m;
  m.bind("", {{1}}, 3);
  m.bind("", {{1}}, 0);
  auto q = ShortcutQuery(m, "", {{1}});
  REQUIRE(q.longer.empty() && q.exact.empty());

  Keymap k;
  k.bind("a", {{'Z'}}, 1);
  k.bind("a", {{'Z'}}, 0);
  REQUIRE(k.press("a", {'Z'}, {}) == 0 && !k.pending());
}
PORT(418) {
  auto m = chords();
  auto q = ShortcutQuery(m, "a", {{'K'}, {'L'}});
  REQUIRE(q.exact.front() == 2 && q.longer.front() == 3);

  auto k = chords();
  REQUIRE(k.press("a", {'K'}, {}) == 0 && k.pending());
}
PORT(419) {
  Keymap m;
  m.bind("Editor", {{'X'}}, 2);
  m.bind("Workspace", {{'X'}, {'0'}}, 0);
  auto q = ShortcutQuery(m, "Workspace>Pane>Editor", {{'X'}});
  REQUIRE(q.exact == std::vector<Id>{2} && q.longer.empty());

  auto k = chords();
  k.press("a", {'K'}, {});
  REQUIRE(k.press("a", {'L'}, {}) == 0 && k.pending() && k.press("a", {'M'}, {}) == 3);
}
PORT(420) {
  auto m = chords();
  m.bind("a", {{'K'}}, 0);
  m.bind("a", {{'K'}}, 5);
  auto q = ShortcutQuery(m, "a", {{'K'}});
  REQUIRE(q.exact == std::vector<Id>{5} && q.longer.empty());

  auto k = chords();
  k.bind("a", {{'K'}}, 0);
  REQUIRE(k.press("a", {'K'}, {}) == 0 && !k.pending());
}
PORT(421) {
  Keymap m;
  m.bind("child", {{1}}, 2);
  m.bind("parent", {{1}}, 1);
  REQUIRE(ShortcutQuery(m, "parent>child", {{1}}).exact == std::vector<Id>{2, 1});

  Keymap k;
  k.bind("a", {{'X'}}, 1);
  k.bind("a && b", {{'X'}}, 2);
  REQUIRE(k.press("a b", {'X'}, {}) == 2 && k.press("a", {'X'}, {}) == 1);
}
PORT(434) {
  for (auto s : {" baz foo = bar baz", "baz foo=bar", "baz foo= bar"})
    REQUIRE(context_tags(s) == "baz foo=bar");

  REQUIRE(matches_context("editor && mode == edit", "editor mode=edit"));
  reject([] {
    matches_context("editor &&", "");
  });
}
PORT(435) {
  REQUIRE(matches_context("my_editor", "my_editor focused") && !matches_context("editor", "my_editor"));
}
PORT(436) {
  REQUIRE(matches_context("!locked", "editor") && !matches_context("!locked", "editor locked"));
}
PORT(437) {
  REQUIRE(matches_context("lang == cpp", "lang=cpp") && matches_context("lang != cpp", "lang=c") &&
          !matches_context("lang == cpp", "lang=c"));
}
PORT(438) {
  REQUIRE(matches_context("a || b && c", "a") && !matches_context("a || b && c", "b"));
}
PORT(439) {
  REQUIRE(!matches_context("(a || b) && c", "a") && matches_context("(a || b) && c", "b c"));
  reject([] {
    matches_context("(a", "");
  });
}
PORT(441) {
  REQUIRE(matches_context("pane > editor", "pane>editor") && !matches_context("editor > pane", "pane>editor"));
}
PORT(442) {
  REQUIRE(matches_context("!(a || b)", "c") && !matches_context("!(a || b)", "b"));
}
}  // namespace g4
