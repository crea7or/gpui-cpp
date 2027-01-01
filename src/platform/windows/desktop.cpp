#include <array>
#include <bit>
#define NOMINMAX
#include <windows.h>

// The following Windows SDK headers depend on windows.h.
#include <commctrl.h>
#include <dwmapi.h>
#include <gpui/clipboard.h>
#include <gpui/desktop.h>
#include <gpui/graphics.h>
#include <gpui/http.h>
#include <gpui/image_request.h>
#include <gpui/windows_application.h>
#include <gpui/windows_input.h>
#include <imm.h>
#include <propkey.h>
#include <propvarutil.h>
#include <shellapi.h>
#include <shlobj.h>
#include <timeapi.h>
#include <wincred.h>
#include <windowsx.h>
#include <winhttp.h>
#include <wrl/client.h>

#include <cctype>
#include <charconv>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <set>
#include <stop_token>

#include "windows_services.h"
#include "../common/window_state.h"
#include "unicode.h"
using Microsoft::WRL::ComPtr;
namespace gpui {
namespace desktopLimits {
inline constexpr auto maxCoordinate = 1e7;
inline constexpr auto pressedMask = 128;
inline constexpr auto maxBorder = 32;

inline constexpr auto readChunkBytes = 16384;
inline constexpr auto lastShellError = 32;
inline constexpr auto clipboardFiles = 4096;
inline constexpr auto clipboardTextUnits = 16777216;
inline constexpr auto maxPathUnits = 32767;
inline constexpr auto dibBitCount = 32;
inline constexpr auto dibRed = 0xff0000;
inline constexpr auto dibGreen = 0xff00;
inline constexpr auto dibAlpha = 0xff000000;
}  // namespace desktopLimits
namespace {
void require(bool value, const char* action) {
  if (!value)
    throw std::runtime_error(action);
}
std::wstring wide(std::string_view input) {
  if (input.empty())
    return {};
  if (input.size() > INT_MAX || input.find('\0') != input.npos)
    throw std::invalid_argument("invalid string");
  return win_unicode::wide(input);
}
std::string utf8(std::wstring_view s) {
  try {
    return win_unicode::utf8(s);
  } catch (const std::invalid_argument&) {
    throw std::runtime_error("UTF-16");
  }
}
Rect rect(RECT r) {
  return {float(r.left), float(r.top), float(r.right - r.left), float(r.bottom - r.top)};
}
void decorate(HWND h, LONG_PTR style) {
  SetLastError(0);
  if (!SetWindowLongPtrW(h, GWL_STYLE, style) && GetLastError())
    throw std::runtime_error("window style");
  require(SetWindowPos(
              h, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER) != 0,
          "frame change");
}
DWORD setting(const wchar_t* path, const wchar_t* key, DWORD fallback) {
  DWORD result = 0, size = sizeof(result);
  return RegGetValueW(HKEY_CURRENT_USER, path, key, RRF_RT_REG_DWORD, nullptr, &result, &size) == ERROR_SUCCESS
             ? result
             : fallback;
}
std::wstring absolute(std::string_view path) {
  auto p = wide(path);
  if (!std::filesystem::path(p).is_absolute())
    throw std::invalid_argument("absolute path required");
  return p;
}
constexpr unsigned firstReservedMenuId = 0x6000;
constexpr int pressedKeyBit = 0x8000;
struct Menu {
  Menu(const Menu&) = delete;
  Menu& operator=(const Menu&) = delete;
  Menu(Menu&&) = delete;
  Menu& operator=(Menu&&) = delete;
  HMENU h;
  explicit Menu(HMENU value) : h(value) {}
  ~Menu() {
    if (h)
      DestroyMenu(h);
  }
  HMENU detach() { return std::exchange(h, nullptr); }
};
void fillMenu(HMENU h, const std::vector<MenuItem>& items, std::set<unsigned>& ids) {
  for (const auto& item : items) {
    UINT flags = (item.enabled ? MF_ENABLED : MF_GRAYED) | (item.checked ? MF_CHECKED : MF_UNCHECKED);
    if (!item.children.empty()) {
      Menu sub{CreatePopupMenu()};
      require(sub.h != nullptr, "submenu");
      fillMenu(sub.h, item.children, ids);
      require(AppendMenuW(h, flags | MF_POPUP, reinterpret_cast<UINT_PTR>(sub.h), wide(item.title).c_str()) != 0,
              "submenu item");
      sub.detach();
    } else {
      if (item.title.empty()) {
        require(AppendMenuW(h, MF_SEPARATOR, 0, nullptr) != 0, "menu separator");
        continue;
      }
      if (!item.id || item.id >= firstReservedMenuId || !ids.insert(item.id).second)
        throw std::invalid_argument("invalid command id");
      require(AppendMenuW(h, flags, item.id, wide(item.title).c_str()) != 0, "menu item");
    }
  }
}
}  // namespace
DesktopWindow::DesktopWindow(void* h, std::weak_ptr<int> life, std::function<GpuSpecs()> adapter)
    : state(std::make_shared<State>()) {
  state->window = static_cast<HWND>(h);
  state->lifetime = std::move(life);
  state->adapter = std::move(adapter);
}
bool DesktopWindow::supports_subpixel() const {
  return valid();
}
bool DesktopWindow::valid() const {
  return state && !state->lifetime.expired() && std::this_thread::get_id() == state->owner && IsWindow(state->window);
}
void* DesktopWindow::native_handle() const {
  if (!valid())
    throw std::logic_error("detached or foreign window");
  return state->window;
}
GpuSpecs DesktopWindow::gpu() const {
  native_handle();
  return state->adapter();
}
WindowState DesktopWindow::snapshot() const {
  auto h = static_cast<HWND>(native_handle());
  RECT outer{}, client{};
  GetWindowRect(h, &outer);
  GetClientRect(h, &client);
  POINT p{};
  GetCursorPos(&p);
  bool hovered = WindowFromPoint(p) == h || IsChild(h, WindowFromPoint(p));
  ScreenToClient(h, &p);
  std::wstring name(GetWindowTextLengthW(h) + 1, 0);
  name.resize(GetWindowTextW(h, name.data(), int(name.size())));
  auto pressed = [](int key) {
    return (GetKeyState(key) & pressedKeyBit) != 0;
  };
  return {rect(outer),
          rect(client),
          static_cast<float>(GetDpiForWindow(h)) / float(USER_DEFAULT_SCREEN_DPI),
          reinterpret_cast<uintptr_t>(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST)),
          float(p.x),
          float(p.y),
          GetActiveWindow() == h,
          bool(IsWindowVisible(h)),
          bool(IsIconic(h)),
          bool(IsZoomed(h)),
          hovered,
          pressed(VK_CONTROL),
          pressed(VK_SHIFT),
          pressed(VK_MENU),
          bool(GetKeyState(VK_CAPITAL) & 1),
          state->fullscreen,
          utf8(name)};
}
void DesktopWindow::title(std::string_view text) const {
  auto h = static_cast<HWND>(native_handle());
  require(SetWindowTextW(h, wide(text).c_str()) != 0, "set title");
  InvalidateRect(h, nullptr, FALSE);
}
WindowControls DesktopWindow::window_controls() const {
  auto handle = static_cast<HWND>(native_handle());
  auto style = state->fullscreen ? state->style : GetWindowLongPtrW(handle, GWL_STYLE);
  return {!(style & WS_CHILD), bool(style & WS_MAXIMIZEBOX), bool(style & WS_MINIMIZEBOX), bool(style & WS_SYSMENU)};
}
Decorations DesktopWindow::window_decorations() const {
  auto style = GetWindowLongPtrW(static_cast<HWND>(native_handle()), GWL_STYLE);
  return (style & WS_CAPTION) == WS_CAPTION ? Decorations::system : Decorations::client;
}
bool DesktopWindow::is_minimizable() const {
  return (GetWindowLongPtrW(static_cast<HWND>(native_handle()), GWL_STYLE) & WS_MINIMIZEBOX) != 0;
}
bool DesktopWindow::is_resizable() const {
  return (GetWindowLongPtrW(static_cast<HWND>(native_handle()), GWL_STYLE) & WS_THICKFRAME) != 0;
}
void DesktopWindow::play_system_bell() const {
  native_handle();
  system_bell();
}
std::optional<std::chrono::duration<double>> DesktopWindow::refresh_interval() const {
  auto monitor = display();
  for (auto& item : windows_displays())
    if (item.id == monitor)
      return gpui::refresh_interval(item.refreshHz);
  return {};
}
void DesktopWindow::bounds(Rect r) const {
  if (!(r.w >= 1 && r.h >= 1 && r.w <= desktopLimits::maxCoordinate && r.h <= desktopLimits::maxCoordinate &&
        std::abs(r.x) <= desktopLimits::maxCoordinate && std::abs(r.y) <= desktopLimits::maxCoordinate))
    throw std::invalid_argument("window rectangle");
  require(SetWindowPos(static_cast<HWND>(native_handle()),
                       nullptr,
                       int(r.x),
                       int(r.y),
                       int(r.w),
                       int(r.h),
                       SWP_NOACTIVATE | SWP_NOZORDER) != 0,
          "set bounds");
}
void DesktopWindow::resize(int w, int h) const {
  auto r = snapshot().outer;
  r.w = float(w);
  r.h = float(h);
  bounds(r);
}
void DesktopWindow::show(Show command) const {
  int mode = SW_SHOW;
  switch (command) {
    case Show::hide:
      mode = SW_HIDE;
      break;
    case Show::minimize:
      mode = SW_MINIMIZE;
      break;
    case Show::maximize:
      mode = SW_MAXIMIZE;
      break;
    case Show::restore:
      mode = SW_RESTORE;
      break;
    default:
      break;
  }
  ShowWindow(static_cast<HWND>(native_handle()), mode);
  if (valid() && (command == Show::show || command == Show::restore))
    schedule_frame();
}
bool DesktopWindow::activate() const {
  return SetForegroundWindow(static_cast<HWND>(native_handle())) != 0;
}
void DesktopWindow::attention() const {
  FLASHWINFO info{sizeof(info), static_cast<HWND>(native_handle()), FLASHW_TRAY, 3, 0};
  FlashWindowEx(&info);
}
bool DesktopWindow::can_drag_files() const {
  if (!valid())
    return false;
  APTTYPE type{};
  APTTYPEQUALIFIER qualifier{};
  return SUCCEEDED(CoGetApartmentType(&type, &qualifier)) && (type == APTTYPE_STA || type == APTTYPE_MAINSTA);
}
void DesktopWindow::set_client_inset(std::optional<float> value) const {
  native_handle();
  if (value && (!std::isfinite(*value) || *value < 0))
    throw std::invalid_argument("client inset");
  state->clientInset = value;
}
Rect DesktopWindow::client_inset() const {
  native_handle();
  if (auto inset = state->clientInset)
    return {*inset, *inset, *inset, *inset};
  return client_insets().scale(1.f / scale_factor());
}
Rect DesktopWindow::client_insets() const {
  auto h = static_cast<HWND>(native_handle());
  RECT client{}, outer{};
  POINT origin{};
  require(GetClientRect(h, &client) && GetWindowRect(h, &outer) && ClientToScreen(h, &origin), "window insets");
  return {float(origin.x - outer.left),
          float(origin.y - outer.top),
          float(outer.right - origin.x - client.right),
          float(outer.bottom - origin.y - client.bottom)};
}
KeyboardLayout KeyboardLayout::current() {
  return {reinterpret_cast<uintptr_t>(GetKeyboardLayout(0))};
}
unsigned KeyboardLayout::remap(unsigned key, KeyboardLayout target) const {
  auto scan = MapVirtualKeyExW(key, MAPVK_VK_TO_VSC_EX, reinterpret_cast<HKL>(handle));
  return scan ? MapVirtualKeyExW(scan, MAPVK_VSC_TO_VK_EX, reinterpret_cast<HKL>(target.handle)) : 0;
}
std::string KeyboardLayout::translate(unsigned key, bool shift, bool ctrl, bool alt) const {
  if (key > 255)
    throw std::invalid_argument("virtual key");
  auto layout = reinterpret_cast<HKL>(handle);
  std::array<BYTE, 256> keys{};
  keys[VK_SHIFT] = shift ? desktopLimits::pressedMask : 0;
  keys[VK_CONTROL] = ctrl ? desktopLimits::pressedMask : 0;
  keys[VK_MENU] = alt ? desktopLimits::pressedMask : 0;
  std::array<wchar_t, 16> buf{};
  int count = ToUnicodeEx(
      key, MapVirtualKeyExW(key, MAPVK_VK_TO_VSC, layout), keys.data(), buf.data(), int(buf.size()), 4, layout);
  return count > 0 ? utf8(std::wstring_view(buf.data(), size_t(count))) : std::string{};
}
void DesktopWindow::position_child(void* child, Rect r, bool visible) const {
  auto parent = static_cast<HWND>(native_handle());
  auto h = static_cast<HWND>(child);
  if (!h || GetParent(h) != parent || !(GetWindowLongPtrW(h, GWL_STYLE) & WS_CHILD) ||
      GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId() || !(r.w >= 0 && r.h >= 0))
    throw std::invalid_argument("expected a child HWND on the UI thread");
  double factor = GetDpiForWindow(parent) / double(USER_DEFAULT_SCREEN_DPI);
  auto px = [&](float n) {
    auto v = std::round(n * factor);
    if (!(v >= INT_MIN && v <= INT_MAX))
      throw std::invalid_argument("child geometry");
    return int(v);
  };
  require(SetWindowPos(h,
                       nullptr,
                       px(r.x),
                       px(r.y),
                       px(r.w),
                       px(r.h),
                       SWP_NOZORDER | SWP_NOACTIVATE | (visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW)) != 0,
          "child placement");
}
bool DesktopWindow::accessibility_has_focus() const {
  return SendMessageW(static_cast<HWND>(native_handle()), services::queryAccessibilityFocus, 0, 0) == 1;
}
bool DesktopWindow::sync_child_focus(void* child, Window& model, const FocusHandle& handle) const {
  auto h = static_cast<HWND>(child);
  auto focused = GetFocus();
  if (!h || !focused || !IsChild(static_cast<HWND>(native_handle()), h) || (h != focused && !IsChild(h, focused)))
    return false;
  return model.request_focus(handle);
}
bool DesktopWindow::update_ime_position(Rect caret) const {
  auto host = static_cast<HWND>(native_handle());
  auto target = GetFocus();
  if (target != host && !IsChild(host, target))
    return false;
  auto dpi = GetDpiForWindow(host) / double(USER_DEFAULT_SCREEN_DPI);
  double x = caret.x * dpi, y = (caret.y + caret.h) * dpi;
  if (!(x >= INT_MIN && x <= INT_MAX && y >= INT_MIN && y <= INT_MAX))
    throw std::invalid_argument("IME point");
  POINT point{LONG(x), LONG(y)};
  MapWindowPoints(host, target, &point, 1);
  auto context = ImmGetContext(target);
  if (!context)
    return false;
  CANDIDATEFORM form{0, CFS_CANDIDATEPOS, point, {}};
  auto ok = ImmSetCandidateWindow(context, &form);
  ImmReleaseContext(target, context);
  return ok != FALSE;
}
void DesktopWindow::post_menu(unsigned id) const {
  if (!id || id >= firstReservedMenuId)
    throw std::invalid_argument("menu command");
  require(PostMessageW(static_cast<HWND>(native_handle()), WM_COMMAND, id, 0) != 0, "post menu");
}
void DesktopWindow::schedule_frame(FrameRequest request) const {
  native_handle();
  request.force = request.force || state->request.force;
  state->request = request;
  InvalidateRect(static_cast<HWND>(native_handle()), nullptr, FALSE);
}
void DesktopWindow::close() const {
  require(PostMessageW(static_cast<HWND>(native_handle()), WM_CLOSE, 0, 0) != 0, "close");
}
void DesktopWindow::fullscreen(bool on) const {
  auto h = static_cast<HWND>(native_handle());
  if (state->fullscreen == on)
    return;
  if (on) {
    MONITORINFO m{};
    m.cbSize = sizeof(m);
    state->saved.length = sizeof(state->saved);
    require(GetWindowPlacement(h, &state->saved) && GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &m),
            "fullscreen monitor");
    state->style = GetWindowLongPtrW(h, GWL_STYLE);
    decorate(h, state->style & ~LONG_PTR(WS_OVERLAPPEDWINDOW));
    state->fullscreen = true;
    bounds(rect(m.rcMonitor));
  } else {
    decorate(h, state->style);
    state->fullscreen = false;
    require(SetWindowPlacement(h, &state->saved) != 0, "restore placement");
  }
  if (valid())
    schedule_frame({FrameSource::resize, true});
}
bool DesktopWindow::backdrop(Backdrop effect) const {
  DWORD value = static_cast<DWORD>(effect);
  return SUCCEEDED(DwmSetWindowAttribute(static_cast<HWND>(native_handle()), 38, &value, sizeof value));
}
std::optional<Backdrop> DesktopWindow::backdrop() const {
  DWORD value = 0;
  if (FAILED(DwmGetWindowAttribute(static_cast<HWND>(native_handle()), 38, &value, sizeof value)) || value > 4)
    return {};
  return static_cast<Backdrop>(value);
}
bool DesktopWindow::appearance() const {
  BOOL enabled = FALSE;
  if (SUCCEEDED(DwmGetWindowAttribute(static_cast<HWND>(native_handle()), 20, &enabled, sizeof enabled)))
    return enabled != FALSE;
  return windows_info().dark;
}
WindowsKeyboardMapper::WindowsKeyboardMapper() {
  auto layout = GetKeyboardLayout(0);
  for (unsigned vk = 32; vk < 255; ++vk) {
    auto scan = MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC, layout);
    if (!scan)
      continue;
    for (bool shift : {false, true}) {
      BYTE state[256]{};
      state[VK_SHIFT] = shift ? 0x80 : 0;
      wchar_t letters[8]{};
      // Preserve the keyboard's pending dead-key state while querying mappings.
      int count = ToUnicodeEx(vk, scan, state, letters, 8, 4, layout);
      if (count > 0 && count <= 8 && letters[0] >= 32)
        equivalents.emplace(std::make_pair(vk, shift), utf8({letters, size_t(count)}));
    }
  }
}
WindowsKeyboardLayout WindowsKeyboardLayout::current() {
  auto layout = GetKeyboardLayout(0);
  wchar_t language[LOCALE_NAME_MAX_LENGTH]{};
  int n = GetLocaleInfoW(MAKELCID(LOWORD(reinterpret_cast<uintptr_t>(layout)), SORT_DEFAULT),
                         LOCALE_SLOCALIZEDDISPLAYNAME,
                         language,
                         LOCALE_NAME_MAX_LENGTH);
  auto key = windows_info().keyboard;
  return {key, n > 1 ? utf8({language, size_t(n - 1)}) : key, WindowsKeyboardMapper{}};
}
void deliver_activation(View& view, std::span<const std::string> urls) {
  if (urls.empty()) {
    view.reopened();
    return;
  }
  for (auto& url : urls) {
    auto colon = url.find(':');
    if (!colon || colon == url.npos || colon + 1 == url.size() || url.find_first_of(" \t\r\n") != url.npos ||
        url.substr(0, colon).find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-"
                                               ".") != url.npos ||
        !std::isalpha(static_cast<unsigned char>(url.front())))
      throw std::invalid_argument("activation URL");
    wide(url);
  }
  view.open_urls(std::vector<std::string>(urls.begin(), urls.end()));
}
namespace {
LRESULT CALLBACK frame_inset(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
  if (msg == WM_NCDESTROY)
    RemoveWindowSubclass(h, frame_inset, id);
  if (msg != WM_NCCALCSIZE || !l || IsZoomed(h) || !(GetWindowLongPtrW(h, GWL_STYLE) & WS_THICKFRAME))
    return DefSubclassProc(h, msg, w, l);
  // NCCALCSIZE_PARAMS begins with the same RECT as the simple message.
  auto& rect = *reinterpret_cast<RECT*>(l);
  auto top = rect.top;
  auto result = DefSubclassProc(h, msg, w, l);
  UINT border = 0;
  if (SUCCEEDED(DwmGetWindowAttribute(h, 37, &border, sizeof border)) && border <= desktopLimits::maxBorder)
    rect.top = std::min(rect.bottom, top + LONG(border));
  return result;
}
LRESULT CALLBACK child_fill(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR color) {
  if (msg == WM_NCDESTROY)
    RemoveWindowSubclass(h, child_fill, id);
  if (msg == WM_ERASEBKGND || msg == WM_PRINTCLIENT || msg == WM_PAINT) {
    PAINTSTRUCT ps{};
    HDC dc = msg == WM_PAINT ? BeginPaint(h, &ps) : reinterpret_cast<HDC>(w);
    if (dc) {
      RECT area{};
      GetClientRect(h, &area);
      auto old = SetDCBrushColor(dc, COLORREF(color));
      FillRect(dc, &area, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
      SetDCBrushColor(dc, old);
    }
    if (msg == WM_PAINT)
      EndPaint(h, &ps);
    return msg == WM_ERASEBKGND;
  }
  return DefSubclassProc(h, msg, w, l);
}
}  // namespace
void DesktopWindow::child_background(void* child, uint32_t rgb) const {
  auto h = static_cast<HWND>(child);
  if (!h || GetParent(h) != native_handle() || GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId())
    throw std::invalid_argument("child background target");
  require(SetWindowSubclass(h, child_fill, 1, RGB(rgb >> 16, rgb >> 8, rgb)) != 0, "child background");
  InvalidateRect(h, nullptr, TRUE);
}
void DesktopWindow::titlebar(bool on) const {
  auto h = static_cast<HWND>(native_handle());
  auto style = GetWindowLongPtrW(h, GWL_STYLE);
  if (on)
    RemoveWindowSubclass(h, frame_inset, 1);
  else if (style & WS_THICKFRAME)
    require(SetWindowSubclass(h, frame_inset, 1, 0) != 0, "custom frame");
  decorate(h, on ? style | WS_CAPTION : style & ~LONG_PTR(WS_CAPTION));
}
bool DesktopWindow::dark_titlebar(bool dark) const {
  BOOL value = dark;
  return SUCCEEDED(DwmSetWindowAttribute(static_cast<HWND>(native_handle()), 20, &value, sizeof(value)));
}
void DesktopWindow::begin_move() const {
  auto h = static_cast<HWND>(native_handle());
  ReleaseCapture();
  // With no pressed mouse button, Windows ignores the caption drag request.
  // Use the native keyboard move loop for menu and keyboard activation.
  auto command = (GetKeyState(VK_LBUTTON) & pressedKeyBit) ? (SC_MOVE | HTCAPTION) : SC_MOVE;
  SendMessageW(h, WM_SYSCOMMAND, command, 0);
}
void DesktopWindow::begin_resize(ResizeEdge edge) const {
  if (unsigned(edge) < 1 || unsigned(edge) > 8)
    throw std::invalid_argument("resize edge");
  auto h = static_cast<HWND>(native_handle());
  ReleaseCapture();
  SendMessageW(h, WM_SYSCOMMAND, SC_SIZE | unsigned(edge), 0);
}
void DesktopWindow::system_menu(int x, int y) const {
  auto h = static_cast<HWND>(native_handle());
  auto cmd = TrackPopupMenu(GetSystemMenu(h, FALSE), TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, h, nullptr);
  if (cmd && valid())
    PostMessageW(h, WM_SYSCOMMAND, cmd, 0);
}
TimerResolution::TimerResolution(unsigned ms) : period(ms) {
  if (!ms || timeBeginPeriod(ms) != TIMERR_NOERROR)
    throw std::invalid_argument("unsupported timer period");
}
TimerResolution::~TimerResolution() {
  timeEndPeriod(period);
}
void DesktopWindow::hide_cursor_until_move() const {
  native_handle();
  state->hidden = true;
  set_cursor(Cursor::hidden);
}
bool DesktopWindow::cursor_hidden() const {
  return valid() && state->hidden;
}
void DesktopWindow::cursor_moved() const {
  if (cursor_hidden()) {
    state->hidden = false;
    set_cursor(Cursor::arrow);
  }
}
std::vector<MenuItem> DesktopWindow::menu() const {
  native_handle();
  return state->entries;
}
void DesktopWindow::install_menu(const std::vector<MenuItem>& items) const {
  auto h = static_cast<HWND>(native_handle());
  Menu next{items.empty() ? nullptr : CreateMenu()};
  std::set<unsigned> ids;
  if (!items.empty()) {
    require(next.h != nullptr, "create menu");
    fillMenu(next.h, items, ids);
  }
  auto entries = items;
  auto previous = GetMenu(h);
  require(SetMenu(h, next.h) != 0, "install menu");
  next.detach();
  state->entries = std::move(entries);
  if (previous)
    DestroyMenu(previous);
  DrawMenuBar(h);
}
bool DesktopWindow::prompt(std::string_view titleText, std::string_view message, bool warning) const {
  int result = MessageBoxW(static_cast<HWND>(native_handle()),
                           wide(message).c_str(),
                           wide(titleText).c_str(),
                           MB_OKCANCEL | (warning ? MB_ICONWARNING : MB_ICONINFORMATION));
  require(result != 0, "message box");
  return result == IDOK;
}
std::vector<std::string> DesktopWindow::paths(const PathOptions& options) const {
  if (options.save && (options.directory || options.multiple))
    throw std::invalid_argument("save requires a file");
  ComPtr<IFileDialog> dialog;
  auto ok = [](HRESULT hr) {
    require(SUCCEEDED(hr), "file dialog");
  };
  ok(CoCreateInstance(options.save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog,
                      nullptr,
                      CLSCTX_INPROC_SERVER,
                      IID_PPV_ARGS(&dialog)));
  FILEOPENDIALOGOPTIONS flags{};
  ok(dialog->GetOptions(&flags));
  ok(dialog->SetOptions(flags | FOS_FORCEFILESYSTEM | FOS_DONTADDTORECENT | FOS_NOCHANGEDIR |
                        (options.multiple ? FOS_ALLOWMULTISELECT : 0) | (options.directory ? FOS_PICKFOLDERS : 0)));
  if (!options.title.empty())
    ok(dialog->SetTitle(wide(options.title).c_str()));
  if (options.directory && !options.initialName.empty() &&
      std::filesystem::path(wide(options.initialName)).is_absolute()) {
    ComPtr<IShellItem> folder;
    ok(SHCreateItemFromParsingName(absolute(options.initialName).c_str(), nullptr, IID_PPV_ARGS(&folder)));
    ok(dialog->SetFolder(folder.Get()));
  } else if (!options.initialName.empty())
    ok(dialog->SetFileName(wide(options.initialName).c_str()));
  auto hr = dialog->Show(static_cast<HWND>(native_handle()));
  if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED) || !valid())
    return {};
  ok(hr);
  std::vector<std::string> result;
  auto append = [&](IShellItem* item) {
    PWSTR raw = nullptr;
    ok(item->GetDisplayName(SIGDN_FILESYSPATH, &raw));
    std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> guard(raw, CoTaskMemFree);
    result.push_back(utf8(raw));
  };
  if (options.multiple) {
    ComPtr<IFileOpenDialog> open;
    ok(dialog.As(&open));
    ComPtr<IShellItemArray> files;
    ok(open->GetResults(&files));
    DWORD n = 0;
    ok(files->GetCount(&n));
    for (DWORD i = 0; i < n; i++) {
      ComPtr<IShellItem> file;
      ok(files->GetItemAt(i, &file));
      append(file.Get());
    }
  } else {
    ComPtr<IShellItem> file;
    ok(dialog->GetResult(&file));
    append(file.Get());
  }
  return result;
}
TextRenderingMode recommended_rendering_mode() {
  BOOL on = FALSE;
  UINT mode = 0;
  return SystemParametersInfoW(SPI_GETFONTSMOOTHING, 0, &on, 0) && on &&
                 SystemParametersInfoW(SPI_GETFONTSMOOTHINGTYPE, 0, &mode, 0) && mode == FE_FONTSMOOTHINGCLEARTYPE
             ? TextRenderingMode::subpixel
             : TextRenderingMode::grayscale;
}
PlatformInfo windows_info() {
  PlatformInfo info;
  info.application = windows_app_path();
  std::array<wchar_t, KL_NAMELENGTH> layout{};
  GetKeyboardLayoutNameW(layout.data());
  info.keyboard = utf8(layout.data());
  info.remote = GetSystemMetrics(SM_REMOTESESSION) != 0;
  HIGHCONTRASTW hc{};
  hc.cbSize = sizeof(hc);
  SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0);
  info.highContrast = (hc.dwFlags & HCF_HIGHCONTRASTON) != 0;
  SYSTEM_POWER_STATUS power{};
  if (GetSystemPowerStatus(&power)) {
    info.onBattery = power.ACLineStatus == 0;
    info.powerSaver = power.SystemStatusFlag == 1;
  }
  info.dark =
      setting(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", 1) == 0;
  info.textScale = static_cast<float>(setting(L"Software\\Microsoft\\Accessibility", L"TextScaleFactor", 100)) / 100.f;
  info.autoHideScrollbars = setting(L"Control Panel\\Accessibility", L"DynamicScrollbars", 1) != 0;
  return info;
}
namespace {
struct HttpHandle {
  HttpHandle(const HttpHandle&) = delete;
  HttpHandle& operator=(const HttpHandle&) = delete;
  HttpHandle(HttpHandle&&) = delete;
  HttpHandle& operator=(HttpHandle&&) = delete;
  HINTERNET h;
  explicit HttpHandle(HINTERNET value) : h(value) {}
  ~HttpHandle() {
    if (h)
      WinHttpCloseHandle(h);
  }
};
// Requests share a session for each proxy choice. WinHTTP loses an event handle
// for most sessions it closes, so a session per request would grow without end.
std::shared_ptr<HttpHandle> http_session(DWORD access, const std::wstring& proxy, const std::wstring& bypass) {
  struct Session {
    DWORD access;
    std::wstring proxy, bypass;
    std::shared_ptr<HttpHandle> handle;
  };
  constexpr size_t limit = 8;
  // Kept open at exit, when WinHTTP may already be unloading.
  static auto& sessions = *new std::vector<Session>;
  static std::mutex mutex;
  std::lock_guard guard(mutex);
  for (auto& item : sessions)
    if (item.access == access && item.proxy == proxy && item.bypass == bypass)
      return item.handle;
  auto handle = std::make_shared<HttpHandle>(WinHttpOpen(L"GPUI/1",
                                                         access,
                                                         proxy.empty() ? nullptr : proxy.c_str(),
                                                         bypass.empty() ? nullptr : bypass.c_str(),
                                                         WINHTTP_FLAG_ASYNC));
  require(handle->h != nullptr, "HTTP session");
  if (sessions.size() == limit)
    sessions.erase(sessions.begin());
  sessions.push_back({access, proxy, bypass, handle});
  return handle;
}
// Runs one request on WinHTTP's threads, so the caller can leave as soon as it
// is cancelled or out of time. WinHTTP may use the buffers until it reports the
// closed handle. The callback context keeps them alive until then.
class HttpTransfer {
  using Clock = std::chrono::steady_clock;
  struct State {
    std::mutex mutex;
    std::condition_variable_any changed;
    bool done = false, failed = false;
    DWORD received = 0;
    std::wstring headers;
    std::vector<unsigned char> body;
    std::array<unsigned char, desktopLimits::readChunkBytes> chunk{};
  };
  static void CALLBACK notify(HINTERNET, DWORD_PTR context, DWORD status, void*, DWORD size) noexcept {
    auto* owner = reinterpret_cast<std::shared_ptr<State>*>(context);
    if (!owner)
      return;
    if (status == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) {
      delete owner;
      return;
    }
    const bool failed = status == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR;
    if (!failed && status != WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE &&
        status != WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE && status != WINHTTP_CALLBACK_STATUS_READ_COMPLETE)
      return;
    auto& state = **owner;
    std::lock_guard guard(state.mutex);
    state.failed = failed;
    state.received = status == WINHTTP_CALLBACK_STATUS_READ_COMPLETE ? size : 0;
    state.done = true;
    state.changed.notify_all();
  }
  std::shared_ptr<State> state = std::make_shared<State>();
  HINTERNET request;
  DWORD_PTR context = 0;
  std::stop_token stop;
  Tick stall;
  Clock::time_point deadline;
  // Returns false when the caller cancelled the request.
  template <class F>
  bool step(const char* action, F start) {
    {
      std::lock_guard guard(state->mutex);
      state->done = false;
    }
    if (stop.stop_requested())
      return false;
    require(start() != FALSE, action);
    std::unique_lock lock(state->mutex);
    const auto until = std::min(deadline, Clock::now() + stall);
    const bool done = state->changed.wait_until(lock, stop, until, [&] {
      return state->done;
    });
    if (stop.stop_requested())
      return false;
    require(done, "HTTP timeout");
    require(!state->failed, action);
    return true;
  }

 public:
  HttpTransfer(HINTERNET handle, std::stop_token token, Tick idle, Clock::time_point end)
      : request(handle), stop(std::move(token)), stall(idle), deadline(end) {
    require(WinHttpSetStatusCallback(
                request, notify, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0) !=
                WINHTTP_INVALID_STATUS_CALLBACK,
            "HTTP callback");
    auto owner = std::make_unique<std::shared_ptr<State>>(state);
    context = reinterpret_cast<DWORD_PTR>(owner.get());
    require(WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context) != FALSE,
            "HTTP callback");
    owner.release();
  }
  bool send(std::wstring headers, std::vector<unsigned char> body) {
    state->headers = std::move(headers);
    state->body = std::move(body);
    const auto count = static_cast<DWORD>(state->body.size());
    constexpr auto action = "image request failed";
    return step(action,
                [&] {
                  return WinHttpSendRequest(request,
                                            state->headers.empty() ? nullptr : state->headers.c_str(),
                                            static_cast<DWORD>(state->headers.size()),
                                            count ? state->body.data() : nullptr,
                                            count,
                                            count,
                                            context);
                }) &&
           step(action, [&] {
             return WinHttpReceiveResponse(request, nullptr);
           });
  }
  // An empty chunk ends the response. No value means the caller cancelled.
  std::optional<std::span<const unsigned char>> read() {
    if (!step("image download", [&] {
          return WinHttpReadData(request, state->chunk.data(), DWORD(state->chunk.size()), nullptr);
        }))
      return {};
    return std::span<const unsigned char>(state->chunk).first(state->received);
  }
};
}  // namespace
static std::vector<unsigned char> read_image_url(std::string_view source,
                                                 std::stop_token stop,
                                                 bool local,
                                                 const HttpRequest* options = nullptr,
                                                 unsigned* responseStatus = nullptr,
                                                 std::optional<std::string> proxy = {},
                                                 std::optional<std::string> bypass = {}) {
  if (stop.stop_requested())
    return {};
  const auto started = std::chrono::steady_clock::now();
  auto url = wide(source);
  URL_COMPONENTS parts{};
  parts.dwStructSize = sizeof(parts);
  parts.dwHostNameLength = parts.dwUserNameLength = parts.dwPasswordLength = parts.dwUrlPathLength =
      parts.dwExtraInfoLength = DWORD(-1);
  if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts) ||
      parts.nScheme != (local ? INTERNET_SCHEME_HTTP : INTERNET_SCHEME_HTTPS) || parts.dwUserNameLength ||
      parts.dwPasswordLength || !parts.dwHostNameLength || url.find(L'#') != url.npos)
    throw std::invalid_argument("expected HTTPS image URL");
  std::wstring host(parts.lpszHostName, parts.dwHostNameLength), path = L"/";
  if (parts.dwUrlPathLength)
    path.assign(parts.lpszUrlPath, parts.dwUrlPathLength);
  if (parts.dwExtraInfoLength)
    path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
  std::wstring endpoint, exceptions;
  if (proxy) {
    if (!proxy->starts_with("http://"))
      throw std::invalid_argument("WinHTTP needs an HTTP proxy");
    auto name = proxy->substr(7);
    if (name.ends_with('/'))
      name.pop_back();
    if (name.empty() || name.find_first_of(" @/;?#\\\t\r\n") != name.npos || name.find('\0') != name.npos)
      throw std::invalid_argument("invalid proxy authority");
    endpoint = wide(name);
    if (bypass) {
      std::replace(bypass->begin(), bypass->end(), ',', ';');
      exceptions = wide(*bypass);
    }
  }
  const Tick stall = options ? options->limit : Tick(ImageRequest::timeoutMs);
  const Tick total = options ? options->deadline : Tick(ImageRequest::deadlineMs);
  for (auto duration : {stall, total})
    if (duration.count() <= 0 || duration.count() > INT32_MAX)
      throw std::invalid_argument("HTTP timeout");
  const int timeout = static_cast<int>(stall.count());
  const auto session = http_session(local   ? WINHTTP_ACCESS_TYPE_NO_PROXY
                                    : proxy ? WINHTTP_ACCESS_TYPE_NAMED_PROXY
                                            : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    endpoint,
                                    exceptions);
  HttpHandle connection{WinHttpConnect(session->h, host.c_str(), parts.nPort, 0)};
  require(connection.h != nullptr, "HTTP connection");
  HttpHandle request{WinHttpOpenRequest(connection.h,
                                        options && options->post ? L"POST" : L"GET",
                                        path.c_str(),
                                        nullptr,
                                        nullptr,
                                        nullptr,
                                        local ? 0 : WINHTTP_FLAG_SECURE)};
  DWORD disabled = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION |
                   ((options && options->redirect) ? 0 : WINHTTP_DISABLE_REDIRECTS) |
                   // WinHTTP may resend a request whose reused connection was closed.
                   ((options && options->post) ? WINHTTP_DISABLE_KEEP_ALIVE : 0);
  require(request.h && WinHttpSetTimeouts(request.h, timeout, timeout, timeout, timeout) &&
              WinHttpSetOption(request.h, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof disabled),
          "HTTP request");
  std::wstring headers;
  std::vector<unsigned char> bodyBytes;
  if (options) {
    if (options->redirect) {
      if (options->post || !options->headers.is_empty())
        throw std::invalid_argument("automatic redirects require a plain GET");
      DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
      require(WinHttpSetOption(request.h, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof policy), "redirect policy");
    }
    for (auto& [key, value] : options->headers.iter())
      headers += wide(key + ": " + value + "\r\n");
    if (headers.size() > 65535)
      throw std::length_error("request headers");
    auto bytes = options->body.view();
    bodyBytes.assign(bytes.begin(), bytes.end());
  }
  HttpTransfer transfer(request.h, stop, stall, started + total);
  if (!transfer.send(std::move(headers), std::move(bodyBytes)))
    return {};
  DWORD status = 0, size = sizeof status;
  require(WinHttpQueryHeaders(
              request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr),
          "image response status");
  if (responseStatus)
    *responseStatus = status;
  else if (status != ImageRequest::httpOk) {
    std::string preview;
    try {
      auto body = transfer.read();
      if (!body)
        return {};
      body = body->first(std::min(body->size(), ImageRequest::statusPreviewBytes));
      preview.assign(body->begin(), body->end());
    } catch (const std::runtime_error&) { /* report the status without a preview */
    }
    ImageRequest::check_status(status, preview);
  }
  std::array<wchar_t, 32> length{};
  size = DWORD(length.size() * sizeof(wchar_t));
  if (WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CONTENT_LENGTH, nullptr, length.data(), &size, nullptr)) {
    wchar_t* end = nullptr;
    auto value = std::wcstoull(length.data(), &end, 10);
    if (end != length.data() && !*end)
      ImageRequest::check_size(value);
  }
  std::vector<unsigned char> result;
  while (auto chunk = transfer.read()) {
    if (chunk->empty())
      return result;
    ImageRequest::check_size(result.size() + chunk->size());
    result.insert(result.end(), chunk->begin(), chunk->end());
  }
  return {};
}
static std::optional<std::string> environment_url(const wchar_t* key) {
  auto size = GetEnvironmentVariableW(key, nullptr, 0);
  if (!size)
    return {};
  std::wstring data(size, L'\0');
  auto count = GetEnvironmentVariableW(key, data.data(), size);
  if (!count || count >= size)
    return {};
  data.resize(count);
  return utf8(data);
}
std::optional<std::string> read_proxy_from_env() {
  for (auto name : {L"ALL_PROXY", L"HTTPS_PROXY", L"HTTP_PROXY"}) {
    auto value = environment_url(name);
    if (!value)
      continue;
    auto pos = value->find("://");
    if (pos && pos != value->npos && pos + 3 < value->size() && value->find_first_of(" \r\n\t") == value->npos)
      return value;
  }
  return {};
}
std::optional<std::string> read_no_proxy_from_env() {
  auto value = environment_url(L"NO_PROXY");
  if (value && value->find_first_not_of(" \r\n\t") != value->npos)
    return value;
  return {};
}
HttpResponse WindowsHttpClient::send(const HttpRequest& request, std::stop_token stop) const {
  HttpResponse result{};
  result.bytes = read_image_url(request.url, stop, false, &request, &result.status, server, bypass);
  if (stop.stop_requested())
    return {0, {}};
  return result;
}
std::vector<uintptr_t> windows_stack() {
  std::vector<uintptr_t> result;
  for (auto h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT)) {
    if (GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId())
      continue;
    std::array<wchar_t, 64> name{};
    GetClassNameW(h, name.data(), int(name.size()));
    if (std::wstring_view(name.data()) == L"GPUI.Host")
      result.push_back(reinterpret_cast<uintptr_t>(h));
  }
  return result;
}
void launch_replacement(const std::string& executable, const std::vector<std::string>& arguments) {
  RestartCommand command{wide(executable), {}};
  if (!std::filesystem::path(command.executable).is_absolute())
    throw std::invalid_argument("absolute executable required");
  for (const auto& argument : arguments)
    command.args.push_back(wide(argument));
  auto line = command.encode();
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(
          command.executable.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process))
    throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "restart");
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
}
std::string auxiliary_path(std::string_view name) {
  std::filesystem::path file(wide(name));
  if (file.empty() || file.has_parent_path() || file == L"." || file == L".." || name.find(':') != name.npos)
    throw std::invalid_argument("sibling filename required");
  return utf8((std::filesystem::path(wide(windows_app_path())).parent_path() / file).wstring());
}
std::string key_name(unsigned key) {
  auto scan = MapVirtualKeyW(key, MAPVK_VK_TO_VSC_EX);
  std::array<wchar_t, 128> label{};
  return GetKeyNameTextW(LONG((scan & 255) << 16 | ((scan >> 8) ? 1u << 24 : 0)), label.data(), int(label.size()))
             ? utf8(label.data())
             : std::string{};
}
bool cursor_visible() {
  CURSORINFO info{};
  info.cbSize = sizeof(info);
  return GetCursorInfo(&info) && (info.flags & CURSOR_SHOWING);
}
void set_cursor(Cursor cursor) {
  if (cursor == Cursor::hidden) {
    SetCursor(nullptr);
    return;
  }
  static constexpr std::array<WORD, 12> ids = {
      32512, 32649, 32513, 32515, 32514, 32644, 32645, 32646, 0, 32648, 32643, 32642};
  if (unsigned(cursor) >= std::size(ids))
    throw std::invalid_argument("cursor");
  SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(ids.at(unsigned(cursor)))));
}
bool open_url(std::string_view url) {
  return services::Shell{}.url(url);
}
bool services::Shell::url(std::string_view url) const {
  if (!url.starts_with("https://") && !url.starts_with("http://"))
    throw std::invalid_argument("web URL required");
  return reinterpret_cast<INT_PTR>(execute(nullptr, L"open", wide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL)) >
         desktopLimits::lastShellError;
}
bool open_document(std::string_view path) {
  return reinterpret_cast<INT_PTR>(
             ShellExecuteW(nullptr, L"open", absolute(path).c_str(), nullptr, nullptr, SW_SHOWNORMAL)) >
         desktopLimits::lastShellError;
}
bool reveal_path(std::string_view path) {
  return services::Shell{}.reveal(path);
}
bool services::Shell::reveal(std::string_view path) const {
  auto item = ILCreateFromPathW(absolute(path).c_str());
  if (!item)
    return false;
  auto hr = select(item, 0, nullptr, 0);
  ILFree(item);
  return SUCCEEDED(hr);
}
void recent_document(std::string_view path) {
  services::Shell{}.remember(path);
}
void services::Shell::remember(std::string_view path) const {
  recent(SHARD_PATHW, absolute(path).c_str());
}
void set_app_identity(std::string_view id) {
  require(SUCCEEDED(SetCurrentProcessExplicitAppUserModelID(wide(id).c_str())), "app identity");
}
void system_bell() {
  services::Shell{}.bell();
}
ComPtr<IDataObject> services::file_data(std::span<const std::string> files) {
  if (files.empty() || files.size() > desktopLimits::clipboardFiles)
    throw std::invalid_argument("drag file count");
  struct Items {
    Items() = default;
    Items(const Items&) = delete;
    Items& operator=(const Items&) = delete;
    Items(Items&&) = delete;
    Items& operator=(Items&&) = delete;
    std::vector<PIDLIST_ABSOLUTE> items;
    ~Items() {
      for (auto id : items)
        CoTaskMemFree(id);
    }
  } ids;
  ids.items.reserve(files.size());
  for (auto& path : files) {
    PIDLIST_ABSOLUTE id = nullptr;
    require(SUCCEEDED(SHParseDisplayName(absolute(path).c_str(), nullptr, &id, 0, nullptr)), "drag path");
    ids.items.push_back(id);
  }
  std::vector<PCIDLIST_ABSOLUTE> pointers(ids.items.begin(), ids.items.end());
  ComPtr<IShellItemArray> array;
  require(SUCCEEDED(SHCreateShellItemArrayFromIDLists(UINT(pointers.size()), pointers.data(), &array)), "drag items");
  ComPtr<IDataObject> data;
  require(SUCCEEDED(array->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data))), "drag data");
  return data;
}
bool DesktopWindow::drag_files(std::span<const std::string> files) const {
  return services::drag(static_cast<HWND>(native_handle()), files);
}
bool services::drag(HWND owner, std::span<const std::string> files, IDropSource* source) {
  auto data = services::file_data(files);
  DWORD result = 0;
  HRESULT hr = SHDoDragDrop(owner, data.Get(), source, DROPEFFECT_COPY, &result);
  require(SUCCEEDED(hr), "shell drag");
  return hr == DRAGDROP_S_DROP && result == DROPEFFECT_COPY;
}
std::optional<unsigned> jump_action(std::string_view argument) {
  if (!argument.starts_with("--gpui-action="))
    return {};
  argument.remove_prefix(std::string_view("--gpui-action=").size());
  unsigned id = 0;
  auto end = argument.data() + argument.size();
  auto parsed = std::from_chars(argument.data(), end, id);
  if (parsed.ec != std::errc{} || parsed.ptr != end || !id || id >= firstReservedMenuId)
    return {};
  return id;
}
ComPtr<IObjectCollection> services::jump_links(std::span<const MenuItem> tasks) {
  auto check = [](HRESULT hr) {
    require(SUCCEEDED(hr), "jump link");
  };
  ComPtr<IObjectCollection> collection;
  check(CoCreateInstance(CLSID_EnumerableObjectCollection, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&collection)));
  std::set<unsigned> ids;
  for (auto& item : tasks) {
    if (!item.enabled)
      continue;
    if (!item.id || item.id >= firstReservedMenuId || item.title.empty() || !item.children.empty() ||
        !ids.insert(item.id).second)
      throw std::invalid_argument("jump task");
    ComPtr<IShellLinkW> link;
    check(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)));
    check(link->SetPath(wide(windows_app_path()).c_str()));
    check(link->SetArguments((L"--gpui-action=" + std::to_wstring(item.id)).c_str()));
    ComPtr<IPropertyStore> store;
    check(link.As(&store));
    PROPVARIANT title{};
    check(InitPropVariantFromString(wide(item.title).c_str(), &title));
    auto hr = store->SetValue(PKEY_Title, title);
    PropVariantClear(&title);
    check(hr);
    check(store->Commit());
    check(collection->AddObject(link.Get()));
  }
  return collection;
}
void update_jump_list(std::string_view appId, std::span<const MenuItem> tasks, bool includeRecent) {
  if (appId.empty())
    throw std::invalid_argument("jump list application id");
  auto check = [](HRESULT hr) {
    require(SUCCEEDED(hr), "jump list");
  };
  ComPtr<ICustomDestinationList> list;
  check(CoCreateInstance(CLSID_DestinationList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&list)));
  check(list->SetAppID(wide(appId).c_str()));
  UINT slots = 0;
  ComPtr<IObjectArray> removed;
  check(list->BeginList(&slots, IID_PPV_ARGS(&removed)));
  try {
    auto collection = services::jump_links(tasks);
    UINT count = 0;
    check(collection->GetCount(&count));
    if (count)
      check(list->AddUserTasks(collection.Get()));
    if (includeRecent)
      check(list->AppendKnownCategory(KDC_RECENT));
    check(list->CommitList());
  } catch (...) {
    list->AbortList();
    throw;
  }
}
void relaunch() {
  auto path = wide(windows_app_path());
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION child{};
  std::wstring command = RestartCommand{path, {}}.encode();
  require(
      CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &child) != 0,
      "launch application");
  CloseHandle(child.hThread);
  CloseHandle(child.hProcess);
}
struct IdleGuard::State {
  State() = default;
  State(const State&) = delete;
  State& operator=(const State&) = delete;
  State(State&&) = delete;
  State& operator=(State&&) = delete;
  HANDLE request = INVALID_HANDLE_VALUE;
  ~State() {
    if (request != INVALID_HANDLE_VALUE) {
      PowerClearRequest(request, PowerRequestSystemRequired);
      CloseHandle(request);
    }
  }
};
IdleGuard::IdleGuard(std::string_view reason) : state(std::make_unique<State>()) {
  auto why = wide(reason);
  REASON_CONTEXT context{};
  context.Version = POWER_REQUEST_CONTEXT_VERSION;
  context.Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
  context.Reason.SimpleReasonString = why.data();
  state->request = PowerCreateRequest(&context);
  require(state->request != INVALID_HANDLE_VALUE && PowerSetRequest(state->request, PowerRequestSystemRequired),
          "power request");
}
IdleGuard::~IdleGuard() = default;

namespace {
struct OpenBoard {
  OpenBoard(const OpenBoard&) = delete;
  OpenBoard& operator=(const OpenBoard&) = delete;
  OpenBoard(OpenBoard&&) = delete;
  OpenBoard& operator=(OpenBoard&&) = delete;
  explicit OpenBoard(HWND hwnd) {
    for (DWORD delay : {1u, 2u, 4u, 8u, 16u, 32u}) {
      if (OpenClipboard(hwnd))
        return;
      Sleep(delay);
    }
    require(OpenClipboard(hwnd) != 0, "clipboard busy");
  }
  ~OpenBoard() { CloseClipboard(); }
};
struct Locked {
  Locked(const Locked&) = delete;
  Locked& operator=(const Locked&) = delete;
  Locked(Locked&&) = delete;
  Locked& operator=(Locked&&) = delete;
  HGLOBAL handle;
  void* data;
  explicit Locked(HGLOBAL h) : handle(h), data(GlobalLock(h)) { require(data != nullptr, "clipboard memory"); }
  ~Locked() { GlobalUnlock(handle); }
};
HGLOBAL allocate_block(const void* data, size_t count) {
  HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, count);
  if (!h)
    throw std::bad_alloc();
  try {
    {
      Locked dest(h);
      std::memcpy(dest.data, data, count);
    }
    return h;
  } catch (...) {
    GlobalFree(h);
    throw;
  }
}
}  // namespace
bool WindowsApplication::reduce_motion() const {
  check();
  if (reduce)
    return *reduce;
  BOOL enabled = TRUE;
  return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0) && !enabled;
}
void ClipboardPacket::Release::operator()(void* h) const noexcept {
  GlobalFree(h);
}
void ClipboardPacket::transfer(const std::function<bool(unsigned, void*)>& accept) {
  while (!formats.empty()) {
    auto i = formats.begin();
    require(accept(i->first, i->second.get()), "publish clipboard");
    i->second.release();
    formats.erase(i);
  }
}
static UINT clipboard_hash_format() {
  static const auto id = RegisterClipboardFormatW(L"GPUI internal text hash");
  return id;
}
static UINT clipboard_metadata_format() {
  static const auto id = RegisterClipboardFormatW(L"GPUI internal metadata");
  return id;
}
ClipboardPacket::ClipboardPacket(const ClipboardData& data) {
  auto publish = [&](unsigned type, const void* bytes, size_t count) {
    auto& entry = formats[type];
    entry.reset(allocate_block(bytes, count));
  };
  auto text = data.text;
  std::replace(text.begin(), text.end(), '\0', ' ');
  auto value = wide(text);
  if (value.find(L'\n') != value.npos) {
    std::wstring native;
    for (auto c : value) {
      if (c == L'\n' && (native.empty() || native.back() != L'\r'))
        native += L'\r';
      native += c;
    }
    value = std::move(native);
  }
  std::vector<wchar_t> names;
  for (auto& file : data.paths) {
    if (file.empty() || file.find('\0') != file.npos)
      throw std::invalid_argument("clipboard path");
    auto path = std::filesystem::absolute(std::filesystem::path(wide(file))).wstring();
    names.insert(names.end(), path.begin(), path.end());
    names.push_back(0);
  }
  if (data.metadata) {
    auto hashFormat = clipboard_hash_format(), metadataFormat = clipboard_metadata_format();
    require(hashFormat && metadataFormat, "register clipboard metadata");
    std::string normalized;
    normalized.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i)
      if (text[i] != '\r' || text[i + 1] != '\n')
        normalized += text[i];
    auto hash = ClipboardString::text_hash(normalized);
    auto metadata = wide(*data.metadata);
    publish(hashFormat, &hash, sizeof hash);
    publish(metadataFormat, metadata.c_str(), (metadata.size() + 1) * sizeof(wchar_t));
  }
  if (!value.empty() || data.metadata)
    publish(CF_UNICODETEXT, value.c_str(), (value.size() + 1) * sizeof(wchar_t));
  if (!names.empty()) {
    names.push_back(0);
    DROPFILES header{};
    header.pFiles = sizeof(header);
    header.fWide = TRUE;
    std::vector<unsigned char> block(sizeof(header) + names.size() * sizeof(wchar_t));
    std::memcpy(block.data(), &header, sizeof(header));
    std::memcpy(std::span(block).subspan(sizeof(header)).data(), names.data(), block.size() - sizeof(header));
    publish(CF_HDROP, block.data(), block.size());
  }
  if (data.image) {
    auto& im = *data.image;
    BITMAPV5HEADER h{};
    h.bV5Size = sizeof(h);
    h.bV5Width = LONG(im.width);
    h.bV5Height = -LONG(im.height);
    h.bV5Planes = 1;
    h.bV5BitCount = desktopLimits::dibBitCount;
    h.bV5Compression = BI_BITFIELDS;
    h.bV5RedMask = desktopLimits::dibRed;
    h.bV5GreenMask = desktopLimits::dibGreen;
    h.bV5BlueMask = 0xff;
    h.bV5AlphaMask = desktopLimits::dibAlpha;
    h.bV5CSType = LCS_sRGB;
    std::vector<unsigned char> block(sizeof(h) + im.bgra.size());
    std::memcpy(block.data(), &h, sizeof(h));
    auto pixels = std::span(block).subspan(sizeof(h));
    for (size_t i = 0; i < im.bgra.size(); i += 4) {
      auto a = im.bgra[i + 3];
      pixels[i + 3] = a;
      if (a)
        for (unsigned j = 0; j < 3; j++)
          pixels[i + j] = static_cast<unsigned char>(std::min(255, (im.bgra[i + j] * 255 + a / 2) / a));
    }
    publish(CF_DIBV5, block.data(), block.size());
  }
}
static void write_native_clipboard(HWND hwnd, const ClipboardData& data) {
  ClipboardPacket packet(data);
  // EmptyClipboard needs a real owner even before the first visible window.
  HWND temporary = nullptr;
  if (!hwnd) {
    temporary = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    require(temporary != nullptr, "clipboard owner");
    hwnd = temporary;
  }
  gpui::detail::ScopeExit release{[&] {
    if (temporary)
      DestroyWindow(temporary);
  }};
  OpenBoard board(hwnd);
  require(EmptyClipboard() != 0, "empty clipboard");
  packet.transfer([](unsigned type, void* h) {
    return SetClipboardData(type, h) != nullptr;
  });
}
void DesktopWindow::clipboard(const ClipboardData& data) const {
  write_native_clipboard(static_cast<HWND>(native_handle()), data);
}
std::future<ClipboardData> DesktopWindow::read_clipboard_async(App& app, bool includeImages) const {
  native_handle();
  std::packaged_task<ClipboardData()> task([window = *this, includeImages] {
    return window.clipboard(includeImages);
  });
  auto result = task.get_future();
  app.defer([task = std::move(task)]() mutable {
    task();
  });
  return result;
}
static ClipboardData read_formats(const std::function<HGLOBAL(unsigned)>& lookup,
                                  bool includeImages,
                                  const ClipboardImagePreferences* preferences = nullptr) {
  ClipboardData result;
  if (auto h = lookup(CF_UNICODETEXT)) {
    Locked lock(h);
    auto data = static_cast<const wchar_t*>(lock.data);
    auto n = GlobalSize(h) / sizeof(wchar_t);
    if (n > 0 && n <= desktopLimits::clipboardTextUnits) {
      auto view = std::wstring_view(data, n);
      auto length = view.find(L'\0');
      if (length != view.npos) {
        auto native = win_unicode::shown(view.substr(0, length));
        for (size_t i = 0; i < native.size(); ++i)
          if (native[i] != '\r' || native[i + 1] != '\n')
            result.text += native[i];
        auto hashFormat = clipboard_hash_format(), metadataFormat = clipboard_metadata_format();
        if (hashFormat && metadataFormat) {
          auto hashBlock = lookup(hashFormat), metaBlock = lookup(metadataFormat);
          if (hashBlock && metaBlock && GlobalSize(hashBlock) >= sizeof(uint64_t)) {
            Locked stored(hashBlock);
            uint64_t hash{};
            std::memcpy(&hash, stored.data, sizeof hash);
            auto units = GlobalSize(metaBlock) / sizeof(wchar_t);
            if (hash == ClipboardString::text_hash(result.text) && units &&
                units <= desktopLimits::clipboardTextUnits) {
              Locked meta(metaBlock);
              std::wstring_view encoded(static_cast<const wchar_t*>(meta.data), units);
              auto end = encoded.find(L'\0');
              if (end != encoded.npos) {
                try {
                  result.metadata = utf8(encoded.substr(0, end));
                } catch (const std::runtime_error&) { /* retain the plain text */
                }
              }
            }
          }
        }
      }
    }
  }
  if (auto drop = static_cast<HDROP>(lookup(CF_HDROP))) {
    auto count = DragQueryFileW(drop, 0xffffffff, nullptr, 0);
    if (count > desktopLimits::clipboardFiles)
      throw std::length_error("clipboard file count");
    for (UINT i = 0; i < count; ++i) {
      auto n = DragQueryFileW(drop, i, nullptr, 0);
      if (n > desktopLimits::maxPathUnits)
        throw std::length_error("clipboard filename");
      std::wstring name(n + 1, 0);
      name.resize(DragQueryFileW(drop, i, name.data(), n + 1));
      if (auto path = win_unicode::path(name))
        result.paths.push_back(std::move(*path));
    }
  }
  if (!includeImages)
    return result;
  if (preferences) {
    result.image = preferred_clipboard_image(*preferences, [&](ImageFormat format) -> Bitmap {
      if (format == ImageFormat::bmp)
        return read_formats(
                   [&](unsigned type) -> HGLOBAL {
                     return type == CF_DIBV5 ? lookup(type) : nullptr;
                   },
                   true)
            .image;
      auto mime = mime_type(format);
      for (auto label : {mime, mime.substr(mime.find('/') + 1)}) {
        auto id = RegisterClipboardFormatW(wide(label).c_str());
        auto handle = id ? lookup(id) : nullptr;
        if (!handle)
          continue;
        auto bytes = GlobalSize(handle);
        if (!bytes || bytes > Image::maxBytes)
          continue;
        Locked lock(handle);
        auto data = std::span(static_cast<const unsigned char*>(lock.data), bytes);
        if (auto decoded = ImageDecoder{}.decode(data, mime))
          return decoded;
      }
      return {};
    });
    return result;
  }
  if (auto h = lookup(CF_DIBV5); h && GlobalSize(h) >= sizeof(BITMAPV5HEADER)) {
    Locked lock(h);
    BITMAPV5HEADER header{};
    std::memcpy(&header, lock.data, sizeof(header));
    if (header.bV5Size == sizeof(header) && header.bV5Width > 0 && header.bV5Width <= Image::maxEdge &&
        header.bV5Height >= -Image::maxEdge && header.bV5Height <= Image::maxEdge && header.bV5Height &&
        header.bV5BitCount == desktopLimits::dibBitCount && header.bV5Planes == 1 && header.bV5ClrUsed == 0 &&
        (header.bV5Compression == BI_RGB ||
         (header.bV5Compression == BI_BITFIELDS && header.bV5RedMask == desktopLimits::dibRed &&
          header.bV5GreenMask == desktopLimits::dibGreen && header.bV5BlueMask == 255))) {
      unsigned width = unsigned(header.bV5Width), height = unsigned(std::abs(header.bV5Height));
      auto size = size_t(width) * height * 4;
      if (size <= Image::maxBytes && size + sizeof(header) <= GlobalSize(h)) {
        std::vector<unsigned char> pixels(size);
        auto source =
            std::span(static_cast<const unsigned char*>(lock.data), GlobalSize(h)).subspan(sizeof(header), size);
        for (unsigned y = 0; y < height; y++) {
          auto row = source.subspan((header.bV5Height < 0 ? y : height - y - 1) * width * 4, width * 4);
          for (unsigned x = 0; x < width; x++) {
            auto dest = std::span(pixels).subspan((x + y * width) * 4, 4);
            dest[3] = header.bV5AlphaMask == desktopLimits::dibAlpha ? row[4 * x + 3] : static_cast<unsigned char>(255);
            for (unsigned j = 0; j < 3; j++)
              dest[j] = static_cast<unsigned char>((row[4 * x + j] * dest[3] + 127) / 255);
          }
        }
        result.image = std::make_shared<Image>(width, height, std::move(pixels));
      }
    }
  }
  return result;
}
ClipboardData read_native_clipboard(const DesktopWindow& window, const ClipboardImagePreferences& preferences) {
  OpenBoard board(static_cast<HWND>(window.native_handle()));
  return read_formats(
      [](unsigned type) {
        return GetClipboardData(type);
      },
      true,
      &preferences);
}
ClipboardData DesktopWindow::clipboard(bool includeImages) const {
  if (includeImages)
    return read_native_clipboard(*this, ClipboardImagePreferences{});
  OpenBoard board(static_cast<HWND>(native_handle()));
  return read_formats(
      [](unsigned type) {
        return GetClipboardData(type);
      },
      includeImages);
}
ClipboardData WindowsApplication::read_from_clipboard(ClipboardKind kind) const {
  check();
  if (kind != ClipboardKind::standard)
    throw std::invalid_argument("clipboard kind");
  if (privateClipboard)
    return privateClipboard->item ? privateClipboard->item->native() : ClipboardData{};
  OpenBoard board(nullptr);
  return read_formats(
      [](unsigned type) {
        return GetClipboardData(type);
      },
      true,
      &clipboardPreferences);
}
void WindowsApplication::write_to_clipboard(ClipboardKind kind, const ClipboardData& data) const {
  check();
  if (kind != ClipboardKind::standard)
    throw std::invalid_argument("clipboard kind");
  if (privateClipboard)
    privateClipboard->item = ClipboardItem::from_native(data);
  else
    write_native_clipboard(nullptr, data);
}
std::optional<ClipboardItem> WindowsApplication::read_clipboard(ClipboardKind kind) const {
  check();
  if (kind != ClipboardKind::standard)
    throw std::invalid_argument("clipboard kind");
  if (privateClipboard)
    return privateClipboard->item;
  return ClipboardItem::from_native(read_from_clipboard(kind));
}
void WindowsApplication::write_clipboard(ClipboardKind kind, ClipboardItem item) {
  check();
  if (kind != ClipboardKind::standard)
    throw std::invalid_argument("clipboard kind");
  if (privateClipboard)
    privateClipboard->item = std::move(item);
  else
    write_to_clipboard(kind, item.native());
}
std::future<std::optional<ClipboardItem>> WindowsApplication::read_clipboard_async(App& app, ClipboardKind kind) const {
  check();
  if (app.token().lock() != owner.lock())
    throw std::logic_error("foreign application");
  // Windows inherits the ready-task default. Snapshot before the next write.
  std::packaged_task<std::optional<ClipboardItem>()> read([this, kind] {
    return read_clipboard(kind);
  });
  auto result = read.get_future();
  read();
  return result;
}
std::future<ClipboardData> WindowsApplication::read_from_clipboard_async(App& app, ClipboardKind kind) const {
  check();
  if (app.token().lock() != owner.lock())
    throw std::logic_error("foreign application");
  std::packaged_task<ClipboardData()> read([this, kind] {
    return read_from_clipboard(kind);
  });
  auto result = read.get_future();
  read();
  return result;
}
std::optional<ClipboardItem> App::read_clipboard(ClipboardKind kind) {
  return WindowsApplication::get(*this).read_clipboard(kind);
}
std::future<std::optional<ClipboardItem>> App::read_clipboard_async(ClipboardKind kind) {
  return WindowsApplication::get(*this).read_clipboard_async(*this, kind);
}
void App::write_clipboard(ClipboardKind kind, ClipboardItem item) {
  WindowsApplication::get(*this).write_clipboard(kind, std::move(item));
}
ClipboardData ClipboardPacket::read(bool images) const {
  return read_formats(
      [&](unsigned type) -> HGLOBAL {
        auto it = formats.find(type);
        return it == formats.end() ? nullptr : it->second.get();
      },
      images);
}
CredentialStore::CredentialStore(std::string appId) {
  if (appId.empty() || appId.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUV"
                                               "WXYZ0123456789.-_") != appId.npos)
    throw std::invalid_argument("application id");
  prefix = "GPUI/" + appId + "/";
}
bool CredentialStore::write(std::string_view account, std::span<const unsigned char> secret, bool replace) const {
  if (account.empty() || secret.empty() || secret.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE)
    throw std::invalid_argument("credential size");
  auto name = wide(prefix + std::string(account));
  auto user = wide(account);
  if (!replace) {
    PCREDENTIALW existing = nullptr;
    if (CredReadW(name.c_str(), CRED_TYPE_GENERIC, 0, &existing)) {
      CredFree(existing);
      return false;
    }
    require(GetLastError() == ERROR_NOT_FOUND, "credential lookup");
  }
  CREDENTIALW entry{};
  entry.Type = CRED_TYPE_GENERIC;
  entry.TargetName = name.data();
  entry.UserName = user.data();
  std::vector<BYTE> buffer(secret.begin(), secret.end());
  gpui::detail::ScopeExit wipe{[&buffer] {
    SecureZeroMemory(buffer.data(), buffer.size());
  }};
  entry.CredentialBlob = buffer.data();
  entry.CredentialBlobSize = DWORD(secret.size());
  entry.Persist = CRED_PERSIST_LOCAL_MACHINE;
  require(CredWriteW(&entry, 0) != 0, "credential write");
  return true;
}
std::optional<std::vector<unsigned char>> CredentialStore::read(std::string_view account) const {
  PCREDENTIALW entry = nullptr;
  if (!CredReadW(wide(prefix + std::string(account)).c_str(), CRED_TYPE_GENERIC, 0, &entry)) {
    require(GetLastError() == ERROR_NOT_FOUND, "credential read");
    return {};
  }
  std::unique_ptr<CREDENTIALW, decltype(&CredFree)> guard(entry, CredFree);
  if (!entry->CredentialBlobSize)
    return std::vector<unsigned char>{};
  return std::vector<unsigned char>(entry->CredentialBlob, entry->CredentialBlob + entry->CredentialBlobSize);
}
bool CredentialStore::erase(std::string_view account) const {
  if (CredDeleteW(wide(prefix + std::string(account)).c_str(), CRED_TYPE_GENERIC, 0))
    return true;
  require(GetLastError() == ERROR_NOT_FOUND, "credential delete");
  return false;
}
}  // namespace gpui
namespace gpui {
std::vector<unsigned char> fetch_image(std::string_view source, std::stop_token stop) {
  return read_image_url(source, stop, false);
}
std::vector<unsigned char> fetch_local_image(uint16_t port, std::stop_token stop) {
  if (!port)
    throw std::invalid_argument("loopback port");
  return read_image_url("http://127.0.0.1:" + std::to_string(port) + "/image", stop, true);
}
}  // namespace gpui
namespace gpui {
void name_current_thread(std::string_view label) {
  auto kernel = GetModuleHandleW(L"kernel32.dll");
  using SetName = HRESULT(WINAPI*)(HANDLE, PCWSTR);
  auto set = kernel ? std::bit_cast<SetName>(GetProcAddress(kernel, "SetThreadDescription")) : nullptr;
  if (set && FAILED(set(GetCurrentThread(), wide(label).c_str())))
    throw std::runtime_error("thread description");
}
ScopedPriority::ScopedPriority(ThreadPriority priority) : previous(GetThreadPriority(GetCurrentThread())) {
  if (previous == THREAD_PRIORITY_ERROR_RETURN ||
      !SetThreadPriority(GetCurrentThread(),
                         priority == ThreadPriority::background   ? THREAD_PRIORITY_BELOW_NORMAL
                         : priority == ThreadPriority::foreground ? THREAD_PRIORITY_ABOVE_NORMAL
                                                                  : THREAD_PRIORITY_NORMAL))
    throw std::runtime_error("thread priority");
}
ScopedPriority::~ScopedPriority() {
  SetThreadPriority(GetCurrentThread(), previous);
}
}  // namespace gpui
