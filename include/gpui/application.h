#pragma once
#ifdef NDEBUG
// Keep source locations captured by inline SDK calls relative to the include root.
#line 6 "gpui/application.h"
#endif
#include <gpui/graphics.h>
#include <gpui/http.h>
#include <gpui/key_dispatch.h>
#include <gpui/scene_cache.h>
#include <gpui/scheduler.h>
#include <gpui/text.h>

#include <variant>
#include <gpui/platform.h>

namespace gpui {
struct ImageAssets;
enum class AppAccessError { closed, wrong_thread, conflict };
template <class T>
using AccessResult = std::variant<AppAccessError, std::conditional_t<std::is_void_v<T>, std::monostate, T>>;

struct ApplicationEvents {
  bool inaccessible = false;
  Events<Event> keystrokes;
  detail::CallbackList<bool(const Event&)> interceptors;
  detail::CallbackList<bool(Id)> actions;
  auto intercept_keystrokes(std::function<bool(const Event&)> fn) { return interceptors.subscribe(std::move(fn)); }
  bool dispatch_keystroke(App& app, const Event& event) {
    if (interceptors.until([&](auto& fn) {
          return fn(event);
        }))
      return true;
    keystrokes.emit(app, event);
    return false;
  }
  auto on_action(Id id, std::function<bool()> fn) {
    if (!id || !fn)
      throw std::invalid_argument("invalid application action");
    return actions.subscribe([id, fn = std::move(fn)](Id action) {
      return id == action && fn();
    });
  }
  bool dispatch_action(Id action, Window* active = nullptr) {
    if (active && active->dispatch_action(action))
      return true;
    return actions.until([&](auto& fn) {
      return fn(action);
    });
  }
  std::vector<std::weak_ptr<Job>> dropped;
  ~ApplicationEvents() {
    for (auto& entry : dropped)
      if (auto fn = entry.lock())
        try {
          (*fn)();
        } catch (...) {}
  }
  auto on_drop(Job fn) {
    auto token = std::make_shared<Job>(std::move(fn));
    dropped.push_back(token);
    return token;
  }
  Events<std::vector<std::string>> urls;
  Events<bool> reopen, quit, restart, refresh;
  std::vector<std::string> arguments;
  std::string path;
  ClipboardImagePreferences clipboardFormats;
  explicit ApplicationEvents(App& a) : keystrokes(a), urls(a), reopen(a), quit(a), restart(a), refresh(a) {}
};
class AnyWeakView;
class AnyView {
  AnyEntity model;
  using Draw = std::function<Scene(const AnyEntity&, App&, Size, Id)>;
  Draw draw;
  friend class AnyWeakView;
  AnyView(AnyEntity entity, Draw renderer) : model(std::move(entity)), draw(std::move(renderer)) {}

 public:
  template <class T, class F>
  AnyView(Entity<T> entity, F render)
      : model(entity),
        draw([render = std::move(render)](const AnyEntity& state, App& app, Size size, Id focus) mutable {
          auto typed = state.downcast<T>();
          Scene result;
          typed.read(app, [&](const T& value) {
            result = std::invoke(render, value, size, focus);
          });
          return result;
        }) {}
  EntityId entity_id() const { return model.id(); }
  std::type_index entity_type() const { return model.entity_type(); }
  template <class T>
  Entity<T> downcast() const {
    return model.downcast<T>();
  }
  AnyWeakView downgrade() const;
  Scene render(App& app, Size size, Id focus = 0) const { return draw(model, app, size, focus); }
  Scene cached(SceneCache& cache, Id mount, App& app, Size size, Id focus = 0, float scale = 1) const {
    auto key = model.id().as_u64();
    SceneCache::Context context{key, focus, uiDefaults::fontSize, size.width, scale, size.height, model.revision(app)};
    return cache.draw_view(mount, context, app, [&](Scene& scene, auto& subscriptions) {
      scene = render(app, size, focus);
      (void)subscriptions;
    });
  }
};
class AnyWeakView {
  friend class AnyView;
  AnyEntity model;
  AnyView::Draw draw;
  explicit AnyWeakView(const AnyView& v) : model(v.model.downgrade()), draw(v.draw) {}

 public:
  std::optional<AnyView> upgrade() const {
    if (auto live = model.upgraded())
      return AnyView(*live, draw);
    return {};
  }
};
inline AnyWeakView AnyView::downgrade() const {
  return AnyWeakView(*this);
}
class AsyncApp;
class ApplicationHandle {
  struct State {
    App app;
    Host* platform = nullptr;
    bool closed = false;
    bool testing = false;
    bool writing = false;
    unsigned readers = 0;
    std::shared_ptr<ImageAssets> assets;
    std::shared_ptr<HttpClient> http = std::make_shared<BlockedHttpClient>();
    std::shared_ptr<BackgroundExecutor> background;
    std::shared_ptr<TextSystem> text;
  };
  std::shared_ptr<State> state;
  friend class AsyncApp;
  friend class TestAppBuilder;
  friend class TestAppContext;
  explicit ApplicationHandle(std::shared_ptr<State> s) : state(std::move(s)) {}
  template <bool write, class F>
  static auto access(std::shared_ptr<State> s, F&& fn) {
    using Arg = std::conditional_t<write, App&, const App&>;
    using R = std::invoke_result_t<F, Arg>;
    static_assert(!std::is_reference_v<R>, "return an owned result from app access");
    using Result = AccessResult<R>;
    auto failure = [](AppAccessError error) {
      return Result(std::in_place_index<0>, error);
    };
    if (!s)
      return failure(AppAccessError::closed);
    if (!s->app.is_main_thread())
      return failure(AppAccessError::wrong_thread);
    if (s->closed)
      return failure(AppAccessError::closed);
    if (s->writing || (write && s->readers))
      return failure(AppAccessError::conflict);
    std::queue<Job> effects;
    if constexpr (write) {
      s->writing = true;
      s->app.synchronous = &effects;
    } else
      ++s->readers;
    detail::ScopeExit release{[&] {
      if constexpr (write) {
        s->app.synchronous = nullptr;
        s->writing = false;
        // An exception leaves notifications for changes that already happened.
        try {
          for (; !s->closed && !effects.empty(); effects.pop())
            s->app.defer(std::move(effects.front()));
        } catch (...) {}
      } else
        --s->readers;
    }};
    auto invoke = [&]() -> Result {
      if constexpr (std::is_void_v<R>) {
        std::invoke(std::forward<F>(fn), static_cast<Arg>(s->app));
        return Result(std::in_place_index<1>);
      } else {
        return Result(std::in_place_index<1>, std::invoke(std::forward<F>(fn), static_cast<Arg>(s->app)));
      }
    };
    auto result = invoke();
    while (!effects.empty()) {
      auto effect = std::move(effects.front());
      effects.pop();
      effect();
    }
    return result;
  }
  State& live() const {
    if (!state)
      throw std::logic_error("empty application handle");
    state->app.check();
    if (state->closed)
      throw std::logic_error("closed application");
    return *state;
  }

 public:
  ApplicationHandle() : state(std::make_shared<State>()) {}
  template <class F>
  auto try_read(F&& f) const {
    return access<false>(state, std::forward<F>(f));
  }
  template <class F>
  auto try_update(F&& f) const {
    return access<true>(state, std::forward<F>(f));
  }
  template <class F>
  auto read(F&& f) const {
    auto r = try_read(std::forward<F>(f));
    if (!r.index())
      throw std::logic_error("application read refused");
    if constexpr (!std::is_void_v<std::invoke_result_t<F, const App&>>)
      return std::get<1>(std::move(r));
  }
  template <class F>
  auto update(F&& f) const {
    auto r = try_update(std::forward<F>(f));
    if (!r.index())
      throw std::logic_error("application update refused");
    if constexpr (!std::is_void_v<std::invoke_result_t<F, App&>>)
      return std::get<1>(std::move(r));
  }
  AsyncApp to_async() const;
  bool is_test() const { return live().testing; }
  bool is_open() const { return state && state->app.is_main_thread() && !state->closed; }
  template <class T, class F>
  Entity<T> build_entity(F&& fn) const {
    return update([&](App& app) {
      auto reservation = Entity<T>::reserve(app);
      auto value = std::invoke(std::forward<F>(fn), reservation.id(), app);
      return Entity<T>(app, std::move(reservation), std::move(value));
    });
  }
  Dispatcher foreground_executor() const { return Dispatcher(live().app); }
  BackgroundExecutor& background_executor() const {
    auto& executor = live().background;
    if (!executor)
      executor = std::make_shared<BackgroundExecutor>();
    return *executor;
  }
  std::shared_ptr<TextSystem> text_system() const {
    auto& system = live().text;
    if (!system)
      system = default_backend().create_text_system();
    return system;
  }
  std::shared_ptr<ImageAssets> assets() const { return live().assets; }
  auto svg_renderer() const {
    auto source = live().assets;
    return [source = std::move(source)](std::string_view path, unsigned width, unsigned height) {
      if (!source || !source->reader)
        throw std::logic_error("SVG asset reader unavailable");
      auto bytes = source->reader(path, {});
      if (bytes.empty())
        throw std::invalid_argument("empty SVG");
      return rasterize_svg(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), width, height);
    };
  }
  const ImageDecoder& image_decoder() const& {
    auto& source = live().assets;
    if (!source)
      source = std::make_shared<ImageAssets>();
    return source->decoder;
  }
  const ImageDecoder& image_decoder() const&& = delete;
  void set_image_decoder(ImageDecoder decoder) {
    auto& source = live().assets;
    if (!source)
      source = std::make_shared<ImageAssets>();
    source->cache.clear();
    source->decoder = std::move(decoder);
  }
  std::string path_for_auxiliary_executable(std::string_view name) const {
    live();
    return default_backend().auxiliary_executable(name);
  }
  std::shared_ptr<HttpClient> http_client() const { return live().http; }
  void set_http_client(std::shared_ptr<HttpClient> client) {
    if (!client)
      throw std::invalid_argument("empty HTTP client");
    live().http = std::move(client);
  }
  void set_assets(std::shared_ptr<ImageAssets> assets) { live().assets = std::move(assets); }
  void set_text_system(std::shared_ptr<TextSystem> system) { live().text = std::move(system); }
  int run_host(Host& platform, std::vector<std::shared_ptr<View>> roots, Mode mode) {
    auto pin = state;
    auto& s = live();
    if (s.writing || s.readers || s.platform)
      throw std::logic_error("nested host loop");
    s.platform = &platform;
    detail::ScopeExit done{[&] {
      s.platform = nullptr;
      s.closed = true;
    }};
    auto result = platform.run(s.app, std::move(roots), mode);
    if (!s.closed && s.app.find_service<ApplicationEvents>())
      update([](App& a) {
        a.service<ApplicationEvents>().quit.emit(a, true);
      });
    return result;
  }
  void open_window(std::shared_ptr<View> view) const {
    auto& s = live();
    if (!view || !s.platform)
      throw std::logic_error("window requires a running host");
    s.platform->open(std::move(view));
  }
  bool pump(Tick now = {}) const {
    auto& s = live();
    if (s.writing || s.readers)
      throw std::logic_error("pump during access");
    return s.app.pump(now);
  }
  void shutdown() {
    auto& s = live();
    if (s.writing || s.readers)
      throw std::logic_error("shutdown during app access");
    if (s.app.find_service<ApplicationEvents>())
      update([](App& a) {
        a.service<ApplicationEvents>().quit.emit(a, true);
      });
    if (s.platform)
      s.platform->quit();
    s.closed = true;
  }
};
class AsyncApp {
  friend class ApplicationHandle;
  std::weak_ptr<ApplicationHandle::State> target;
  explicit AsyncApp(const ApplicationHandle& handle) : target(handle.state) {}
  ApplicationHandle acquire() const {
    ApplicationHandle owner(target.lock());
    owner.live();
    return owner;
  }

 public:
  auto on_drop(Job fn) const {
    return acquire().update([&](App& a) {
      return a.service<ApplicationEvents>().on_drop(std::move(fn));
    });
  }
  void refresh() const {
    acquire().update([](App& a) {
      a.service<ApplicationEvents>().refresh.emit(a, true);
    });
  }
  bool is_test() const { return acquire().is_test(); }
  Dispatcher foreground_executor() const { return acquire().foreground_executor(); }
  std::shared_ptr<BackgroundExecutor> background_executor() const {
    auto app = acquire();
    app.background_executor();
    return app.state->background;
  }
  void open_window(std::shared_ptr<View> view) const { acquire().open_window(std::move(view)); }
  template <class F>
  auto update(F&& fn) const {
    return acquire().update(std::forward<F>(fn));
  }
  template <class T>
  bool has_global() const {
    return acquire().read([](const App& a) {
      return a.has_global<T>();
    });
  }
  template <class T, class F>
  auto read_global(F&& fn) const {
    return acquire().read([&](const App& a) {
      return std::invoke(std::forward<F>(fn), a.global<T>());
    });
  }
  template <class T, class F>
  auto read_default_global(F&& fn) const {
    return update([&](App& a) {
      return std::invoke(std::forward<F>(fn), std::as_const(a.default_global<T>()));
    });
  }
  template <class T, class F>
  auto try_read_global(F&& fn) const {
    using R = std::invoke_result_t<F, const T&>;
    return acquire().read([&](const App& a) -> std::optional<R> {
      if (auto value = a.try_global<T>())
        return std::invoke(std::forward<F>(fn), *value);
      return {};
    });
  }
  template <class T, class F>
  auto update_global(F&& fn) const {
    return update([&](App& a) {
      return a.update_global<T>(std::forward<F>(fn));
    });
  }
  template <class T, class F>
  auto subscribe(Events<T>& source, F fn) const {
    return update([&](App& a) {
      return source.subscribe(a, std::move(fn));
    });
  }
  template <class F>
  auto spawn(F fn) const {
    using R = std::invoke_result_t<F&, App&>;
    std::packaged_task<R(App&)> task(std::move(fn));
    auto future = task.get_future();
    auto app = acquire();
    auto weak = target;
    app.foreground_executor().post([weak, work = std::move(task)]() mutable {
      if (auto pin = weak.lock(); pin && !pin->closed)
        work(pin->app);
    });
    return future;
  }
  template <class F>
  auto try_read(F&& f) const {
    return ApplicationHandle::access<false>(target.lock(), std::forward<F>(f));
  }
  template <class F>
  auto try_update(F&& f) const {
    return ApplicationHandle::access<true>(target.lock(), std::forward<F>(f));
  }
};
inline AsyncApp ApplicationHandle::to_async() const {
  return AsyncApp(*this);
}

// A window owns its root. Replacing or closing it invalidates all old handles.
class HeadlessWindows;
namespace detail {
inline std::atomic<uint64_t> nextWindow{1};
}
template <class T>
class WindowHandle {
  friend class HeadlessWindows;
  struct Slot {
    ApplicationHandle owner;
    uint64_t id = detail::nextWindow.fetch_add(1);
    Entity<T> root;
    // Focus listeners may retain the Window address across a typed root change.
    std::unique_ptr<Window> window = std::make_unique<Window>();
    bool active = false;
    bool busy = false;
    Slot(ApplicationHandle app, Entity<T> view) : owner(std::move(app)), root(std::move(view)) {}
  };
  std::weak_ptr<Slot> target;
  explicit WindowHandle(const std::shared_ptr<Slot>& slot) : target(slot) {}

 public:
  WindowHandle() = default;
  uint64_t window_id() const {
    auto slot = target.lock();
    if (!slot)
      throw std::logic_error("closed window");
    return slot->id;
  }
  template <class F>
  bool with_window_in(App& a, F&& fn) const {
    auto slot = target.lock();
    if (!slot || !slot->owner.is_open() || slot->busy)
      return false;
    slot->busy = true;
    detail::ScopeExit release{[&] {
      slot->busy = false;
    }};
    slot->root.read(a, [](const T&) {});
    std::invoke(std::forward<F>(fn), *slot->window);
    return true;
  }
  bool valid() const {
    auto pin = target.lock();
    return pin && pin->owner.is_open();
  }
  bool is_active() const {
    auto pin = target.lock();
    return pin && pin->owner.is_open() && pin->active;
  }
  void set_active(bool value) const {
    if (!valid())
      throw std::logic_error("closed window");
    target.lock()->active = value;
  }
  Entity<T> root() const { return entity(); }
  AsyncApp to_async() const {
    auto pin = target.lock();
    if (!pin || !pin->owner.is_open())
      throw std::logic_error("closed window");
    return pin->owner.to_async();
  }
  template <class U, class F>
  Entity<U> build_entity(F&& fn) const {
    Entity<U> result;
    update([&](T&, Window& w, App& a) {
      auto reservation = Entity<U>::reserve(a);
      auto model = std::invoke(std::forward<F>(fn), reservation.id(), w, a);
      result = Entity<U>(a, std::move(reservation), std::move(model));
    });
    return result;
  }
  Entity<T> entity() const {
    auto slot = target.lock();
    if (!slot || !slot->owner.is_open() || slot->busy)
      throw std::logic_error("closed or borrowed window");
    return slot->root;
  }
  template <class F>
  void update_in(App& app, F&& fn) const {
    auto slot = target.lock();
    if (!slot || !slot->owner.is_open() || slot->busy)
      throw std::logic_error("closed or borrowed window");
    slot->busy = true;
    detail::ScopeExit release{[&] {
      slot->busy = false;
    }};
    slot->root.update(app, [&](T& root) {
      std::invoke(fn, root, *slot->window, app);
    });
  }
  template <class F>
  void read_with(App& app, F&& fn) const {
    auto slot = target.lock();
    if (!slot || !slot->owner.is_open() || slot->busy)
      throw std::logic_error("closed or borrowed window");
    slot->busy = true;
    detail::ScopeExit release{[&] {
      slot->busy = false;
    }};
    slot->root.read(app, [&](const T& root) {
      std::invoke(fn, root, std::as_const(*slot->window));
    });
  }
  template <class F>
  void update(F&& fn) const {
    auto slot = target.lock();
    if (!slot)
      throw std::logic_error("closed window");
    slot->owner.update([&](App& app) {
      update_in(app, std::forward<F>(fn));
    });
  }
  template <class F>
  void read(F&& fn) const {
    auto slot = target.lock();
    if (!slot)
      throw std::logic_error("closed window");
    slot->owner.update([&](App& app) {
      read_with(app, std::forward<F>(fn));
    });
  }
};
class HeadlessWindows {
  ApplicationHandle app;
  std::vector<std::shared_ptr<void>> slots;

 public:
  explicit HeadlessWindows(ApplicationHandle owner = {}) : app(std::move(owner)) {}
  HeadlessWindows(const HeadlessWindows&) = delete;
  HeadlessWindows& operator=(const HeadlessWindows&) = delete;
  bool is_empty() const { return slots.empty(); }
  ApplicationHandle application_handle() const { return app; }
  template <class T>
  WindowHandle<T> open(T value) {
    auto root = app.update([&](App& a) {
      return Entity<T>(a, std::move(value));
    });
    auto slot = std::make_shared<typename WindowHandle<T>::Slot>(app, std::move(root));
    slots.push_back(slot);
    return WindowHandle<T>(slot);
  }
  template <class T>
  bool close(const WindowHandle<T>& handle) {
    auto pin = handle.target.lock();
    if (!pin || pin->busy)
      return false;
    return std::erase(slots, pin) > 0;
  }
  template <class T, class U>
  WindowHandle<U> replace_root_view(const WindowHandle<T>& handle, U value) {
    auto pin = handle.target.lock();
    if (!pin || pin->busy || std::find(slots.begin(), slots.end(), pin) == slots.end())
      throw std::logic_error("foreign or closed window");
    // Entity creation can dispatch observers synchronously.
    pin->busy = true;
    detail::ScopeExit release{[&] {
      pin->busy = false;
    }};
    auto result = open(std::move(value));
    auto replacement = result.target.lock();
    replacement->id = pin->id;
    replacement->active = pin->active;
    replacement->window = std::move(pin->window);
    std::erase(slots, pin);
    return result;
  }
};

class AnyWindowHandle {
  uint64_t id;
  std::any handle;
  std::type_index type;
  std::function<bool()> alive;

 public:
  template <class T>
  explicit AnyWindowHandle(WindowHandle<T> window)
      : id(window.window_id()), handle(window), type(typeid(T)), alive([window] {
          return window.valid();
        }) {}
  uint64_t window_id() const { return id; }
  bool valid() const { return alive(); }
  std::type_index root_entity_type() const { return type; }
  std::string root_entity_type_name() const { return type.name(); }
  template <class T>
  std::optional<WindowHandle<T>> downcast() const {
    if (auto w = std::any_cast<WindowHandle<T>>(&handle); w && w->valid())
      return *w;
    return {};
  }
  template <class T, class F>
  void read(F&& fn) const {
    downcast<T>().value().read(std::forward<F>(fn));
  }
  template <class T, class F>
  void update(F&& fn) const {
    downcast<T>().value().update(std::forward<F>(fn));
  }
  template <class T, class U, class F>
  Entity<U> build_entity(F&& fn) const {
    return downcast<T>().value().template build_entity<U>(std::forward<F>(fn));
  }
};
template <class T>
class AsyncWindowContext {
  WindowHandle<T> handle;

 public:
  explicit AsyncWindowContext(WindowHandle<T> h) : handle(std::move(h)) {}
  AnyWindowHandle window_handle() const { return AnyWindowHandle(handle); }
  template <class F>
  void on_next_frame(Frame& frame, F fn) {
    frame.on_next_frame([window = handle, fn = std::move(fn)]() mutable {
      if (window.valid())
        window.update(std::move(fn));
    });
  }
  template <class F>
  auto prompt(F fn) const {
    return handle.to_async().spawn([window = handle, fn = std::move(fn)](App& app) mutable {
      bool answer = false;
      if (window.valid())
        window.with_window_in(app, [&](Window& w) {
          answer = std::invoke(fn, w, app);
        });
      return answer;
    });
  }
  template <class F>
  void update(F&& fn) const {
    handle.update(std::forward<F>(fn));
  }
  template <class F>
  void update_root(F&& fn) const {
    handle.update([&](T& model, Window&, App& a) {
      std::invoke(fn, model, a);
    });
  }
  template <class U, class F>
  auto read_global(F&& fn) const {
    return handle.to_async().template read_global<U>(std::forward<F>(fn));
  }
  template <class U, class F>
  auto update_global(F&& fn) const {
    return handle.to_async().template update_global<U>(std::forward<F>(fn));
  }
  template <class F>
  auto spawn(F fn) const {
    return handle.to_async().spawn([h = handle, work = std::move(fn)](App& a) mutable {
      h.update_in(a, std::move(work));
    });
  }
};

// Explicitly scoped context for code that already owns an App update.
class AppContext {
  App& app;

 public:
  explicit AppContext(App& a) : app(a) { app.check(); }
  template <class F>
  auto read_app(F&& f) const {
    app.check();
    return std::invoke(std::forward<F>(f), std::as_const(app));
  }
  template <class F>
  auto update_app(F&& f) {
    app.check();
    return std::invoke(std::forward<F>(f), app);
  }
  template <class F>
  auto update_for_entity_creation(F&& f) {
    return update_app(std::forward<F>(f));
  }
  template <class T>
  auto reserve_entity() {
    return Entity<T>::reserve(app);
  }
  template <class T>
  Entity<T> insert_entity(typename Entity<T>::Reservation&& reservation, T value) {
    return Entity<T>(app, std::move(reservation), std::move(value));
  }
  template <class T, class F>
  Entity<T> new_entity(F&& build) {
    auto slot = reserve_entity<T>();
    auto value = std::invoke(std::forward<F>(build), slot.id(), app);
    return insert_entity<T>(std::move(slot), std::move(value));
  }
  template <class T, class F>
  void read_entity(const Entity<T>& e, F&& f) const {
    e.read(app, std::forward<F>(f));
  }
  template <class T, class F>
  void update_entity(const Entity<T>& e, F&& f) {
    e.update(app, std::forward<F>(f));
  }
  template <class T, class F>
  auto read_global(F&& f) const {
    return std::invoke(std::forward<F>(f), std::as_const(app).global<T>());
  }
  template <class T, class F>
  auto update_global(F&& f) {
    return app.update_global<T>(std::forward<F>(f));
  }
  template <class T, class F>
  auto update_default_global(F&& f) {
    app.default_global<T>();
    return app.update_global<T>(std::forward<F>(f));
  }
  template <class T>
  void set_global(T value) {
    app.set_global(std::move(value));
  }
  template <class T, class F>
  void read_window(const WindowHandle<T>& w, F&& fn) const {
    w.read_with(app, std::forward<F>(fn));
  }
  template <class T, class F>
  void update_window(const WindowHandle<T>& w, F&& fn) {
    w.update_in(app, std::forward<F>(fn));
  }
  template <class T, class F>
  void with_window(const WindowHandle<T>& w, F&& fn) {
    update_window(w, std::forward<F>(fn));
  }
  template <class F>
  auto background_spawn(BackgroundExecutor& workers, F&& f) {
    return workers.submit(std::forward<F>(f));
  }
};
template <class T>
class Context : public AppContext {
  App& owner;
  Entity<T> model;

 public:
  Context(App& app, Entity<T> e) : AppContext(app), owner(app), model(std::move(e)) {}
  Entity<T> entity() const { return model; }
  WeakEntity<T> weak_entity() const { return model.weak(); }
  EntityId entity_id() const { return model.id(); }
  void notify() const { model.notify(owner); }
  template <class F>
  auto on_release(F fn) {
    return model.on_release(owner, std::move(fn));
  }
  template <class F>
  auto observe_self(F fn) {
    return model.observe(owner, std::move(fn));
  }
  template <class F>
  auto listener(F fn) const {
    return [weak = model.weak(), app = &owner, fn = std::move(fn)](auto&&... args) mutable {
      auto live = weak.lock();
      if (!live)
        return false;
      live.update(*app, [&](T& value) {
        Context cx(*app, live);
        std::invoke(fn, value, cx, std::forward<decltype(args)>(args)...);
      });
      return true;
    };
  }
  template <class U, class F>
  auto observe(Entity<U> source, F fn) {
    return source.observe(owner, listener(std::move(fn)));
  }
  template <class U, class F>
  auto observe_global(F fn) {
    return owner.observe_global<U>(listener(std::move(fn)));
  }
  template <class U>
  void emit(Events<U>& events, U value) {
    events.emit(owner, std::move(value));
  }
  template <class U, class F>
  auto subscribe(Events<U>& events, F fn) {
    return events.subscribe(owner, listener(std::move(fn)));
  }
  template <class W, class F>
  auto listener_for(WindowHandle<W> window, F fn) const {
    return [window, app = &owner, invoke = listener(std::move(fn))](auto&&... args) mutable {
      if (!window.valid())
        return false;
      return window.with_window_in(*app, [&](Window& w) {
        invoke(w, std::forward<decltype(args)>(args)...);
      });
    };
  }
  template <class W, class U, class F>
  auto observe_in(WindowHandle<W> window, Entity<U> source, F fn) {
    return source.observe(owner, listener_for(window, std::move(fn)));
  }
  template <class U, class W, class F>
  auto observe_global_in(WindowHandle<W> window, F fn) {
    return owner.observe_global<U>(listener_for(window, std::move(fn)));
  }
  template <class W, class U, class F>
  auto subscribe_in(WindowHandle<W> window, Events<U>& stream, F fn) {
    return stream.subscribe(owner, listener_for(window, std::move(fn)));
  }
  template <class U, class F>
  auto subscribe_self(Events<U>& stream, F fn) {
    return subscribe(stream, std::move(fn));
  }
  template <class W, class F>
  void defer_in(WindowHandle<W> window, F fn) {
    owner.defer(listener_for(window, std::move(fn)));
  }
  template <class F>
  auto spawn(F fn) {
    return ForegroundExecutor(owner).spawn(listener(std::move(fn)));
  }
  template <class F>
  auto observe_window_bounds(DesktopWindow window, F fn) {
    return window.observe_window_bounds([window, invoke = listener(std::move(fn))](WindowChange) mutable {
      if (window.valid())
        invoke(window);
    });
  }
  template <class W, class F>
  auto spawn_in_with_priority(WindowHandle<W> window, int priority, F fn) {
    return ForegroundExecutor(owner).spawn_with_priority(priority, listener_for(window, std::move(fn)));
  }
  template <class W, class F>
  auto spawn_in(WindowHandle<W> window, F fn) {
    return spawn_in_with_priority(window, 0, std::move(fn));
  }
  bool focus_view(Window& w, const FocusHandle& h) { return w.request_focus(h); }
  bool focus_self(Window& w)
    requires requires(const T& value) { value.focus_handle(); }
  {
    bool result = false;
    model.read(owner, [&](const T& value) {
      result = focus_view(w, value.focus_handle());
    });
    return result;
  }
  template <class F>
  void on_next_frame(Frame& frame, F fn) {
    frame.on_next_frame(listener(std::move(fn)));
  }
  template <class F>
  auto on_focus_in(Window& w, Id id, F fn) {
    return w.observe_focus([&w, id, invoke = listener(std::move(fn))](Id old, Id next) mutable {
      if (next && (next == id || w.scene.ancestor(id, next)) && old != id && (!old || !w.scene.ancestor(id, old)))
        invoke();
    });
  }
  template <class F>
  auto on_focus_out(Window& w, Id id, F fn) {
    return w.observe_focus([&w, id, invoke = listener(std::move(fn))](Id old, Id next) mutable {
      if (old && (old == id || w.scene.ancestor(id, old)) && next != id && (!next || !w.scene.ancestor(id, next)))
        invoke();
    });
  }
  template <class F>
  auto on_action(Element& element, Id id, F fn) {
    auto invoke = listener(std::move(fn));
    element.on_action(id, [invoke = std::move(invoke)]() mutable {
      return invoke();
    });
  }
  template <class F>
  auto on_focus(Window& w, Id id, F fn) {
    return w.on_focus_in(id, listener(std::move(fn)));
  }
  template <class F>
  auto on_blur(Window& w, Id id, F fn) {
    return w.on_focus_out(id, listener(std::move(fn)));
  }
  template <class F>
  auto on_focus_lost(Window& w, F fn) {
    return w.observe_focus([invoke = listener(std::move(fn))](Id old, Id next) mutable {
      if (old && !next)
        invoke();
    });
  }
  template <class F>
  auto observe_button_layout_changed(Window& window, F fn) {
    return window.observe_button_layout_changed(listener(std::move(fn)));
  }
  template <class F>
  void observe_pending_input(KeyDispatch& keys, F fn) {
    keys.pendingChanged = listener(std::move(fn));
  }
  template <class F>
  auto observe_keystrokes(F fn) {
    return subscribe(owner.service<ApplicationEvents>().keystrokes, std::move(fn));
  }
  template <class F>
  auto processor(F fn) const {
    return listener(std::move(fn));
  }
  template <class F>
  auto on_drop(F fn) {
    return on_release(std::move(fn));
  }
  template <class W, class F>
  auto on_release_in(WindowHandle<W> window, F fn) {
    auto dispatcher = Dispatcher(owner);
    return model.on_release(owner, [window, dispatcher, app = &owner, fn = std::move(fn)]() mutable noexcept {
      try {
        dispatcher.post([window, fn = std::move(fn), app]() mutable {
          if (window.valid())
            window.with_window_in(*app, std::move(fn));
        });
      } catch (...) {}
    });
  }
  template <class F>
  auto on_app_quit(F fn) {
    return subscribe(owner.service<ApplicationEvents>().quit, std::move(fn));
  }
  template <class F>
  auto on_app_restart(F fn) {
    return subscribe(owner.service<ApplicationEvents>().restart, std::move(fn));
  }
  template <class U, class F>
  auto observe_release(Entity<U> source, F fn) {
    auto target = Dispatcher(owner);
    return source.on_release(owner, [target, invoke = listener(std::move(fn))]() mutable noexcept {
      try {
        target.post(std::move(invoke));
      } catch (...) {}
    });
  }
  template <class W, class U, class F>
  auto observe_release_in(WindowHandle<W> window, Entity<U> source, F fn) {
    auto target = Dispatcher(owner);
    return source.on_release(owner, [target, invoke = listener_for(window, std::move(fn))]() mutable noexcept {
      try {
        target.post(std::move(invoke));
      } catch (...) {}
    });
  }
  template <class F>
  void defer(F fn) {
    owner.defer(listener(std::move(fn)));
  }
};
template <class T>
class WindowContext {
  WindowHandle<T> handle;

 public:
  explicit WindowContext(WindowHandle<T> h) : handle(std::move(h)) {}
  WindowHandle<T> window_handle() const { return handle; }
  template <class F>
  void update_context_window(F&& f) {
    handle.update(std::forward<F>(f));
  }
  template <class U>
  Entity<U> new_window_entity(U initial) {
    Entity<U> result;
    handle.update([&](T&, Window&, App& a) {
      result = Entity<U>(a, std::move(initial));
    });
    return result;
  }
  template <class U, class F>
  void update_window_entity(const Entity<U>& e, F&& f) {
    handle.update([&](T&, Window& w, App& a) {
      e.update(a, [&](U& value) {
        std::invoke(f, value, w, a);
      });
    });
  }
  template <class U>
  bool focus(const Entity<U>& entity) {
    return handle.to_async().update([&](App& a) {
      bool ok = false;
      handle.with_window_in(a, [&](Window& w) {
        std::optional<FocusHandle> token;
        entity.read(a, [&](const U& view) {
          if constexpr (requires { view.focus_handle(std::as_const(a)); })
            token = view.focus_handle(std::as_const(a));
          else
            token = view.focus_handle();
        });
        ok = token && w.request_focus(*token);
      });
      return ok;
    });
  }
  bool focus(const FocusHandle& focusHandle) {
    bool ok = false;
    handle.update([&](T&, Window& w, App&) {
      ok = w.request_focus(focusHandle);
    });
    return ok;
  }
  template <class U>
  WindowHandle<U> replace_root_view(HeadlessWindows& windows, U value) {
    return windows.replace_root_view(handle, std::move(value));
  }
};
class Application {
  ApplicationHandle app;
  std::shared_ptr<Host> host;
  std::optional<QuitMode> quitMode;
  std::optional<WindowingMode> initial;

 public:
  static Application new_inaccessible(std::shared_ptr<Host> platform) {
    Application result;
    result.host = std::move(platform);
    result.app.update([](App& a) {
      a.service<ApplicationEvents>().inaccessible = true;
    });
    return result;
  }
  template <class F>
  Application& on_open_urls(F fn) {
    app.update([&](App& a) {
      Subscription(a.service<ApplicationEvents>().urls.subscribe(a, std::move(fn))).detach(a);
    });
    return *this;
  }
  template <class F>
  Application& on_reopen(F fn) {
    app.update([&](App& a) {
      Subscription(a.service<ApplicationEvents>().reopen.subscribe(a, [fn = std::move(fn)](bool) mutable {
        std::invoke(fn);
      })).detach(a);
    });
    return *this;
  }
  std::string path_for_auxiliary_executable(std::string_view name) const {
    return app.path_for_auxiliary_executable(name);
  }
  void set_restart_path(std::string path) {
    app.update([&](App& a) {
      a.service<ApplicationEvents>().path = std::move(path);
    });
  }
  void set_restart_arguments(std::vector<std::string> args) { with_restart_arguments(std::move(args)); }
  // Consume a restart request only after the replacement process starts.
  void restart(std::function<void(const std::string&, const std::vector<std::string>&)> launch =
                   [](const std::string& exe, const std::vector<std::string>& args) {
                     default_backend().launch(exe, args);
                   }) {
    request_restart();
    app.update([&](App& a) {
      auto& events = a.service<ApplicationEvents>();
      launch(events.path.empty() ? platform_info().application : events.path, events.arguments);
      events.path.clear();
      events.arguments.clear();
    });
    app.shutdown();
  }
  Application& with_restart_arguments(std::vector<std::string> args) {
    app.update([&](App& a) {
      a.service<ApplicationEvents>().arguments = std::move(args);
    });
    return *this;
  }
  void deliver_activation(std::vector<std::string> urls) {
    app.update([&](App& a) {
      auto& events = a.service<ApplicationEvents>();
      if (urls.empty())
        events.reopen.emit(a, true);
      else
        events.urls.emit(a, std::move(urls));
    });
  }
  void request_restart() {
    app.update([](App& a) {
      a.service<ApplicationEvents>().restart.emit(a, true);
    });
  }
  Application& with_http_client(std::shared_ptr<HttpClient> client) {
    app.set_http_client(std::move(client));
    return *this;
  }
  Application& with_shared_assets(std::shared_ptr<ImageAssets> source) {
    app.set_assets(std::move(source));
    return *this;
  }
  Application& with_clipboard_image_preferences(ClipboardImagePreferences formats) {
    app.update([&](App& a) {
      a.service<ApplicationEvents>().clipboardFormats = std::move(formats);
    });
    return *this;
  }
  Application& with_assets(ImageAssets::Reader reader) {
    auto source = std::make_shared<ImageAssets>();
    source->reader = std::move(reader);
    return with_shared_assets(std::move(source));
  }
  Application& with_image_decoder(ImageDecoder decoder) {
    app.set_image_decoder(std::move(decoder));
    return *this;
  }
  Application& with_platform(std::shared_ptr<Host> platform) {
    host = std::move(platform);
    return *this;
  }
  Application& with_quit_mode(QuitMode policy) {
    quitMode = policy;
    return *this;
  }
  Application& with_windowing(WindowingMode mode) {
    initial = mode;
    return *this;
  }
  Application& with_text_system(std::shared_ptr<TextSystem> text) {
    app.set_text_system(std::move(text));
    return *this;
  }
  Dispatcher foreground_executor() const { return app.foreground_executor(); }
  BackgroundExecutor& background_executor() const { return app.background_executor(); }
  std::shared_ptr<TextSystem> text_system() const { return app.text_system(); }
  template <class F>
  ApplicationHandle run_embedded(F&& initialize) {
    auto keep = app;
    keep.update(std::forward<F>(initialize));
    return keep;
  }
  int run(std::vector<std::shared_ptr<View>> roots, Mode mode = Mode::automatic) {
    auto platform = host;
    if (!platform)
      platform = default_backend().create_host();
    if (!platform)
      throw std::logic_error("missing host");
    platform->quitMode =
        quitMode ? *quitMode
                 : (platform->quits_after_last_window_by_default() ? QuitMode::lastWindow : QuitMode::explicitRequest);
    if (initial)
      platform->initial_windowing(*initial);
    return app.run_host(*platform, std::move(roots), mode);
  }
};
inline std::shared_ptr<Host> current_platform(bool headlessMode = false) {
  auto platform = default_backend().create_host();
  if (headlessMode)
    platform->initial_windowing(WindowingMode::headless);
  return platform;
}
inline Application application() {
  return Application{};
}
inline Application headless() {
  Application result;
  result.with_windowing(WindowingMode::headless);
  return result;
}
inline std::shared_ptr<TextSystem> current_text_system() {
  return default_backend().create_text_system();
}
inline std::shared_ptr<TextSystem> text_system() {
  return current_text_system();
}
inline BackgroundExecutor background_executor() {
  return BackgroundExecutor{};
}
}  // namespace gpui
