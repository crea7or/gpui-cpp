#pragma once
#include <gpui/frame.h>
#include <gpui/graphics.h>
namespace gpui {
inline Rect attached_menu(AnchorOptions options, Rect area, Point point, Point offset, Size size, float inset = 0) {
  auto margins = options.margins;
  auto axis = [&](float at, float delta, float span, float start, float end, bool reverse) {
    float edge = at + (reverse ? -delta : delta);
    float value = edge - (reverse ? span : 0);
    if (options.flip && (value < start || value + span > end)) {
      float alternate = at + (reverse ? delta : -delta) - (reverse ? 0 : span);
      if (alternate >= start && alternate + span <= end)
        value = alternate;
    }
    return std::clamp(value, start, std::max(start, end - span));
  };
  return {axis(point.x,
               offset.x,
               size.width,
               area.x + margins.x + inset,
               area.x + area.w - margins.w - inset,
               options.corner == Anchor::topRight || options.corner == Anchor::bottomRight),
          axis(point.y,
               offset.y,
               size.height,
               area.y + margins.y + inset,
               area.y + area.h - margins.h - inset,
               options.corner == Anchor::bottomLeft || options.corner == Anchor::bottomRight),
          size.width,
          size.height};
}
struct HoverTracker {
  Id group = 0;
  bool independent = false;
  std::function<void(bool)> change;
  void set(Id next) {
    if (next == group)
      return;
    bool had = group != 0;
    group = next;
    if (change) {
      if (had)
        change(false);
      if (next)
        change(true);
    }
  }
  void key() {
    if (!independent)
      set(0);
  }
};
inline std::vector<uint32_t> iteration_seeds(size_t iterations,
                                             std::vector<uint32_t> specific = {},
                                             std::optional<uint32_t> environment = {}) {
  if (!specific.empty())
    return specific;
  return test_seeds(environment.value_or(0), iterations);
}
struct LayerJournal {
  struct Primitive {
    Id id;
    unsigned layer;
    bool operator==(const Primitive&) const = default;
  };
  std::vector<Primitive> commands;
  void append(const Scene& scene, unsigned base = 0) {
    for (auto& n : scene.nodes)
      if (n.visible && n.opacity > 0)
        commands.push_back({n.id, base + unsigned(n.deferredPaint)});
    std::stable_sort(commands.begin(), commands.end(), [](auto& a, auto& b) {
      return a.layer < b.layer;
    });
  }
  size_t batches() const {
    size_t count = 0;
    for (size_t i = 0; i < commands.size(); ++i)
      count += !i || commands[i - 1].layer != commands[i].layer;
    return count;
  }
};
}  // namespace gpui