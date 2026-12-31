#pragma once
#include <gpui/ui.h>

#include <tuple>
namespace gpui {
namespace fontDefaults {
inline constexpr auto normalWeight = 400;
inline constexpr auto probePixels = 16;
}  // namespace fontDefaults
struct GpuSpecs {
  std::string name;
  unsigned vendor = 0, device = 0;
  bool software = false;
  uint64_t dedicatedBytes = 0;
};
enum class OperatingSystem { windows, linux_os, macos, android, ios, unknown };
inline constexpr OperatingSystem operating_system() noexcept {
#if defined(_WIN32)
  return OperatingSystem::windows;
#elif defined(__ANDROID__)
  return OperatingSystem::android;
#elif defined(__linux__)
  return OperatingSystem::linux_os;
#elif defined(__APPLE__) && defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__)
  return OperatingSystem::ios;
#elif defined(__APPLE__)
  return OperatingSystem::macos;
#else
  return OperatingSystem::unknown;
#endif
}
struct GraphicalEnvironment {
  static GraphicalEnvironment detect() { return {}; }
  template <class T>
  void apply_to(T&) const {}
  static std::optional<std::string> desktop_environment() { return {}; }
};
enum class CursorHideMode { never, typing, typingAndActions };
enum class PlatformTarget { native, headless };
struct PlatformInfo {
  OperatingSystem os = operating_system();
  bool is_mac() const { return os == OperatingSystem::macos; }
  PlatformTarget target = PlatformTarget::native;
  std::string application, keyboard;
  float textScale = 1;
  bool dark = false, highContrast = false, remote = false, powerSaver = false, onBattery = false,
       autoHideScrollbars = false;
};
inline constexpr std::pair<int, int> default_window_size{1536, 1095};
std::optional<std::chrono::duration<double>> refresh_interval(double hz);
inline auto refresh_interval_from_hz(double hz) {
  return refresh_interval(hz);
}
Desktop primary_display();
Rect default_bounds(const Desktop&);
enum class TextRenderingMode { grayscale, subpixel };
TextRenderingMode recommended_rendering_mode();
inline constexpr unsigned subpixel_variants_x = 4, subpixel_variants_y = 1;
inline constexpr unsigned glyph_dilation_for_color(uint32_t) {
  return 0;
}
inline constexpr float underline_y_offset(float line, float ascent, float descent) {
  constexpr float descentFraction = .618f;
  return (line - ascent - descent) / 2 + ascent + descentFraction * descent;
}
struct WindowState {
  Rect outer, client;
  float scale;
  uintptr_t display;
  float mouseX, mouseY;
  bool active, visible, minimized, maximized, hovered, control, shift, alt, capsLock, fullscreen;
  std::string title;
};
enum class ResizeEdge { left = 1, right, top, topLeft, topRight, bottom, bottomLeft, bottomRight };
enum class Backdrop { automatic, none, mica, acrylic, tabbed };
enum class Decorations { system, client };
struct WindowControls {
  bool fullscreen, maximize, minimize, window_menu;
};
enum class Show { hide, show, minimize, maximize, restore };
struct PathOptions {
  std::string title, initialName;
  bool save = false, directory = false, multiple = false;
};
struct ClipboardData {
  std::string text;
  std::vector<std::string> paths;
  Bitmap image;
  std::optional<std::string> metadata = {};
};
class SpriteAtlas;
struct KeyboardLayout {
  uintptr_t handle;
  static KeyboardLayout current();
  std::string translate(unsigned key, bool shift = false, bool ctrl = false, bool alt = false) const;
  unsigned remap(unsigned key, KeyboardLayout target) const;
};
struct PlatformDebug {
  PlatformInfo platform;
  WindowState window;
  GpuSpecs gpu;
  std::vector<EntityId> entities;
};
class DesktopWindow {
  friend class RecordingHost;
  struct State;
  std::shared_ptr<State> state;

 public:
  DesktopWindow() = default;
  DesktopWindow(void* handle, std::weak_ptr<int> lifetime, std::function<GpuSpecs()> adapter);
  bool valid() const;
  void* native_handle() const;
  void* get_raw_handle() const { return native_handle(); }
  std::string get_title() const { return window_title(); }
  void set_title(std::string_view name) const { title(name); }
  void set_window_title(std::string_view name) const { title(name); }
  bool activate_window() const { return activate(); }
  void zoom_window() const { zoom(); }
  void minimize_window() const { minimize(); }
  bool is_window_active() const { return is_active(); }
  bool is_window_hovered() const { return is_hovered(); }
  void start_window_resize(ResizeEdge edge) const { begin_resize(edge); }
  WindowState snapshot() const;
  GpuSpecs gpu() const;
  float scale_factor() const { return snapshot().scale; }
  bool is_active() const { return snapshot().active; }
  bool is_hovered() const { return snapshot().hovered; }
  bool is_maximized() const { return snapshot().maximized; }
  bool is_fullscreen() const { return snapshot().fullscreen; }
  bool appearance() const;
  bool is_visible() const {
    auto s = snapshot();
    return s.visible && !s.minimized;
  }
  bool capslock() const { return snapshot().capsLock; }
  struct Modifiers {
    bool control, shift, alt;
  };
  Modifiers modifiers() const {
    auto s = snapshot();
    return {s.control, s.shift, s.alt};
  }
  uintptr_t display() const { return snapshot().display; }
  Point mouse_position() const {
    auto s = snapshot();
    return {s.mouseX / s.scale, s.mouseY / s.scale};
  }
  // Snapshot and bounds(Rect) use physical pixels. Logical helpers convert once.
  Rect window_bounds() const {
    auto s = snapshot();
    return s.outer.scale(1.f / s.scale);
  }
  Rect inner_window_bounds() const {
    auto s = snapshot();
    return s.client.scale(1.f / s.scale);
  }
  Size content_size() const {
    auto r = inner_window_bounds();
    return {r.w, r.h};
  }
  void set_bounds(Rect logical) const {
    auto current = snapshot();
    if (!current.fullscreen)
      bounds(logical.scale(current.scale));
  }
  WindowControls window_controls() const;
  Decorations window_decorations() const;
  void set_native_titlebar_visibility(bool visible) const { titlebar(visible); }
  bool set_background_appearance(Backdrop effect) const { return backdrop(effect); }
  Backdrop background_appearance() const { return backdrop().value_or(Backdrop::none); }
  bool is_subpixel_rendering_supported() const { return supports_subpixel(); }
  bool can_start_external_drag() const { return can_drag_files(); }
  GpuSpecs gpu_specs() const { return gpu(); }
  Rect client_inset() const;
  void set_client_inset(std::optional<float> logical) const;
  bool visibility() const { return is_visible(); }
  void remove_window() const { close(); }
  void request_animation_frame() const { schedule_frame(); }
  std::string window_title() const { return snapshot().title; }
  void toggle_fullscreen() const { fullscreen(!is_fullscreen()); }
  void minimize() const { show(Show::minimize); }
  void zoom() const { show(is_maximized() ? Show::restore : Show::maximize); }
  bool is_minimizable() const;
  bool is_resizable() const;
  void play_system_bell() const;
  std::optional<std::chrono::duration<double>> refresh_interval() const;
  void title(std::string_view) const;
  void bounds(Rect) const;
  void resize(int width, int height) const;
  void show(Show) const;
  bool activate() const;
  bool accessibility_has_focus() const;
  void attention() const;
  void request_attention() const { attention(); }
  WindowState native_window_state() const { return snapshot(); }
  void restore_native_window_state(const WindowState& saved) const {
    if (snapshot().fullscreen)
      fullscreen(false);
    show(Show::restore);
    bounds(saved.outer);
    if (saved.maximized)
      show(Show::maximize);
    if (saved.fullscreen)
      fullscreen(true);
    if (saved.minimized)
      show(Show::minimize);
    if (!saved.visible)
      show(Show::hide);
  }
  Rect visual_viewport_bounds() const { return inner_window_bounds(); }
  void titlebar_double_click() const { zoom(); }
  void schedule_frame(FrameRequest request = {FrameSource::application, false}) const;
  FrameRequest consume_request() const;
  using Observer = std::function<void(WindowChange)>;
  std::shared_ptr<Observer> observe(WindowChange, Observer) const;
  void notify(WindowChange) const;
  using Observation = std::vector<std::shared_ptr<Observer>>;
  Observation observe_changes(std::initializer_list<WindowChange> changes, Observer fn) const {
    Observation result;
    for (auto change : changes)
      result.push_back(observe(change, fn));
    return result;
  }
  Observation on_visibility_change(Observer fn) const {
    return observe_changes({WindowChange::shown, WindowChange::hidden}, std::move(fn));
  }
  Observation on_active_status_change(Observer fn) const {
    return observe_changes({WindowChange::activated, WindowChange::deactivated}, std::move(fn));
  }
  Observation on_appearance_changed(Observer fn) const {
    return observe_changes({WindowChange::appearance}, std::move(fn));
  }
  Observation on_display_changed(Observer fn) const { return observe_changes({WindowChange::display}, std::move(fn)); }
  Observation on_resize(Observer fn) const {
    return observe_changes({WindowChange::resized, WindowChange::scale}, std::move(fn));
  }
  Observation on_moved(Observer fn) const { return observe_changes({WindowChange::moved}, std::move(fn)); }
  Observation observe_window_activation(Observer fn) const { return on_active_status_change(std::move(fn)); }
  Observation observe_window_appearance(Observer fn) const { return on_appearance_changed(std::move(fn)); }
  Observation observe_window_display(Observer fn) const { return on_display_changed(std::move(fn)); }
  Observation observe_window_visibility(Observer fn) const { return on_visibility_change(std::move(fn)); }
  Observation on_hover_status_change(Observer fn) const {
    return observe_changes({WindowChange::hover, WindowChange::leave}, std::move(fn));
  }
  Observation observe_window_bounds(Observer fn) const {
    return observe_changes({WindowChange::moved, WindowChange::resized, WindowChange::scale}, std::move(fn));
  }
  SpriteAtlas& sprite_atlas() const;
  PlatformDebug debug_state(App&) const;
  void post_menu(unsigned id) const;
  void position_child(void* child, Rect bounds, bool visible = true) const;
  // A solid native surface. Takes over client painting of a blank child.
  void child_background(void* child, uint32_t rgb) const;
  bool sync_child_focus(void* child, Window&, const FocusHandle&) const;
  bool update_ime_position(Rect caret) const;
  bool supports_subpixel() const;
  std::function<bool()> frame_waker(App&) const;
  using InputHandler = std::function<bool(const Event&)>;
  void set_input_handler(InputHandler) const;
  InputHandler take_input_handler() const;
  bool filter_input(const Event&) const;
  using CloseCheck = std::function<bool()>;
  using CloseHandler = std::function<void()>;
  using FrameHandler = std::function<void(FrameRequest)>;
  std::shared_ptr<InputHandler> on_input(InputHandler) const;
  std::shared_ptr<CloseCheck> on_should_close(CloseCheck) const;
  std::shared_ptr<CloseCheck> on_window_should_close(CloseCheck fn) const { return on_should_close(std::move(fn)); }
  std::shared_ptr<CloseHandler> on_close(CloseHandler) const;
  std::shared_ptr<FrameHandler> on_request_frame(FrameHandler) const;
  bool should_close() const;
  void notify_closed() const;
  void prepare_frame(FrameRequest) const;
  bool can_drag_files() const;
  Rect client_insets() const;  // left, top, right, bottom in device pixels
  void close() const;
  void fullscreen(bool) const;
  bool backdrop(Backdrop) const;
  std::optional<Backdrop> backdrop() const;
  void titlebar(bool) const;
  bool dark_titlebar(bool) const;
  void begin_move() const;
  void start_window_move() const { begin_move(); }
  void show_window_menu(int x, int y) const { system_menu(x, y); }
  bool start_external_drag(std::span<const std::string> paths) const { return drag_files(paths); }
  void begin_resize(ResizeEdge) const;
  void system_menu(int x, int y) const;
  bool prompt(std::string_view title, std::string_view message, bool warning = false) const;
  std::vector<std::string> paths(const PathOptions&) const;
  void clipboard(const ClipboardData&) const;
  ClipboardData clipboard(bool includeImages = true) const;
  std::future<ClipboardData> read_clipboard_async(App&, bool includeImages = true) const;
  ClipboardData read_clipboard(ClipboardKind kind = ClipboardKind::standard, bool images = true) const {
    if (kind != ClipboardKind::standard)
      throw std::invalid_argument("clipboard kind");
    return clipboard(images);
  }
  void write_clipboard(ClipboardKind kind, const ClipboardData& data) const {
    if (kind != ClipboardKind::standard)
      throw std::invalid_argument("clipboard kind");
    clipboard(data);
  }
  std::future<ClipboardData> read_clipboard_async(App& app, ClipboardKind kind, bool images = true) const {
    if (kind != ClipboardKind::standard)
      throw std::invalid_argument("clipboard kind");
    return read_clipboard_async(app, images);
  }
  void hide_cursor_until_move() const;
  bool cursor_hidden() const;
  void cursor_moved() const;
  std::vector<MenuItem> menu() const;
  void install_menu(const std::vector<MenuItem>&) const;
  bool drag_files(std::span<const std::string>) const;
};
#ifdef GPUI_HAS_WINDOWS
std::vector<unsigned char> fetch_image(std::string_view httpsUrl, std::stop_token stop = {});
// Explicit loopback-only transport for local image providers. Remote URLs stay
// HTTPS-only.
std::vector<unsigned char> fetch_local_image(uint16_t port, std::stop_token stop = {});
PlatformInfo windows_info();
std::vector<uintptr_t> windows_stack();
std::string auxiliary_path(std::string_view filename);
void launch_replacement(const std::string& executable, const std::vector<std::string>& arguments);
std::string key_name(unsigned key);
bool cursor_visible();
void set_cursor(Cursor);
bool open_url(std::string_view url);
bool reveal_path(std::string_view absolutePath);
bool open_document(std::string_view absolutePath);
void recent_document(std::string_view absolutePath);
void set_app_identity(std::string_view appId);
void update_jump_list(std::string_view appId, std::span<const MenuItem> tasks, bool includeRecent = true);
std::optional<unsigned> jump_action(std::string_view argument);
void relaunch();
void deliver_activation(View&, std::span<const std::string> urls);
std::string fallback_family(char32_t point, std::span<const std::string> choices);
void prewarm_fonts(std::span<const std::string> families, float size);
enum class GenericFont { sans, serif, monospace, emoji };
std::string generic_font(GenericFont);
void system_bell();
class TimerResolution {
  unsigned period;

 public:
  explicit TimerResolution(unsigned milliseconds = 1);
  TimerResolution(const TimerResolution&) = delete;
  TimerResolution& operator=(const TimerResolution&) = delete;
  TimerResolution(TimerResolution&&) = delete;
  TimerResolution& operator=(TimerResolution&&) = delete;
  ~TimerResolution();
};
class IdleGuard {
  struct State;
  std::unique_ptr<State> state;

 public:
  explicit IdleGuard(std::string_view reason);
  ~IdleGuard();
  IdleGuard(IdleGuard&&) = delete;
  IdleGuard& operator=(IdleGuard&&) = delete;
  IdleGuard(const IdleGuard&) = delete;
  IdleGuard& operator=(const IdleGuard&) = delete;
};
class CredentialStore {
  std::string prefix;

 public:
  explicit CredentialStore(std::string appId);
  bool write(std::string_view account, std::span<const unsigned char> secret, bool replace = true) const;
  std::optional<std::vector<unsigned char>> read(std::string_view account) const;
  bool erase(std::string_view account) const;
};
struct FontMetrics {
  float ascent, descent, lineGap, underline, underlineThickness;
  float capHeight = 0, xHeight = 0;
  unsigned unitsPerEm = 0;
  Rect box{};
  Rect bounding_box() const { return box; }
  float line_gap() const { return lineGap; }
  float underline_position() const { return underline; }
  float underline_thickness() const { return underlineThickness; }
  float baseline_offset(float lineHeight) const { return (lineHeight - ascent - descent) / 2 + ascent; }
};
struct Glyph {
  uint16_t index;
  float advance;
  Rect ink;
  Bitmap coverage;
};
enum class FallbackClass { any, monospace, proportional };
struct FontFaceInfo {
  static FontFaceInfo from_font_data(std::span<const unsigned char> bytes, unsigned face = 0);
  FallbackClass fallback_class() const { return monospaced ? FallbackClass::monospace : FallbackClass::proportional; }
  std::string family;
  unsigned weight;
  bool italic, monospaced, color, bitmap, colr;
};
class WindowsFont {
  struct State;
  std::shared_ptr<State> state;

 public:
  explicit WindowsFont(std::string_view family, unsigned weight = fontDefaults::normalWeight, bool italic = false);
  explicit WindowsFont(std::span<const unsigned char> data, unsigned faceIndex = 0);
  unsigned face_index() const;
  static std::vector<std::string> families(bool typographic = true);
  // Borrowed IDWriteFontCollection. The WindowsFont owns the loader.
  void* native_collection() const;
  FontMetrics metrics(float size) const;
  bool is_color_glyph(uint16_t glyph) const;
  Glyph glyph(char32_t point, float size, bool raster = true) const;
  float ascent(float size) const { return metrics(size).ascent; }
  float descent(float size) const { return metrics(size).descent; }
  float cap_height(float size) const { return metrics(size).capHeight; }
  float x_height(float size) const { return metrics(size).xHeight; }
  unsigned units_per_em() const { return metrics(1).unitsPerEm; }
  float baseline_offset(float size, float height) const { return metrics(size).baseline_offset(height); }
  float advance(char32_t scalar, float size) const { return glyph(scalar, size, false).advance; }
  float em_width(float size) const { return typographic_bounds(U'm', size).w; }
  float ch_width(float size) const { return typographic_bounds(U'0', size).w; }
  float em_advance(float size) const { return advance(U'm', size); }
  float ch_advance(float size) const { return advance(U'0', size); }
  Rect typographic_bounds(char32_t scalar, float size) const { return glyph(scalar, size, false).ink; }
  std::vector<unsigned char> data() const;
  std::string family() const;
  FontFaceInfo info() const;
  void missing(std::function<void(char32_t)>) const;
  bool color_glyph(char32_t point, unsigned pixels = fontDefaults::probePixels) const;
  std::shared_ptr<std::function<void(char32_t)>> observe_missing(std::function<void(char32_t)>) const;
};
struct FontId {
  size_t index;
  bool operator==(const FontId&) const = default;
};

// A catalog owns the faces it returns. IDs are local to a single catalog.
class FontCatalog {
  std::map<std::vector<std::string>, size_t> familyIds;
  std::map<std::tuple<std::string, unsigned, bool>, FontId> descriptors;
  std::vector<WindowsFont> faces;
  using MissingHandler = std::function<void(char32_t)>;
  struct Observers {
    detail::CallbackList<void(char32_t)> callbacks;
    std::shared_ptr<MissingHandler> sink;
  };
  std::shared_ptr<Observers> observers = std::make_shared<Observers>();
  std::vector<std::shared_ptr<MissingHandler>> subscriptions;
  void observe_face() {
    subscriptions.push_back(faces.back().observe_missing([weak = std::weak_ptr(observers)](char32_t cp) {
      if (auto state = weak.lock())
        state->callbacks.emit(cp);
    }));
  }

 public:
  auto on_missing_glyphs(MissingHandler fn) { return observers->callbacks.subscribe(std::move(fn)); }
  void set_missing_glyph_sink(MissingHandler fn) { observers->sink = fn ? on_missing_glyphs(std::move(fn)) : nullptr; }
  std::optional<FontId> fallback_font(FontId base, char32_t point, std::span<const FontId> excluded = {});
  size_t family_id(std::vector<std::string> names) {
    if (names.empty())
      throw std::invalid_argument("empty family");
    return familyIds.try_emplace(std::move(names), familyIds.size()).first->second;
  }
  FontId resolve(std::string family, unsigned weight = fontDefaults::normalWeight, bool italic = false);
  FontId add_font(std::span<const unsigned char> bytes, unsigned index = 0);
  std::vector<FontId> add_fonts(std::span<const std::vector<unsigned char>> fonts);
  static auto all_font_names() { return WindowsFont::families(); }
  FontId resolve_font(std::string family, unsigned weight = fontDefaults::normalWeight, bool italic = false) {
    return resolve(std::move(family), weight, italic);
  }
  WindowsFont get_font_for_id(FontId id) const { return get(id); }
  WindowsFont get(FontId id) const { return faces.at(id.index); }
  size_t size() const { return faces.size(); }
  std::optional<FontId> fallback(char32_t point,
                                 std::span<const std::string> choices,
                                 FallbackClass spacing = FallbackClass::any);
  void prewarm(std::span<const std::string>, float size);
};
#endif
}  // namespace gpui
