#pragma once
#include <gpui/desktop.h>
#ifdef GPUI_HAS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
namespace gpui {
namespace windowLimits {
inline constexpr auto maxParentDepth = 64;
inline constexpr auto systemCommandMask = 0xfff0;
}  // namespace windowLimits
struct RestoreFrame {
  RECT pixels;
  float captureScale;
  Rect logical() const {
    if (!(captureScale > 0))
      throw std::invalid_argument("scale");
    return {static_cast<float>(pixels.left) / captureScale,
            static_cast<float>(pixels.top) / captureScale,
            (float(pixels.right) - static_cast<float>(pixels.left)) / captureScale,
            (float(pixels.bottom) - static_cast<float>(pixels.top)) / captureScale};
  }
};
struct WorkArea {
  RECT screen, work;
  RECT convert(RECT bounds, bool tool, bool toScreen) const {
    if (!tool)
      OffsetRect(
          &bounds, (toScreen ? 1 : -1) * (work.left - screen.left), (toScreen ? 1 : -1) * (work.top - screen.top));
    return bounds;
  }
  static std::optional<size_t> resolve(RECT normal,
                                       std::span<const WorkArea> monitors,
                                       size_t current,
                                       bool tool = false) {
    std::optional<size_t> best;
    double largest = 0;
    for (size_t i = 0; i < monitors.size(); ++i) {
      auto& m = monitors[i];
      auto candidate = m.convert(normal, tool, true);
      RECT intersection{};
      if (!IntersectRect(&intersection, &candidate, &m.screen))
        continue;
      if (i == current)
        return i;
      double area = (double(intersection.right) - intersection.left) * (double(intersection.bottom) - intersection.top);
      if (area > largest) {
        largest = area;
        best = i;
      }
    }
    return best;
  }
};
inline HWND activation_target(HWND owner) {
  if (!IsWindow(owner) || !IsWindowVisible(owner))
    return nullptr;
  for (int depth = 0; depth < windowLimits::maxParentDepth; ++depth) {
    if (IsWindowEnabled(owner))
      return owner;
    auto next = GetWindow(owner, GW_ENABLEDPOPUP);
    if (!next || owner == next || !IsWindowVisible(next))
      break;
    owner = next;
  }
  return nullptr;
}
class ModalScope {
  HWND parent;
  bool restore;

 public:
  explicit ModalScope(HWND h) : parent(h), restore(IsWindowEnabled(h) != FALSE) {
    if (!IsWindow(h))
      throw std::invalid_argument("modal owner");
    if (restore)
      EnableWindow(h, FALSE);
  }
  ModalScope(const ModalScope&) = delete;
  ModalScope(ModalScope&&) = delete;
  ModalScope& operator=(ModalScope&&) = delete;
  ModalScope& operator=(const ModalScope&) = delete;
  ~ModalScope() {
    if (restore && IsWindow(parent))
      EnableWindow(parent, TRUE);
  }
};
struct CursorPolicy {
  Cursor current = Cursor::arrow;
  bool hidden = false;
  Cursor select(bool hovered, bool captured) const {
    if (!hovered && !captured)
      return Cursor::arrow;
    return hidden ? Cursor::hidden : current;
  }
  void moved() { hidden = false; }
};
inline std::pair<int, int> menu_point(LPARAM point) {
  return {short(LOWORD(point)), short(HIWORD(point))};
}
}  // namespace gpui
#endif

#ifdef GPUI_HAS_WINDOWS
#include <thread>
namespace gpui {
template <class F>
auto dedicated(std::wstring name, bool high, F action) {
  std::packaged_task<decltype(action())()> task([name = std::move(name), high, fn = std::move(action)]() mutable {
    if (FAILED(SetThreadDescription(GetCurrentThread(), name.c_str())))
      throw std::runtime_error("thread name");
    if (high && !SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL))
      throw std::runtime_error("thread priority");
    return fn();
  });
  auto result = task.get_future();
  std::jthread worker(std::move(task));
  return result.get();
}
struct BackdropState {
  Backdrop current = Backdrop::none;
  template <class Apply>
  bool change(Backdrop desired, Apply apply) {
    if (desired == current)
      return true;
    if (!apply(desired))
      return false;
    current = desired;
    return true;
  }
};
struct StoredCredential {
  std::wstring user;
  std::vector<unsigned char> bytes;
  static StoredCredential copy(const wchar_t* account, std::span<const unsigned char> data) {
    return {account ? account : L"", {data.begin(), data.end()}};
  }
};
struct CaptionCapture {
  int target = HTNOWHERE;
  bool release(int hit, Rect client, float border, float x, float y) {
    auto down = std::exchange(target, HTNOWHERE);
    return down != HTNOWHERE && hit == down && x >= client.x + border && y >= client.y + border &&
           x < client.x + client.w - border && y < client.y + client.h - border;
  }
};
inline bool native_system_key(UINT msg, WPARAM key, LPARAM detail = 0) {
  return (msg == WM_SYSCOMMAND && ((key & windowLimits::systemCommandMask) == SC_CLOSE ||
                                   ((key & windowLimits::systemCommandMask) == SC_KEYMENU && detail == VK_SPACE))) ||
         (msg == WM_SYSCHAR && key == VK_SPACE) ||
         (msg == WM_SYSKEYDOWN && (key == VK_F4 || key == VK_SPACE || key == VK_MENU || key == VK_F10));
}
}  // namespace gpui
#endif

#ifdef GPUI_HAS_WINDOWS
namespace gpui {
inline std::optional<HWND> try_handle(const DesktopWindow& window) {
  if (!window.valid())
    return {};
  return static_cast<HWND>(window.native_handle());
}
struct OwnedChild {
  static std::shared_ptr<std::remove_pointer_t<HWND>> create(HWND parent, const wchar_t* kind) {
    auto handle =
        CreateWindowExW(0, kind, L"", WS_CHILD, 0, 0, 0, 0, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!handle)
      throw std::runtime_error("create native child");
    // An HWND can be recycled before the final owner drops.
    auto token = std::make_shared<int>();
    if (!SetPropW(handle, L"gpui.child", token.get())) {
      DestroyWindow(handle);
      throw std::runtime_error("tag native child");
    }
    return {handle, [token](HWND h) {
              if (GetPropW(h, L"gpui.child") == token.get()) {
                RemovePropW(h, L"gpui.child");
                DestroyWindow(h);
              }
            }};
  }
};
struct NativeDrag {
  bool interacting = false;
  void begin(DesktopWindow& host) {
    interacting = true;
    frame(host);
  }
  void frame(DesktopWindow& host) {
    if (interacting)
      host.schedule_frame({FrameSource::animation, false});
  }
  void end() { interacting = false; }
};
struct WindowWake {
  bool posted = false, pending = false;
  template <class F>
  void request(F post) {
    pending = true;
    if (posted)
      return;
    posted = true;
    try {
      post();
    } catch (...) {
      posted = false;
      throw;
    }
  }
  template <class F, class P>
  void dispatch(F current, P post) {
    if (!posted)
      return;
    pending = false;
    current();
    posted = false;
    if (pending)
      request(post);
  }
};
inline std::optional<POINT> caption_menu(LPARAM location, bool consumed, bool prevented) {
  if (consumed || prevented)
    return {};
  auto [x, y] = menu_point(location);
  return POINT{x, y};
}
}  // namespace gpui
#endif

#ifdef GPUI_HAS_WINDOWS
namespace gpui {
struct VisibleFrame {
  float resize, thickness;
  float hidden() const { return std::max(0.f, resize - thickness); }
  Rect window(Rect r) const {
    auto edge = hidden();
    return {r.x - edge, r.y, r.w + 2 * edge, r.h + edge};
  }
  Rect frame(Rect r) const {
    auto edge = hidden();
    return {r.x + edge, r.y, std::max(0.f, r.w - 2 * edge), std::max(0.f, r.h - edge)};
  }
};
}  // namespace gpui
#endif
