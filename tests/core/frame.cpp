#include <gpui/application.h>
#include <gpui/frame.h>

#include <stdexcept>
using namespace gpui;
struct Sample : View {
  bool duplicate = false;
  Scene render(float w, float h, Id) override {
    Scene result;
    result.add({1, {0, 0, w, h}, "content"});
    if (duplicate)
      result.add({1, {1, 1, 5, 5}, "duplicate"});
    return result;
  }
  void event(const Event&, Id) override {}
};
namespace {
void require(bool value, const char* message) {
  if (!value)
    throw std::runtime_error(message);
}
void dependencies() {
  App app;
  Entity<int> root(app, 1), other(app, 2), unused(app, 0);
  std::optional<Entity<int>> source;
  source.emplace(app, 10);
  SceneCache inner, outer;
  int children = 0, parents = 0;
  AnyView child(other, [&](int v, Size, Id) {
    ++children;
    Scene s;
    source->read(app, [&](int n) {
      s.add({1, {0, 0, 50, 20}, std::to_string(v + n), Role::label});
    });
    return s;
  });
  AnyView parent(root, [&](int, Size size, Id) {
    ++parents;
    auto scene = child.cached(inner, 1, app, size);
    inner.commit();
    return scene;
  });
  auto draw = [&] {
    auto s = parent.cached(outer, 1, app, {50, 20});
    outer.commit();
    return s.nodes.at(0).text;
  };
  require(draw() == "12" && draw() == "12" && children == 1 && parents == 1, "nested reuse");
  unused.write(app, 5);
  require(draw() == "12" && parents == 1, "unrelated update");
  root.notify(app);
  require(draw() == "12" && parents == 2 && children == 1, "nested cache hit");
  source->write(app, 20);
  require(draw() == "22" && parents == 3 && children == 2, "transitive dependency");
  auto id = source->id();
  source.reset();
  source.emplace(app, 30);
  require(source->id().slot == id.slot && source->id() != id && draw() == "32", "expired dependency slot");
  try {
    source->update(app, [](int& v) {
      v = 40;
      throw 1;
    });
  } catch (int) {}
  require(draw() == "42", "update throwing after mutation");
  inner.clear();
  outer.clear();
  SceneCache shared;
  auto renderBoth = [&] {
    auto a = child.cached(shared, 1, app, {50, 20});
    auto b = child.cached(shared, 2, app, {50, 20});
    shared.commit();
    return a.nodes.at(0).text + b.nodes.at(0).text;
  };
  require(renderBoth() == "4242", "shared dependency before");
  source->write(app, 50);
  require(renderBoth() == "5252", "both mounts invalidated");
  shared.invalidate(other.id().as_u64());
  auto count = children;
  require(renderBoth() == "5252" && children == count + 2, "manual invalidation");
}
void late_invalidation() {
  SceneCache cache;
  SceneCache::Context context;
  context.model = 7;
  int version = 1, paints = 0;
  auto draw = [&](Id mount, bool invalidateDuringPaint = false) {
    auto scene = cache.draw(mount, context, [&](Scene& out, auto&) {
      ++paints;
      out.add({1, {0, 0, 5, 5}, std::to_string(version), Role::label});
      if (invalidateDuringPaint)
        cache.invalidate(context.model);
    });
    return scene.nodes.front().text;
  };
  draw(1);
  draw(2);
  cache.commit();
  require(draw(1) == "1" && paints == 2, "reuse first mount");
  ++version;
  cache.invalidate(context.model);
  require(draw(2) == "2", "second mount sees update immediately");
  cache.commit();
  require(draw(1) == "2" && draw(2) == "2" && paints == 4, "refresh only the stale mount");
  cache.commit();
  cache.invalidate(context.model);
  draw(1, true);
  cache.commit();
  ++version;
  require(draw(1) == "3", "invalidation during paint survives commit");
  cache.abandon();
  require(draw(1) == "3" && paints == 7, "abandoned refresh remains invalidated");
  cache.commit();
  require(draw(1) == "3" && paints == 7, "reuse after successful refresh");
}
void snapshot_reuse() {
  SceneCache cache;
  Scene scratch;
  unsigned paints = 0;
  auto paint = [&](Scene& out, auto&) {
    ++paints;
    out.add({1, {0, 0, 10, 20}, "untouched", Role::label});
  };
  cache.draw_into(scratch, 1, {1}, paint, .5f);
  cache.commit();
  require(scratch.nodes.at(0).opacity == .5f, "scaled snapshot");
  scratch.nodes[0].text = "modified";
  cache.draw_into(scratch, 1, {1}, paint);
  cache.commit();
  require(paints == 1 && scratch.nodes.at(0).text == "untouched" && scratch.nodes[0].opacity == 1,
          "cached snapshot isolation");
}
void indexed_frame() {
  struct Nested : View {
    bool move = false;
    Scene render(float, float, Id) override {
      Scene s;
      Element group{20, {0, 0, 50, 50}, "", Role::group, 0x111111};
      group.hoverColor = 0xabcdef;
      group.hoverMode = HoverMode::descendants;
      s.add(std::move(group));
      Element child{3, {0, 0, 20, 20}, "", Role::button};
      child.parent = move ? 0 : 20;
      s.add(std::move(child));
      return s;
    }
    void event(const Event&, Id) override {}
  } view;
  Frame frame;
  Recorder renderer;
  frame.window.cursor = {{5.0f, 5.0f}};
  frame.present(view, renderer, {50, 50, 1, {}, {}});
  require(renderer.last.nodes.front().color == 0xabcdef, "descendant hover");
  frame.window.pressed = 3;
  view.move = true;
  frame.present(view, renderer, {50, 50, 1, {}, {}});
  require(!frame.window.pressed && renderer.last.nodes.front().color == 0x111111, "changed ancestor");
}
}  // namespace
int main() {
  dependencies();
  late_invalidation();
  indexed_frame();
  snapshot_reuse();
  Frame frame;
  Sample view;
  struct Cache : Recorder {
    unsigned trims = 0;
    void trim() override {
      ++trims;
      last.nodes.clear();
    }
  } r;
  Surface s{400, 800, 1.5f, {10, 20, 0, 40}, {0, 0, 0, 250}};
  if (!frame.present(view, r, s) || r.scale != 1.5f)
    return 1;
  auto b = r.last.nodes.at(0).bounds;
  if (b.h != 530 || b.w != 390 || b.x != 10 || b.y != 20)
    return 2;
  frame.window.dispatch({Kind::down, 25, 50});
  s.attached = false;
  if (frame.present(view, r, s))
    return 3;
  frame.memory_warning(r);
  if (r.trims != 1 || !r.last.nodes.empty() || !frame.needs_frame() || frame.window.scene.hit(25, 50) != 1 ||
      frame.window.focus != 1 || frame.window.pressed)
    return 8;
  s.width = 800;
  s.attached = true;
  s.visible = false;
  if (frame.present(view, r, s))
    return 4;
  s.visible = true;
  if (!frame.present(view, r, s) || frame.window.focus != 1 || r.last.nodes.at(0).bounds.w != 790)
    return 5;
  view.duplicate = true;
  try {
    frame.present(view, r, s);
    return 6;
  } catch (const std::logic_error&) {}
  return frame.window.scene.nodes.size() == 1 ? 0 : 7;
}
