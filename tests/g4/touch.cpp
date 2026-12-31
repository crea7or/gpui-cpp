#include <gpui/host_services.h>
#include <gpui/touch.h>

#include "suite.h"
namespace g4 {
struct Contact : TouchRecognizer {
  auto touch(Kind k, int ms, float px = 4, float py = 5, unsigned id = 1, Offer claim = {}) {
    return feed({k, px, py, {}, Pointer::touch, id}, Tick(ms), claim);
  }
  Contact() { touch(Kind::down, 0); }
  static bool yes(const Action&) { return true; }
  static bool no(const Action&) { return false; }
};
using TouchType = TouchRecognizer::Type;
PORT(335) {
  Contact c;
  REQUIRE(c.touch(Kind::up, 5)->count == 1);
  c.touch(Kind::down, 10);
  REQUIRE(c.touch(Kind::up, 15)->count == 2);
  c.touch(Kind::down, 800);
  REQUIRE(c.touch(Kind::up, 815)->count == 1);
}
PORT(357) {
  Contact c;
  auto drag = c.touch(Kind::move, 10, 30, 40, 1, c.yes);
  REQUIRE(drag && drag->type == TouchType::drag && drag->phase == GesturePhase::begin);
  auto move = c.touch(Kind::move, 15, 42, 54);
  REQUIRE(move && move->phase == GesturePhase::update);
  auto up = c.touch(Kind::up, 20, 45, 55);
  REQUIRE(up && up->phase == GesturePhase::end && up->x == 45 && up->y == 55 && !c.ticket());
}
PORT(358) {
  Contact c;
  auto a = c.touch(Kind::move, 20, 4, 20, 1, c.no);
  REQUIRE(a && a->type == TouchType::pan && a->phase == GesturePhase::begin);
}
PORT(359) {
  Contact c;
  REQUIRE(c.hold(*c.ticket(), Tick(500), c.yes));
  auto a = c.touch(Kind::move, 510, 20, 30);
  REQUIRE(a && a->type == TouchType::hold && a->phase == GesturePhase::update);
  auto b = c.touch(Kind::up, 520);
  REQUIRE(b && b->type == TouchType::hold && b->phase == GesturePhase::end);
}
PORT(360) {
  Contact c;
  REQUIRE(!c.hold(*c.ticket(), Tick(500), c.no));
  REQUIRE(c.touch(Kind::up, 510)->type == TouchType::tap);
}
PORT(361) {
  Contact c;
  c.hold(*c.ticket(), Tick(500), c.no);
  REQUIRE(c.touch(Kind::move, 550, 40, 10)->type == TouchType::pan);
}
PORT(362) {
  Contact c;
  auto id = *c.ticket();
  REQUIRE(!c.hold({2, id.generation}, Tick(500), c.yes));
  int calls = 0;
  c.hold(id, Tick(501), [&](auto&) {
    ++calls;
    return false;
  });
  REQUIRE(!c.hold(id, Tick(502), c.yes) && calls == 1);
}
PORT(363) {
  for (auto k : {Kind::up, Kind::cancel, Kind::move}) {
    Contact c;
    auto id = *c.ticket();
    c.touch(k, 10, 70, 15);
    REQUIRE(!c.hold(id, Tick(510), c.yes));
  }
}
PORT(364) {
  Contact c;
  c.hold(*c.ticket(), Tick(500), c.yes);
  REQUIRE(!c.touch(Kind::cancel, 510, 0, 0, 2));
  auto r = c.touch(Kind::cancel, 520, 6, 7);
  REQUIRE(r && r->phase == GesturePhase::cancelled && r->startX == 4 && r->startY == 5 && r->x == 6 && r->y == 7);
}
PORT(366) {
  Contact c;
  auto first = *c.ticket();
  c.touch(Kind::up, 10);
  c.touch(Kind::down, 20);
  REQUIRE(!c.hold(first, Tick(600), c.yes) && c.hold(*c.ticket(), Tick(600), c.yes));
}
PORT(195) {
  Contact finger;
  InputLayers listeners;
  int hits = 0;
  listeners.add({1, {50, 50, 10, 10}, [&] {
                   ++hits;
                   return true;
                 }});
  REQUIRE(!hits);
  for (int i = 1; i <= 2; ++i) {
    auto a = finger.touch(Kind::up, i);
    if (a && a->type == TouchType::tap)
      listeners.dispatch(a->x, a->y, false, true);
  }
  REQUIRE(hits == 1);

  Contact c;
  auto a = c.touch(Kind::up, 10, 100, 100);
  REQUIRE(a && a->type == TouchType::tap && !c.touch(Kind::up, 11));
}
PORT(196) {
  for (bool cancel : {true, false}) {
    Contact finger;
    int outside = 0;
    if (!cancel)
      finger.touch(Kind::move, 5, 30, 40);
    auto result = finger.touch(cancel ? Kind::cancel : Kind::up, 10);
    if (result && result->type == TouchType::tap)
      ++outside;
    REQUIRE(!outside && !finger.ticket());
  }

  Contact c;
  c.touch(Kind::move, 10, 4, 50);
  auto e = c.touch(Kind::cancel, 20);
  REQUIRE(e && e->type == TouchType::pan && e->phase == GesturePhase::cancelled && !c.touch(Kind::up, 30));
}
PORT(821) {
  Contact finger;
  auto first = finger.touch(Kind::move, 5, 20, 20, 1, finger.yes), second = finger.touch(Kind::move, 7, 30, 30),
       last = finger.touch(Kind::up, 9, 40, 40);
  REQUIRE(first && second && last && first->phase == GesturePhase::begin && second->phase == GesturePhase::update &&
          last->phase == GesturePhase::end && first->x == 20 && second->x == 30 && last->x == 40);

  Contact c;
  c.touch(Kind::move, 10, 15, 15, 1, c.yes);
  auto m = c.touch(Kind::move, 11, 25, 30);
  auto u = c.touch(Kind::up, 12, 30, 40);
  REQUIRE(m->type == TouchType::drag && m->x == 25 && u->type == TouchType::drag && u->y == 40);
}
PORT(823) {
  Contact finger;
  int starts = 0;
  auto t = *finger.ticket();
  auto decline = [&](auto&) {
    ++starts;
    return false;
  };
  REQUIRE(!finger.hold(t, Tick(500), decline) && !finger.hold(t, Tick(510), decline) && starts == 1);

  for (bool accept : {false, true}) {
    Contact c;
    REQUIRE(c.hold(*c.ticket(), Tick(500), [&](auto& a) {
      return accept && a.phase == GesturePhase::begin;
    }) == accept);
    auto e = c.touch(Kind::up, 520);
    REQUIRE(e->type == (accept ? TouchType::hold : TouchType::tap));
  }
}
PORT(824) {
  Contact c;
  c.hold(*c.ticket(), Tick(500), c.yes);
  c.touch(Kind::up, 550);
  c.touch(Kind::down, 600);
  c.hold(*c.ticket(), Tick(1100), c.no);
  REQUIRE(c.touch(Kind::up, 1110)->type == TouchType::tap);
}
PORT(825) {
  for (auto k : {Kind::up, Kind::cancel, Kind::move}) {
    TestSession t;
    Contact c;
    int n = 0;
    Timer timer;
    timer.schedule(t.app, Tick(500), [&, id = *c.ticket()] {
      c.hold(id, t.now, [&](auto&) {
        ++n;
        return true;
      });
    });
    c.touch(k, 250, 50, 50);
    t.advance(Tick(501));
    REQUIRE(n == 0);
  }
}
PORT(826) {
  TestSession t;
  Contact c;
  int n = 0;
  auto schedule = [&] {
    t.app.defer(
        [&, id = *c.ticket()] {
          c.hold(id, t.now, [&](auto&) {
            ++n;
            return true;
          });
        },
        t.now + Tick(500));
  };
  schedule();
  t.advance(Tick(250));
  c.touch(Kind::up, 250);
  c.touch(Kind::down, 250);
  schedule();
  t.advance(Tick(250));
  REQUIRE(n == 0);
  t.advance(Tick(250));
  REQUIRE(n == 1);
}
}  // namespace g4
