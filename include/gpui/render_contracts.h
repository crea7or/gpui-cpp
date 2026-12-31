#pragma once
#include <gpui/frame.h>
#include <gpui/graphics.h>
#include <gpui/motion.h>
#include <gpui/scene_cache.h>
namespace gpui {
struct BackgroundFill {
  std::vector<ColorStop> colors;
  explicit BackgroundFill(Rgba color) : colors{{0, color}} {}
  BackgroundFill(Rgba first, Rgba last) : colors{{0, first}, {1, last}} {}
  BackgroundFill opacity(float value) const {
    auto copy = *this;
    for (auto& stop : copy.colors)
      stop.color = stop.color.opacity(value);
    return copy;
  }
  bool transparent() const {
    return std::all_of(colors.begin(), colors.end(), [](auto& stop) {
      return stop.color.a == 0;
    });
  }
};
struct ActionStack {
  std::vector<std::function<bool()>> handlers;
  void dispatch() {
    auto retained = handlers;
    for (auto i = retained.rbegin(); i != retained.rend(); ++i)
      if (!(*i)())
        break;
  }
};
struct InspectionSession {
  Id window = 0;
  std::vector<Rect> hits;
  void open(Id id) {
    window = id;
    std::vector<Rect>{}.swap(hits);
  }
  void record(Id id, const Scene& scene) {
    if (!window || window != id)
      return;
    hits.clear();
    for (auto& n : scene.nodes)
      if (n.visible && n.hitTest)
        hits.push_back(n.bounds);
  }
};
struct StrokePiece {
  Rect geometry, mask;
  float opacity;
};
inline auto excluded_line(StrokePiece line, std::span<const Rect> exclusions) {
  std::vector<StrokePiece> pieces;
  for (auto r : underline_segments(line.geometry, exclusions))
    pieces.push_back({r, line.mask, line.opacity});
  return pieces;
}
struct LogicalPixel {
  float value;
};
inline LogicalPixel spring_output(LogicalPixel, float v) {
  return {v};
}
inline float spring_target(LogicalPixel v) {
  return v.value;
}
inline float spring_target(float v) {
  return v;
}
inline float spring_target(bool v) {
  return v ? 1.f : 0.f;
}
inline Rect window_layout(Layout& root, Size available) {
  float w = root.style.width > 0 && !root.style.percent ? root.style.width : available.width;
  root.compute(w);
  return root.bounds;
}
}  // namespace gpui