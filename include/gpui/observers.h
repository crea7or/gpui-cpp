#pragma once
#ifdef NDEBUG
// Keep source locations captured by inline SDK calls relative to the include root.
#line 6 "gpui/observers.h"
#endif
#include <gpui/runtime.h>
namespace gpui {
// Pending loads notify an entity at most once, even if multiple views of
// that entity read the resource. A weak handle cannot extend its lifetime.
class AssetObservers {
  using Key = std::pair<size_t, uint64_t>;
  App& app;
  std::map<std::string, std::map<Key, std::function<void(App&)>>> pending;

 public:
  explicit AssetObservers(App& owner) : app(owner) {}
  template <class T>
  void watch(std::string name, const Entity<T>& target) {
    target.read(app, [](const T&) {});
    auto id = target.id();
    pending[std::move(name)].try_emplace(Key{id.slot, id.generation}, [weak = target.weak()](App& owner) {
      if (auto entity = weak.lock())
        entity.notify(owner);
    });
  }
  void resolve(const std::string& name) {
    app.check();
    auto waiting = pending.extract(name);
    if (waiting)
      for (auto& entry : waiting.mapped())
        entry.second(app);
  }
  template <class T>
  size_t remove(ResourceCache<T>& cache, const std::string& name) {
    auto count = cache.invalidate(name);
    resolve(name);
    return count;
  }
};
template <class T>
class SingleEvent {
  using Handler = std::function<void(const T&)>;
  App& app;
  std::weak_ptr<Handler> current;

 public:
  explicit SingleEvent(App& owner) : app(owner) {}
  auto subscribe(Handler f) {
    app.check();
    auto next = std::make_shared<Handler>(std::move(f));
    current = next;
    return next;
  }
  void emit(T event) {
    app.defer([weak = current, event = std::move(event)] {
      if (auto cb = weak.lock())
        (*cb)(event);
    });
  }
};
}  // namespace gpui
