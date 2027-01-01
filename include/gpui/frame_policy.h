#pragma once
#include <gpui/session.h>

#include <mutex>
namespace gpui {
// The compositor worker snapshots the revision before inspecting windows.
// A concurrent wake invalidates only that snapshot.
class FrameDemand {
  mutable std::mutex lock;
  uint64_t version = 0;
  bool stopping = false;

 public:
  enum class Next { park, wait, rescan, stop };
  enum class Signal { compositor, local };
  template <class Wait, class Schedule>
  std::optional<Signal> wait(uint64_t observed, Wait compositor, Schedule fallback) {
    if (next(observed, true) != Next::wait)
      return {};
    bool synced = compositor();
    if (next(observed, true) != Next::wait)
      return {};
    if (!synced)
      fallback();
    return synced ? Signal::compositor : Signal::local;
  }
  uint64_t scan() const {
    std::scoped_lock l(lock);
    return version;
  }
  void wake() {
    std::scoped_lock l(lock);
    ++version;
  }
  void stop() {
    std::scoped_lock l(lock);
    stopping = true;
  }
  Next next(uint64_t observed, bool active) const {
    std::scoped_lock l(lock);
    return stopping ? Next::stop : observed != version ? Next::rescan : active ? Next::wait : Next::park;
  }
  static Tick interval(Tick app, Tick display, Tick power = {}) { return std::max({app, display, power, Tick{}}); }
};
class FrameImages {
  struct Sample {
    std::weak_ptr<const Image> image;
    bool active = false, evict = false;
  };
  std::map<Id, Sample> cache;
  detail::CacheLoads loads;

 public:
  bool contains(Id key) const { return cache.contains(key); }
  void request_drop(Id key) {
    if (auto it = cache.find(key); it != cache.end())
      it->second.evict = true;
  }
  void begin() {
    for (auto& [key, item] : cache)
      item.active = false;
  }
  void end() {
    std::erase_if(cache, [](auto& entry) {
      auto& s = entry.second;
      return s.image.expired() || (!s.active && s.evict);
    });
  }
  template <class Load>
  Bitmap paint(Id key, Rect bounds, Rect clip, Load make) {
    if (!bounds.intersects(clip) || bounds.w <= 0 || bounds.h <= 0 || clip.w <= 0 || clip.h <= 0)
      return {};
    auto it = cache.find(key);
    if (it != cache.end())
      if (auto image = it->second.image.lock()) {
        it->second.active = true;
        return image;
      }
    auto loaded = loads.load(make, [&] {
      auto current = cache.find(key);
      return current != cache.end() && !current->second.image.expired();
    });
    if (loaded)
      cache[key] = {loaded, true, false};
    return loaded;
  }
};
// Retain first visible occurrence in paint order. A later overlay may
// still prevent native child input over part of that occurrence.
struct ChildPlacement {
  struct Item {
    Id id;
    Rect bounds;
    bool native;
  };
  std::vector<Item> items;
  bool append(Id id, Rect bounds, bool native = true) {
    if (bounds.w <= 0 || bounds.h <= 0)
      return false;
    if (native && std::any_of(items.begin(), items.end(), [&](auto& n) {
          return n.native && n.id == id;
        }))
      return false;
    items.push_back({id, bounds, native});
    return true;
  }
  Id hit(float x, float y) const {
    for (auto it = items.rbegin(); it != items.rend(); ++it)
      if (it->bounds.contains(x, y))
        return it->native ? it->id : 0;
    return 0;
  }
};
}  // namespace gpui
