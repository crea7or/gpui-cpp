#include "../common/window_state.h"
#include <gpui/image_frames.h>
#include <gpui/platform.h>

namespace gpui {
namespace {
[[noreturn]] void unavailable() {
  throw std::logic_error("native service unavailable on recording backend");
}
}  // namespace
DesktopWindow::DesktopWindow(void* handle, std::weak_ptr<int> lifetime, std::function<GpuSpecs()> adapter)
    : state(std::make_shared<State>()) {
  if (handle || !adapter)
    throw std::invalid_argument("recording window");
  state->lifetime = std::move(lifetime);
  state->adapter = std::move(adapter);
  state->snapshot.scale = 1;
}
bool DesktopWindow::valid() const {
  return state && state->owner == std::this_thread::get_id() && !state->lifetime.expired();
}
void* DesktopWindow::native_handle() const {
  if (!valid())
    throw std::logic_error("detached or foreign window");
  return nullptr;
}
GpuSpecs DesktopWindow::gpu() const {
  native_handle();
  return state->adapter();
}
WindowState DesktopWindow::snapshot() const {
  native_handle();
  return state->snapshot;
}
bool DesktopWindow::appearance() const {
  native_handle();
  return false;
}
WindowControls DesktopWindow::window_controls() const {
  native_handle();
  return {true, true, true, false};
}
Decorations DesktopWindow::window_decorations() const {
  native_handle();
  return state->decorated ? Decorations::system : Decorations::client;
}
void DesktopWindow::titlebar(bool on) const {
  native_handle();
  state->decorated = on;
}
void DesktopWindow::title(std::string_view value) const {
  native_handle();
  state->snapshot.title = value;
}
void DesktopWindow::bounds(Rect box) const {
  native_handle();
  if (!(box.w > 0 && box.h > 0) || !std::isfinite(box.x) || !std::isfinite(box.y) || !std::isfinite(box.w) ||
      !std::isfinite(box.h))
    throw std::invalid_argument("bounds");
  auto old = state->snapshot.outer;
  state->snapshot.outer = state->snapshot.client = box;
  schedule_frame({FrameSource::resize, true});
  if (old.x != box.x || old.y != box.y)
    notify(WindowChange::moved);
  if (old.w != box.w || old.h != box.h)
    notify(WindowChange::resized);
}
void DesktopWindow::resize(int width, int height) const {
  auto box = snapshot().outer;
  bounds({box.x, box.y, float(width), float(height)});
}
void DesktopWindow::show(Show mode) const {
  native_handle();
  auto& s = state->snapshot;
  auto visible = is_visible();
  if (mode == Show::maximize && !s.maximized && !s.fullscreen)
    state->restored = s.outer;
  bool restore = mode == Show::restore && s.maximized;
  s.visible = mode != Show::hide;
  s.minimized = mode == Show::minimize;
  if (mode == Show::maximize || mode == Show::restore)
    s.maximized = mode == Show::maximize;
  if (mode == Show::maximize)
    bounds(primary_display().work);
  if (restore)
    bounds(state->restored);
  if (visible != is_visible())
    notify(is_visible() ? WindowChange::shown : WindowChange::hidden);
  schedule_frame();
}
bool DesktopWindow::activate() const {
  show(Show::show);
  if (!std::exchange(state->snapshot.active, true))
    notify(WindowChange::activated);
  return true;
}
void DesktopWindow::fullscreen(bool value) const {
  native_handle();
  if (state->snapshot.fullscreen == value)
    return;
  if (value)
    state->fullscreenRestore = state->snapshot.outer;
  state->snapshot.fullscreen = value;
  bounds(value ? primary_display().bounds : state->fullscreenRestore);
}
void DesktopWindow::schedule_frame(FrameRequest r) const {
  native_handle();
  r.force |= state->request.force;
  state->request = r;
  state->pending = true;
}
void DesktopWindow::close() const {
  native_handle();
  state->closing = true;
}
void DesktopWindow::clipboard(const ClipboardData& value) const {
  native_handle();
  *state->board = value;
}
ClipboardData DesktopWindow::clipboard(bool images) const {
  native_handle();
  auto copy = *state->board;
  if (!images)
    copy.image.reset();
  return copy;
}
std::future<ClipboardData> DesktopWindow::read_clipboard_async(App& a, bool images) const {
  a.check();
  std::promise<ClipboardData> p;
  p.set_value(clipboard(images));
  return p.get_future();
}
void DesktopWindow::install_menu(const std::vector<MenuItem>& items) const {
  native_handle();
  state->entries = items;
}
std::vector<MenuItem> DesktopWindow::menu() const {
  native_handle();
  return state->entries;
}
bool DesktopWindow::cursor_hidden() const {
  native_handle();
  return state->hidden;
}
void DesktopWindow::hide_cursor_until_move() const {
  native_handle();
  state->hidden = true;
}
void DesktopWindow::cursor_moved() const {
  native_handle();
  state->hidden = false;
}
bool DesktopWindow::is_minimizable() const {
  return valid();
}
bool DesktopWindow::is_resizable() const {
  return valid();
}
bool DesktopWindow::supports_subpixel() const {
  return false;
}
bool DesktopWindow::accessibility_has_focus() const {
  return false;
}
bool DesktopWindow::can_drag_files() const {
  return false;
}
bool DesktopWindow::drag_files(std::span<const std::string>) const {
  return false;
}
bool DesktopWindow::backdrop(Backdrop effect) const {
  return effect == Backdrop::none;
}
std::optional<Backdrop> DesktopWindow::backdrop() const {
  return Backdrop::none;
}
bool DesktopWindow::dark_titlebar(bool) const {
  return false;
}
bool DesktopWindow::sync_child_focus(void*, Window&, const FocusHandle&) const {
  return false;
}
bool DesktopWindow::update_ime_position(Rect) const {
  return false;
}
void DesktopWindow::play_system_bell() const {
  unavailable();
}
void DesktopWindow::attention() const {
  unavailable();
}
void DesktopWindow::post_menu(unsigned) const {
  unavailable();
}
void DesktopWindow::begin_move() const {
  unavailable();
}
void DesktopWindow::begin_resize(ResizeEdge) const {
  unavailable();
}
void DesktopWindow::system_menu(int, int) const {
  unavailable();
}
void DesktopWindow::position_child(void*, Rect, bool) const {
  unavailable();
}
void DesktopWindow::child_background(void*, uint32_t) const {
  unavailable();
}
bool DesktopWindow::prompt(std::string_view, std::string_view, bool) const {
  unavailable();
}
std::vector<std::string> DesktopWindow::paths(const PathOptions&) const {
  unavailable();
}
std::optional<std::chrono::duration<double>> DesktopWindow::refresh_interval() const {
  return {};
}
void DesktopWindow::set_client_inset(std::optional<float> px) const {
  native_handle();
  if (px && (!std::isfinite(*px) || *px < 0))
    throw std::invalid_argument("inset");
  state->clientInset = px;
}
Rect DesktopWindow::client_insets() const {
  native_handle();
  auto n = state->clientInset.value_or(0);
  return {n, n, n, n};
}
Rect DesktopWindow::client_inset() const {
  return client_insets();
}
TextRenderingMode recommended_rendering_mode() {
  return TextRenderingMode::grayscale;
}
KeyboardLayout KeyboardLayout::current() {
  return {0};
}
unsigned KeyboardLayout::remap(unsigned key, KeyboardLayout) const {
  return key;
}
std::string KeyboardLayout::translate(unsigned key, bool shift, bool ctrl, bool alt) const {
  if (ctrl || alt || key < 32 || key > 126)
    return {};
  if (!shift && key >= 'A' && key <= 'Z')
    key += 'a' - 'A';
  return std::string(1, char(key));
}
Bitmap decode_platform_image(std::span<const unsigned char>, std::stop_token, DecodeLimits) {
  unavailable();
}
bool ImageDecoder::supports_webp() const {
  return extensions.contains("image/webp");
}
Bitmap decode_png(std::span<const unsigned char>) {
  unavailable();
}
Bitmap decode_png(std::span<const unsigned char>, std::stop_token stop, std::function<void(unsigned, unsigned)>) {
  if (stop.stop_requested())
    return {};
  unavailable();
}
std::vector<ImageFrame> decode_gif(std::span<const unsigned char>) {
  unavailable();
}
std::vector<unsigned char> png_bytes(const Image&) {
  unavailable();
}
Bitmap rasterize_svg(std::string_view, unsigned, unsigned) {
  unavailable();
}
Bitmap rasterize_path(std::span<const PathCommand>, unsigned, unsigned, uint32_t, float) {
  unavailable();
}
}  // namespace gpui
