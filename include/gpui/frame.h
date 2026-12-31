#pragma once
#include <gpui/ui.h>

namespace gpui {
struct Insets {
  float left = 0, top = 0, right = 0, bottom = 0;
};
struct Surface {
  float width = 0, height = 0, scale = 1;
  Insets safe, keyboard;
  bool attached = true, visible = true;
  Rect content() const {
    float x = std::max(safe.left, keyboard.left), y = std::max(safe.top, keyboard.top);
    return {x,
            y,
            std::max(0.f, width - x - std::max(safe.right, keyboard.right)),
            std::max(0.f, height - y - std::max(safe.bottom, keyboard.bottom))};
  }
};

// Keep transient frame construction separate from the last committed input
// tree.
class Frame {
  bool dirty = true;
  std::vector<Job> callbacks;

 public:
  void invalidate() { dirty = true; }
  void memory_warning(Renderer& renderer) {
    invalidate();
    renderer.trim();
  }
  bool needs_frame() const { return dirty || !callbacks.empty(); }
  void on_next_frame(Job callback) { callbacks.push_back(std::move(callback)); }
  void run_next_frame_callbacks() {
    std::vector<Job> current;
    current.swap(callbacks);
    for (auto& job : current)
      job();
  }
  Window window;
  bool draw(View& view, const Surface& surface) {
    struct NoSubmit final : Renderer {
      void draw(const Scene&, float) override {}
    } recorder;
    return present(view, recorder, surface);
  }
  void present_committed(Renderer& renderer, float scale) const {
    if (!(scale > 0 && std::isfinite(scale)))
      throw std::invalid_argument("scale");
    renderer.draw(window.scene, scale);
  }
  bool present(View& view, Renderer& renderer, const Surface& surface) {
    auto box = surface.content();
    if (!surface.visible || !surface.attached || box.w <= 0 || box.h <= 0) {
      window.dispatch({Kind::cancel});
      invalidate();
      return false;
    }
    if (!(surface.scale > 0 && std::isfinite(surface.scale)))
      throw std::invalid_argument("invalid scale");
    dirty = false;
    gpui::detail::ScopeExit retry{[this, depth = std::uncaught_exceptions()] {
      if (std::uncaught_exceptions() > depth)
        dirty = true;
    }};
    auto next = view.render(box.w, box.h, window.focus);
    next.prepare();
    detail::IdIndex keys;
    keys.reserve(next.nodes.size());
    bool namedLabels = false;
    for (size_t i = 0; i < next.nodes.size(); ++i) {
      auto& node = next.nodes[i];
      if (node.role != Role::label) {
        if (!node.id)
          throw std::logic_error("invalid or duplicate interactive key");
        keys.add(node.id, i);
      } else if (node.id)
        namedLabels = true;
      node.bounds.x += box.x;
      node.bounds.y += box.y;
      if (node.clip) {
        node.clip->x += box.x;
        node.clip->y += box.y;
      }
    }
    keys.sort();
    if (!keys.unique())
      throw std::logic_error("invalid or duplicate interactive key");
    // Follow each chain only up to an ancestor that is known to be sound.
    std::vector<bool> sound(next.nodes.size());
    std::vector<size_t> path;
    Id checked = 0;
    for (auto& n : next.nodes) {
      if (n.parent == checked)
        continue;
      path.clear();
      for (Id parent = n.parent; parent;) {
        auto position = keys.find(parent);
        if (!position || path.size() >= next.nodes.size())
          throw std::logic_error("invalid element parent path");
        if (sound[*position])
          break;
        path.push_back(*position);
        parent = next.nodes[*position].parent;
      }
      for (auto position : path)
        sound[position] = true;
      checked = n.parent;
    }
    // Labels can share an ID and are deliberately absent from keys.
    window.refine_indexed(next, namedLabels ? nullptr : &keys);
    renderer.draw(next, surface.scale);
    window.set_scale_factor(surface.scale);
    window.set_viewport(box);
    window.commit_indexed(std::move(next), &keys);
    run_next_frame_callbacks();
    return true;
  }
};
// In-process visual test session. Advances only when explicitly driven.
struct TestSession {
  App app;
  Frame frame;
  Recorder renderer;
  Tick now{};
  static constexpr unsigned initialWidth = 640, initialHeight = 480;
  static constexpr unsigned maxPumpRounds = 256;
  Surface surface{initialWidth, initialHeight, 1, {}, {}};
  void advance(Tick delta) {
    if (delta.count() < 0 || delta > Tick::max() - now)
      throw std::invalid_argument("invalid time step");
    now += delta;
    for (unsigned i = 0; i < maxPumpRounds; ++i)
      if (!app.pump(now))
        return;
    throw std::runtime_error("test dispatcher failed to settle");
  }
  bool draw(View& view) { return frame.present(view, renderer, surface); }
  void input(View& view, const Event& event) {
    bool consumed = false;
    auto target = frame.window.route(event, [&](Id key, Phase phase, const Event& e) {
      consumed = view.on_route(key, phase, e);
      return consumed;
    });
    if (!consumed)
      view.event(event, target);
  }
  void click(View& view, float x, float y) {
    input(view, {Kind::down, x, y});
    input(view, {Kind::up, x, y});
  }
};
inline std::vector<uint32_t> test_seeds(uint32_t first, size_t count) {
  std::vector<uint32_t> seeds;
  for (size_t i = 0; i < count; i++) {
    seeds.push_back(first);
    constexpr uint32_t multiplier = 1664525u, increment = 1013904223u;
    first = multiplier * first + increment;
  }
  return seeds;
}
}  // namespace gpui

namespace gpui {
inline Scene seeded_scene(uint32_t seed, size_t count) {
  Scene scene;
  constexpr unsigned sceneWidth = 300, sceneHeight = 200, yShift = 8;
  constexpr float itemSize = 20;
  for (auto n : test_seeds(seed, count)) {
    auto id = scene.nodes.size() + 1;
    Element item{
        id, {float(n % sceneWidth), float((n >> yShift) % sceneHeight), itemSize, itemSize}, std::to_string(id)};
    item.parent = n % id;
    scene.add(std::move(item));
  }
  return scene;
}
// Reduce a reproducible failure while keeping the parent graph valid.
inline Scene shrink_scene(Scene scene, const std::function<bool(const Scene&)>& fails) {
  if (!fails(scene))
    throw std::invalid_argument("no failure");
  for (size_t i = scene.nodes.size(); i > 0;) {
    --i;
    Scene trial = scene;
    auto node = trial.nodes[i];
    trial.nodes.erase(trial.nodes.begin() + static_cast<std::ptrdiff_t>(i));
    for (auto& child : trial.nodes)
      if (child.parent == node.id)
        child.parent = node.parent;
    if (fails(trial))
      scene = std::move(trial);
  }
  return scene;
}
}  // namespace gpui
