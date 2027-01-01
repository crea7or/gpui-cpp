#pragma once
#ifdef NDEBUG
// Keep source locations captured by inline SDK calls relative to the include root.
#line 6 "gpui/runtime.h"
#endif
#include <algorithm>
#include <any>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <future>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <source_location>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <typeindex>
#include <utility>
#include <variant>
#include <vector>
namespace gpui {
namespace detail {
// Updates are in-place. If a callback throws, observers still need to
// re-read the state. Do not retry delivery if notification itself failed.
template <class F, class Notify>
decltype(auto) invoke_update(F&& update, Notify&& notify) {
  try {
    return std::forward<F>(update)();
  } catch (...) {
    try {
      notify();
    } catch (...) {
      // Preserve the original application error.
    }
    throw;
  }
}
template <class F>
class ScopeExit final {
  F cleanup;

 public:
  explicit ScopeExit(F action) : cleanup(std::move(action)) {}
  ScopeExit(const ScopeExit&) = delete;
  ScopeExit& operator=(const ScopeExit&) = delete;
  ScopeExit(ScopeExit&&) = delete;
  ScopeExit& operator=(ScopeExit&&) = delete;
  ~ScopeExit() noexcept { cleanup(); }
};
}  // namespace detail
class Job {
  struct Callable {
    Callable() = default;
    Callable(const Callable&) = delete;
    Callable& operator=(const Callable&) = delete;
    Callable(Callable&&) = delete;
    Callable& operator=(Callable&&) = delete;
    virtual ~Callable() = default;
    virtual void run() = 0;
  };
  template <class F>
  struct Model final : Callable {
    F callback;
    explicit Model(F f) : callback(std::move(f)) {}
    void run() override { callback(); }
  };
  std::unique_ptr<Callable> target;

 public:
  Job() = default;
  template <class F>
    requires(!std::is_same_v<std::decay_t<F>, Job> && std::is_invocable_v<F&>)
  Job(F&& f) : target(std::make_unique<Model<std::decay_t<F>>>(std::forward<F>(f))) {}
  void operator()() {
    if (!target)
      throw std::bad_function_call();
    target->run();
  }
};
namespace detail {
struct SingleDelivery {
  std::weak_ptr<void> subject;
  std::weak_ptr<Job> observer;
};
// One notification for many observers. The queue runs one observer per step, as
// if each had its own job. The weak references are taken when it is posted.
struct Delivery {
  std::weak_ptr<void> subject;
  std::vector<std::weak_ptr<Job>> observers;
  size_t next = 0;
};
}  // namespace detail
template <class T>
class Entity;
struct EntityId {
  uint64_t as_u64() const {
    if (slot > UINT32_MAX || generation > UINT32_MAX || !generation)
      throw std::overflow_error("entity id is not representable");
    return (generation << 32) | slot;
  }
  uint64_t as_non_zero_u64() const { return as_u64(); }
  size_t slot;
  uint64_t generation;
  bool operator==(const EntityId&) const = default;
};
namespace detail {
// Handles own pinned values. The registry supplies stable identity and type
// checks without extending the lifetime of any value.
class Registry {
  mutable std::mutex mutex;
  static constexpr size_t none = std::numeric_limits<size_t>::max();
  struct Slot {
    std::weak_ptr<void> value;
    std::type_index type{typeid(void)};
    uint64_t generation = 0;
    size_t next = none;
  };
  std::vector<Slot> slots;
  size_t free_head = none;

 public:
  std::vector<EntityId> snapshot() const {
    std::lock_guard guard(mutex);
    std::vector<EntityId> ids;
    for (size_t i = 0; i < slots.size(); i++)
      if (!slots[i].value.expired())
        ids.push_back({i, slots[i].generation});
    return ids;
  }
  size_t live() {
    std::lock_guard guard(mutex);
    size_t count = 0;
    for (auto& slot : slots)
      if (!slot.value.expired())
        ++count;
    return count;
  }
  template <class T>
  EntityId insert(const std::shared_ptr<T>& value) {
    std::lock_guard lock(mutex);
    size_t i = free_head;
    if (i == none) {
      i = slots.size();
      slots.emplace_back();
    } else
      free_head = slots[i].next;
    auto& slot = slots[i];
    slot.type = typeid(T);
    slot.value = value;
    return {i, ++slot.generation};
  }
  template <class T>
  void publish(EntityId id, const std::shared_ptr<T>& value) {
    std::lock_guard lock(mutex);
    auto& slot = slots.at(id.slot);
    if (slot.generation != id.generation || slot.type != typeid(T) || !slot.value.expired())
      throw std::logic_error("invalid reservation");
    slot.value = value;
  }
  void retire(EntityId id) noexcept {
    std::lock_guard lock(mutex);
    auto& slot = slots[id.slot];
    slot.value.reset();
    if (slot.generation != std::numeric_limits<uint64_t>::max()) {
      slot.next = free_head;
      free_head = id.slot;
    }
  }
  template <class T>
  std::shared_ptr<T> get(EntityId id) const {
    std::lock_guard lock(mutex);
    if (id.slot >= slots.size())
      return {};
    const auto& s = slots[id.slot];
    if (s.generation != id.generation || s.type != typeid(T))
      return {};
    return std::static_pointer_cast<T>(s.value.lock());
  }
};
}  // namespace detail
using Tick = std::chrono::milliseconds;
inline Tick monotonic_now() {
  return std::chrono::duration_cast<Tick>(std::chrono::steady_clock::now().time_since_epoch());
}
// Posters may hold the queue while its application is being destroyed. Closing
// keeps every accepted job on the UI thread. A refused job stays with its poster.
struct Queue {
  // A shared job can be withdrawn before it is due.
  using Entry = std::variant<Job, detail::Delivery, detail::SingleDelivery, std::shared_ptr<Job>>;
  std::mutex mutex;
  std::multimap<Tick, Entry> pending;
  std::queue<Job> idle;
  std::function<void()> wake;
  bool closed = false;
  bool post(Tick due, Entry f) {
    std::function<void()> signal;
    {
      std::lock_guard lock(mutex);
      if (closed)
        return false;
      if (pending.empty() || pending.begin()->first > due)
        signal = wake;
      pending.emplace(due, std::move(f));
    }
    if (signal)
      signal();
    return true;
  }
  // Removes a shared job that has not started. Does nothing if it has.
  void withdraw(Tick due, const std::shared_ptr<Job>& job) {
    // Captured values may use the queue while they are destroyed, so release
    // them outside the lock.
    decltype(pending)::node_type dropped;
    std::lock_guard lock(mutex);
    auto [first, last] = pending.equal_range(due);
    for (auto it = first; it != last; ++it)
      if (auto* shared = std::get_if<std::shared_ptr<Job>>(&it->second); shared && *shared == job) {
        dropped = pending.extract(it);
        return;
      }
  }
  bool when_idle(Job f) {
    std::function<void()> signal;
    {
      std::lock_guard lock(mutex);
      if (closed)
        return false;
      if (idle.empty())
        signal = wake;
      idle.push(std::move(f));
    }
    if (signal)
      signal();
    return true;
  }
  void close() {
    std::multimap<Tick, Entry> dropped;
    std::queue<Job> droppedIdle;
    std::function<void()> signal;
    // Captured values may post again while they are destroyed, so release them
    // outside the lock.
    std::lock_guard lock(mutex);
    closed = true;
    dropped.swap(pending);
    droppedIdle.swap(idle);
    signal.swap(wake);
  }
};
enum class ClipboardKind { standard };
class ClipboardItem;
class App {
  std::string applicationName;
  bool accessibilityEnabled = true;
  static constexpr unsigned maxPumpSteps = 10000;
  static constexpr unsigned defaultPumpBatch = 64;
  template <class>
  friend class Entity;
  std::shared_ptr<detail::Registry> registry = std::make_shared<detail::Registry>();
  std::thread::id owner = std::this_thread::get_id();
  std::shared_ptr<Queue> queue = std::make_shared<Queue>();
  std::map<std::type_index, std::any> globals;
  std::map<std::type_index, std::shared_ptr<void>> services;
  std::map<std::type_index, std::vector<std::weak_ptr<Job>>> globalObservers;
  std::map<std::type_index, bool> updatingGlobals;
  void require_free(std::type_index key) const {
    if (updatingGlobals.contains(key))
      throw std::logic_error("global already borrowed");
  }
  std::queue<Job>* synchronous = nullptr;
  std::shared_ptr<int> lifetime = std::make_shared<int>(0);
  void effect(Job job) {
    if (synchronous)
      synchronous->push(std::move(job));
    else
      defer(std::move(job));
  }
  void effect(detail::Delivery delivery) {
    if (synchronous) {
      for (auto& observer : delivery.observers)
        synchronous->push([subject = delivery.subject, observer = std::move(observer)] {
          deliver(subject, observer);
        });
    } else {
      check();
      queue->post({}, std::move(delivery));
    }
  }
  static void deliver(const std::weak_ptr<void>& subject, const std::weak_ptr<Job>& observer) {
    if (auto pin = subject.lock())
      if (auto callback = observer.lock())
        (*callback)();
  }
  std::vector<std::shared_ptr<void>> detached;
  friend class Subscription;
  friend class ApplicationHandle;
  template <class>
  friend class Events;

 public:
  App() = default;
  void set_name(std::string value) {
    check();
    applicationName = std::move(value);
  }
  const std::string& get_name() const {
    check();
    return applicationName;
  }
  void disable_accessibility() {
    check();
    accessibilityEnabled = false;
  }
  bool accessibility_enabled() const {
    check();
    return accessibilityEnabled;
  }

 private:
  template <class T>
  struct Creations {
    using Handler = std::function<void(Entity<T>)>;
    std::vector<std::weak_ptr<Handler>> callbacks;
    explicit Creations(App&) {}
  };
  template <class T>
  void created(const Entity<T>& model) {
    if (auto stream = find_service<Creations<T>>()) {
      auto& callbacks = stream->callbacks;
      std::erase_if(callbacks, [](auto& sub) {
        return sub.expired();
      });
      for (auto sub : callbacks)
        effect([sub, weak = model.weak()] {
          if (auto fn = sub.lock())
            if (auto live = weak.lock())
              (*fn)(live);
        });
    }
  }

 public:
  template <class T, class F>
  auto observe_new(F fn) {
    auto sub = std::make_shared<typename Creations<T>::Handler>(std::move(fn));
    service<Creations<T>>().callbacks.push_back(sub);
    return sub;
  }
  auto leak_detector_snapshot() const { return live_snapshot(); }
  template <class F>
  void assert_no_new_leaks(F fn) {
    auto baseline = live_snapshot();
    std::invoke(fn, *this);
    for (auto id : live_snapshot())
      if (std::find(baseline.begin(), baseline.end(), id) == baseline.end())
        throw std::logic_error("new live entity");
  }
  std::optional<ClipboardItem> read_clipboard(ClipboardKind kind = ClipboardKind::standard);
  std::future<std::optional<ClipboardItem>> read_clipboard_async(ClipboardKind kind = ClipboardKind::standard);
  void write_clipboard(ClipboardKind kind, ClipboardItem item);
  template <class T>
  T& service() {
    check();
    auto& item = services[typeid(T)];
    if (!item)
      item = std::make_shared<T>(*this);
    return *static_cast<T*>(item.get());
  }
  template <class T>
  T* find_service() const {
    check();
    auto it = services.find(typeid(T));
    return it == services.end() ? nullptr : static_cast<T*>(it->second.get());
  }

 private:
  friend class SceneCache;
  // An aliasing weak pointer observes the precise entity lifetime, even after
  // the registry reuses its slot. Only a cacheable render collects revisions.
  struct Dependency {
    EntityId id;
    std::weak_ptr<const uint64_t> revision;
    uint64_t observed;
    bool current() const {
      auto value = revision.lock();
      return value && *value == observed;
    }
  };
  std::vector<Dependency>* dependencies = nullptr;
  void depend(const Dependency& item) {
    if (dependencies && std::none_of(dependencies->begin(), dependencies->end(), [&](const auto& known) {
          return known.id == item.id;
        }))
      dependencies->push_back(item);
  }
  std::vector<EntityId>* reads = nullptr;
  std::optional<std::source_location> origin;
  struct Borrow {
    Borrow(const Borrow&) = delete;
    Borrow& operator=(const Borrow&) = delete;
    Borrow(Borrow&&) = delete;
    Borrow& operator=(Borrow&&) = delete;
    App& app;
    std::optional<std::source_location> saved;
    Borrow(App& a, EntityId id, std::source_location loc) : app(a), saved(a.origin) {
      if (a.reads && std::find(a.reads->begin(), a.reads->end(), id) == a.reads->end())
        a.reads->push_back(id);
      if (!saved)
        a.origin = loc;
    }
    ~Borrow() { app.origin = saved; }
  };

 public:
  struct WindowReads {
    std::vector<EntityId> rendered, read;
  };

 private:
  std::vector<std::weak_ptr<WindowReads>> windowReads;

 public:
  void track_window_reads(const std::shared_ptr<WindowReads>& frame) {
    check();
    std::erase_if(windowReads, [](auto& entry) {
      return entry.expired();
    });
    windowReads.emplace_back(frame);
  }
  bool is_read_without_view(EntityId id) const {
    check();
    for (auto& weak : windowReads)
      if (auto window = weak.lock()) {
        auto contains = [&](const auto& ids) {
          return std::find(ids.begin(), ids.end(), id) != ids.end();
        };
        if (contains(window->read) && !contains(window->rendered))
          return true;
      }
    return false;
  }
  auto borrow_origin() const {
    check();
    return origin;
  }
  template <class F>
  std::vector<EntityId> accessed(F fn) {
    check();
    std::vector<EntityId> result;
    auto previous = std::exchange(reads, &result);
    try {
      fn();
    } catch (...) {
      reads = previous;
      throw;
    }
    reads = previous;
    return result;
  }
  bool idle(Tick time = {}) const {
    std::lock_guard lock(queue->mutex);
    return queue->idle.empty() && (queue->pending.empty() || queue->pending.begin()->first > time);
  }
  template <class Ready>
  bool run_until(Ready ready, Tick now = {}, unsigned limit = maxPumpSteps) {
    while (!ready() && limit--) {
      if (!pump(now, 1))
        break;
    }
    return ready();
  }
  bool is_main_thread() const { return owner == std::this_thread::get_id(); }
  auto ref_counts_drop_handle() const {
    check();
    return registry;
  }
  std::vector<EntityId> live_snapshot() const {
    check();
    return registry->snapshot();
  }
  size_t live_entities() const {
    check();
    return registry->live();
  }
  template <class T>
  void set_global(T value) {
    check();
    require_free(typeid(T));
    globals.insert_or_assign(typeid(T), std::any(std::move(value)));
    notify_global<T>();
  }
  template <class T>
  std::shared_ptr<Job> observe_global(Job fn) {
    check();
    auto token = std::make_shared<Job>(std::move(fn));
    globalObservers[typeid(T)].push_back(token);
    return token;
  }
  template <class T>
  void notify_global() {
    check();
    enqueue_global_observers(typeid(T));
  }

 private:
  void enqueue_global_observers(std::type_index type) {
    auto found = globalObservers.find(type);
    if (found == globalObservers.end())
      return;
    auto& subscriptions = found->second;
    std::erase_if(subscriptions, [](const auto& w) {
      return w.expired();
    });
    for (auto w : subscriptions)
      effect([w] {
        if (auto fn = w.lock())
          (*fn)();
      });
  }

 public:
  template <class T, class F>
  auto update_global(F&& fn) {
    auto& value = global<T>();
    updatingGlobals.emplace(typeid(T), true);
    detail::ScopeExit unlock{[&] {
      updatingGlobals.erase(typeid(T));
    }};
    using R = std::invoke_result_t<F, T&>;
    static_assert(!std::is_reference_v<R>);
    auto change = [&]() -> R {
      return std::invoke(std::forward<F>(fn), value);
    };
    auto notify = [&] {
      notify_global<T>();
    };
    if constexpr (std::is_void_v<R>) {
      detail::invoke_update(change, notify);
      notify();
    } else {
      auto result = detail::invoke_update(change, notify);
      notify();
      return result;
    }
  }
  template <class T>
  const T& global() const {
    check();
    return std::any_cast<const T&>(globals.at(typeid(T)));
  }
  template <class T>
  const T* try_global() const {
    check();
    auto it = globals.find(typeid(T));
    return it == globals.end() ? nullptr : std::any_cast<T>(&it->second);
  }
  template <class T>
  T& default_global() {
    check();
    require_free(typeid(T));
    auto [it, inserted] = globals.try_emplace(typeid(T), std::in_place_type<T>);
    return std::any_cast<T&>(it->second);
  }
  void clear_globals() {
    check();
    if (!updatingGlobals.empty())
      throw std::logic_error("global already borrowed");
    auto removed = std::exchange(globals, {});
    for (const auto& item : removed)
      enqueue_global_observers(item.first);
  }
  template <class T>
  T& global() {
    check();
    require_free(typeid(T));
    return std::any_cast<T&>(globals.at(typeid(T)));
  }
  template <class T>
  bool remove_global() {
    check();
    require_free(typeid(T));
    if (!globals.erase(typeid(T)))
      return false;
    notify_global<T>();
    return true;
  }
  template <class T>
  bool has_global() const {
    check();
    return globals.contains(typeid(T));
  }
  ~App() {
    lifetime.reset();
    queue->close();
  }
  App(const App&) = delete;
  App& operator=(const App&) = delete;
  App(App&&) = delete;
  App& operator=(App&&) = delete;
  void check() const {
    if (owner != std::this_thread::get_id())
      throw std::logic_error("wrong UI thread");
  }
  std::weak_ptr<Queue> token() const { return queue; }
  void set_waker(std::function<void()> wake) {
    check();
    std::lock_guard lock(queue->mutex);
    queue->wake.swap(wake);
  }
  Tick timeout(Tick now) const {
    check();
    std::lock_guard lock(queue->mutex);
    if (!queue->idle.empty())
      return Tick::zero();
    if (queue->pending.empty())
      return Tick::max();
    auto due = queue->pending.begin()->first;
    return due <= now ? Tick::zero() : due - now;
  }
  void when_idle(Job job) {
    check();
    queue->when_idle(std::move(job));
  }
  Tick idle_budget(Tick now) const {
    check();
    std::lock_guard lock(queue->mutex);
    if (queue->pending.empty())
      return Tick::max();
    return std::max(Tick{}, queue->pending.begin()->first - now);
  }
  void defer(Job job, Tick due = {}) {
    check();
    queue->post(due, std::move(job));
  }
  bool pump(Tick now = {}, unsigned limit = defaultPumpBatch) {
    check();
    bool ran = false;
    while (limit--) {
      Job f;
      std::shared_ptr<Job> shared;
      std::weak_ptr<void> subject;
      std::weak_ptr<Job> observer;
      bool delivery = false;
      {
        std::lock_guard lock(queue->mutex);
        auto i = queue->pending.begin();
        if (i == queue->pending.end() || i->first > now) {
          if (queue->idle.empty())
            break;
          f = std::move(queue->idle.front());
          queue->idle.pop();
        } else {
          auto* batch = std::get_if<detail::Delivery>(&i->second);
          delivery = batch != nullptr;
          if (batch) {
            observer = std::move(batch->observers[batch->next++]);
            const bool last = batch->next == batch->observers.size();
            subject = last ? std::move(batch->subject) : batch->subject;
            if (last)
              queue->pending.erase(i);
          } else if (auto* single = std::get_if<detail::SingleDelivery>(&i->second)) {
            delivery = true;
            observer = std::move(single->observer);
            subject = std::move(single->subject);
            queue->pending.erase(i);
          } else if (auto* job = std::get_if<std::shared_ptr<Job>>(&i->second)) {
            shared = std::move(*job);
            queue->pending.erase(i);
          } else {
            f = std::move(std::get<Job>(i->second));
            queue->pending.erase(i);
          }
        }
      }
      if (delivery)
        deliver(subject, observer);
      else if (shared)
        (*shared)();
      else
        f();
      ran = true;
    }
    return ran;
  }
};
template <class T>
class WeakEntity;
template <class T>
class Entity {
  struct State {
    std::vector<std::weak_ptr<Job>> release;
    // Drop ended subscriptions before the list grows. Doubling the capacity
    // when most are active keeps the cost per subscription constant.
    void add_release(const std::shared_ptr<Job>& job) {
      if (release.size() == release.capacity()) {
        std::erase_if(release, [](const auto& weak) {
          return weak.expired();
        });
        if (release.size() > release.capacity() / 2)
          release.reserve(release.capacity() * 2);
      }
      release.push_back(job);
    }
    std::weak_ptr<detail::Registry> registry;
    EntityId id{};
    T value;
    bool writing = false;
    uint64_t revision = 0;
    unsigned readers = 0;
    // Keep the common single observer allocation-free. Overflow retains order.
    std::weak_ptr<Job> firstObserver;
    std::vector<std::weak_ptr<Job>> observers;
    explicit State(T t) : value(std::move(t)) {}
    State(const State&) = delete;
    State& operator=(const State&) = delete;
    State(State&&) = delete;
    State& operator=(State&&) = delete;
    ~State() {
      if (auto owner = registry.lock())
        owner->retire(id);
      for (auto& weak : release)
        if (auto f = weak.lock())
          (*f)();
    }
  };
  std::shared_ptr<State> state;
  friend class WeakEntity<T>;
  template <class>
  friend class EntityInputHandler;
  void check(App& a) const {
    a.check();
    if (!state || state->registry.lock() != a.registry || state->writing)
      throw std::logic_error("invalid entity access");
  }

 public:
  class MutableBorrow {
    friend class Entity;
    std::shared_ptr<State> pin;
    App* owner;
    std::weak_ptr<int> lifetime;
    MutableBorrow(const Entity& entity, App& a) : pin(entity.state), owner(&a), lifetime(a.lifetime) {
      entity.check(a);
      if (pin->readers)
        throw std::logic_error("mutation during read");
      pin->writing = true;
    }

   public:
    MutableBorrow(const MutableBorrow&) = delete;
    MutableBorrow& operator=(const MutableBorrow&) = delete;
    T& operator*() const { return pin->value; }
    T* operator->() const { return &pin->value; }
    ~MutableBorrow() noexcept {
      pin->writing = false;
      if (lifetime.expired())
        return;
      Entity entity;
      entity.state = pin;
      entity.notify(*owner);
    }
  };
  [[nodiscard]] MutableBorrow as_mut(App& app) const { return MutableBorrow(*this, app); }
  template <class C, class F>
  void update_in(C& cx, F&& update) const {
    cx.update_window_entity(*this, std::forward<F>(update));
  }
  class Reservation {
    friend class Entity<T>;
    std::weak_ptr<detail::Registry> registry;
    EntityId key;
    explicit Reservation(App& app) : registry(app.registry), key(app.registry->insert(std::shared_ptr<State>{})) {}

   public:
    Reservation(Reservation&&) = default;
    Reservation& operator=(const Reservation&) = delete;
    Reservation& operator=(Reservation&&) = delete;
    Reservation(const Reservation&) = delete;
    ~Reservation() {
      if (auto r = registry.lock())
        r->retire(key);
    }
    EntityId id() const {
      if (registry.expired())
        throw std::logic_error("expired reservation");
      return key;
    }
  };
  static Reservation reserve(App& app) {
    app.check();
    return Reservation(app);
  }
  Entity(App& app, Reservation&& reservation, T value) {
    app.check();
    if (app.registry != reservation.registry.lock())
      throw std::logic_error("foreign or used reservation");
    state = std::make_shared<State>(std::move(value));
    state->id = reservation.key;
    app.registry->publish(state->id, state);
    // Consume the reservation only once publication succeeds.
    state->registry = std::move(reservation.registry);
    app.created(*this);
  }
  Entity() = default;
  Entity(App& a, T value)
      : state([&] {
          a.check();
          return std::make_shared<State>(std::move(value));
        }()) {
    state->id = a.registry->insert(state);
    state->registry = a.registry;
    a.created(*this);
  }
  explicit operator bool() const { return state && !state->registry.expired(); }
  EntityId id() const {
    if (!*this)
      throw std::logic_error("expired entity");
    return state->id;
  }
  uint64_t revision(App& app) const {
    check(app);
    return state->revision;
  }
  auto into_any() const;
  WeakEntity<T> weak() const { return WeakEntity<T>(*this); }
  template <class F>
    requires std::is_nothrow_invocable_v<F&>
  std::shared_ptr<Job> on_release(App& app, F callback) {
    check(app);
    auto sub = std::make_shared<Job>(std::move(callback));
    state->add_release(sub);
    return sub;
  }
  std::shared_ptr<Job> observe(App& a, Job f) {
    check(a);
    auto sub = std::make_shared<Job>(std::move(f));
    if (state->observers.empty() && state->firstObserver.expired())
      state->firstObserver = sub;
    else
      state->observers.push_back(sub);
    return sub;
  }
  template <class F>
  void read(App& a, F f, std::source_location loc = std::source_location::current()) const {
    check(a);
    if (a.dependencies)
      a.depend({state->id, std::shared_ptr<const uint64_t>(state, &state->revision), state->revision});
    App::Borrow scope(a, state->id, loc);
    auto s = state;
    detail::ScopeExit g{[&s] {
      --s->readers;
    }};
    ++s->readers;
    f(std::as_const(s->value));
  }
  template <class F>
  void update(App& a, F f, std::source_location loc = std::source_location::current()) const {
    check(a);
    if (a.dependencies)
      a.depend({state->id, std::shared_ptr<const uint64_t>(state, &state->revision), state->revision});
    App::Borrow scope(a, state->id, loc);
    auto s = state;
    if (s->readers)
      throw std::logic_error("update while reading");
    detail::ScopeExit g{[&s] {
      s->writing = false;
    }};
    s->writing = true;
    auto original = *this;
    // A callback can mutate the model even when it subsequently throws.
    ++s->revision;
    auto deliver = [&] {
      original.enqueue_observers(a);
    };
    detail::invoke_update(
        [&] {
          f(s->value);
        },
        deliver);
    deliver();
  }
  void write(App& a, T value) const {
    update(a, [&](T& target) {
      target = std::move(value);
    });
  }
  void notify(App& a) const {
    check(a);
    ++state->revision;
    enqueue_observers(a);
  }

 private:
  void enqueue_observers(App& a) const {
    std::erase_if(state->observers, [](auto& w) {
      return w.expired();
    });
    const bool first = !state->firstObserver.expired();
    const auto count = state->observers.size() + size_t(first);
    if (!count)
      return;
    if (count == 1) {
      detail::SingleDelivery one{state, first ? state->firstObserver : state->observers.front()};
      if (a.synchronous)
        a.effect([one = std::move(one)] {
          App::deliver(one.subject, one.observer);
        });
      else
        a.queue->post({}, std::move(one));
      return;
    }
    detail::Delivery delivery;
    delivery.observers.reserve(count);
    if (first)
      delivery.observers.push_back(state->firstObserver);
    delivery.observers.insert(delivery.observers.end(), state->observers.begin(), state->observers.end());
    // This notification already knows the exact state. A weak reference
    // pins it only during delivery and cannot resolve to a reused slot.
    delivery.subject = state;
    a.effect(std::move(delivery));
  }
};
template <class T>
class WeakEntity {
  std::weak_ptr<detail::Registry> registry;
  EntityId id{};

 public:
  WeakEntity() = default;
  template <class C, class F>
  bool update_in(C& cx, F&& update) const {
    auto entity = lock();
    if (!entity)
      return false;
    entity.update_in(cx, std::forward<F>(update));
    return true;
  }
  static WeakEntity new_invalid() { return {}; }
  template <class F>
  bool read_with(App& app, F&& f) const {
    app.check();
    auto strong = lock();
    if (!strong)
      return false;
    strong.read(app, std::forward<F>(f));
    return true;
  }
  template <class F>
  bool update(App& app, F&& f) const {
    app.check();
    auto strong = lock();
    if (!strong)
      return false;
    strong.update(app, std::forward<F>(f));
    return true;
  }
  explicit WeakEntity(const Entity<T>& e) {
    if (e) {
      registry = e.state->registry;
      id = e.id();
    }
  }
  Entity<T> lock() const {
    Entity<T> e;
    if (auto owner = registry.lock())
      e.state = owner->template get<typename Entity<T>::State>(id);
    if (!e)
      return {};
    return e;
  }
};
// Emission snapshots the listener list. Destroying a subscription also
// suppresses callbacks queued before its removal.
template <class T>
class Events {
  std::weak_ptr<Queue> owner;
  using Handler = std::function<void(const T&)>;
  std::vector<std::weak_ptr<Handler>> listeners;
  void check(App& app) const {
    app.check();
    if (owner.lock() != app.token().lock())
      throw std::logic_error("foreign event stream");
  }

 public:
  explicit Events(App& app) : owner(app.token()) { app.check(); }
  auto subscribe(App& app, Handler callback) {
    check(app);
    auto token = std::make_shared<Handler>(std::move(callback));
    listeners.push_back(token);
    return token;
  }
  void emit(App& app, T event) {
    check(app);
    auto data = std::make_shared<const T>(std::move(event));
    std::erase_if(listeners, [](const auto& w) {
      return w.expired();
    });
    for (auto w : listeners)
      app.effect([w, data] {
        if (auto f = w.lock())
          (*f)(*data);
      });
  }
};
// Runs work on its own thread and delivers the result to the UI thread.
// By default, replacement and destruction request a stop without joining.
// Use Shutdown::join for a worker borrowing data that outlives the task.
class Task {
 public:
  enum class Shutdown { detach, join };

 private:
  Shutdown shutdown = Shutdown::detach;
  template <class Done>
  struct Completion {
    std::optional<Done> done;
  };
  std::jthread thread;
  // Owns the completion callback, so it is only destroyed on the UI thread.
  std::shared_ptr<void> generation;
  void abandon() {
    cancel();
    if (!thread.joinable())
      return;
    if (shutdown == Shutdown::join && thread.get_id() != std::this_thread::get_id())
      thread.join();
    else
      thread.detach();
  }

 public:
  Task() = default;
  explicit Task(Shutdown policy) : shutdown(policy) {}
  Task(const Task&) = delete;
  Task& operator=(const Task&) = delete;
  Task(Task&&) noexcept = default;
  Task& operator=(Task&& other) noexcept {
    if (this != &other) {
      abandon();
      shutdown = other.shutdown;
      thread = std::move(other.thread);
      generation = std::move(other.generation);
    }
    return *this;
  }
  ~Task() { abandon(); }
  void cancel() {
    auto retired = std::exchange(generation, {});
    thread.request_stop();
  }
  template <class T, class Work, class Done>
  void start_for(App& app, const Entity<T>& owner, Work work, Done done) {
    owner.read(app, [](const T&) {});
    start(app, std::move(work), [weak = owner.weak(), &app, done = std::move(done)](auto value) mutable {
      if (auto live = weak.lock())
        live.update(app, [&](T& state) {
          done(state, std::move(value));
        });
    });
  }
  template <class Work, class Done>
  void start(App& app, Work work, Done done) {
    app.check();
    abandon();
    auto completion = std::make_shared<Completion<Done>>();
    completion->done.emplace(std::move(done));
    std::weak_ptr<Completion<Done>> ticket = completion;
    generation = std::move(completion);
    thread = std::jthread(
        [q = app.token(), ticket = std::move(ticket), work = std::move(work)](std::stop_token stop) mutable {
          // Release the callback before it runs, since it may restart the task.
          auto claim = [](const std::weak_ptr<Completion<Done>>& weak) {
            std::optional<Done> callback;
            if (auto live = weak.lock(); live && live->done) {
              callback.emplace(std::move(*live->done));
              live->done.reset();
            }
            return callback;
          };
          try {
            auto value = std::make_shared<decltype(work(stop))>(work(stop));
            if (!stop.stop_requested())
              if (auto target = q.lock())
                target->post({}, [ticket, claim, value]() mutable {
                  if (auto callback = claim(ticket))
                    (*callback)(std::move(*value));
                });
          } catch (...) {
            if (auto target = q.lock())
              target->post({}, [ticket, claim, error = std::current_exception()] {
                if (claim(ticket))
                  std::rethrow_exception(error);
              });
          }
        });
  }
  // Join before replacement or destruction if the worker borrows data.
  void cancel_and_wait() {
    cancel();
    wait();
  }
  void wait() {
    if (thread.joinable())
      thread.join();
  }
};
class AnyEntity {
  std::any strong, weak;
  EntityId identity;
  using Lock = std::any (*)(const std::any&);
  std::type_index type;
  Lock upgrade;
  uint64_t (*readRevision)(const AnyEntity&, App&) = nullptr;

 public:
  template <class T>
  explicit AnyEntity(Entity<T> e)
      : strong(e),
        weak(e.weak()),
        identity(e.id()),
        type(typeid(T)),
        upgrade([](const std::any& w) -> std::any {
          auto handle = std::any_cast<const WeakEntity<T>&>(w).lock();
          return handle ? std::any(handle) : std::any{};
        }),
        readRevision([](const AnyEntity& entity, App& app) {
          return entity.lock<T>().revision(app);
        }) {}
  uint64_t revision(App& app) const {
    if (!readRevision)
      throw std::logic_error("invalid entity");
    return readRevision(*this, app);
  }
  static AnyEntity new_invalid() { return AnyEntity(); }

 private:
  AnyEntity()
      : identity{}, type(typeid(void)), upgrade([](const std::any&) {
          return std::any{};
        }) {}

 public:
  AnyEntity downgrade() const {
    auto copy = *this;
    copy.strong.reset();
    return copy;
  }
  EntityId id() const { return identity; }
  std::type_index entity_type() const { return type; }
  bool is_upgradable() const { return upgrade(weak).has_value(); }
  void assert_released() const {
    if (is_upgradable())
      throw std::logic_error("entity still alive");
  }
  std::optional<AnyEntity> upgraded() const {
    auto value = upgrade(weak);
    if (!value.has_value())
      return {};
    auto copy = *this;
    copy.strong = std::move(value);
    return copy;
  }
  template <class T>
  Entity<T> downcast() const {
    return lock<T>();
  }
  template <class T>
  Entity<T> lock() const {
    auto value = strong.has_value() ? strong : upgrade(weak);
    auto typed = std::any_cast<Entity<T>>(&value);
    return typed ? *typed : Entity<T>{};
  }
};
template <class T>
auto Entity<T>::into_any() const {
  return AnyEntity(*this);
}
class Subscription {
  std::vector<std::shared_ptr<void>> tokens;

 public:
  Subscription() = default;
  template <class T>
  explicit Subscription(std::shared_ptr<T> token) {
    if (token)
      tokens.emplace_back(std::move(token));
  }
  Subscription(const Subscription&) = delete;
  Subscription& operator=(const Subscription&) = delete;
  Subscription(Subscription&&) = default;
  Subscription& operator=(Subscription&&) = default;
  void join(Subscription other) {
    tokens.insert(
        tokens.end(), std::make_move_iterator(other.tokens.begin()), std::make_move_iterator(other.tokens.end()));
  }
  void detach(App& app);
  void reset() { tokens.clear(); }
};
// Posting never prolongs the application's lifetime.
inline void Subscription::detach(App& app) {
  app.check();
  app.detached.insert(
      app.detached.end(), std::make_move_iterator(tokens.begin()), std::make_move_iterator(tokens.end()));
  tokens.clear();
}
class Dispatcher {
  std::weak_ptr<Queue> target;

 public:
  bool when_idle(Job job) const {
    auto queue = target.lock();
    return queue && queue->when_idle(std::move(job));
  }
  explicit Dispatcher(App& app) : target(app.token()) {}
  bool post(Job job, Tick due = {}) const {
    auto q = target.lock();
    return q && q->post(due, std::move(job));
  }
};
template <class T>
class PriorityChannel {
  std::mutex mutex;
  std::condition_variable_any ready;
  size_t sleepers = 0;
  std::map<int, std::queue<T>, std::greater<int>> queues;
  bool closed = false;

 public:
  bool send(T value, int priority = 0) {
    bool wake = false;
    {
      std::lock_guard guard(mutex);
      if (closed)
        return false;
      auto [bucket, inserted] = queues.try_emplace(priority);
      try {
        bucket->second.push(std::move(value));
      } catch (...) {
        if (inserted)
          queues.erase(bucket);
        throw;
      }
      wake = sleepers != 0;
    }
    if (wake)
      ready.notify_one();
    return true;
  }
  void close() {
    std::lock_guard guard(mutex);
    closed = true;
    ready.notify_all();
  }
  bool is_empty() {
    std::lock_guard guard(mutex);
    return queues.empty();
  }
  bool spin_send(T value, int priority = 0) { return send(std::move(value), priority); }
  std::optional<T> spin_try_pop() { return try_pop(); }
  template <class F>
  void try_iter(F consume) {
    while (auto value = try_pop())
      std::invoke(consume, std::move(*value));
  }
  template <class F>
  void iter(F consume, std::stop_token stop = {}) {
    while (auto value = receive(stop))
      std::invoke(consume, std::move(*value));
  }
  std::optional<T> try_pop() {
    std::lock_guard guard(mutex);
    if (queues.empty())
      return {};
    auto it = queues.begin();
    T value = std::move_if_noexcept(it->second.front());
    it->second.pop();
    if (it->second.empty())
      queues.erase(it);
    return value;
  }
  std::optional<T> receive(std::stop_token stop = {}) {
    std::unique_lock guard(mutex);
    // Only register a stop callback when we actually have to block.
    if (!closed && queues.empty()) {
      ++sleepers;
      detail::ScopeExit leave{[this] {
        --sleepers;
      }};
      ready.wait(guard, stop, [&] {
        return closed || !queues.empty();
      });
    }
    if (stop.stop_requested() || queues.empty())
      return {};
    auto it = queues.begin();
    // Leave the bucket intact on failure. Prefer a copy for throwing moves.
    auto value = std::move_if_noexcept(it->second.front());
    it->second.pop();
    if (it->second.empty())
      queues.erase(it);
    return value;
  }
};
// Cancelling, restarting or destroying a timer destroys its waiting callback.
class Timer {
  std::weak_ptr<Queue> queue;
  std::weak_ptr<Job> job;
  Tick due{};

 public:
  Timer() = default;
  ~Timer() { cancel(); }
  Timer(const Timer&) = delete;
  Timer& operator=(const Timer&) = delete;
  Timer(Timer&&) = delete;
  Timer& operator=(Timer&&) = delete;
  void cancel() {
    // The callback may own this timer. Leave no member to touch once it is
    // destroyed.
    const auto waiting = std::exchange(job, {});
    const auto target = std::exchange(queue, {}).lock();
    const auto time = due;
    if (auto pinned = waiting.lock(); pinned && target)
      target->withdraw(time, pinned);
  }
  void schedule(App& app, Tick when, Job callback) {
    app.check();
    auto next = std::make_shared<Job>(std::move(callback));
    const auto target = app.token().lock();
    // Cancels the earlier callback last, since that may destroy this timer.
    Timer previous;
    previous.queue = std::exchange(queue, target);
    previous.job = std::exchange(job, next);
    previous.due = std::exchange(due, when);
    target->post(when, std::move(next));
  }
};
// Drains accepted jobs on shutdown. A task exception travels through its
// future.
enum class ThreadPriority { background = -1, normal = 0, foreground = 1 };
#ifdef GPUI_HAS_WINDOWS
void name_current_thread(std::string_view name);
class ScopedPriority {
  int previous;

 public:
  explicit ScopedPriority(ThreadPriority);
  ScopedPriority(const ScopedPriority&) = delete;
  ScopedPriority& operator=(const ScopedPriority&) = delete;
  ScopedPriority(ScopedPriority&&) = delete;
  ScopedPriority& operator=(ScopedPriority&&) = delete;
  ~ScopedPriority();
};
#endif
class DedicatedExecutor;
class DedicatedBuilder {
  std::string threadName;
  ThreadPriority priority = ThreadPriority::normal;

 public:
  DedicatedBuilder& name(std::string value) {
    threadName = std::move(value);
    return *this;
  }
  DedicatedExecutor executor() const;
  ThreadPriority requested_priority() const { return priority; }
  DedicatedBuilder& with_priority(ThreadPriority value) {
    priority = value;
    return *this;
  }
  template <class F>
  auto spawn(F fn) const {
    return std::async(std::launch::async,
                      [fn = std::move(fn), p = priority, label = threadName]() mutable -> decltype(auto) {
                        (void)label;
#ifdef GPUI_HAS_WINDOWS
                        if (!label.empty())
                          name_current_thread(label);
                        ScopedPriority scope(p);
#else
      (void)p;
#endif
                        return std::invoke(fn);
                      });
  }
};
namespace detail {
// One lazy worker serves all executors. Timers outlive their executor but
// process shutdown never waits for distant deadlines.
class TimerQueue {
  using Clock = std::chrono::steady_clock;
  struct State {
    std::mutex mutex;
    std::condition_variable changed;
    std::multimap<Clock::time_point, std::promise<void>> waiting;
    bool closed = false;
  };
  State storage;
  std::jthread worker;
  static void serve(State* state) {
    std::unique_lock lock(state->mutex);
    while (!state->closed) {
      if (state->waiting.empty()) {
        state->changed.wait(lock);
      } else if (auto due = state->waiting.begin()->first; due > Clock::now())
        state->changed.wait_until(lock, due);
      else {
        auto timer = state->waiting.extract(state->waiting.begin());
        lock.unlock();
        timer.mapped().set_value();
        lock.lock();
      }
    }
  }
  TimerQueue() : worker(serve, &storage) {}

 public:
  static TimerQueue& shared() {
    static TimerQueue timers;
    return timers;
  }
  TimerQueue(const TimerQueue&) = delete;
  TimerQueue& operator=(const TimerQueue&) = delete;
  TimerQueue(TimerQueue&&) = delete;
  TimerQueue& operator=(TimerQueue&&) = delete;
  ~TimerQueue() {
    std::lock_guard lock(storage.mutex);
    storage.closed = true;
    storage.changed.notify_one();
    // The lock is released before worker joins and storage is destroyed.
  }
  std::future<void> add(Tick delay) {
    constexpr Tick longest = std::chrono::hours(24 * 365 * 100);
    std::promise<void> done;
    auto result = done.get_future();
    const auto due = Clock::now() + std::min(delay, longest);
    std::lock_guard lock(storage.mutex);
    auto it = storage.waiting.emplace(due, std::move(done));
    if (it == storage.waiting.begin())
      storage.changed.notify_one();
    return result;
  }
};
}  // namespace detail
class DedicatedExecutor;
class BackgroundExecutor {
  std::thread::id owner = std::this_thread::get_id();
  // Shared with the workers: a job may release the last executor reference.
  std::shared_ptr<PriorityChannel<Job>> jobs = std::make_shared<PriorityChannel<Job>>();
  std::vector<std::jthread> workers;

 public:
  unsigned num_cpus() const { return static_cast<unsigned>(workers.size()); }
  bool is_main_thread() const { return owner == std::this_thread::get_id(); }
  bool is_test() const { return false; }
  Tick now() const { return monotonic_now(); }
  auto utc_now() const { return std::chrono::system_clock::now(); }
  template <class F>
  auto spawn_with_priority(ThreadPriority priority, F fn) {
    return submit(std::move(fn), priority);
  }
  template <class F>
  auto spawn_realtime(F fn) const {
    return DedicatedBuilder{}.with_priority(ThreadPriority::foreground).spawn(std::move(fn));
  }
  template <class F>
  auto spawn_blocking(F fn) const {
    return std::async(std::launch::async, std::move(fn));
  }
  DedicatedBuilder dedicated() const { return {}; }
  DedicatedExecutor dedicated_executor() const;
  BackgroundExecutor& scheduler() { return *this; }
  BackgroundExecutor& scheduler_executor() { return *this; }
  std::future<void> timer(Tick delay) const {
    if (delay < Tick{})
      throw std::invalid_argument("negative timer");
    return detail::TimerQueue::shared().add(delay);
  }
  template <class F>
  auto spawn_dedicated(F fn) const {
    return dedicated().spawn(std::move(fn));
  }
  template <class F>
  auto spawn_dedicated_with_priority(ThreadPriority p, F fn) const {
    return dedicated().with_priority(p).spawn(std::move(fn));
  }
  explicit BackgroundExecutor(unsigned count = 2) {
    constexpr unsigned maxWorkers = 64;
    if (!count || count > maxWorkers)
      throw std::invalid_argument("worker count");
    for (unsigned i = 0; i < count; i++)
      workers.emplace_back([channel = jobs](std::stop_token stop) {
        while (auto job = channel->receive(stop))
          (*job)();
      });
  }
  BackgroundExecutor(const BackgroundExecutor&) = delete;
  BackgroundExecutor& operator=(const BackgroundExecutor&) = delete;
  BackgroundExecutor(BackgroundExecutor&&) = delete;
  BackgroundExecutor& operator=(BackgroundExecutor&&) = delete;
  template <class F>
  auto submit(F fn, ThreadPriority priority) {
    return submit(
        [priority, fn = std::move(fn)]() mutable -> decltype(auto) {
#ifdef GPUI_HAS_WINDOWS
          ScopedPriority scope(priority);
#else
          (void)priority;
#endif
          return fn();
        },
        static_cast<int>(priority));
  }
  ~BackgroundExecutor() {
    jobs->close();
    // A worker cannot join itself. It drains the shared channel and exits.
    for (auto& thread : workers)
      if (thread.get_id() == std::this_thread::get_id())
        thread.detach();
      else
        thread.join();
  }
  template <class F>
  auto submit(F fn, int priority = 0) {
    std::packaged_task<std::invoke_result_t<F>()> task(std::move(fn));
    auto future = task.get_future();
    if (!jobs->send(
            [task = std::move(task)]() mutable {
              task();
            },
            priority))
      throw std::logic_error("closed executor");
    return future;
  }
};
class DedicatedExecutor {
 public:
  using Dispatch = std::function<bool(Job, int)>;

 private:
  Dispatch dispatch;
  explicit DedicatedExecutor(Dispatch send) : dispatch(std::move(send)) {
    if (!dispatch)
      throw std::invalid_argument("empty dedicated dispatch");
  }
  std::shared_ptr<PriorityChannel<Job>> jobs = std::make_shared<PriorityChannel<Job>>();
  std::jthread worker;

 public:
  DedicatedExecutor()
      : worker([channel = jobs](std::stop_token stop) {
          while (auto job = channel->receive(stop))
            (*job)();
        }) {}
  DedicatedExecutor(std::string name, ThreadPriority priority) {
    std::promise<void> initialized;
    auto started = initialized.get_future();
    worker = std::jthread([channel = jobs, label = std::move(name), priority, ready = std::move(initialized)](
                              std::stop_token stop) mutable {
#ifdef GPUI_HAS_WINDOWS
      std::optional<ScopedPriority> scope;
      try {
        if (!label.empty())
          name_current_thread(label);
        scope.emplace(priority);
      } catch (...) {
        ready.set_exception(std::current_exception());
        return;
      }
#else
      (void)label;
      (void)priority;
#endif
      ready.set_value();
      while (auto job = channel->receive(stop))
        (*job)();
    });
    started.get();
  }
  static DedicatedExecutor from_dispatch(Dispatch send) { return DedicatedExecutor(std::move(send)); }
  static DedicatedExecutor start_thread() { return DedicatedExecutor(); }
  template <class F>
  auto submit(F fn, ThreadPriority priority) {
    return submit(
        [fn = std::move(fn), priority]() mutable -> decltype(auto) {
#ifdef GPUI_HAS_WINDOWS
          ScopedPriority guard(priority);
#else
          (void)priority;
#endif
          return std::invoke(fn);
        },
        static_cast<int>(priority));
  }
  ~DedicatedExecutor() {
    worker.request_stop();
    if (worker.get_id() == std::this_thread::get_id())
      worker.detach();
  }
  DedicatedExecutor(const DedicatedExecutor&) = delete;
  DedicatedExecutor& operator=(const DedicatedExecutor&) = delete;
  DedicatedExecutor(DedicatedExecutor&&) = delete;
  DedicatedExecutor& operator=(DedicatedExecutor&&) = delete;
  template <class F>
  auto submit(F fn, int priority = 0) {
    std::packaged_task<std::invoke_result_t<F>()> task(std::move(fn));
    auto result = task.get_future();
    Job work = [task = std::move(task)]() mutable {
      task();
    };
    if (!(dispatch ? dispatch(std::move(work), priority) : jobs->send(std::move(work), priority)))
      throw std::logic_error("closed executor");
    return result;
  }
};
}  // namespace gpui

namespace gpui {
// A timeout leaves the future live. Callers can await it again or cancel it.
inline DedicatedExecutor DedicatedBuilder::executor() const {
  return DedicatedExecutor(threadName, priority);
}
inline DedicatedExecutor BackgroundExecutor::dedicated_executor() const {
  return DedicatedExecutor::start_thread();
}
template <class Future>
bool ready_within(Future& task, Tick timeout) {
  if (timeout.count() < 0)
    throw std::invalid_argument("negative timeout");
  return task.wait_for(timeout) == std::future_status::ready;
}
template <class T>
struct Resource {
  std::shared_future<T> result;
  std::stop_source cancellation;
  void cancel() { cancellation.request_stop(); }
  bool ready() const { return ready_within(result, Tick::zero()); }
};
// In-flight requests for the same key share one completion and stop source.
// Invalidating a dependency also retires consumers, including cyclic graphs.
template <class T>
class ResourceCache {
  struct Entry {
    Resource<T> value;
    std::vector<std::string> dependencies;
  };
  std::map<std::string, Entry, std::less<>> entries;

 public:
  ResourceCache() = default;
  ResourceCache(const ResourceCache&) = delete;
  ResourceCache& operator=(const ResourceCache&) = delete;
  ResourceCache(ResourceCache&&) = delete;
  ResourceCache& operator=(ResourceCache&&) = delete;
  ~ResourceCache() {
    for (auto& [_, e] : entries)
      e.value.cancel();
  }
  template <class F>
  Resource<T> request(BackgroundExecutor& workers,
                      std::string key,
                      F load,
                      std::vector<std::string> dependencies = {}) {
    if (key.empty())
      throw std::invalid_argument("empty resource key");
    if (auto it = entries.find(key); it != entries.end()) {
      if (!it->second.value.cancellation.stop_requested())
        return it->second.value;
      invalidate(key);
    }
    std::stop_source cancel;
    auto task = workers.submit([fn = std::move(load), token = cancel.get_token()]() mutable -> T {
      return fn(token);
    });
    Resource<T> value{task.share(), cancel};
    entries.emplace(std::move(key), Entry{value, std::move(dependencies)});
    return value;
  }
  size_t invalidate(std::string key) {
    std::vector<std::string> pending{std::move(key)};
    std::map<std::string, bool> visited;
    std::vector<Resource<T>> removed;
    while (!pending.empty()) {
      auto current = std::move(pending.back());
      pending.pop_back();
      if (!visited.emplace(current, true).second)
        continue;
      if (auto node = entries.extract(current); node)
        removed.push_back(std::move(node.mapped().value));
      for (auto& [name, entry] : entries)
        for (auto& dependency : entry.dependencies)
          if (dependency == current) {
            pending.push_back(name);
            break;
          }
    }
    for (auto& item : removed)
      item.cancel();
    return removed.size();
  }
};
}  // namespace gpui
