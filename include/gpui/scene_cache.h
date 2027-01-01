#pragma once
#include <gpui/frame.h>

#include <unordered_map>
namespace gpui {
// Per-window retained scenes. A mount is unique within a frame. Different
// mounts of one model share its invalidation but never its interaction state.
class SceneCache {
 public:
  struct Context {
    Id model = 0, group = 0;
    float rem = uiDefaults::fontSize, width = 0, scale = 1, height = 0;
    uint64_t revision = 0;
    bool operator==(const Context&) const = default;
  };
  struct Entry {
    Context context;
    Scene scene;
    std::vector<std::shared_ptr<void>> subscriptions;
    std::vector<EntityId> reads;
  };

 private:
  struct CachedEntry : Entry {
    std::vector<App::Dependency> dependencies;
    std::vector<EntityId> rendered;
    uint64_t generation = 0;
    bool current() const {
      return std::all_of(dependencies.begin(), dependencies.end(), [](const auto& dep) {
        return dep.current();
      });
    }
  };
  using Records = std::map<Id, std::shared_ptr<const CachedEntry>>;
  Records published, building;
  // The view being painted. It keeps the reads of nested views, which are not
  // drawn again when it is reused.
  CachedEntry* painting = nullptr;
  static void append(std::vector<EntityId>& ids, const std::vector<EntityId>& more) {
    ids.insert(ids.end(), more.begin(), more.end());
  }
  std::shared_ptr<App::WindowReads> tracked;
  std::weak_ptr<void> registry;
  uint64_t generation = 0;
  struct Invalidation {
    uint64_t generation;
    bool pending = false;
  };
  std::unordered_map<Id, Invalidation> changed;

 public:
  size_t size() const { return published.size(); }
  void invalidate(Id model) { changed[model] = {++generation}; }
  void abandon() { building.clear(); }
  void commit() {
    if (tracked) {
      App::WindowReads next;
      for (auto& [_, entry] : building) {
        append(next.rendered, entry->rendered);
        append(next.read, entry->reads);
      }
      *tracked = std::move(next);
    }
    // Retain late invalidations only while a published mount still predates them.
    if (!changed.empty()) {
      for (const auto& [_, entry] : building) {
        auto it = changed.find(entry->context.model);
        if (it != changed.end() && entry->generation < it->second.generation)
          it->second.pending = true;
      }
      for (auto it = changed.begin(); it != changed.end();) {
        if (std::exchange(it->second.pending, false))
          ++it;
        else
          it = changed.erase(it);
      }
    }
    published.swap(building);
    building.clear();
  }
  void clear() {
    abandon();
    published.clear();
    tracked.reset();
    registry.reset();
    changed.clear();
  }
  template <class F>
  Scene draw_view(Id mount, Context context, App& app, F render) {
    auto owner = app.ref_counts_drop_handle();
    if (tracked && registry.lock() != owner)
      throw std::logic_error("scene cache belongs to another app");
    if (!tracked) {
      auto frame = std::make_shared<App::WindowReads>();
      app.track_window_reads(frame);
      tracked = std::move(frame);
      registry = owner;
    }
    return draw(mount, context, std::move(render), 1, &app);
  }
  template <class F>
  Scene draw(Id mount, Context context, F render, float opacity = 1, App* app = nullptr) {
    Scene result;
    draw_into(result, mount, context, render, opacity, app);
    return result;
  }
  // A caller retaining its own mutable snapshot may reuse element and string
  // storage. Never expose mutable aliases into the published cache.
  template <class F>
  void draw_into(Scene& copy, Id mount, Context context, F&& render, float opacity = 1, App* app = nullptr) {
    if (!mount || building.contains(mount))
      throw std::invalid_argument("duplicate scene mount");
    auto it = published.find(mount);
    std::shared_ptr<const CachedEntry> entry;
    const auto invalidation = changed.find(context.model);
    if (it != published.end() &&
        (invalidation == changed.end() || it->second->generation >= invalidation->second.generation) &&
        it->second->context == context && it->second->current())
      entry = it->second;
    else {
      auto next = std::make_shared<CachedEntry>();
      next->context = context;
      next->generation = generation;
      auto paint = [&] {
        render(next->scene, next->subscriptions);
      };
      if (app) {
        auto previous = std::exchange(app->dependencies, &next->dependencies);
        auto outer = std::exchange(painting, next.get());
        detail::ScopeExit restore{[&] {
          app->dependencies = previous;
          painting = outer;
        }};
        auto reads = app->accessed(paint);
        if (!reads.empty())
          next->rendered.push_back({size_t(context.model & UINT32_MAX), context.model >> 32});
        append(next->reads, reads);
      } else
        paint();
      next->scene.prepare();
      entry = std::move(next);
    }
    // Nested cache hits must also contribute their transitive dependencies.
    if (app && app->dependencies)
      for (const auto& dep : entry->dependencies)
        app->depend(dep);
    if (app && painting) {
      append(painting->rendered, entry->rendered);
      append(painting->reads, entry->reads);
    }
    copy = entry->scene;
    const float factor = std::clamp(opacity, 0.f, 1.f);
    if (factor != 1)
      for (auto& n : copy.nodes)
        n.opacity *= factor;
    building.emplace(mount, entry);
  }
};
inline Rect crop_pixels(Rect image, Rect clip, unsigned width, unsigned height) {
  if (!width || !height || image.w <= 0 || image.h <= 0 || !image.intersects(clip) || clip.w <= 0 || clip.h <= 0)
    return {};
  auto axis = [](float start, float size, float a, float extent, unsigned n) {
    auto convert = [&](float x) {
      return std::clamp((x - start) / size, 0.f, 1.f) * float(n);
    };
    auto lo = std::min(float(n - 1), std::round(convert(a)));
    auto hi = std::max(lo + 1, std::round(convert(a + extent)));
    return std::pair{lo, hi - lo};
  };
  auto [x, w] = axis(image.x, image.w, clip.x, clip.w, width);
  auto [y, h] = axis(image.y, image.h, clip.y, clip.h, height);
  return {x, y, w, h};
}
inline Corners fit_corners(Corners c, Rect bounds) {
  auto limit = std::max(0.f, std::min(bounds.w, bounds.h) / 2);
  auto cap = [&](float r) {
    return std::clamp(r, 0.f, limit);
  };
  return {cap(c.topLeft), cap(c.topRight), cap(c.bottomRight), cap(c.bottomLeft)};
}
inline std::vector<Rect> underline_segments(Rect line, std::span<const Rect> exclusions) {
  if (line.w <= 0 || line.h <= 0)
    return {};
  std::vector<std::pair<float, float>> holes;
  for (auto r : exclusions)
    if (r.w > 0 && r.h > 0 && line.intersects(r))
      holes.emplace_back(std::max(r.x, line.x), std::min(r.x + r.w, line.x + line.w));
  std::sort(holes.begin(), holes.end());
  float cursor = line.x;
  std::vector<Rect> result;
  for (auto [a, b] : holes) {
    if (a > cursor)
      result.push_back({cursor, line.y, a - cursor, line.h});
    cursor = std::max(cursor, b);
  }
  if (cursor < line.x + line.w)
    result.push_back({cursor, line.y, line.x + line.w - cursor, line.h});
  return result;
}
}  // namespace gpui
