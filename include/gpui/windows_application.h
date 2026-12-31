#pragma once
#include <gpui/clipboard.h>
#include <gpui/desktop.h>
#include <gpui/windows_input.h>
#ifdef GPUI_HAS_WINDOWS
namespace gpui {
struct SystemWindowTab {
  uintptr_t id;
  std::string title;
  std::function<void()> activate;
};
class SystemWindowTabController {
  using Group = std::vector<SystemWindowTab>;
  std::map<uintptr_t, Group> groups;
  std::optional<bool> visible;
  uintptr_t lastActive = 0;
  auto find_group(uintptr_t id) const {
    return std::find_if(groups.begin(), groups.end(), [&](auto& g) {
      return std::any_of(g.second.begin(), g.second.end(), [&](auto& tab) {
        return tab.id == id;
      });
    });
  }
  static size_t position(const Group& group, uintptr_t id) {
    return static_cast<size_t>(std::find_if(group.begin(),
                                            group.end(),
                                            [&](auto& t) {
                                              return t.id == id;
                                            }) -
                               group.begin());
  }
  const SystemWindowTab* adjacent(uintptr_t id, bool next) const {
    auto g = tabs(id);
    if (!g || g->size() < 2)
      return nullptr;
    auto at = position(*g, id);
    return &g->at((at + (next ? 1 : g->size() - 1)) % g->size());
  }
  void select(const SystemWindowTab* tab) {
    if (!tab)
      return;
    auto fn = tab->activate;
    lastActive = tab->id;
    if (fn)
      fn();
  }

 public:
  static auto& init(App& app) { return app.default_global<SystemWindowTabController>(); }
  void init_visible(bool value) {
    if (!visible.has_value())
      visible = value;
  }
  void set_visible(bool value) { visible = value; }
  bool is_visible() const { return visible.value_or(false); }
  const auto& tab_groups() const { return groups; }
  const Group* tabs(uintptr_t id) const {
    auto it = find_group(id);
    return it == groups.end() ? nullptr : &it->second;
  }
  const SystemWindowTab* get_next_tab_group_window(uintptr_t id) const { return adjacent(id, true); }
  const SystemWindowTab* get_prev_tab_group_window(uintptr_t id) const { return adjacent(id, false); }
  void select_next_tab(uintptr_t id) { select(adjacent(id, true)); }
  void select_previous_tab(uintptr_t id) { select(adjacent(id, false)); }
  void update_last_active(uintptr_t id) {
    if (tabs(id))
      lastActive = id;
  }
  uintptr_t last_active() const { return lastActive; }
  void update_tab_title(uintptr_t id, std::string value) {
    auto it = find_group(id);
    if (it != groups.end())
      groups.at(it->first).at(position(it->second, id)).title = std::move(value);
  }
  void update_tab_position(uintptr_t id, size_t index) {
    auto it = find_group(id);
    if (it == groups.end() || index >= it->second.size())
      throw std::out_of_range("tab index");
    auto& items = groups.at(it->first);
    auto old = position(items, id);
    if (index < old)
      std::rotate(items.begin() + index, items.begin() + old, items.begin() + old + 1);
    if (index > old)
      std::rotate(items.begin() + old, items.begin() + old + 1, items.begin() + index + 1);
  }
  std::optional<SystemWindowTab> remove_tab(uintptr_t id) {
    auto it = find_group(id);
    if (it == groups.end())
      return {};
    auto& group = groups.at(it->first);
    auto at = position(group, id);
    auto result = std::move(group[at]);
    group.erase(group.begin() + at);
    if (lastActive == id)
      lastActive = group.empty() ? 0 : group[at % group.size()].id;
    if (group.empty())
      groups.erase(it);
    else if (it->first == id) {
      auto node = groups.extract(it);
      node.key() = node.mapped().front().id;
      groups.insert(std::move(node));
    }
    return result;
  }
  void sync_tab_group(Group items) {
    if (items.empty())
      return;
    std::map<uintptr_t, bool> ids;
    for (auto& item : items)
      if (!item.id || !ids.emplace(item.id, true).second)
        throw std::invalid_argument("tab identity");
    auto active = lastActive;
    for (auto& item : items)
      remove_tab(item.id);
    auto key = items.front().id;
    groups.emplace(key, std::move(items));
    lastActive = active;
  }
  void add_tab(uintptr_t id, Group items) {
    auto existing = tabs(id);
    Group combined = existing ? *existing : Group{};
    for (auto& item : items) {
      auto at = position(combined, item.id);
      if (at == combined.size())
        combined.push_back(std::move(item));
      else
        combined[at] = std::move(item);
    }
    sync_tab_group(std::move(combined));
  }
  void move_tab_to_new_window(uintptr_t id) {
    if (auto tab = remove_tab(id))
      sync_tab_group({std::move(*tab)});
  }
  void merge_all_windows(uintptr_t id) {
    Group merged;
    if (auto first = tabs(id))
      merged = *first;
    for (auto& [key, items] : groups)
      if (position(items, id) == items.size())
        merged.insert(merged.end(), items.begin(), items.end());
    sync_tab_group(std::move(merged));
  }
};
// Per-application service registry. Native handles are checked on each access.
class WindowsApplication {
  std::vector<DesktopWindow> registered;
  std::weak_ptr<Queue> owner;
  std::string identity;
  template <class T>
  class Signal {
    using Handler = std::function<void(T)>;
    std::vector<std::weak_ptr<Handler>> handlers;

   public:
    auto observe(Handler h) {
      if (!h)
        throw std::invalid_argument("empty listener");
      auto token = std::make_shared<Handler>(std::move(h));
      handlers.push_back(token);
      return token;
    }
    void emit(T value) {
      std::erase_if(handlers, [](auto& item) {
        return item.expired();
      });
      auto current = handlers;
      for (auto& w : current)
        if (auto pin = w.lock())
          (*pin)(value);
    }
  };
  detail::CallbackList<void()> menuOpening;
  detail::CallbackList<bool(unsigned)> menuValidation;
  detail::CallbackList<void(unsigned)> menuActions;
  Signal<Lifecycle> lifecycle;
  Signal<WindowChange> changes;
  Signal<Kind> notificationResponse;
  std::optional<DesktopWindow> notificationOwner;
  std::string notificationText;
  Signal<uintptr_t> closed;
  Signal<DesktopWindow> opened;
  Host* host = nullptr;
  std::optional<bool> reduce, appearanceOverride;
  std::optional<TextRenderingMode> renderingMode;
  ClipboardImagePreferences clipboardPreferences;
  struct PrivateClipboard {
    std::optional<ClipboardItem> item;
  };
  mutable std::optional<PrivateClipboard> privateClipboard;
  CursorHideMode cursorMode = CursorHideMode::typingAndActions;
  using Prompt = std::function<bool(const DesktopWindow&, std::string_view, std::string_view)>;
  Prompt customPrompt;
  bool prompting = false;
  void check() const {
    if (owner.expired() || thread != std::this_thread::get_id())
      throw std::logic_error("inactive UI thread");
  }
  std::thread::id thread = std::this_thread::get_id();

 public:
  explicit WindowsApplication(App& app) : owner(app.token()) { app.check(); }
  WindowsApplication(const WindowsApplication&) = delete;
  WindowsApplication& operator=(const WindowsApplication&) = delete;
  static WindowsApplication& get(App& app) { return app.service<WindowsApplication>(); }
  void connect(Host& platform) {
    check();
    if (host)
      throw std::logic_error("application already attached");
    host = &platform;
  }
  void disconnect() {
    host = nullptr;
    registered.clear();
  }
  void register_window(DesktopWindow w) {
    check();
    if (!w.valid())
      throw std::invalid_argument("invalid native window");
    registered.push_back(w);
    opened.emit(w);
  }
  void unregister_window(uintptr_t hwnd) {
    check();
    auto count = std::erase_if(registered, [](auto& w) {
      return !w.valid();
    });
    if (count)
      closed.emit(hwnd);
  }
  void changed(WindowChange value) {
    check();
    changes.emit(value);
  }
  void announce(Lifecycle value) {
    check();
    lifecycle.emit(value);
  }
  auto on_window_closed(std::function<void(uintptr_t)> fn) {
    check();
    return closed.observe(std::move(fn));
  }
  auto on_window_opened(std::function<void(DesktopWindow)> fn) {
    check();
    return opened.observe(std::move(fn));
  }
  auto on_app_lifecycle(std::function<void(Lifecycle)> fn) {
    check();
    return lifecycle.observe(std::move(fn));
  }
  auto on_change(WindowChange filter, std::function<void()> fn) {
    check();
    return changes.observe([filter, fn = std::move(fn)](WindowChange value) {
      if (value == filter)
        fn();
    });
  }
  auto on_app_quit(std::function<void()> fn) {
    return on_app_lifecycle([fn = std::move(fn)](Lifecycle phase) {
      if (phase == Lifecycle::stopping)
        fn();
    });
  }
  auto observe_displays(std::function<void()> fn) { return on_change(WindowChange::display, std::move(fn)); }
  auto on_keyboard_layout_change(std::function<void()> fn) { return on_change(WindowChange::keyboard, std::move(fn)); }
  auto on_memory_warning(std::function<void()> fn) { return on_change(WindowChange::low_memory, std::move(fn)); }
  auto on_power_mode_change(std::function<void()> fn) { return on_change(WindowChange::power, std::move(fn)); }
  auto on_system_sleep(std::function<void()> fn) { return on_change(WindowChange::suspend, std::move(fn)); }
  auto on_system_wake(std::function<void()> fn) { return on_change(WindowChange::resume, std::move(fn)); }
  auto on_text_scale_factor_change(std::function<void()> fn) {
    return on_change(WindowChange::textScale, std::move(fn));
  }
  std::vector<DesktopWindow> windows() const {
    check();
    auto result = registered;
    std::erase_if(result, [](auto& w) {
      return !w.valid();
    });
    return result;
  }
  std::optional<DesktopWindow> active_window() const {
    for (auto& w : windows())
      if (w.is_active())
        return w;
    return {};
  }
  std::vector<DesktopWindow> window_stack() const {
    auto own = windows();
    std::vector<DesktopWindow> result;
    for (auto id : windows_stack())
      for (auto& w : own)
        if (reinterpret_cast<uintptr_t>(w.native_handle()) == id)
          result.push_back(w);
    return result;
  }
  bool activate() {
    for (auto& w : window_stack())
      if (w.activate())
        return true;
    return false;
  }
  void hide() {
    for (auto& w : windows())
      if (w.valid())
        w.show(Show::hide);
  }
  void open_window(std::shared_ptr<View> view) {
    check();
    if (!host || !view)
      throw std::logic_error("no host or view");
    host->open(std::move(view));
  }
  void quit() {
    check();
    if (host)
      host->quit();
  }
  void request_windowing(WindowingMode mode) {
    check();
    if (!host)
      throw std::logic_error("no host");
    host->request_windowing(mode);
  }
  void set_quit_mode(QuitMode mode) {
    check();
    if (!host)
      throw std::logic_error("no host");
    host->quitMode = mode;
  }
  std::vector<Desktop> displays() const {
    check();
    return windows_displays();
  }
  std::optional<Desktop> find_display(uintptr_t id) const {
    for (auto& display : displays())
      if (display.id == id)
        return display;
    return {};
  }
  std::optional<Desktop> active_display() const {
    if (auto w = active_window())
      return find_display(w->display());
    return {};
  }
  Desktop primary_display() const {
    check();
    return gpui::primary_display();
  }
  PlatformInfo platform_info() const {
    check();
    return windows_info();
  }
  float text_scale_factor() const { return platform_info().textScale; }
  bool should_auto_hide_scrollbars() const { return platform_info().autoHideScrollbars; }
  WindowsKeyboardMapper keyboard_mapper() const {
    check();
    return WindowsKeyboardLayout::current().mapper;
  }
  bool open_with_system(std::string_view path) const {
    check();
    return open_document(path);
  }
  bool open_url(std::string_view url) const {
    check();
    return gpui::open_url(url);
  }
  bool reveal_path(std::string_view path) const {
    check();
    return gpui::reveal_path(path);
  }
  KeyboardLayout keyboard_layout() const {
    check();
    return KeyboardLayout::current();
  }
  bool is_cursor_visible() const {
    check();
    return cursor_visible();
  }
  bool reduce_motion() const;
  void set_reduce_motion(std::optional<bool> enabled) {
    check();
    reduce = enabled;
  }
  void set_app_identity(std::string id) {
    check();
    gpui::set_app_identity(id);
    identity = std::move(id);
  }
  CredentialStore credentials() const {
    check();
    if (identity.empty())
      throw std::logic_error("missing application identity");
    return CredentialStore(identity);
  }
  bool write_credentials(std::string_view key, std::span<const unsigned char> data) const {
    return credentials().write(key, data);
  }
  bool write_credentials_if_not_exists(std::string_view key, std::span<const unsigned char> data) const {
    return credentials().write(key, data, false);
  }
  auto read_credentials(std::string_view key) const { return credentials().read(key); }
  bool delete_credentials(std::string_view key) const { return credentials().erase(key); }
  IdleGuard prevent_idle_sleep(std::string_view reason) const {
    check();
    return IdleGuard(reason);
  }
  DesktopWindow service_window() const {
    if (auto active = active_window())
      return *active;
    auto available = windows();
    if (available.empty())
      throw std::logic_error("service requires a native window");
    return available.front();
  }
  void set_clipboard_image_preferences(ClipboardImagePreferences formats) {
    check();
    clipboardPreferences = std::move(formats);
  }
  // Private storage is scoped to this application, including asynchronous reads.
  void use_private_clipboard() {
    check();
    if (!privateClipboard)
      privateClipboard.emplace();
  }
  std::optional<ClipboardItem> read_clipboard(ClipboardKind kind = ClipboardKind::standard) const;
  std::future<std::optional<ClipboardItem>> read_clipboard_async(App&,
                                                                 ClipboardKind kind = ClipboardKind::standard) const;
  void write_clipboard(ClipboardKind kind, ClipboardItem item);
  ClipboardData read_from_clipboard(ClipboardKind kind = ClipboardKind::standard) const;
  std::future<ClipboardData> read_from_clipboard_async(App&, ClipboardKind kind = ClipboardKind::standard) const;
  void write_to_clipboard(ClipboardKind kind, const ClipboardData& data) const;
  auto on_will_open_app_menu(std::function<void()> fn) {
    check();
    return menuOpening.subscribe(std::move(fn));
  }
  auto on_validate_app_menu_command(std::function<bool(unsigned)> fn) {
    check();
    return menuValidation.subscribe(std::move(fn));
  }
  auto on_app_menu_action(std::function<void(unsigned)> fn) {
    check();
    return menuActions.subscribe(std::move(fn));
  }
  void will_open_app_menu() {
    check();
    menuOpening.emit();
  }
  bool validate_app_menu_command(unsigned id) {
    check();
    return !menuValidation.until([&](auto& fn) {
      return !fn(id);
    });
  }
  void dispatch_app_menu_action(unsigned id) {
    check();
    menuActions.emit(id);
  }
  void install_menus(const std::vector<MenuItem>& items) { set_menus(items); }
  auto get_menus() const { return service_window().menu(); }
  void set_menus(const std::vector<MenuItem>& items) {
    for (auto& w : windows())
      if (w.valid())
        w.install_menu(items);
  }
  auto prompt_for_paths(const PathOptions& options) const { return service_window().paths(options); }
  bool has_active_prompt() const {
    check();
    return prompting;
  }
  void set_prompt_builder(Prompt fn) {
    check();
    customPrompt = std::move(fn);
  }
  void reset_prompt_builder() { set_prompt_builder({}); }
  bool prompt(std::string_view title, std::string_view message) {
    check();
    if (prompting)
      throw std::logic_error("prompt already active");
    auto w = service_window();
    auto builder = customPrompt;
    prompting = true;
    detail::ScopeExit restore{[&] {
      prompting = false;
    }};
    return builder ? builder(w, title, message) : w.prompt(title, message);
  }
  CursorHideMode cursor_hide_mode() const {
    check();
    return cursorMode;
  }
  void set_cursor_hide_mode(CursorHideMode value) {
    check();
    cursorMode = value;
  }
  std::optional<GraphicalEnvironment> graphical_environment() const {
    check();
    if (!host)
      return {};
    return GraphicalEnvironment::detect();
  }
  std::string app_path() const {
    check();
    return windows_info().application;
  }
  bool window_appearance() const {
    check();
    return appearanceOverride.value_or(windows_info().dark);
  }
  void set_window_appearance(std::optional<bool> dark) {
    check();
    appearanceOverride = dark;
    auto effective = window_appearance();
    for (auto& w : windows())
      if (w.valid()) {
        w.dark_titlebar(effective);
        w.schedule_frame();
      }
  }
  bool power_mode() const {
    check();
    return windows_info().powerSaver;
  }
  void refresh_windows() {
    for (auto& w : windows())
      if (w.valid())
        w.schedule_frame();
  }
  void set_text_rendering_mode(std::optional<TextRenderingMode> mode) {
    check();
    renderingMode = mode;
    refresh_windows();
  }
  TextRenderingMode text_rendering_mode() const {
    check();
    return renderingMode.value_or(recommended_rendering_mode());
  }
  void set_cursor_style(Cursor value) {
    check();
    gpui::set_cursor(value);
  }
  auto debug_state(App& app) const { return service_window().debug_state(app); }
  std::optional<std::string> prompt_for_new_path(std::string name) const {
    PathOptions options;
    options.initialName = std::move(name);
    options.save = true;
    auto selected = prompt_for_paths(options);
    if (selected.empty())
      return {};
    return selected.front();
  }
  void show_system_notification(std::string message) {
    check();
    if (message.empty())
      throw std::invalid_argument("empty notification");
    auto target = service_window();
    auto old = notificationOwner;
    notificationOwner = target;
    notificationText = std::move(message);
    if (old && old->valid())
      old->schedule_frame();
    target.schedule_frame();
  }
  void dismiss_system_notification() {
    check();
    auto target = std::exchange(notificationOwner, {});
    notificationText.clear();
    if (target && target->valid())
      target->schedule_frame();
  }
  auto on_system_notification_response(std::function<void(Kind)> fn) {
    check();
    return notificationResponse.observe(std::move(fn));
  }
  std::optional<std::string> notification_for(const DesktopWindow& target) const {
    check();
    if (notificationOwner && notificationOwner->valid() && target.valid() &&
        notificationOwner->native_handle() == target.native_handle())
      return notificationText;
    return {};
  }
  void respond(const DesktopWindow& target, Kind kind) {
    if (!notification_for(target))
      return;
    if (kind != Kind::notification_shown)
      dismiss_system_notification();
    notificationResponse.emit(kind);
  }
  void hide_cursor_until_mouse_moves() { service_window().hide_cursor_until_move(); }
  static constexpr bool can_select_mixed_files_and_dirs() { return false; }
  static constexpr std::string_view compositor_name() { return {}; }
  enum class ThermalState { nominal };
  static constexpr ThermalState thermal_state() { return ThermalState::nominal; }
  static constexpr std::optional<std::string_view> button_layout() { return {}; }
  static constexpr bool can_preview_files() { return false; }
  static constexpr bool is_simple_fullscreen() { return false; }
  static constexpr bool tab_bar_visible() { return false; }
  static constexpr bool apple_press_and_hold_enabled() { return true; }
  static std::future<void> register_url_scheme(std::string_view) {
    std::promise<void> result;
    result.set_exception(std::make_exception_ptr(std::logic_error("URL scheme registration unsupported")));
    return result.get_future();
  }
  void set_dock_menu(std::span<const MenuItem> tasks) { update_jump_list(tasks); }
  void perform_dock_menu_action(unsigned command) { service_window().post_menu(command); }
  void add_recent_document(std::string_view path) {
    check();
    recent_document(path);
  }
  void update_jump_list(std::span<const MenuItem> items, bool recent = true) const {
    check();
    gpui::update_jump_list(identity, items, recent);
  }
};
}  // namespace gpui
#endif
