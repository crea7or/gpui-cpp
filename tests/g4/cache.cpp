#include <gpui/frame_geometry.h>
#include <gpui/frame_policy.h>
#include <gpui/render_contracts.h>
#include <gpui/scene_cache.h>

#include <array>

#include "suite.h"
namespace g4 {
struct Cached {
  SceneCache cache;
  SceneCache::Context key{42};
  unsigned renders = 0;
  std::weak_ptr<int> lease;
  Scene draw(Id mount = 1, float opacity = 1) {
    return cache.draw(
        mount,
        key,
        [&](Scene& scene, auto& subs) {
          ++renders;
          auto p = std::make_shared<int>();
          lease = p;
          subs.push_back(p);
          auto n = button(mount);
          n.accessibleName = "accessible";
          n.color = renders;
          n.fontSize = key.rem;
          n.group = key.group;
          scene.add(n);
          scene.defer(button(mount + 10, 10, 10), 5);
        },
        opacity);
  }
  Scene next() {
    auto scene = draw();
    cache.commit();
    return scene;
  }
};
PORT(150) {
  Cached c;
  c.next();
  auto p = c.lease;
  c.next();
  REQUIRE(c.renders == 1 && !p.expired());
  c.cache.commit();
  REQUIRE(p.expired());
}
PORT(151) {
  Cached nested;
  for (int i = 0; i < 4; ++i) {
    auto s = nested.next();
    s.defer(button(52, 12, 12), 10);
    s.prepare();
    REQUIRE(s.hit(15, 15) == 52 && s.hit(11, 11) == 11);
  }
  REQUIRE(nested.renders == 1);

  Cached c;
  c.next();
  auto s = c.next();
  REQUIRE(c.renders == 1 && s.hit(15, 15) == 11);
}
PORT(161) {
  ImageCache cache;
  std::weak_ptr<const Image> ref = cache.get_or_insert("svg", [] {
#ifdef GPUI_HAS_WINDOWS
    return rasterize_svg(
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 8 8"><rect width="8" height="8"/></svg>)", 8, 8);
#else
    // Exercise ownership without requiring a native SVG rasterizer.
    return std::make_shared<Image>(8,8,std::vector<unsigned char>(8*8*4,255));
#endif
  });
  REQUIRE(!ref.expired());
  cache.remove("svg");
  REQUIRE(ref.expired());
}
PORT(162) {
  REQUIRE(crop_pixels({10, 10, 80, 80}, {30, 30, 40, 40}, 160, 160) == Rect{40, 40, 80, 80});
}
PORT(165) {
  auto r = crop_pixels({0, 0, 100, 100}, {99.99f, 99.99f, 5, 5}, 4, 4);
  REQUIRE(r == Rect{3, 3, 1, 1});
}
PORT(168) {
  auto r = fit_corners({40, 30, 20, 5}, {0, 0, 30, 20});
  REQUIRE(r.topLeft == 10 && r.bottomRight == 10 && r.bottomLeft == 5);
}
PORT(169) {
  auto r = fit_corners({12, 12, 12, 12}, device_bounds({.4f, .4f, 5, 4}, 2));
  REQUIRE(r.topLeft <= 4);
}
PORT(174) {
  TestSession ui;
  TestView v;
  auto node = button();
  node.cursor = Cursor::hand;
  v.scene.add(node);
  ui.draw(v);
  REQUIRE(v.events.empty() && ui.renderer.last.nodes.at(0).cursor == Cursor::hand);

  auto e = button();
  e.cursor = Cursor::hand;
  Scene s;
  s.add(e);
  REQUIRE(s.hit(1, 1) == 1 && s.nodes[0].cursor == Cursor::hand);
}
PORT(199) {
  Element item = button(3);
  item.range = AccessibleRange{3, 1, 8, 1};
  item.accessibleName = "Speed";
  item.help = "steps";
  AccessibleSubtree root(item);
  Scene out;
  std::move(root).append_to(out.nodes);
  auto& stored = out.nodes.at(0);
  REQUIRE(stored.help == "steps" && stored.accessibleName == "Speed" && stored.range->minimum == 1 &&
          stored.range->maximum == 8 && stored.range->step == 1);

  auto n = button();
  n.accessibleName = "Volume";
  n.range = AccessibleRange{5, 0, 10};
  AccessibleSubtree t(n);
  Scene s;
  std::move(t).append_to(s.nodes);
  REQUIRE(s.nodes[0].accessibleName == "Volume" && s.nodes[0].range->value == 5);
}
PORT(574) {
  Cached tree;
  for (int n = 0; n < 10; ++n) {
    for (Id id = 1; id <= 8; ++id) {
      tree.key.model = id;
      tree.draw(id);
    }
    tree.cache.commit();
    REQUIRE(tree.renders == unsigned(8 + n));
    tree.cache.invalidate(n % 8 + 1);
  }

  Cached c;
  c.draw(1);
  c.key.model = 43;
  c.draw(2);
  c.cache.commit();
  c.cache.invalidate(42);
  c.draw(2);
  c.key.model = 42;
  c.draw(1);
  REQUIRE(c.renders == 3);
}
PORT(576) {
  for (int width : {0, 1, 128}) {
    Scene tree;
    tree.add(button());
    for (int i = 0; i < width; ++i) {
      auto n = button(i + 2);
      n.parent = 1;
      tree.add(n);
    }
    tree.prepare();
    REQUIRE(tree.nodes.size() == size_t(width + 1));
  }

  for (auto depth : {0, 1, 10, 50}) {
    Scene s;
    for (int i = 0; i < depth; i++) {
      auto n = button(i + 1);
      n.parent = i;
      s.add(n);
    }
    REQUIRE(s.ancestor(1, depth) == (depth > 1));
  }
}
static void compare_workspace(unsigned seed, bool controls, bool layout, bool nested) {
  SceneCache cache;
  std::mt19937 rng(seed);
  std::array<unsigned, 16> colors{};
  int built = 0;
  for (int frame = 0; frame < 14; ++frame) {
    auto changed = rng() % 16;
    colors.at(changed) = rng() & 0xffffff;
    cache.invalidate(changed + 1);
    Scene fresh, retained;
    for (Id id = 1; id <= 16; ++id) {
      auto build = [&](Scene& scene) {
        auto node = button(id, float(id % 4) * 50, float(id / 4) * 40);
        node.color = colors.at(id - 1);
        if (layout) {
          Layout box;
          box.style.height = 25;
          box.compute(30 + float(frame / 4));
          node.bounds.w = box.bounds.w;
          node.bounds.h = box.bounds.h;
        }
        if (controls) {
          node.checked = (colors.at(id - 1) & 1) != 0;
          node.accessibleName = std::to_string(id);
        }
        if (nested && id > 1)
          node.parent = id / 2;
        scene.add(node);
      };
      build(fresh);
      auto actual = cache.draw(id, {id, 0, 16, layout ? float(frame / 4) : 0.f, 1}, [&](Scene& s, auto&) {
        ++built;
        build(s);
      });
      retained.add(actual.nodes.front());
    }
    cache.commit();
    fresh.prepare();
    retained.prepare();
    for (size_t i = 0; i < 16; ++i) {
      auto& a = fresh.nodes.at(i);
      auto& b = retained.nodes.at(i);
      REQUIRE(a.id == b.id && a.bounds == b.bounds && a.color == b.color && a.parent == b.parent &&
              a.checked == b.checked && a.accessibleName == b.accessibleName);
      REQUIRE(fresh.hit(a.bounds.x + 1, a.bounds.y + 1) == retained.hit(a.bounds.x + 1, a.bounds.y + 1));
    }
  }
  REQUIRE(built >= 29 && built < 224);
}
void replay(unsigned seed, bool invalidate, bool rem, bool hover) {
  std::mt19937 rng(seed);
  SceneCache cache;
  for (int t = 0; t < 24; t++) {
    auto width = float(rng() % 3 + 1) * 100;
    SceneCache::Context key{1, hover ? Id(t % 2) : 0, rem ? float(t + 12) : 16.f, width, 1};
    if (invalidate)
      cache.invalidate(1);
    auto build = [&](Scene& s, auto&) {
      auto n = button();
      n.bounds.w = width;
      n.fontSize = key.rem;
      n.color = invalidate ? unsigned(t) : 1;
      n.group = key.group;
      s.add(n);
    };
    Scene expected;
    std::vector<int> dummy;
    build(expected, dummy);
    auto actual = cache.draw(1, key, build);
    cache.commit();
    auto& a = actual.nodes.at(0);
    auto& b = expected.nodes.at(0);
    REQUIRE(a.color == b.color && a.bounds == b.bounds && a.fontSize == b.fontSize && a.group == b.group &&
            expected.hit(2, 2) == actual.hit(2, 2));
  }
}
PORT(581) {
  compare_workspace(581, true, false, false);
  replay(581, false, false, true);
}
PORT(582) {
  compare_workspace(582, false, false, false);
  replay(582, false, true, true);
}
PORT(584) {
  compare_workspace(584, true, true, false);
  replay(584, true, false, false);
}
PORT(585) {
  for (unsigned seed : {2u, 7u, 16u, 103u, 585u})
    compare_workspace(seed, false, true, false);
  replay(585, false, false, false);
}
PORT(586) {
  compare_workspace(586, true, false, true);
  replay(586, true, true, false);
}
PORT(587) {
  compare_workspace(587, false, false, true);
  replay(587, true, true, true);
}
PORT(588) {
  compare_workspace(588, true, true, true);
  replay(588, false, true, false);
}
PORT(589) {
  compare_workspace(589, false, true, true);
  replay(589, true, false, true);
}
PORT(590) {
  Cached c;
  auto s = c.next();
  REQUIRE(s.nodes.size() == 2 && !c.lease.expired());
  c.cache.clear();
  REQUIRE(c.lease.expired());
}
PORT(592) {
  Cached view;
  LayerJournal journal;
  journal.append(view.next());
  REQUIRE(journal.commands.size() == 2 && journal.batches() == 2);
  journal.commands.clear();
  REQUIRE(!journal.batches());

  Cached c;
  auto a = c.next();
  REQUIRE(a.nodes.size() == 2 && a.nodes[1].deferredPaint);
}
PORT(597) {
  Cached source;
  LayerJournal direct, replayed;
  direct.append(source.next(), 1);
  replayed.append(source.next(), 1);
  REQUIRE(direct.commands == replayed.commands && direct.batches() == replayed.batches());

  Cached c;
  auto a = c.next(), b = c.next();
  REQUIRE(a.nodes[1].zIndex == b.nodes[1].zIndex && b.nodes[1].deferredPaint);
}
PORT(827) {
  std::array<Rect, 1> mask{{{2, 0, 3, 8}}};
  auto r = underline_segments({.25f, 3, 10, 1}, mask);
  REQUIRE(r.size() == 2 && r[0] == Rect{.25f, 3, 1.75f, 1} && r[1] == Rect{5, 3, 5.25f, 1});
}
PORT(829) {
  std::array<Rect, 2> warnings{{{0, 0, 28, 2}, {48, 0, 12, 2}}};
  REQUIRE(underline_segments({0, 0, 60, 1}, warnings) == std::vector<Rect>{{28, 0, 20, 1}});

  std::array<Rect, 2> mask{{{-1, 0, 2, 2}, {9, 0, 5, 2}}};
  REQUIRE(underline_segments({0, 1, 10, 1}, mask) == std::vector<Rect>{{1, 1, 8, 1}});
}
PORT(830) {
  StrokePiece line{{0, 0, 50, 2}, {5, 0, 40, 5}, .25f};
  std::array<Rect, 1> gaps{{{15, 0, 10, 2}}};
  auto pieces = excluded_line(line, gaps);
  REQUIRE(pieces.size() == 2);
  for (auto& piece : pieces)
    REQUIRE(piece.opacity == line.opacity && piece.mask == line.mask);

  std::array<Rect, 1> exclusions{{{20, 0, 5, 2}}};
  REQUIRE(underline_segments({10, 0, 20, 1}, exclusions) == std::vector<Rect>{{10, 0, 10, 1}, {25, 0, 5, 1}});

  std::array<Rect, 1> mask{{{2, 3, 4, 1}}};
  REQUIRE(underline_segments({0, 0, 10, 1}, mask) == std::vector<Rect>{{0, 0, 10, 1}});
}
PORT(831) {
  std::array<Rect, 4> mask{{{1, 0, 3, 2}, {2, 0, 3, 2}, {7, 0, 1, 2}, {6, 0, 3, 2}}};
  auto less = [](auto a, auto b) {
    return a.x < b.x;
  };
  std::sort(mask.begin(), mask.end(), less);
  for (;;) {
    REQUIRE(underline_segments({0, 1, 10, 1}, mask) == std::vector<Rect>{{0, 1, 1, 1}, {5, 1, 1, 1}, {9, 1, 1, 1}});
    if (!std::next_permutation(mask.begin(), mask.end(), less))
      break;
  }
}
PORT(836) {
  auto r = fit_corners({12, 11, 10, 9}, {0, 0, 12, 20});
  REQUIRE(r.topLeft == 6 && r.bottomLeft == 6);
}
PORT(837) {
  auto r = fit_corners({1, 2, 3, 4}, {0, 0, 20, 20});
  REQUIRE(r.topLeft == 1 && r.topRight == 2 && r.bottomRight == 3 && r.bottomLeft == 4);
}
PORT(842) {
  Cached parent;
  for (bool hidden : {false, true, false}) {
    if (!hidden) {
      auto scene = parent.draw();
      REQUIRE(scene.hit(1, 1) == 1);
    }
    parent.cache.commit();
    REQUIRE(parent.cache.size() == size_t(!hidden));
  }

  Cached c;
  c.next();
  c.cache.commit();
  REQUIRE(c.next().hit(2, 2) == 1 && c.renders == 2);
}
PORT(843) {
  Cached child;
  for (bool background : {true, false, true}) {
    Scene parent;
    if (background)
      parent.add(button(50));
    auto part = child.next();
    for (auto& n : part.nodes)
      parent.add(n);
    parent.prepare();
    REQUIRE(parent.nodes.size() == 2 + size_t(background) && parent.hit(15, 15) == 11);
  }
  REQUIRE(child.renders == 1);

  Cached c;
  auto s = c.next();
  c.cache.clear();
  REQUIRE(c.next().nodes[0].id == s.nodes[0].id && c.renders == 2);
}
PORT(844) {
  Cached c;
  c.next();
  c.draw();
  c.cache.abandon();
  REQUIRE(c.next().hit(1, 1) == 1 && c.renders == 1);
}
PORT(845) {
  Cached c;
  c.next();
  REQUIRE(c.draw(1, .25).nodes[0].opacity == .25f);
  c.cache.commit();
  REQUIRE(c.next().nodes[0].opacity == 1 && c.renders == 1);
}
PORT(846) {
  SceneCache cache;
  int renders = 0;
  for (int i = 0; i < 3; ++i) {
    auto scene = cache.draw(1, {1}, [&](Scene& s, auto&) {
      ++renders;
      auto n = button();
      n.control = WindowControl::close;
      s.add(n);
    });
    cache.commit();
    REQUIRE(scene.hit_control(2, 2) == WindowControl::close && scene.hit_control(64, 64) == WindowControl::client &&
            scene.hit_control(2, 2) == WindowControl::close && scene.hit_control(-1, -1) == WindowControl::client &&
            renders == 1);
  }

  Cached owner;
  for (int i = 0; i < 3; ++i) {
    auto hit = owner.next().hit(2, 2);
    REQUIRE(hit == 1);
  }

  Cached c;
  c.next();
  auto s = c.next();
  REQUIRE(s.hit(2, 2) == 1 && s.hit(12, 12) == 11);
}
PORT(847) {
  Cached c;
  c.next();
  c.key.rem = 24;
  REQUIRE(c.next().nodes[0].fontSize == 24 && c.renders == 2);
}
PORT(849) {
  Cached c;
  c.next();
  auto initial = c.lease;
  c.key.rem = 17;
  c.draw();
  auto trial = c.lease;
  c.cache.abandon();
  REQUIRE(trial.expired() && !initial.expired());
  c.key.rem = 16;
  REQUIRE(c.next().nodes[0].color == 1);
}
PORT(854) {
  Cached c;
  c.draw(1);
  c.draw(2);
  c.cache.commit();
  c.cache.invalidate(42);
  REQUIRE(c.draw(1).nodes[0].color == 3 && c.draw(2).nodes[0].color == 4);
}
PORT(855) {
  Cached c;
  c.draw(1);
  c.draw(2);
  c.cache.commit();
  c.next();
  REQUIRE(c.cache.size() == 1 && c.renders == 2);
  c.cache.invalidate(42);
  c.next();
  REQUIRE(c.renders == 3);
}
PORT(856) {
  Cached c;
  c.next();
  c.key.group = 7;
  REQUIRE(c.next().nodes[0].group == 7 && c.renders == 2);
}
PORT(857) {
  Cached c;
  c.next();
  REQUIRE(c.next().nodes[0].accessibleName == "accessible" && c.renders == 1);
}
PORT(878) {
  Cached reuse;
  reuse.next();
  auto lease = reuse.lease;
  reuse.draw(2);
  reuse.draw(1);
  reuse.cache.abandon();
  REQUIRE(!lease.expired());
  reuse.cache.commit();
  REQUIRE(lease.expired());

  Cached c;
  c.next();
  auto old = c.lease;
  c.draw(2);
  c.draw(1);
  c.cache.abandon();
  REQUIRE(!old.expired() && c.cache.size() == 1);
}
PORT(879) {
  Cached deep;
  std::vector<std::weak_ptr<int>> refs;
  for (Id id = 1; id < 1025; ++id) {
    deep.draw(id);
    refs.push_back(deep.lease);
  }
  deep.cache.commit();
  deep.cache.commit();
  for (auto& ref : refs)
    REQUIRE(ref.expired());

  Cached c;
  for (int i = 1; i <= 512; i++)
    c.draw(i);
  c.cache.commit();
  REQUIRE(c.cache.size() == 512);
  c.cache.commit();
  REQUIRE(!c.cache.size() && c.lease.expired());
}
PORT(880) {
  REQUIRE(crop_pixels({0, 0, 30, 30}, {0, 0, 20, 10}, 0, 3) == Rect{});
}
PORT(884) {
  FrameImages images;
  int loads = 0;
  for (float x : {-10.f, 10.f, 0.f}) {
    auto result = images.paint(1, {x, 0, 10, 10}, {0, 0, 10, 10}, [&] {
      ++loads;
      return std::make_shared<Image>(1, 1, std::vector<unsigned char>{1, 2, 3, 255});
    });
    REQUIRE(bool(result) == (x == 0));
  }
  REQUIRE(loads == 1);

  REQUIRE(crop_pixels({0, 0, 10, 10}, {20, 20, 10, 10}, 20, 20) == Rect{});
}
PORT(889) {
  auto r = crop_pixels({.25f, .5f, 10.1f, 10.2f}, {9.9f, 10, 10, 10}, 10, 10);
  REQUIRE(r.x + r.w <= 10 && r.y + r.h <= 10);
}
PORT(890) {
  auto r = crop_pixels({0, 0, 1024, 128}, {1000, 120, 24, 8}, 32, 4);
  REQUIRE(r.x + r.w == 32 && r.y + r.h == 4);
}
}  // namespace g4
