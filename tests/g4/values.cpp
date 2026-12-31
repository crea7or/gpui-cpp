#include <gpui/motion.h>
#include <gpui/render_contracts.h>

#include "suite.h"
namespace g4 {
PORT(102) {
  REQUIRE(Rgba::hex("#f09").packed() == 0xff0099ff);
}
PORT(103) {
  REQUIRE(Rgba::hex("#f09f").packed() == 0xff0099ff);
}
PORT(104) {
  REQUIRE(Rgba::hex("#ff0099").packed() == 0xff0099ff);
}
PORT(105) {
  REQUIRE(Rgba::hex("#ff0099ff").packed() == 0xff0099ff);
}
PORT(106) {
  REQUIRE(Rgba::hex(" #f5f5f5ff ").packed() == 0xf5f5f5ff);
}
PORT(107) {
  REQUIRE(Rgba::hex("#DeAdbEeF").packed() == 0xdeadbeef);
  for (auto s : {"#", "ffg", "0x0123", "12"})
    reject([&] {
      Rgba::hex(s);
    });
}
PORT(108) {
  BackgroundFill solid(Rgba::unpack(0xff0099ff));
  REQUIRE(solid.colors.size() == 1 && !solid.transparent() && solid.opacity(.5f).colors[0].color.a == .5f &&
          solid.opacity(0).transparent());

  auto c = Rgba::unpack(0xff0099ff);
  REQUIRE(c.opacity(.5).a == .5 && c.a == 1 && c.alpha(0).a == 0);
}
PORT(109) {
  BackgroundFill bg(Rgba::unpack(0xff0099ff), Rgba::unpack(0x00ff99ff));
  auto faded = bg.opacity(.5f);
  REQUIRE(!bg.transparent() && bg.opacity(0).transparent() && faded.colors[0].color.a == .5f &&
          faded.colors[1].color.a == .5f && faded.colors[1].at == 1);

  for (auto opacity : {0.f, .5f, 1.f}) {
    std::array<ColorStop, 2> stops{
        {{0, Rgba::unpack(0xff0099ff).opacity(opacity)}, {1, Rgba::unpack(0x00ff99ff).opacity(opacity)}}};
    auto bitmap = linear_gradient(4, 1, stops);
    REQUIRE(near(bitmap->bgra[3], 255 * opacity, 1) && near(bitmap->bgra[15], 255 * opacity, 1));
  }
}
PORT(110) {
  Rgba c{.2f, .6f, 1, .8f};
  REQUIRE(c.alpha(.25f).a == .25f && c.alpha(1.5f).a == 1);
}
PORT(111) {
  Rgba c{.2f, .6f, 1, .8f};
  REQUIRE(near(c.opacity(.5).a, .4, 1e-6) && c.opacity(2).a == c.a);
}
PORT(121) {
  REQUIRE(device_bounds({1038 / 2.625f, 0, 10, 10}, 2.625f).x == 1038);
}
PORT(122) {
  REQUIRE(device_bounds({10, 20, 100, 50}, 2) == Rect{20, 40, 200, 100});
}
PORT(123) {
  float x = 786 / 2.625f;
  REQUIRE(device_bounds({x, 0, x, x}, 2.625f) == Rect{786, 0, 786, 786});
}
PORT(324) {
  for (auto s : {"12.5%", "0.5%", "-12.5%", "150.25%"})
    REQUIRE(Length::parse_percent(s).percentage() == s);
}
PORT(325) {
  REQUIRE(pixel_integer(12.9f) == 12 && pixel_integer(-12.9f) == -12 && pixel_integer(NAN) == 0);
  for (auto x : {INFINITY, FLT_MAX})
    REQUIRE(pixel_integer(x) == INT32_MAX && pixel_integer(-x) == INT32_MIN);
}
PORT(326) {
  Rect r{5, 5, 5, 5}, e{0, 0, 0, 10};
  REQUIRE(r.join({20, 0, 5, 5}) == Rect{5, 0, 20, 10} && r.join(e) == r && e.join(r) == r && Rect{}.join(r) == r);
}
PORT(327) {
  Rect r{0, 0, 5, 5};
  REQUIRE(r.intersects({3, 3, 5, 5}) && !r.intersects({10, 10, 5, 5}) && r.intersects(r));
}
PORT(691) {
  REQUIRE(FontFeature{"ss01"}.code() == 0x31307373);
  for (auto s : {"", "cal", "calt ", "cal-", "caltt", "caé"})
    reject([&] {
      FontFeature{s}.code();
    });
}
template <class T>
void rounding() {
  for (auto sign : {T(-1), T(1)})
    for (int i = 0; i <= 3; ++i) {
      auto x = sign * (T(i) + T(.5));
      REQUIRE(round_half_toward_zero(x) == sign * i);
      REQUIRE(round_half_toward_zero(x + sign * T(.0001)) == sign * (i + 1));
      REQUIRE(round_half_toward_zero(x - sign * T(.0001)) == sign * i);
      REQUIRE(round_half_toward_zero(sign * i) == sign * i);
    }
}
PORT(776) {
  rounding<float>();
}
PORT(777) {
  REQUIRE(device_bounds({1, -1, 2, 2}, 1.5f) == Rect{1, -1, 3, 2});
  REQUIRE(device_bounds({1, -1, 2, 2}, 1.5f, true) == Rect{1, -2, 4, 4});
  REQUIRE(device_bounds({2, 2, 2, 2}, 2) == Rect{4, 4, 4, 4});
}
PORT(778) {
  rounding<double>();
}
PORT(832) {
  for (float scale : {1.f, 1.25f, 1.5f, 2.625f}) {
    REQUIRE(device_bounds({.25f, .25f, 0, 1}, scale, true).w == 0);
    REQUIRE(device_bounds({.25f, .25f, 1, 0}, scale, true).h == 0);
  }
}
PORT(833) {
  for (float s : {1.f, 1.25f, 1.5f, 2.625f}) {
    auto r = device_bounds({30.25f, 40.25f, .125f, .125f}, s, true);
    REQUIRE(r.x == floor(30.25 * s) && r.y == floor(40.25 * s) && r.x + r.w == ceil(30.375 * s) &&
            r.y + r.h == ceil(40.375 * s));
  }
}
PORT(598) {
  PaintOrder p;
  REQUIRE(p.insert({0, 0, 10, 10}, 1, 0) == 1);
  REQUIRE(p.insert({5, 5, 10, 10}, 1, 0) == 2);
  REQUIRE(p.insert({10, 10, 10, 10}, 1, 0) == 3);
  REQUIRE(p.insert({30, 0, 4, 4}, 1, 0) == 1);
  REQUIRE(p.insert({60, 0, 4, 4}, 1, 0) == 1);
  REQUIRE(p.insert({32, 2, 4, 4}, 1, 0) == 2);
}
template <class Make>
void oracle(PaintOrder& order, unsigned seed, Make make) {
  std::mt19937 rng(seed);
  std::vector<std::pair<Rect, std::pair<unsigned, unsigned>>> history;
  for (int i = 0; i < 256; ++i) {
    Rect b = make(i, rng);
    unsigned kind = rng() % 5, shared = rng() % 5;
    std::pair<unsigned, unsigned> prior{};
    for (auto [a, key] : history) {
      if (!(a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h))
        continue;
      prior = std::max(prior, key);
    }
    unsigned expected = std::max(1u, prior.first + (prior.second > shared));
    REQUIRE(order.insert(b, kind, shared) == expected);
    history.emplace_back(b, std::pair{expected, kind});
  }
}
static Rect randomBox(int, std::mt19937& rng) {
  return {float(rng() % 300), float(rng() % 300), float(rng() % 80), float(rng() % 80)};
}
PORT(599) {
  for (int seed = 0; seed < 8; ++seed) {
    PaintOrder p;
    oracle(p, seed, randomBox);
  }
}
PORT(600) {
  PaintOrder p;
  oracle(p, 1, [](int, auto& g) {
    return Rect{float(g() % 20), float(g() % 20), 50, 50};
  });
}
PORT(601) {
  PaintOrder p;
  oracle(p, 2, [](int index, auto&) {
    auto i = float(index);
    return Rect{i, i, 520 - 2 * i, 520 - 2 * i};
  });
}
PORT(602) {
  PaintOrder p;
  oracle(p, 3, [](int index, auto&) {
    auto i = float(index);
    return Rect{-i, -i, 1 + 2 * i, 1 + 2 * i};
  });
}
PORT(603) {
  PaintOrder p;
  oracle(p, 4, [](int i, auto& g) {
    return Rect{float(i % 4 * 100 + g() % 20), float(g() % 40), 25, 12};
  });
}
PORT(604) {
  PaintOrder p;
  oracle(p, 5, [](int i, auto&) {
    return Rect{float(i % 16 * 8), float(i / 16 * 8), 10, 10};
  });
}
PORT(605) {
  PaintOrder p;
  oracle(p, 6, [](int i, auto&) {
    return i % 2 ? Rect{float(i), 0, 2, 260} : Rect{0, float(i), 260, 2};
  });
}
PORT(606) {
  PaintOrder p;
  oracle(p, 7, [](int i, auto& g) {
    return i % 13 ? randomBox(i, g) : Rect{0, 0, 400, 400};
  });
}
PORT(607) {
  PaintOrder p;
  oracle(p, 8, randomBox);
}
PORT(608) {
  PaintOrder p;
  REQUIRE(p.insert({0, 0, .1f, 10}, 1, 0) == 1);
  REQUIRE(p.insert({-1000, 0, 1, 10}, 2, 0) == 1);
  REQUIRE(p.insert({.09999f, 0, 1, 10}, 1, 0) == 2);
}
PORT(609) {
  PaintOrder increasing, separate;
  for (unsigned i = 0; i < 256; ++i) {
    float w = 1.f + static_cast<float>(i);
    REQUIRE(increasing.insert({0, 0, w, w}, 1, 0) == i + 1 && separate.insert({i * 10.f, 0, 5, 5}, 1, 0) == 1);
  }
  REQUIRE(increasing.size() == 1 && separate.size() == 256);

  for (int direction : {-1, 1}) {
    PaintOrder p;
    for (int i = 0; i < 200; ++i) {
      float w = 201.f + static_cast<float>(i * direction);
      REQUIRE(p.insert({0, 0, w, w}, 1, 1) == 1);
    }
    REQUIRE(p.size() == 1);
  }
}
PORT(610) {
  PaintOrder p;
  REQUIRE(p.insert({-1, 0, 1, 1}, 1, 0) == 1 && p.insert({-0.f, 0, 1, 1}, 1, 0) == 1);
}
PORT(611) {
  PaintOrder p;
  oracle(p, 11, [](int, auto& g) {
    return Rect{float(g() % 40 * 5), float(g() % 40 * 5), float(g() % 6 * 5), float(g() % 6 * 5)};
  });
}
PORT(612) {
  PaintOrder p;
  REQUIRE(p.insert({0, 0, 100, 100}, 1, 0) == 1 && p.insert({10, 10, 0, 0}, 1, 0) == 2);
  p.clear();
  oracle(p, 12, [](int i, auto& g) {
    auto r = randomBox(i, g);
    r.w -= 40;
    r.h -= 40;
    return r;
  });
}
PORT(613) {
  PaintOrder p;
  oracle(p, 13, [](int i, auto& g) {
    auto r = randomBox(i, g);
    r.x -= 5000;
    r.y -= 1000;
    return r;
  });
}
PORT(614) {
  PaintOrder p;
  for (int seed = 15; seed < 18; ++seed) {
    p.clear();
    REQUIRE(!p.size());
    oracle(p, seed, randomBox);
  }
}
PORT(615) {
  const auto edges = std::to_array<float>({-0.f,
                                           0.f,
                                           INFINITY,
                                           -INFINITY,
                                           FLT_MAX,
                                           -FLT_MAX,
                                           NAN,
                                           -NAN,
                                           std::bit_cast<float>(0x7fc00001u),
                                           std::bit_cast<float>(0xffc00001u)});
  PaintOrder history;
  oracle(history, 20, [&](int, auto& rng) {
    auto n = [&] {
      return rng() % 6 == 0 ? edges.at(rng() % edges.size()) : float(int(rng() % 100) - 20);
    };
    return Rect{n(), n(), n(), n()};
  });

  for (auto x : {-0.f, 0.f, FLT_MAX, -FLT_MAX, INFINITY, -INFINITY}) {
    PaintOrder p;
    REQUIRE(p.insert({x, x, 1, 1}, 1, 0) == 1);
  }
}
PORT(620) {
  for (float ratio : {.4f, 1.f, 1.5f}) {
    Spring a{1, 0, 0, 144, 24 * ratio}, b{0, 1, 0, 144, 24 * ratio};
    auto c = a, d = b;
    for (auto p : {&a, &b})
      p->advance(Tick(34));
    for (auto p : {&c, &d}) {
      p->advance(Tick(13));
      p->advance(Tick(21));
    }
    REQUIRE(near(a.position, c.position) && near(b.position, d.position) && near(a.velocity, c.velocity) &&
            near(b.velocity, d.velocity));
    REQUIRE(near(a.position * b.velocity - a.velocity * b.position, std::exp(-24 * ratio * .034), .0002));
  }
}
PORT(621) {
  for (float damping : {4.f, 20.f, 40.f}) {
    Spring s{-3, 5, 7, 100, damping};
    auto t = s;
    s.advance(Tick(13));
    s.advance(Tick(21));
    t.advance(Tick(34));
    REQUIRE(near(s.position, t.position, .0002) && near(s.velocity, t.velocity, .0002));
  }
}
PORT(623) {
  REQUIRE(!Spring{1, 1, 1, 100, 10}.settled(.01f));
  REQUIRE(Spring{1.005f, .05f, 1, 100, 10}.settled(.01f));
}
PORT(626) {
  Spring s{0, 0, 1, 100, 0};
  REQUIRE(settle_time(s, .001f) == Tick::max());
  for (int i = 0; i < 100; ++i)
    REQUIRE(s.advance(Tick(30)));
  reject([&] {
    sampled_easing(s);
  });
}
PORT(627) {
  auto f = sampled_easing({0, 0, 1, 100, 6});
  REQUIRE(f.sample(0) == 0 && f.sample(1) == 1);
  bool over = false;
  for (int i = 1; i < 100; ++i)
    over |= f.sample(static_cast<float>(i) / 100.f) > 1;
  REQUIRE(over);
}
}  // namespace g4
