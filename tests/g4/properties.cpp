#include <gpui/scroll_view.h>
#include <gpui/shaped_line.h>
#include <gpui/testing.h>
#include <gpui/text_frames.h>

#include "suite.h"

namespace g4 {
void compare_frames(uint32_t seed, bool nested, bool change);

PORT(1489) {
  for (unsigned seed : test_seeds(0, 8)) {
    unsigned count = 0;
    {
      TestHost host;
      host.shutdown.emplace_back([&] {
        ++count;
      });
      if (seed % 2)
        host.quit();
    }
    REQUIRE(count == 1);
  }
}
PORT(1490) {
  for (auto seed : test_seeds(5, 12)) {
    std::mt19937 random(seed);
    const auto count = 1u + random() % 60;
    const auto height = 1u + random() % 50;
    const auto viewport = 1u + random() % 250;
    UniformRows rows(count, height, viewport);
    for (unsigned i = 0; i < 40; ++i) {
      const auto offset = random() % (count * height + 100);
      const auto maximum = count * height - std::min(viewport, count * height);
      rows.set(offset);
      REQUIRE(rows.logical_scroll_top_index() == std::min(offset, maximum) / height);
      REQUIRE(rows.is_scrollable() == (maximum != 0));
    }
  }
}
PORT(1491) {
  for (auto seed : test_seeds(17, 12)) {
    std::mt19937 random(seed);
    VirtualList list;
    std::vector<Id> keys(32);
    std::iota(keys.begin(), keys.end(), Id{1});
    std::vector<float> heights;
    for (auto key : keys)
      heights.push_back(float(5 + (random() ^ key) % 30));
    list.replace(keys, [&](Id key) {
      return heights.at(size_t(key - 1));
    });
    for (int step = 0; step < 30; ++step) {
      const size_t changed = random() % keys.size();
      heights[changed] = float(1 + random() % 50);
      list.remeasure(changed, heights[changed], 80);
      list.scroll = float(random() % 720);
      list.constrain(80);
      size_t first = 0, end = 0;
      float top = 0;
      for (float h : heights) {
        first += top + h <= list.scroll;
        end += top < list.scroll + 80;
        top += h;
      }
      REQUIRE(list.visible(80) == std::pair{first, end});
      REQUIRE(list.anchor().value().first == keys.at(first));
    }
  }
}
static void drainBeforeRelease(bool nested) {
  auto app = TestAppContext::single();
  auto executor = app.executor();
  int calls = 0;
  std::weak_ptr<int> witness;
  {
    auto owner = std::make_shared<int>(42);
    witness = owner;
    executor.post([&, owner] {
      if (nested)
        executor.post([&, owner] {
          calls += *owner;
        });
      else
        calls += *owner;
    });
  }
  REQUIRE(!witness.expired());
  app.run_until_parked();
  REQUIRE(witness.expired() && calls == 42 && !app.scheduler().has_pending_tasks());
}
PORT(1492) {
  drainBeforeRelease(false);
}
PORT(1493) {
  drainBeforeRelease(true);
}
PORT(1494) {
  for (auto seed : test_seeds(37, 8))
    compare_frames(seed, seed % 2 != 0, true);
}
PART(1495) {
  for (auto seed : test_seeds(1, 4)) {
    Scene scene;
    for (Id id = 1; id <= 12; ++id)
      scene.add(button(id));
    auto keep = Id(1 + seed % 12);
    auto minimal = shrink_scene(scene, [keep](const Scene& current) {
      return std::any_of(current.nodes.begin(), current.nodes.end(), [keep](auto& node) {
        return node.id == keep;
      });
    });
    REQUIRE(minimal.nodes.size() == 1 && minimal.nodes.front().id == keep);
  }
}
PART(1496) {
  auto retained = windows_text();
  for (float width : {150.f, 42.f, 200.f, 42.f, 150.f}) {
    for (const auto* value : {"alpha beta gamma", "one two", "abc def ghi"}) {
      auto a = retained->shape(value, width, true);
      auto fresh = windows_text();
      auto b = fresh->shape(value, width, true);
      REQUIRE(a->bounds() == b->bounds() && a->stops() == b->stops());
      for (auto stop : a->stops())
        REQUIRE(a->caret(stop) == b->caret(stop));
    }
  }
}
PART(1497) {
  auto fonts = windows_text();
  auto text = fonts->shape("abcdefgh", 400, true);
  for (size_t start = 0; start < 8; ++start)
    for (size_t end = start + 1; end <= 8; ++end) {
      auto boxes = draw_underlines(*text, 400, {start, end}, 1);
      REQUIRE(boxes.size() == 1);
      REQUIRE(std::abs(boxes[0].x - text->caret(start).x) < .01f);
      REQUIRE(std::abs(boxes[0].x + boxes[0].w - text->caret(end).x) < .01f);
    }
}
PART(1498) {
  D3D11HeadlessRenderer renderer(Mode::warp);
  for (int y : {-4, -1, 0, 3, 7, 8}) {
    Scene scene;
    Element sprite{1, {0, float(y), 8, 4}, "", Role::label, 0xff0000, 0};
    sprite.clip = Rect{2, 1, 4, 6};
    scene.add(std::move(sprite));
    auto image = renderer.render_scene_to_image(scene, 8, 8);
    for (int row = 0; row < 8; ++row)
      for (int x = 0; x < 8; ++x) {
        bool covered = x >= 2 && x < 6 && row >= 1 && row < 7 && row >= y && row < y + 4;
        REQUIRE((image.as_bytes()[size_t(row * 8 + x) * 4 + 2] == 255) == covered);
      }
  }
}
PORT(1134) {
  ScrollView viewport;
  viewport.outer = {0, 0, 100, 100};
  viewport.padding = {12, 12, 12, 12};
  viewport.allowX = true;
  REQUIRE(viewport.inner() == Rect{12, 12, 76, 76});
  for (bool content : {false, true, false}) {
    viewport.reset(content ? 1 : 0, 200);
    viewport.contentWidth = content ? 200.f : 0.f;
    auto unused = viewport.scroll({200, 200});
    float limit = content ? 124.f : 0.f;
    REQUIRE(viewport.rows.list.scroll == limit && viewport.rows.horizontal == limit);
    REQUIRE(unused == Point{200 - limit, 200 - limit});
  }
}
PART(1175) {
  TextRun first{0, 1}, second{1, 2};
  first.underline = second.underline = true;
  second.bold = true;
  ShapedLine line{"ab", {{12, false, {{10, 0, 0, 0, 4}, {11, 1, 4, 0, 6}}, "Segoe UI"}}, {first, second}};
  std::vector<Rect> boxes;
  auto painted = line.paint_with_underline_handler(1, {2, 3, 20, 15}, [&](Rect box) {
    boxes.push_back(box);
  });
  REQUIRE(boxes == std::vector<Rect>{{2, 17, 10, 1}});
  REQUIRE(!painted.runs[0].underline && !painted.runs[1].underline);
}
}  // namespace g4
