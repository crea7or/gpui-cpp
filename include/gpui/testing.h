#pragma once
#ifdef NDEBUG
// Keep source locations captured by inline SDK calls relative to the include root.
#line 6 "gpui/testing.h"
#endif
#include <gpui/application.h>
#include <gpui/capture.h>
#ifdef GPUI_HAS_WINDOWS
#include <gpui/windows_application.h>
#endif
#include <gpui/d3d11_renderer.h>
#include <gpui/desktop.h>
#include <gpui/elements.h>
#include <gpui/interaction.h>
#include <gpui/motion.h>
#include <gpui/platform_flags.h>
#include <gpui/scheduler.h>
#include <gpui/session.h>

#include <random>

namespace gpui {
using RendererFactory = std::function<std::unique_ptr<Renderer>()>;
class TestWindow {
  Frame frame;
  KeyboardActivation activation;
  std::shared_ptr<View> view;
  std::unique_ptr<Renderer> renderer;
  Surface surface{640, 480, 1, {}, {}};
  WindowBounds placement{{0, 0, 640, 480}};
  const uint64_t identity = detail::nextWindow.fetch_add(1);
  size_t draws = 0, minimizes = 0;
  bool accessibility = true;
  bool closing = false, rendering = false;
  unsigned pixelWidth = 0, pixelHeight = 0;
  static unsigned dimension(double logical, double scale) {
    double pixels = logical * scale;
    if (!(pixels > 0 && pixels <= 16384))
      throw std::invalid_argument("screenshot size");
    return static_cast<unsigned>(std::ceil(pixels));
  }
  unsigned routing = 0;
  bool active = false, hovered = false, caps = false;
  Modifiers held{};
  Point mouse{};
  uintptr_t monitor = 0;
  unsigned moves = 0;
  std::optional<std::string> document;
  std::optional<std::pair<std::string, std::vector<KeybindingKeystroke>>> preview;
  std::optional<Point> menu;
  void require_open() const {
    if (!view)
      throw std::logic_error("test window closed: " + std::to_string(identity));
  }

 public:
  TestWindow(std::shared_ptr<View> root, std::unique_ptr<Renderer> output, bool a11y)
      : view(std::move(root)), renderer(std::move(output)), accessibility(a11y) {
    frame.window.enable_accessibility(accessibility);
    if (!view || !renderer)
      throw std::invalid_argument("missing test window dependency");
  }
  bool is_open() const { return bool(view); }
  bool simulate_close() {
    require_open();
    auto pin = view;
    if (closing || rendering)
      return false;
    closing = true;
    detail::ScopeExit restore{[&] {
      closing = false;
    }};
    if (!pin->should_close())
      return false;
    view.reset();
    if (!routing)
      frame = Frame{};
    pin->closed();
    return true;
  }
  bool run_frame() {
    require_open();
    auto pin = view;
    if (rendering || closing)
      return false;
    rendering = true;
    detail::ScopeExit restore{[&] {
      rendering = false;
    }};
    if (auto* native = dynamic_cast<SurfaceRenderer*>(renderer.get());
        native && surface.visible && surface.width > 0 && surface.height > 0) {
      auto width = dimension(surface.width, surface.scale);
      auto height = dimension(surface.height, surface.scale);
      if (width != pixelWidth || height != pixelHeight) {
        native->resize(width, height);
        pixelWidth = width;
        pixelHeight = height;
      }
    }
    if (!frame.present(*pin, *renderer, surface))
      return false;
    ++draws;
    return true;
  }
  bool simulate_scheduled_frame() { return is_open() && frame.needs_frame() && run_frame(); }
  void run_next_frame_callbacks() {
    require_open();
    frame.run_next_frame_callbacks();
  }
  void deactivate_window() {
    require_open();
    simulate_active_status_change(false);
  }
  void dispatch_mouse_move(Point point) { simulate_mouse_move(point); }
  void simulate_frame_request() {
    require_open();
    frame.invalidate();
  }
  void on_next_frame(Job fn) {
    require_open();
    frame.on_next_frame(std::move(fn));
  }
  size_t draw_count() const { return draws; }
  size_t minimize_count() const { return minimizes; }
  bool frame_scheduled() const { return is_open() && frame.needs_frame(); }
  void simulate_visual_viewport_change(Insets safe, Insets keyboard) {
    require_open();
    for (auto v :
         {safe.left, safe.right, safe.top, safe.bottom, keyboard.left, keyboard.right, keyboard.top, keyboard.bottom})
      if (!std::isfinite(v) || v < 0)
        throw std::invalid_argument("viewport insets");
    surface.safe = safe;
    surface.keyboard = keyboard;
    frame.invalidate();
    view->changed(WindowChange::resized);
  }
  void simulate_decorations_change() {
    require_open();
    frame.window.notify_button_layout_changed();
    if (!view)
      return;
    frame.invalidate();
    view->changed(WindowChange::appearance);
  }
  bool force_frame() {
    simulate_frame_request();
    return run_frame();
  }
  std::string window_title() const {
    require_open();
    return view->title();
  }
  uint64_t window_id() const { return identity; }
  WindowBounds window_bounds() const {
    require_open();
    return placement;
  }
  bool is_maximized() const { return placement.maximized; }
  bool is_fullscreen() const { return placement.fullscreen; }
  void set_window_bounds(WindowBounds value) {
    require_open();
    auto box = value.bounds;
    if (!std::isfinite(box.x) || !std::isfinite(box.y) || !std::isfinite(box.w + box.h) || box.w < 0 || box.h < 0 ||
        (value.maximized && value.fullscreen))
      throw std::invalid_argument("window placement");
    placement = value;
    simulate_resize({box.w, box.h});
  }
  void simulate_resize(Size s) {
    require_open();
    if (!(s.width >= 0 && s.height >= 0 && std::isfinite(s.width + s.height)))
      throw std::invalid_argument("window size");
    placement.bounds.w = s.width;
    placement.bounds.h = s.height;
    surface.width = s.width;
    surface.height = s.height;
    frame.invalidate();
    view->changed(WindowChange::resized);
  }
  void simulate_scale_factor_change(float scale) {
    require_open();
    if (!(scale > 0 && std::isfinite(scale)))
      throw std::invalid_argument("scale");
    surface.scale = scale;
    frame.invalidate();
    view->changed(WindowChange::display);
  }
  void show_window_menu(Point position) {
    require_open();
    menu = position;
  }
  std::optional<Point> window_menu_position() const { return menu; }
  void start_window_move() {
    require_open();
    ++moves;
  }
  unsigned window_move_count() const { return moves; }
  uintptr_t display() const { return monitor; }
  void simulate_move_to_display(uintptr_t id) {
    require_open();
    monitor = id;
    frame.invalidate();
    view->display_changed(id);
  }
  void simulate_visibility_change(bool visible) {
    require_open();
    if (surface.visible == visible)
      return;
    surface.visible = visible;
    if (!visible)
      ++minimizes;
    frame.invalidate();
    view->changed(visible ? WindowChange::shown : WindowChange::hidden);
  }
  void simulate_accessibility_activation(bool enabled = true) {
    require_open();
    frame.window.set_a11y_active(enabled);
    if (accessibility)
      view->accessibility_active(enabled);
  }
  bool is_active() const { return active && is_open(); }
  bool is_hovered() const { return hovered && is_open(); }
  bool capslock() const { return caps; }
  Point mouse_position() const { return mouse; }
  Modifiers modifiers() const { return held; }
  void simulate_capslock(bool on) {
    require_open();
    caps = on;
  }
  void simulate_capslock_change(bool on) {
    require_open();
    if (caps == on)
      return;
    caps = on;
    view->changed(WindowChange::keyboard);
    frame.invalidate();
  }
  TestWindow& platform_window() {
    require_open();
    return *this;
  }
  bool simulate_next_frame() { return force_frame(); }
  void simulate_active_status_change(bool status) {
    if (!is_open() && !status)
      return;
    require_open();
    if (std::exchange(active, status) == status)
      return;
    frame.invalidate();
    auto pin = view;
    pin->changed(status ? WindowChange::activated : WindowChange::deactivated);
  }
  auto debug_bounds(std::string_view selector) const {
    require_open();
    return frame.window.debug_bounds(selector);
  }
  const auto& document_path() const { return document; }
  void set_document_path(std::optional<std::string> path) {
    require_open();
    document = std::move(path);
  }
  void preview_file(std::string path, std::vector<KeybindingKeystroke> keys = {}) {
    require_open();
    preview.emplace(std::move(path), std::move(keys));
  }
  const auto& previewed_file() const { return preview; }
  void dispatch_action(unsigned code) {
    require_open();
    if (frame_scheduled())
      run_frame();
    if (frame.window.dispatch_action(code)) {
      frame.invalidate();
      return;
    }
    Event event{Kind::menu_action};
    event.code = code;
    dispatch_event(event);
  }
  bool animating() const { return view && view->animating(); }
  void step_animation(Tick time) {
    if (!animating())
      return;
    auto pin = view;
    pin->tick(time);
    frame.invalidate();
  }
  void simulate_modifiers_change(Modifiers value) {
    Event e{Kind::modifiers_changed};
    e.control = value.ctrl;
    e.alt = value.alternate;
    e.win = value.platform;
    e.shift = value.shifted;
    dispatch_event(e);
  }
  void simulate_button(Point p, unsigned button, Modifiers mods, bool down) {
    Event e{button == 1 ? (down ? Kind::down : Kind::up) : (down ? Kind::mouse_press : Kind::mouse_release), p.x, p.y};
    e.code = button;
    e.control = mods.ctrl;
    e.shift = mods.shifted;
    e.alt = mods.alternate;
    e.win = mods.platform;
    dispatch_event(e);
  }
  void simulate_mouse_down(Point p, unsigned button = 1, Modifiers mods = {}) {
    simulate_button(p, button, mods, true);
  }
  void simulate_mouse_up(Point p, unsigned button = 1, Modifiers mods = {}) { simulate_button(p, button, mods, false); }
  void simulate_mouse_move(Point p) { dispatch_event({Kind::move, p.x, p.y}); }
  void simulate_file_drag(Point at, std::vector<std::string> paths, bool drop = false) {
    Event event{drop ? Kind::drop : Kind::drag_move, at.x, at.y};
    event.files = std::move(paths);
    dispatch_event(event);
  }
  void simulate_mouse_exit() { dispatch_event({Kind::leave}); }
  void simulate_click(Point p) {
    dispatch_event({Kind::down, p.x, p.y});
    if (is_open())
      dispatch_event({Kind::up, p.x, p.y});
  }
  void dispatch_event(const Event& event) {
    require_open();
    if (!routing && frame_scheduled() && !rendering)
      run_frame();
    require_open();
    auto pin = view;
    ++routing;
    detail::ScopeExit finish{[&] {
      if (!--routing && !view)
        frame = Frame{};
    }};
    bool unchangedHover = false;
    if (event.kind == Kind::move && hovered && event.pointer == Pointer::mouse && frame.window.cursor &&
        !frame.window.suppressHoverStyle && !frame.window.pressed) {
      const auto& scene = frame.window.scene;
      const auto [x, y] = *frame.window.cursor;
      const auto* target = scene.hit_element(event.x, event.y);
      // Anonymous styles have no ID. Compare hits in the same committed scene
      // before dispatch, since a callback may replace the scene.
      unchangedHover =
          (scene.nodes.empty() || (target && !target->id && target->hoverColor)) && target == scene.hit_element(x, y);
    }
    if (event.kind == Kind::drag_move ||
        (event.pointer == Pointer::mouse &&
         (event.kind == Kind::move || event.kind == Kind::down || event.kind == Kind::up))) {
      mouse = {event.x, event.y};
      if (!std::exchange(hovered, true))
        pin->changed(WindowChange::hover);
    }
    if ((event.kind == Kind::leave || event.kind == Kind::file_drop_exit) && std::exchange(hovered, false))
      pin->changed(WindowChange::leave);
    if (!view)
      return;
    if (event.kind == Kind::modifiers_changed || event.kind == Kind::key_down || event.kind == Kind::key_up)
      held = {event.control, event.shift, event.alt, event.win};

    auto prior = frame.window.focus;
    bool fire = activation.feed(event, prior);
    bool handled = false;
    auto target = frame.window.route(event, [&](Id id, Phase phase, const Event& e) {
      handled = !view || pin->on_route(id, phase, e);
      return handled;
    });
    bool stopped = handled || frame.window.propagation_stopped() || frame.window.default_prevented();
    if (view && !stopped)
      pin->event(event, target);
    if (!view || stopped || prior != frame.window.focus)
      activation.focus_changed();
    else if (fire) {
      for (const auto& item : frame.window.scene.nodes) {
        if (item.id != prior)
          continue;
        Event click{Kind::activate};
        click.code = event.code;
        click.click = KeyboardClick{event.code == uiDefaults::spaceKey ? KeyboardButton::space : KeyboardButton::enter,
                                    item.bounds};
        dispatch_event(click);
        break;
      }
    }
    if (!unchangedHover)
      frame.invalidate();
  }
  void simulate_scroll(Point origin, ScrollDelta delta, float lineHeight) {
    auto box = surface.content();
    auto scroll = Event::Scroll::resolve(origin, delta, lineHeight, {box.w, box.h});
    Event e{scroll.dy == 0 ? Kind::horizontal_wheel : Kind::wheel, scroll.dx, scroll.dy};
    e.scroll = scroll;
    dispatch_event(e);
  }
  const Scene& rendered_scene() const {
    require_open();
    return frame.window.scene;
  }
#ifdef GPUI_HAS_WINDOWS
  std::vector<unsigned char> capture_screenshot(Mode mode = Mode::warp) const {
    require_open();
    if (!draws)
      throw std::logic_error("no committed frame");
    auto width = dimension(surface.width, surface.scale);
    auto height = dimension(surface.height, surface.scale);
    if (auto* native = dynamic_cast<SurfaceRenderer*>(renderer.get());
        native && pixelWidth == width && pixelHeight == height && mode == Mode::automatic)
      return native->render_to_image(rendered_scene(), surface.scale);
    return render_bgra(rendered_scene(), width, height, surface.scale, mode);
  }
#endif
};
// The stream owns subscription tokens, never the emitting entity.
template <class T>
class Observation {
  friend class TestAppContext;
  std::shared_ptr<std::queue<T>> ready = std::make_shared<std::queue<T>>();
  std::shared_ptr<void> token;
  std::function<bool()> expired;

 public:
  bool ended() const { return ready->empty() && (!token || (expired && expired())); }
  std::optional<T> try_next() {
    if (ready->empty())
      return {};
    T value = std::move(ready->front());
    ready->pop();
    return value;
  }
  void cancel() { token.reset(); }
};
class TestPlatform {
  TestHost services;
  using Credential = std::pair<std::string, std::vector<unsigned char>>;
  std::map<std::string, Credential, std::less<>> credentials;
  std::map<uintptr_t, Desktop> displays;
  std::vector<std::weak_ptr<TestWindow>> views;
  std::queue<std::promise<std::optional<std::string>>> save;
  struct Question {
    std::string label;
    std::vector<std::string> answers;
    std::promise<size_t> response;
  };
  std::queue<Question> questions;
  std::vector<std::string> shown, dismissed;
  struct PathPrompt {
    std::optional<std::string> directory;
    std::promise<TestHost::Paths> response;
  };
  std::queue<PathPrompt> pathPrompts;
  Tick sleepDelay{};
  bool sleepFails = false;
  std::shared_ptr<size_t> sleepCount = std::make_shared<size_t>(0);
  std::optional<std::string> path, url, revealed;
  std::function<void()> restartHandler;
  PlatformInfo info;
  void changed(uintptr_t id, uintptr_t target) {
    auto snapshot = views;
    for (auto& handle : snapshot)
      if (auto w = handle.lock(); w && w->is_open() && w->display() == id)
        w->simulate_move_to_display(target);
  }

 public:
  std::optional<Credential> read_credentials(std::string_view key) const {
    auto it = credentials.find(key);
    if (it == credentials.end())
      return {};
    return it->second;
  }
  bool write_credentials(std::string key, std::string user, std::vector<unsigned char> bytes, bool replace = true) {
    if (!replace && credentials.contains(key))
      return false;
    credentials.insert_or_assign(std::move(key), Credential{std::move(user), std::move(bytes)});
    return true;
  }
  bool delete_credentials(std::string_view key) { return credentials.erase(std::string(key)) != 0; }
  std::optional<std::string> app_path() const { return {}; }
  std::optional<std::string> path_for_auxiliary_executable(std::string_view) const { return {}; }
  void set_idle_sleep_prevention_delay(Tick t) {
    if (t.count() < 0)
      throw std::invalid_argument("negative response delay");
    sleepDelay = t;
  }
  void set_idle_sleep_prevention_fails(bool fails) { sleepFails = fails; }
  size_t active_idle_sleep_preventions() const { return *sleepCount; }
  std::future<std::shared_ptr<void>> prevent_idle_sleep(TestScheduler::Session session) {
    std::promise<std::shared_ptr<void>> result;
    auto pending = result.get_future();
    session.post(
        [p = std::move(result), count = sleepCount, fail = sleepFails]() mutable {
          if (fail) {
            p.set_exception(std::make_exception_ptr(std::runtime_error("sleep prevention denied")));
            return;
          }
          struct Lease {
            std::shared_ptr<size_t> active;
            explicit Lease(std::shared_ptr<size_t> n) : active(std::move(n)) { ++*active; }
            ~Lease() { --*active; }
          };
          p.set_value(std::make_shared<Lease>(count));
        },
        sleepDelay);
    return pending;
  }
  void attach(const std::shared_ptr<TestWindow>& w) {
    std::erase_if(views, [](auto& v) {
      return v.expired();
    });
    views.push_back(w);
    if (!displays.empty())
      w->simulate_move_to_display(displays.begin()->first);
  }
  std::shared_ptr<TestWindow> window(size_t index) const {
    auto value = views.at(index).lock();
    return value && value->is_open() ? value : nullptr;
  }
  void simulate_display_added(Desktop screen) {
    if (!screen.id || !displays.emplace(screen.id, screen).second)
      throw std::invalid_argument("duplicate or empty display");
    if (displays.size() == 1)
      changed(0, screen.id);
  }
  void simulate_display_removed(uintptr_t id) {
    if (!displays.erase(id))
      throw std::out_of_range("display");
    changed(id, displays.empty() ? 0 : displays.begin()->first);
  }
  void simulate_display_refresh_interval_change(uintptr_t id, unsigned hz) {
    auto& screen = displays.at(id);
    if (std::exchange(screen.refreshHz, hz) != hz)
      changed(id, id);
  }
  const Desktop& display(uintptr_t id) const { return displays.at(id); }
  void set_platform_info(PlatformInfo p) { info = std::move(p); }
  const PlatformInfo& platform_info() const { return info; }
  void set_app_identity(std::string value) { services.identity = std::move(value); }
  const std::string& app_identity() const { return services.identity; }
  void open_path(std::string p) { path = std::move(p); }
  void reveal_path(std::string p) { revealed = std::move(p); }
  void open_url(std::string p) { url = std::move(p); }
  const auto& opened_path() const { return path; }
  const auto& revealed_path() const { return revealed; }
  const auto& opened_url() const { return url; }
  void expect_restart(std::function<void()> fn) { restartHandler = std::move(fn); }
  void restart() {
    auto fn = std::exchange(restartHandler, {});
    if (!fn)
      throw std::logic_error("unexpected restart");
    fn();
  }
  auto prompt_for_paths_in(std::optional<std::string> directory) {
    return pathPrompts.emplace(std::move(directory), std::promise<TestHost::Paths>{}).response.get_future();
  }
  auto prompt_for_paths() { return prompt_for_paths_in(std::nullopt); }
  auto prompt_for_new_path() { return save.emplace().get_future(); }
  bool did_prompt_for_new_path() const { return !save.empty(); }
  bool did_prompt_for_paths() const { return !pathPrompts.empty(); }
  std::optional<std::string> pending_path_directory() const {
    if (pathPrompts.empty())
      throw std::logic_error("no path prompt");
    return pathPrompts.front().directory;
  }
  void simulate_path_prompt_response(TestHost::Paths result) {
    if (pathPrompts.empty())
      throw std::logic_error("no path prompt");
    pathPrompts.front().response.set_value(std::move(result));
    pathPrompts.pop();
  }
  void simulate_new_path_selection(std::optional<std::string> result) {
    if (save.empty())
      throw std::logic_error("no save prompt");
    save.front().set_value(std::move(result));
    save.pop();
  }
  std::future<size_t> prompt(std::string label, std::vector<std::string> answers) {
    if (answers.empty())
      throw std::invalid_argument("prompt needs answers");
    questions.push({std::move(label), std::move(answers), {}});
    return questions.back().response.get_future();
  }
  bool has_pending_prompt() const { return !questions.empty(); }
  std::optional<std::string> pending_prompt() const {
    if (questions.empty())
      return {};
    return questions.front().label;
  }
  void simulate_prompt_answer(size_t index) {
    if (questions.empty() || index >= questions.front().answers.size())
      throw std::out_of_range("prompt answer");
    questions.front().response.set_value(index);
    questions.pop();
  }
  void show_system_notification(std::string tag, std::string body) {
    services.notify(tag, std::move(body));
    shown.push_back(std::move(tag));
  }
  bool dismiss_system_notification(const std::string& tag) {
    if (!services.notifications.erase(tag))
      return false;
    dismissed.push_back(tag);
    return true;
  }
  const auto& delivered_system_notifications() const { return services.notifications; }
  const auto& shown_system_notifications() const { return shown; }
  const auto& dismissed_system_notifications() const { return dismissed; }
  void on_response(std::function<void(std::string, std::string)> fn) { services.response = std::move(fn); }
  bool simulate_system_notification_response(std::string tag, std::string action) {
    return services.respond(std::move(tag), std::move(action));
  }
};
class TestAppBuilder;
class TestAppContext {
  friend class TestAppBuilder;
  friend class VisualTestAppContext;
  explicit TestAppContext(const TestAppBuilder& builder);
  ApplicationHandle app;
  std::shared_ptr<TestScheduler> clock;
  TestScheduler::Session local;
  HeadlessWindows roots;
  RendererFactory factory;
  TestPlatform simulated;
  std::mt19937 random;
  std::vector<std::shared_ptr<TestWindow>> windows;
  bool accessibility = true;
  std::string name;
  TestAppContext(ApplicationHandle handle,
                 std::shared_ptr<TestScheduler> scheduler,
                 RendererFactory output,
                 uint32_t seed,
                 std::string testName)
      : app(std::move(handle)),
        clock(std::move(scheduler)),
        local(clock->session()),
        roots(app),
        factory(std::move(output)),
        random(seed),
        name(std::move(testName)) {
#ifdef GPUI_HAS_WINDOWS
    app.update([](App& a) {
      WindowsApplication::get(a).use_private_clipboard();
    });
#endif
  }

 public:
  ~TestAppContext() { clock->release(local); }
  TestScheduler::Session executor() const { return local; }
  TestAppContext(const TestAppContext&) = delete;
  template <class T>
  Observation<std::monostate> notifications(Entity<T> source) {
    Observation<std::monostate> stream;
    stream.expired = [weak = source.weak()] {
      return !weak.lock();
    };
    stream.token = update([&](App& a) {
      return source.observe(a, [queue = stream.ready] {
        queue->emplace();
      });
    });
    return stream;
  }
  template <class T, class U>
  Observation<U> events(Entity<T> source, Events<U>& events) {
    Observation<U> stream;
    stream.expired = [weak = source.weak()] {
      return !weak.lock();
    };
    stream.token = update([&](App& a) {
      source.read(a, [](const T&) {});
      return events.subscribe(a, [queue = stream.ready, weak = source.weak()](const U& value) {
        if (weak.lock())
          queue->push(value);
      });
    });
    return stream;
  }
  template <class U>
  std::optional<U> next_event(Observation<U>& stream, Tick timeout = {}) {
    if (timeout.count() < 0 || timeout > Tick::max() - clock->now)
      throw std::invalid_argument("timeout");
    const auto end = clock->now + timeout;
    for (unsigned i = 0; i < TestSession::maxPumpRounds; ++i) {
      tick();
      if (auto v = stream.try_next())
        return v;
      if (stream.ended() || clock->now >= end)
        return {};
      auto left = end - clock->now;
      auto wake = app.read([&](const App& a) {
        return a.timeout(clock->now);
      });
      auto step = std::min({left, local.remaining().value_or(left), wake});
      clock->elapse(step);
    }
    throw std::runtime_error("event stream failed to settle");
  }
  bool next_notification(Observation<std::monostate>& stream, Tick timeout = {}) {
    return next_event(stream, timeout).has_value();
  }
  TestAppContext& operator=(const TestAppContext&) = delete;
  template <class F>
  auto update(F&& f) {
    return app.update(std::forward<F>(f));
  }
  template <class F>
  auto read(F&& f) const {
    return app.read(std::forward<F>(f));
  }
  template <class T>
  void set_global(T value) {
    app.update([&](App& a) {
      a.set_global(std::move(value));
    });
  }
  template <class T>
  bool has_global() const {
    return app.read([](const App& a) {
      return a.has_global<T>();
    });
  }
  template <class T>
  std::optional<T> try_read_global() const {
    return app.read([](const App& a) -> std::optional<T> {
      if (auto v = a.try_global<T>())
        return *v;
      return {};
    });
  }
  template <class T, class F>
  auto update_global(F&& fn) {
    return app.update([&](App& a) {
      return AppContext(a).update_global<T>(std::forward<F>(fn));
    });
  }
  auto foreground_executor() const { return app.foreground_executor(); }
  auto& background_executor() const { return app.background_executor(); }
  auto to_async() const { return app.to_async(); }
  auto text_system() const { return app.text_system(); }
  const std::string& test_function_name() const { return name; }
  template <class F>
  auto spawn_blocking(F fn) {
    return background_executor().submit(std::move(fn));
  }
  template <class T>
  WindowHandle<T> open_headless_window(T root) {
    return roots.open(std::move(root));
  }
  template <class F>
  auto spawn(F fn) {
    return app.to_async().spawn(std::move(fn));
  }
  static TestAppBuilder builder();
  static TestAppContext single();
  static TestAppContext for_test(std::shared_ptr<TestScheduler> scheduler, std::string name);
  TestAppBuilder new_app_builder() const;
  TestAppContext new_app() const;
  TestPlatform& platform() { return simulated; }
  auto open_windows() const {
    auto snapshot = windows;
    std::erase_if(snapshot, [](const auto& w) {
      return !w->is_open();
    });
    return snapshot;
  }
  void simulate_click(TestWindow& w, Point position) { w.simulate_click(position); }
  void simulate_mouse_down(TestWindow& w, Point position, unsigned button = 1, Modifiers mods = {}) {
    w.simulate_mouse_down(position, button, mods);
  }
  void simulate_mouse_up(TestWindow& w, Point position, unsigned button = 1, Modifiers mods = {}) {
    w.simulate_mouse_up(position, button, mods);
  }
  void simulate_mouse_move(TestWindow& w, Point position) { w.simulate_mouse_move(position); }
  void simulate_event(TestWindow& w, const Event& event) { w.dispatch_event(event); }
#ifdef GPUI_HAS_WINDOWS
  std::vector<unsigned char> capture_screenshot(TestWindow& w, Mode mode = Mode::automatic) {
    if (!w.is_open())
      throw std::logic_error("closed screenshot target");
    run_frame();
    return w.capture_screenshot(mode);
  }
#endif
  void dispatch_keystroke(TestWindow& w, Stroke k) {
    Event key{Kind::key_down};
    key.code = k.key;
    key.control = k.ctrl;
    key.shift = k.shift;
    key.alt = k.alt;
    key.win = k.win;
    w.dispatch_event(key);
    key.kind = Kind::key_up;
    if (w.is_open())
      w.dispatch_event(key);
  }
  void simulate_input(TestWindow& w, std::string text) {
    Event input{Kind::input};
    input.text = std::move(text);
    w.dispatch_event(input);
  }
  void simulate_keystrokes(TestWindow& w, std::string_view sequence) {
    while (!sequence.empty() && w.is_open()) {
      auto pos = sequence.find_first_of(" \t\r\n");
      if (pos) {
        auto token = sequence.substr(0, pos);
        Stroke key{};
        try {
          key = parse_stroke(token);
        } catch (const std::invalid_argument&) {
          throw std::invalid_argument("invalid test keystroke: " + std::string(token));
        }
        dispatch_keystroke(w, key);
      }
      if (pos == sequence.npos)
        break;
      sequence.remove_prefix(pos + 1);
    }
  }
  void quit() {
    auto snapshot = windows;
    for (auto& w : snapshot)
      if (w->is_open() && !w->simulate_close())
        return;
    windows.clear();
    app.shutdown();
  }
  ApplicationHandle application_handle() const { return app; }
  TestScheduler& scheduler() { return *clock; }
  std::mt19937& rng() { return random; }
  void set_name(std::string value) {
    app.update([&](App& a) {
      a.set_name(std::move(value));
    });
  }
  std::string get_name() const {
    return app.read([](const App& a) {
      return a.get_name();
    });
  }
  void disable_accessibility() {
    app.update([](App& a) {
      a.disable_accessibility();
    });
    accessibility = false;
  }
  std::shared_ptr<TestWindow> add_window(std::shared_ptr<View> view) { return add_window_view(std::move(view)); }
  std::shared_ptr<TestWindow> add_window_view(std::shared_ptr<View> view) {
    const bool enabled = accessibility && app.read([](const App& a) {
      return a.accessibility_enabled();
    });
    auto window = std::make_shared<TestWindow>(std::move(view), factory(), enabled);
    simulated.attach(window);
    windows.push_back(window);
    return window;
  }
  std::shared_ptr<TestWindow> open_offscreen_window(Size size, std::shared_ptr<View> root) {
    if (!(size.width > 0 && size.height > 0 && std::isfinite(size.width + size.height)))
      throw std::invalid_argument("invalid offscreen window dimensions");
    auto w = add_window_view(std::move(root));
    w->simulate_resize(size);
    return w;
  }
  std::shared_ptr<TestWindow> open_window(Size size, std::shared_ptr<View> view) {
    return open_offscreen_window(size, std::move(view));
  }
  std::shared_ptr<TestWindow> from_window(size_t index) const {
    auto w = windows.at(index);
    if (!w->is_open())
      throw std::logic_error("closed test window: " + std::to_string(w->window_id()));
    return w;
  }
  std::shared_ptr<TestWindow> open_offscreen_window_default(std::shared_ptr<View> root) {
    return open_offscreen_window({640, 480}, std::move(root));
  }
  void dispatch_action(TestWindow& window, unsigned action) { window.dispatch_action(action); }
  template <class T, class F>
  bool wait_for(const Entity<T>& entity, F&& predicate, Tick timeout) {
    if (timeout.count() < 0 || timeout > Tick::max() - clock->now)
      throw std::invalid_argument("timeout");
    auto deadline = clock->now + timeout;
    for (unsigned i = 0; i < clock->limit; ++i) {
      run_frame();
      bool ok = false;
      update([&](App& a) {
        entity.read(a, [&](const T& v) {
          ok = std::invoke(predicate, v);
        });
      });
      if (ok)
        return true;
      if (clock->now >= deadline)
        return false;
      auto delay = app.read([&](const App& a) {
        return a.timeout(clock->now);
      });
      auto wake = local.remaining().value_or(Tick::max());
      clock->elapse(std::min({deadline - clock->now, wake, delay}));
    }
    throw std::runtime_error("condition failed to settle");
  }
  void wait_for_animations(Tick interval = Tick{16}) {
    if (interval.count() <= 0)
      throw std::invalid_argument("frame interval");
    for (unsigned i = 0; i < clock->limit; ++i) {
      run_frame();
      auto snapshot = windows;
      if (std::none_of(snapshot.begin(), snapshot.end(), [](auto& w) {
            return w->animating();
          }))
        return;
      advance_clock(interval);
      for (auto& w : snapshot)
        w->step_animation(clock->now);
    }
    throw std::runtime_error("animations failed to settle");
  }
  template <class T, class F>
  bool condition(const Entity<T>& entity, F&& predicate, Tick timeout) {
    return wait_for(entity, std::forward<F>(predicate), timeout);
  }
  template <class T>
  T block_test(std::future<T>& result) {
    for (unsigned i = 0; i < clock->limit; ++i) {
      if (result.wait_for(Tick{}) != std::future_status::timeout)
        return result.get();
      tick();
      if (result.wait_for(Tick{}) != std::future_status::timeout)
        return result.get();
      auto delay = app.read([&](const App& a) {
        return a.timeout(clock->now);
      });
      auto step = std::min(delay, local.remaining().value_or(Tick::max()));
      if (step == Tick::max()) {
        if (!clock->parking_allowed() || !clock->blocking)
          throw std::logic_error("scheduler blocking disabled");
        result.wait_for(Tick{1});
      } else
        clock->elapse(step);
    }
    throw std::runtime_error("test future timed out");
  }
  std::shared_ptr<TestWindow> add_empty_window() { return add_window_view(std::make_shared<EmptyView>()); }
  void advance_clock(Tick delta) {
    clock->elapse(delta);
    clock->drain(local);
    for (unsigned i = 0; i < TestSession::maxPumpRounds; ++i) {
      bool ran = app.update([&](App& a) {
        return a.pump(clock->now);
      });
      clock->drain(local);
      if (!ran && app.read([&](const App& a) {
            return a.idle(clock->now);
          }))
        return;
    }
    throw std::runtime_error("unsettled dispatcher in " + name);
  }
  void allow_parking() { clock->allow_parking(); }
  void forbid_parking() { clock->forbid_parking(); }
  void allow_blocking_threads() { clock->allow_blocking_threads(); }
  void forbid_blocking_threads() { clock->forbid_blocking_threads(); }
  void set_block_on_ticks(unsigned count) { clock->set_block_on_ticks(count); }
  void set_num_cpus(unsigned count) { clock->set_num_cpus(count); }
  bool simulate_random_delay() { return (random() & 1u) && clock->tick(false, local.id); }
  void tick() { advance_clock({}); }
  void run_until_parked() { tick(); }
  template <class F>
  bool condition(F&& fn, size_t ticks = TestSession::maxPumpRounds) {
    for (size_t i = 0; i < ticks; ++i) {
      if (std::invoke(fn))
        return true;
      tick();
    }
    return std::invoke(fn);
  }
  size_t run_frame() {
    tick();
    auto snapshot = windows;
    size_t count = 0;
    for (auto& w : snapshot)
      if (w->simulate_scheduled_frame())
        ++count;
    std::erase_if(windows, [](const auto& w) {
      return !w->is_open();
    });
    return count;
  }
  void run_until_parked_with_frame() {
    for (unsigned i = 0; i < TestSession::maxPumpRounds; ++i)
      if (!run_frame())
        return;
    throw std::runtime_error("unsettled frames in " + name);
  }
};
class TestAppBuilder {
  friend class TestAppContext;
  uint32_t seed = 0;
  std::string testName;
  std::shared_ptr<TestScheduler> scheduler;
  std::shared_ptr<ImageAssets> assets;
  std::shared_ptr<TextSystem> text;
  RendererFactory output = [] {
    return std::make_unique<Recorder>();
  };

 public:
  TestAppBuilder& with_name(std::string n) {
    testName = std::move(n);
    return *this;
  }
  TestAppBuilder& with_seed(uint32_t n) {
    seed = n;
    return *this;
  }
  TestAppBuilder& with_scheduler(std::shared_ptr<TestScheduler> p) {
    scheduler = std::move(p);
    return *this;
  }
  TestAppBuilder& with_assets(std::shared_ptr<ImageAssets> p) {
    assets = std::move(p);
    return *this;
  }
  TestAppBuilder& with_text_system(std::shared_ptr<TextSystem> p) {
    text = std::move(p);
    return *this;
  }
  TestAppBuilder& with_renderer_factory(RendererFactory f) {
    if (!f)
      throw std::invalid_argument("empty renderer factory");
    output = std::move(f);
    return *this;
  }
  TestAppContext build() const { return TestAppContext(*this); }
};
inline TestAppContext::TestAppContext(const TestAppBuilder& builder)
    : TestAppContext(ApplicationHandle{},
                     builder.scheduler ? builder.scheduler : std::make_shared<TestScheduler>(),
                     builder.output,
                     builder.seed,
                     builder.testName) {
  app.state->testing = true;
  app.update([&](App& a) {
    a.set_name(name);
  });
  app.set_assets(builder.assets);
  app.set_text_system(builder.text);
}
inline TestAppBuilder TestAppContext::builder() {
  return {};
}
inline TestAppContext TestAppContext::single() {
  return builder().build();
}
inline TestAppContext TestAppContext::for_test(std::shared_ptr<TestScheduler> scheduler, std::string name) {
  return builder().with_scheduler(std::move(scheduler)).with_name(std::move(name)).build();
}
inline TestAppBuilder TestAppContext::new_app_builder() const {
  TestAppBuilder result;
  result.with_scheduler(clock)
      .with_renderer_factory(factory)
      .with_assets(app.assets())
      .with_text_system(app.text_system())
      .with_name(name);
  return result;
}
inline TestAppContext TestAppContext::new_app() const {
  return new_app_builder().build();
}
inline Scene draw_element_for_test(Layout layout, Point origin, Size available) {
  Scene scene = layout.compose(available.width, available.height);
  for (auto& item : scene.nodes) {
    item.bounds.x += origin.x;
    item.bounds.y += origin.y;
    if (item.clip) {
      item.clip->x += origin.x;
      item.clip->y += origin.y;
    }
  }
  scene.prepare();
  return scene;
}
#ifdef GPUI_HAS_WINDOWS
inline TestAppBuilder visual_test_platform(Mode mode = Mode::warp) {
  TestAppBuilder builder;
  builder.with_renderer_factory([session = D3D11Session(mode)] {
    return session.create_renderer(640, 480);
  });
  return builder;
}
#endif
using TestClock = TestScheduler;
#ifdef GPUI_HAS_WINDOWS
class VisualTestPlatform {
  D3D11Session session;

 public:
  explicit VisualTestPlatform(Mode mode = Mode::warp) : session(mode) {}
  static VisualTestPlatform connected_for_visual_test(Mode mode = Mode::automatic) { return VisualTestPlatform(mode); }
  TestAppBuilder builder() const {
    TestAppBuilder result;
    result.with_renderer_factory([device = session] {
      return device.create_renderer(1, 1);
    });
    return result;
  }
};
class VisualTestAppContext final : public TestAppContext {
 public:
  explicit VisualTestAppContext(const VisualTestPlatform& platform) : TestAppContext(platform.builder()) {}
  VisualTestAppContext(const VisualTestPlatform& platform, std::shared_ptr<ImageAssets> assets)
      : TestAppContext(platform.builder().with_assets(std::move(assets))) {}
  static VisualTestAppContext with_asset_source(const VisualTestPlatform& platform,
                                                std::shared_ptr<ImageAssets> assets) {
    return VisualTestAppContext(platform, std::move(assets));
  }
};
#endif
inline std::vector<uint64_t> calculate_seeds(uint64_t iterations,
                                             std::span<const uint64_t> explicitSeeds,
                                             std::optional<uint64_t> first = {}) {
  std::vector<uint64_t> result;
  if (iterations == 1 && !explicitSeeds.empty() && !first)
    iterations = 0;
  auto start = first.value_or(0);
  if (iterations > result.max_size() || (iterations && iterations - 1 > UINT64_MAX - start))
    throw std::length_error("test seed range");
  for (uint64_t i = 0; i < iterations; ++i)
    result.push_back(start + i);
  if (!first)
    result.insert(result.end(), explicitSeeds.begin(), explicitSeeds.end());
  return result;
}
class TestRuntime {
  std::shared_ptr<TestScheduler> instance = std::make_shared<TestScheduler>();

 public:
  explicit TestRuntime(uint32_t seed = 0) { instance->rng().seed(seed); }
  std::shared_ptr<TestScheduler> scheduler() const { return instance; }
  void finish() {
    if (!instance)
      throw std::logic_error("runtime already finished");
    instance->advance({});
    if (instance->has_pending_tasks())
      throw std::logic_error("test left outstanding work");
    instance.reset();
  }
};
inline std::vector<uint32_t> seed_strategy(uint32_t seed, size_t count) {
  std::mt19937 rng(seed);
  std::vector<uint32_t> seeds(count);
  for (auto& next : seeds)
    next = static_cast<uint32_t>(rng());
  return seeds;
}
inline Hsla opaque_strategy(std::mt19937& engine) {
  auto value = [&] {
    return std::generate_canonical<float, 24>(engine);
  };
  return {value(), value(), value(), 1};
}
template <class F>
void run_test_once(uint32_t seed, F&& test) {
  TestRuntime runtime(seed);
  {
    auto app = TestAppBuilder{}.with_scheduler(runtime.scheduler()).with_seed(seed).build();
    std::invoke(test, app);
  }
  runtime.finish();
}
template <class F>
void run_test(std::span<const uint32_t> seeds, F&& test, unsigned retries = 0) {
  for (auto seed : seeds) {
    for (unsigned attempt = 0;; ++attempt) {
      try {
        run_test_once(seed, test);
        break;
      } catch (...) {
        if (attempt >= retries)
          throw;
      }
    }
  }
}
}  // namespace gpui
