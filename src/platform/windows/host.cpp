#include "../../core/caught.h"
#include <array>
#define NOMINMAX
#include <windows.h>

// The following Windows SDK headers depend on windows.h.
#include <bcrypt.h>
#include <commctrl.h>
#include <commdlg.h>
#include <d2d1.h>
#include <d3d11.h>
#include <d3d11sdklayers.h>
#include <dwrite_3.h>
#include <dxgi1_4.h>
#include <gpui/application.h>
#include <gpui/d3d11_renderer.h>
#include <gpui/desktop.h>
#include <gpui/frame.h>
#include <gpui/graphics.h>
#include <gpui/text.h>
#include <gpui/window_policy.h>
#include <gpui/windows_application.h>
#include <gpui/windows_input.h>
#include <icu.h>
#include <imm.h>
#include <shellapi.h>
#include <wrl/client.h>
#include <wtsapi32.h>

#include <bit>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unordered_map>

#include "accessibility.h"
#include "commands.h"
#include "../../core/keys.h"
#include "../../timing.h"
#include "windows_services.h"
#include "../../renderer/d3d11/device.h"
namespace gpui {
using namespace win_graphics;
namespace {
void mapBounds(HWND from, HWND to, RECT& rect) {
  std::array<POINT, 2> ends{{{rect.left, rect.top}, {rect.right, rect.bottom}}};
  MapWindowPoints(from, to, ends.data(), static_cast<UINT>(ends.size()));
  rect = {ends[0].x, ends[0].y, ends[1].x, ends[1].y};
}
struct Editor {
  Editor() = default;
  Editor(const Editor&) = delete;
  Editor& operator=(const Editor&) = delete;
  Editor(Editor&&) = delete;
  Editor& operator=(Editor&&) = delete;
  HFONT font = nullptr;
  int fontHeight = 0;
  ~Editor() {
    if (font)
      DeleteObject(font);
  }
  HWND handle = nullptr;
  Id id = 0;
  bool syncing = false;
  std::unique_ptr<TextSystem> shaper;
  std::unique_ptr<TextClient> composing;
  std::string prefix, suffix;
  std::optional<std::string> delivered;
  unsigned changes = 0;
  void begin() {
    if (composing || !id)
      return;
    DWORD start = 0, end = 0;
    SendMessageW(handle, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
    auto initial = value();
    auto text = wide(initial);
    if (start > end || end > text.size())
      return;
    prefix = utf8(std::wstring_view(text).substr(0, start));
    suffix = utf8(std::wstring_view(text).substr(end));
    RECT r{};
    GetClientRect(handle, &r);
    if (!shaper)
      shaper = windows_text();
    auto client = std::make_unique<TextClient>(*shaper, std::max(1.f, float(r.right)), initial);
    client->select({prefix.size(), initial.size() - suffix.size()});
    composing = std::move(client);
  }
  void preview() {
    if (!composing)
      return;
    auto context = ImmGetContext(handle);
    if (!context)
      return;
    gpui::detail::ScopeExit release{[window = handle, context] {
      ImmReleaseContext(window, context);
    }};
    LONG bytes = ImmGetCompositionStringW(context, GCS_COMPSTR, nullptr, 0);
    if (bytes < 0 || bytes % 2)
      return;
    std::vector<unsigned char> buffer(static_cast<size_t>(bytes));
    auto written =
        bytes ? ImmGetCompositionStringW(context, GCS_COMPSTR, buffer.data(), static_cast<DWORD>(bytes)) : 0L;
    if (auto part = ime_composition_text(buffer, written))
      composing->mark(utf8(std::wstring(part->begin(), part->end())));
  }
  // Report the actual native edit coordinates in screen pixels. Defer to
  // EDIT when the service draws provisional text outside the edit buffer.
  bool imePosition(IMECHARPOSITION& position) const {
    if (!composing || position.dwSize < sizeof position)
      return false;
    auto range = composing->composition();
    if (!range)
      return false;
    auto mark = wide(composing->text().substr(range->first, range->last - range->first));
    auto offset = position.dwCharPos;
    if (offset > mark.size() || (offset < mark.size() && IS_LOW_SURROGATE(mark[offset])))
      return false;
    if (offset && value() != composing->text())
      return false;
    auto index = wide(prefix).size() + offset;
    auto point = SendMessageW(handle, EM_POSFROMCHAR, index, 0);
    POINT at{};
    if (point == -1) {
      if (GetFocus() != handle || !GetCaretPos(&at))
        return false;
    } else
      at = {short(LOWORD(point)), short(HIWORD(point))};
    RECT bounds{};
    if (!GetClientRect(handle, &bounds) || !ClientToScreen(handle, &at))
      return false;
    mapBounds(handle, nullptr, bounds);
    if (!PtInRect(&bounds, at))
      return false;
    position.pt = at;
    position.cLineHeight = DWORD(std::max(1, -fontHeight));
    position.rcDocument = bounds;
    return true;
  }
  void finish() {
    auto client = std::move(composing);
    if (!client || !id)
      return;
    auto finalText = value();
    if (finalText == delivered)
      client->cancel();
    else if (finalText.size() >= prefix.size() + suffix.size() && finalText.starts_with(prefix) &&
             finalText.ends_with(suffix))
      client->commit(finalText.substr(prefix.size(), finalText.size() - prefix.size() - suffix.size()));
    SendMessageW(GetParent(handle), WM_COMMAND, MAKEWPARAM(0, EN_CHANGE), reinterpret_cast<LPARAM>(handle));
  }
  bool alignSelection(bool erase, bool backward) {
    if (!id || composing || !IsWindowEnabled(handle) || (GetWindowLongW(handle, GWL_STYLE) & ES_READONLY))
      return false;
    auto text = wide(value());
    DWORD start = 0, end = 0;
    SendMessageW(handle, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
    if (start > end || end > text.size())
      return false;
    if (!erase && start == end && (start == 0 || end == text.size()))
      return false;
    auto originalStart = start, originalEnd = end;
    auto stops = graphemes(text);
    auto boundary = [&](DWORD i) {
      return !i || i == text.size() || (stops.empty() ? !IS_HIGH_SURROGATE(text[i - 1]) : stops[i]);
    };
    if (start == end && boundary(start)) {
      if (!erase)
        return false;
      if (backward && start)
        --start;
      else if (!backward && end < text.size())
        ++end;
      else
        return true;
    }
    while (!boundary(start))
      --start;
    while (!boundary(end))
      ++end;
    if (!erase && originalStart == originalEnd)
      start = end;
    // Keep undo, caret updates and the single EN_CHANGE owned by EDIT.
    if (start != originalStart || end != originalEnd)
      SendMessageW(handle, EM_SETSEL, start, end);
    if (!erase)
      return false;
    SendMessageW(handle, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L""));
    return true;
  }
  static LRESULT CALLBACK subclass(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    auto& self = *reinterpret_cast<Editor*>(data);
    // The EDIT control owns IME placement and text insertion. Leave it in
    // control when a native selection splits a shaping cluster.
    try {
      if (((msg == WM_CHAR && w == VK_BACK) ||
           (msg == WM_KEYDOWN && w == VK_DELETE && !(GetKeyState(VK_SHIFT) & keyDownMask))) &&
          !(GetKeyState(VK_CONTROL) & keyDownMask) && self.alignSelection(true, w == VK_BACK))
        return 0;
      if (msg == WM_PASTE || msg == WM_CUT || msg == WM_CLEAR || msg == WM_COPY ||
          (msg == WM_CHAR && w >= hostMetrics::firstPrintable && !IS_LOW_SURROGATE(w)))
        self.alignSelection(false, false);
      if (msg == WM_IME_REQUEST && w == IMR_QUERYCHARPOSITION && l &&
          self.imePosition(*reinterpret_cast<IMECHARPOSITION*>(l)))
        return TRUE;
      if (msg == WM_IME_NOTIFY && (w == IMN_OPENCANDIDATE || w == IMN_CHANGECANDIDATE)) {
        if (auto context = ImmGetContext(hwnd)) {
          for (DWORD i = 0; i < hostMetrics::candidateLists; ++i) {
            CANDIDATEFORM form{};
            if ((static_cast<DWORD>(l) & (1u << i)) &&
                ImmGetCandidateListW(context, i, nullptr, 0) > sizeof(CANDIDATELIST) &&
                ImmGetCandidateWindow(context, i, &form)) {
              PostMessageW(GetParent(hwnd), services::imeCandidatesChanged, 0, 0);
              break;
            }
          }
          ImmReleaseContext(hwnd, context);
        }
      }
      if (msg == WM_IME_STARTCOMPOSITION)
        self.begin();
      if (msg == WM_IME_COMPOSITION && (l & GCS_COMPSTR))
        self.preview();
    } catch (...) {
      self.composing.reset();
    }
    // The view already received these keys. A single-line EDIT only beeps.
    if (msg == WM_CHAR && (w == VK_RETURN || w == VK_ESCAPE) && !(GetWindowLongW(hwnd, GWL_STYLE) & ES_MULTILINE))
      return 0;
    auto result = DefSubclassProc(hwnd, msg, w, l);
    if ((msg == WM_KEYUP || msg == WM_LBUTTONUP || msg == EM_SETSEL) && self.id)
      PostMessageW(GetParent(hwnd), uia::syncEdit, 0, 0);
    if (msg == WM_IME_ENDCOMPOSITION || msg == WM_KILLFOCUS) {
      try {
        self.finish();
      } catch (...) {
        self.composing.reset();
      }
      // Apply any model change that was held back by the composition.
      InvalidateRect(GetParent(hwnd), nullptr, FALSE);
    }
    return result;
  }
  std::string value() const {
    std::wstring data(GetWindowTextLengthW(handle) + 1, L'\0');
    int length = GetWindowTextW(handle, data.data(), static_cast<int>(data.size()));
    return utf8({data.data(), size_t(length)});
  }
  static std::wstring nativeLines(std::wstring text, bool multiline) {
    if (!multiline || text.find(L'\n') == text.npos)
      return text;
    std::wstring result;
    result.reserve(text.size());
    for (auto ch : text) {
      if (ch == L'\n' && (result.empty() || result.back() != L'\r'))
        result += L'\r';
      result += ch;
    }
    return result;
  }
  std::wstring nativeText(const std::string& text) const {
    return nativeLines(display(text), (GetWindowLongW(handle, GWL_STYLE) & ES_MULTILINE) != 0);
  }
  // Preserve the original line endings outside the edited range.
  std::string modelValue() const {
    auto next = value();
    if (!delivered || delivered->find('\n') == std::string::npos)
      return next;
    const auto& old = *delivered;
    auto before = utf8(nativeText(old));
    if (before == old)
      return next;
    size_t prefixLength = 0, suffixLength = 0;
    auto common = std::min(before.size(), next.size());
    while (prefixLength < common && before[prefixLength] == next[prefixLength])
      ++prefixLength;
    while (suffixLength < common - prefixLength &&
           before[before.size() - 1 - suffixLength] == next[next.size() - 1 - suffixLength])
      ++suffixLength;
    std::string result;
    size_t original = 0, normalized = 0;
    bool crlf = old.find("\r\n") != old.npos;
    for (size_t j = 0; j < next.size(); ++j) {
      if (next[j] == '\r' && j + 1 < next.size() && next[j + 1] == '\n') {
        bool keep = crlf;
        if (j + 1 < prefixLength || j >= next.size() - suffixLength) {
          auto pos = j + 1 < prefixLength ? j : before.size() - (next.size() - j);
          while (normalized < pos && original < old.size()) {
            normalized += old[original] == '\n' && (!original || old[original - 1] != '\r') ? 2 : 1;
            ++original;
          }
          keep = original < old.size() && old[original] == '\r';
        }
        if (!keep)
          continue;
      }
      result += next[j];
    }
    return result;
  }
  static bool sameText(std::string_view a, std::string_view b) {
    // EDIT reports CRLF. A model may keep bare newlines for the same text.
    size_t i = 0, j = 0;
    auto skip = [](std::string_view s, size_t& at) {
      if (at + 1 < s.size() && s[at] == '\r' && s[at + 1] == '\n')
        ++at;
    };
    for (;; ++i, ++j) {
      skip(a, i);
      skip(b, j);
      if (i >= a.size() || j >= b.size())
        return i >= a.size() && j >= b.size();
      if (a[i] != b[j])
        return false;
    }
  }
  // The model is authoritative: it may clear, filter or reject typed text.
  void reset(const std::string& text) {
    std::wstring before(GetWindowTextLengthW(handle) + 1, L'\0');
    before.resize(GetWindowTextW(handle, before.data(), int(before.size())));
    DWORD start = 0, end = 0;
    SendMessageW(handle, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
    delivered = text;
    syncing = true;
    SetWindowTextW(handle, nativeText(text).c_str());
    syncing = false;
    std::wstring after(GetWindowTextLengthW(handle) + 1, L'\0');
    after.resize(GetWindowTextW(handle, after.data(), int(after.size())));
    // Stay in front of the same following text, or else at the same offset.
    auto keep = [&](size_t at) {
      auto tail = std::wstring_view(before).substr(std::min(at, before.size()));
      return after.ends_with(tail) ? after.size() - tail.size() : std::min(at, after.size());
    };
    auto last = keep(end), first = std::min(keep(start), last);
    SendMessageW(handle, EM_SETSEL, first, static_cast<LPARAM>(last));
    SendMessageW(handle, EM_SCROLLCARET, 0, 0);
  }
  void sync(HWND hwnd, const Window& window, float scale) {
    for (auto& node : window.scene.nodes) {
      if (node.id != window.focus || node.role != Role::edit)
        continue;
      if (handle && bool(GetWindowLongW(handle, GWL_STYLE) & ES_MULTILINE) != node.wrap) {
        finish();
        id = 0;
        DestroyWindow(handle);
        handle = nullptr;
        fontHeight = 0;
      }
      if (!handle) {
        DWORD style = node.wrap ? ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL | WS_VSCROLL : ES_AUTOHSCROLL;
        handle = CreateWindowExW(
            0, L"EDIT", L"", WS_CHILD | style, 0, 0, 0, 0, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!handle)
          throw std::runtime_error("native text field");
        if (!SetWindowSubclass(handle, subclass, 1, reinterpret_cast<DWORD_PTR>(this)))
          throw std::runtime_error("edit composition hook");
      }
      int height =
          -std::max(1, int(std::lround((node.fontSize > 0 ? node.fontSize : float(uiDefaults::fontSize)) * scale)));
      if (fontHeight != height) {
        auto next = CreateFontW(height,
                                0,
                                0,
                                0,
                                FW_NORMAL,
                                FALSE,
                                FALSE,
                                FALSE,
                                DEFAULT_CHARSET,
                                OUT_DEFAULT_PRECIS,
                                CLIP_DEFAULT_PRECIS,
                                DEFAULT_QUALITY,
                                DEFAULT_PITCH,
                                L"Segoe UI");
        if (!next)
          throw std::runtime_error("edit font");
        SendMessageW(handle, WM_SETFONT, reinterpret_cast<WPARAM>(next), TRUE);
        if (font)
          DeleteObject(font);
        font = next;
        fontHeight = height;
      }
      auto [x, y, w, h] = node.bounds;
      if (node.clip) {
        const auto& clip = *node.clip;
        float right = std::min(x + w, clip.x + clip.w), bottom = std::min(y + h, clip.y + clip.h);
        x = std::max(x, clip.x);
        y = std::max(y, clip.y);
        w = right - x;
        h = bottom - y;
        if (w <= hostMetrics::editorHorizontalPadding || h <= hostMetrics::editorVerticalPadding) {
          if (id != node.id) {
            finish();
            id = 0;
          }
          ShowWindow(handle, SW_HIDE);
          return;
        }
      }
      SetWindowPos(handle,
                   HWND_TOP,
                   int((x + hostMetrics::editorLeft) * scale),
                   int((y + hostMetrics::editorVerticalPadding / 2) * scale),
                   std::max(1, int((w - hostMetrics::editorHorizontalPadding) * scale)),
                   std::max(1, int((h - hostMetrics::editorVerticalPadding) * scale)),
                   SWP_NOACTIVATE | SWP_SHOWWINDOW);
      const auto text = repaired(node.text);
      if (id != node.id) {
        composing.reset();
        delivered = text;
        id = node.id;
        syncing = true;
        SetWindowTextW(handle, nativeText(text).c_str());
        syncing = false;
        SendMessageW(handle, EM_SETSEL, GetWindowTextLengthW(handle), GetWindowTextLengthW(handle));
        if (IsWindowVisible(hwnd))
          SetFocus(handle);
      } else if (GetFocus() == hwnd && IsWindowVisible(hwnd)) {
        // Restore focus within this window only. A repaint in a sibling
        // must never take focus from the active editor.
        SetFocus(handle);
      }
      if (!composing && delivered && !sameText(*delivered, text))
        reset(text);
      return;
    }
    if (id) {
      finish();
      id = 0;
      if (GetFocus() == handle)
        SetFocus(hwnd);
      ShowWindow(handle, SW_HIDE);
    }
  }
};
// A one-shot wait coalesces delayed frames and avoids the 10 ms WM_TIMER floor.
struct FrameClock {
  static constexpr UINT message = WM_APP + 119;

  HANDLE timer = nullptr;
  PTP_WAIT wait = nullptr;
  HMONITOR monitor = nullptr;
  unsigned hz = 60;
  bool armed = false;
  FrameClock() = default;
  FrameClock(const FrameClock&) = delete;
  FrameClock& operator=(const FrameClock&) = delete;
  ~FrameClock() { stop(); }
  void stop() {
    if (wait) {
      SetThreadpoolWait(wait, nullptr, nullptr);
      WaitForThreadpoolWaitCallbacks(wait, TRUE);
      CloseThreadpoolWait(wait);
      wait = nullptr;
    }
    if (timer) {
      CloseHandle(timer);
      timer = nullptr;
    }
    armed = false;
  }
  static void CALLBACK ready(PTP_CALLBACK_INSTANCE, void* data, PTP_WAIT, TP_WAIT_RESULT) {
    PostMessageW(static_cast<HWND>(data), message, 0, 0);
  }
  void refresh(HWND hwnd) {
    auto current = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    if (monitor == current)
      return;
    monitor = current;
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    hz = GetMonitorInfoW(current, &info) && EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode) &&
                 mode.dmDisplayFrequency >= 24 && mode.dmDisplayFrequency <= 1000
             ? mode.dmDisplayFrequency
             : 60;
  }
  static constexpr LONGLONG period(unsigned rate) { return (10000000LL + rate / 2) / rate; }
  void schedule(HWND hwnd, bool active) {
    if (!active) {
      if (timer)
        stop();
      return;
    }
    if (armed)
      return;
    if (!timer) {
      refresh(hwnd);
      timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
      if (!timer)
        timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
      wait = CreateThreadpoolWait(ready, hwnd, nullptr);
      if (!timer || !wait) {
        stop();
        throw std::runtime_error("frame clock");
      }
    }
    LARGE_INTEGER due{};
    due.QuadPart = -period(hz);
    if (!SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE))
      throw std::runtime_error("frame timer");
    armed = true;
    SetThreadpoolWait(wait, timer, nullptr);
  }
};
static_assert(FrameClock::period(120) == 83333 && FrameClock::period(60) == 166667);
struct Native {
  DesktopWindow desktop;
  bool hovering = false;
  HWND tip = nullptr;
  std::wstring tipText;
  void dismissTip() {
    if (auto h = std::exchange(tip, nullptr); h && IsWindow(h))
      DestroyWindow(h);
    tipText.clear();
  }
  void showTip(HWND owner, float x, float y) {
    dismissTip();
    auto id = window.scene.hit(x, y);
    if (!id || window.pressed)
      return;
    for (auto& n : window.scene.nodes)
      if (n.id == id && detail::is_control(n) && !n.help.empty()) {
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_WIN95_CLASSES};
        if (!InitCommonControlsEx(&controls))
          return;
        tipText = display(n.help);
        tip = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                              TOOLTIPS_CLASSW,
                              nullptr,
                              WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
                              CW_USEDEFAULT,
                              CW_USEDEFAULT,
                              CW_USEDEFAULT,
                              CW_USEDEFAULT,
                              owner,
                              nullptr,
                              GetModuleHandleW(nullptr),
                              nullptr);
        if (!tip)
          return;
        TOOLINFOW tool{};
        // Version 5 common controls reject the v6 reserved field in an
        // unmanifested consumer. All fields used here fit the v2 prefix.
        tool.cbSize = TTTOOLINFOW_V2_SIZE;
        tool.hwnd = owner;
        tool.uId = 1;
        tool.uFlags = TTF_TRACK | TTF_ABSOLUTE;
        tool.lpszText = tipText.data();
        auto data = reinterpret_cast<LPARAM>(&tool);
        if (!SendMessageW(tip, TTM_ADDTOOLW, 0, data)) {
          dismissTip();
          return;
        }
        POINT p{};
        GetCursorPos(&p);
        SendMessageW(tip, TTM_SETMAXTIPWIDTH, 0, LPARAM(hostMetrics::tooltipMaxWidth * scale));
        SendMessageW(tip, TTM_TRACKPOSITION, 0, MAKELPARAM(p.x + 10, p.y + 20));
        SendMessageW(tip, TTM_TRACKACTIVATE, TRUE, data);
        break;
      }
  }
  std::shared_ptr<uia::Tree> accessibility = std::make_shared<uia::Tree>();
  ComPtr<IRawElementProviderSimple> root;
  std::optional<Rect> notifyingBounds;
  Editor editor;
  Target target;
  App& app;
  View& view;
  Frame frame;
  Window& window = frame.window;
  float scale = 1;
  std::exception_ptr& failure;
  std::function<void(bool)> recover;
  bool automatic = false;
  bool suspended = false;
  wchar_t high = 0;
  Shortcuts shortcuts;
  bool closed = false, powerSuspended = false, prompting = false;
  bool closeAfterPrompt = false;
  HPOWERNOTIFY sourceNotify{}, saverNotify{};
  bool sessionRegistered = false, disconnected = false, locked = false;
  std::shared_ptr<int> lifetime = std::make_shared<int>(0);
  void queuePaths(HWND hwnd, std::vector<std::string> paths) {
    if (closed || paths.empty())
      return;
    app.defer([this, hwnd, weak = std::weak_ptr(lifetime), paths = std::move(paths)]() mutable {
      // Native and all callbacks run on the same STA thread.
      if (weak.lock())
        deliver(hwnd, std::move(paths));
    });
  }
  // Paths without a position, such as those from a dialog, go to the cursor.
  void deliver(HWND hwnd, std::vector<std::string> paths, std::optional<std::pair<float, float>> dropped = {}) {
    if (closed || paths.empty() || !view.accepts_files())
      return;
    Event event{Kind::drop};
    event.files = paths;
    if (!dropped)
      dropped = window.cursor;
    if (dropped)
      std::tie(event.x, event.y) = *dropped;
    window.dispatch(event);
    if (!closed && !window.propagation_stopped() && !window.default_prevented())
      view.files_received(std::move(paths));
    if (!closed)
      InvalidateRect(hwnd, nullptr, FALSE);
  }
  void prompt(HWND hwnd) {
    if (prompting || closed)
      return;
    std::wstring path(hostMetrics::pathCapacity, 0);
    OPENFILENAMEW open{};
    open.lStructSize = sizeof open;
    open.hwndOwner = hwnd;
    open.lpstrFile = path.data();
    open.nMaxFile = DWORD(path.size());
    open.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT;
    prompting = true;
    bool selected = GetOpenFileNameW(&open) != FALSE;
    prompting = false;
    // The modal loop can destroy the owner before control returns.
    if (closed)
      return;
    if (std::exchange(closeAfterPrompt, false)) {
      DestroyWindow(hwnd);
      return;
    }
    if (selected)
      queuePaths(hwnd, {win_graphics::utf8(path.c_str())});
    else if (auto error = CommDlgExtendedError())
      std::cerr << "Open dialog failed " << error << "\n";
  }
  static bool windows_down() { return ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & keyDownMask) != 0; }
  std::optional<Id> announced;
  bool shortcut(HWND hwnd, unsigned key, bool control, bool shift, bool alt, Tick now, bool repeat) {
    Event keystroke{Kind::key_down, 0, 0, {}, Pointer::mouse, 0, 0, key, control, shift, alt};
    keystroke.repeat = repeat;
    keystroke.win = windows_down();
    if (editor.id && (editor.composing || (control && alt)))
      keystroke.preference = InputPreference::characters;
    activation.focus_changed();
    if (view.intercept_key(keystroke) || closed)
      return true;
    if (keystroke.win) {
      shortcuts.reset();
      return false;
    }
    if (!editor.id && !editor.composing && !repeat && !(control && alt) && key != VK_CONTROL && key != VK_SHIFT &&
        key != VK_MENU && view.key(key, control, shift, alt, now)) {
      shortcuts.reset();
      if (!closed && desktop.valid() &&
          WindowsApplication::get(app).cursor_hide_mode() == CursorHideMode::typingAndActions)
        desktop.hide_cursor_until_move();
      InvalidateRect(hwnd, nullptr, FALSE);
      return true;
    }
    auto command = shortcuts.key(
        key, control, shift, alt, editor.id != 0, bool(editor.composing), now, view.accepts_files(), repeat);
    if (command == Command::open) {
      prompt(hwnd);
      return true;
    }
    if (command == Command::search) {
      for (auto& node : window.scene.nodes)
        if (node.role == Role::edit && window.focus_eligible(node.id)) {
          window.focus = node.id;
          InvalidateRect(hwnd, nullptr, FALSE);
          return true;
        }
      return false;
    }
    if (command == Command::refresh)
      send(hwnd, {Kind::refresh});
    return command != Command::pass;
  }
  static bool systemAlt(UINT msg, LPARAM l) {
    constexpr LPARAM contextCode = LPARAM(1) << 29;
    return (GetKeyState(VK_MENU) & keyDownMask) != 0 ||
           ((msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) && (l & contextCode));
  }
  void sendKey(HWND hwnd, Kind kind, UINT msg, WPARAM w, LPARAM l) {
    Event key{kind,
              0,
              0,
              {},
              Pointer::mouse,
              0,
              0,
              unsigned(w),
              bool(GetKeyState(VK_CONTROL) & keyDownMask),
              bool(GetKeyState(VK_SHIFT) & keyDownMask),
              systemAlt(msg, l)};
    key.repeat = kind == Kind::key_down && (l & keyRepeatMask) != 0;
    send(hwnd, std::move(key));
  }
  // Offer a key to the view before Windows translates it. The focused EDIT
  // receives its own messages, so mirror those to the view as well.
  bool filterKey(HWND hwnd, const MSG& m) {
    const bool down = m.message == WM_KEYDOWN || m.message == WM_SYSKEYDOWN;
    const bool up = m.message == WM_KEYUP || m.message == WM_SYSKEYUP;
    if (!down && !up)
      return false;
    const bool edit = m.hwnd != hwnd;
    if (edit && (editor.composing || m.wParam == VK_PROCESSKEY))
      return false;
    if (edit && (m.wParam == VK_SHIFT || m.wParam == VK_CONTROL || m.wParam == VK_MENU || m.wParam == VK_CAPITAL ||
                 m.wParam == VK_LWIN || m.wParam == VK_RWIN)) {
      sendKey(hwnd, Kind::modifiers_changed, m.message, m.wParam, m.lParam);
      return false;
    }
    if (down) {
      if (native_system_key(m.message, m.wParam, m.lParam))
        return false;
      auto held = [](int vk) {
        return (GetKeyState(vk) & keyDownMask) != 0;
      };
      if (shortcut(hwnd,
                   unsigned(m.wParam),
                   held(VK_CONTROL),
                   held(VK_SHIFT),
                   systemAlt(m.message, m.lParam),
                   Tick(GetTickCount64()),
                   (m.lParam & keyRepeatMask) != 0))
        return true;
    }
    if (edit && !closed)
      sendKey(hwnd, down ? Kind::key_down : Kind::key_up, m.message, m.wParam, m.lParam);
    return false;
  }
  Native(Device& d, App& a, View& v, std::exception_ptr& error) : target(d), app(a), view(v), failure(error) {}
  bool paused() const { return powerSuspended || disconnected || locked || suspended; }
  FrameClock frames;
  bool animating = false;
  services::Tray tray;
  void syncNotification(HWND hwnd, std::wstring text) {
    if (!tray.sync(hwnd, text, text.empty() ? std::wstring{} : display(view.title()), Shell_NotifyIconW))
      std::cerr << "Shell notification unavailable\n";
  }
  float previousTextScale = 1;
  uintptr_t previousMonitor = 0;
  void paint(HWND hwnd, float replayScale = 0) {
    RECT r{};
    GetClientRect(hwnd, &r);
    if (paused() || !r.right || !r.bottom)
      return;
    FrameRequest request{};
    if (desktop.valid()) {
      request = desktop.consume_request();
      if (request.source == FrameSource::paint && view.animating())
        request.source = FrameSource::animation;
      if (request.force)
        frame.invalidate();
      desktop.prepare_frame(request);
      if (closed)
        return;
      view.prepare_frame(request);
      if (closed)
        return;

      auto monitor = reinterpret_cast<uintptr_t>(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST));
      if (monitor != previousMonitor) {
        previousMonitor = monitor;
        view.display_changed(monitor);
      }
      if (closed)
        return;
      view.frame_requested(Tick(GetTickCount64()));
      if (closed)
        return;
    }
    scale = replayScale > 0 ? replayScale : float(GetDpiForWindow(hwnd)) / USER_DEFAULT_SCREEN_DPI;
    std::string causes;
    for (int attempt = 0;; ++attempt) {
      target.presentationFailed = false;
      try {
        target.resize(hwnd, r.right, r.bottom);
        frame.present(
            view,
            target,
            Surface{static_cast<float>(r.right) / scale, static_cast<float>(r.bottom) / scale, scale, {}, {}});
        if (desktop.valid())
          view.drawn({request, unsigned(attempt + 1), target.software()});
        if (closed)
          return;
        break;
      } catch (const GraphicsError&) {
        const auto& error = gpui::detail::caught<GraphicsError>();
        bool lost = error.code == DXGI_ERROR_DEVICE_REMOVED || error.code == DXGI_ERROR_DEVICE_RESET ||
                    error.code == DXGI_ERROR_DEVICE_HUNG || error.code == D2DERR_RECREATE_TARGET;
        bool fallback = automatic && !target.software() &&
                        ((lost && attempt == 1) ||
                         (target.presentationFailed &&
                          (error.code == DXGI_ERROR_UNSUPPORTED || error.code == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE)));
        causes += std::string(target.software() ? "WARP " : "hardware ") + error.what() + ". ";
        if (!recover || attempt >= 2 || (!fallback && (!lost || attempt)))
          throw GraphicsError(error.code, causes);
        std::cerr << causes << (fallback ? "Trying WARP" : "Recreating device") << "\n";
        try {
          recover(fallback);
        } catch (const GraphicsError&) {
          const auto& next = gpui::detail::caught<GraphicsError>();
          throw GraphicsError(next.code, causes + next.what());
        }
      }
    }
    syncScroll(hwnd);
    auto message = WindowsApplication::get(app).notification_for(desktop);
    syncNotification(hwnd, display(message ? *message : view.notification()));
    animating = view.animating();
    frames.schedule(hwnd, animating || scrollTimer);
    editor.sync(hwnd, window, scale);
    if (root)
      publish(hwnd);
  }
  SCROLLINFO bar{};
  double units = 1;
  float position = 0;
  void syncScroll(HWND hwnd) {
    auto& scroll = window.scene.vertical;
    if (!scroll) {
      if (bar.cbSize)
        ShowScrollBar(hwnd, SB_VERT, FALSE);
      bar = {};
      return;
    }
    units = std::max(1., double(scroll->extent) / hostMetrics::scrollRange);
    position = std::clamp(scroll->position, 0.f, scroll->limit());
    SCROLLINFO next{};
    next.cbSize = sizeof(next);
    next.fMask = SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL;
    next.nPage = UINT(std::max(1L, std::lround(scroll->viewport / units)));
    next.nMax = int(std::lround(scroll->limit() / units)) + int(next.nPage) - 1;
    next.nPos = int(std::lround(position / units));
    if (bar.cbSize && next.nMax == bar.nMax && next.nPage == bar.nPage && next.nPos == bar.nPos)
      return;
    bar = next;
    SetScrollInfo(hwnd, SB_VERT, &bar, TRUE);
  }
  void scrollByCommand(HWND hwnd, UINT command) {
    auto& scroll = window.scene.vertical;
    if (!scroll)
      return;
    float offset = position;
    switch (command) {
      case SB_TOP:
        offset = 0;
        break;
      case SB_BOTTOM:
        offset = scroll->limit();
        break;
      case SB_LINEUP:
        offset -= hostMetrics::scrollStep;
        break;
      case SB_LINEDOWN:
        offset += hostMetrics::scrollStep;
        break;
      case SB_PAGEUP:
        offset -= scroll->viewport;
        break;
      case SB_PAGEDOWN:
        offset += scroll->viewport;
        break;
      case SB_THUMBPOSITION:
      case SB_THUMBTRACK: {
        // HIWORD(wParam) truncates long lists at 16 bits.
        SCROLLINFO tracking{};
        tracking.cbSize = sizeof(tracking);
        tracking.fMask = SIF_TRACKPOS;
        if (!GetScrollInfo(hwnd, SB_VERT, &tracking))
          return;
        offset = float(tracking.nTrackPos * units);
        break;
      }
      default:
        return;
    }
    position = std::clamp(offset, 0.f, scroll->limit());
    send(hwnd, {Kind::scroll_to, 0, position});
  }
  void publishEdit(uia::Node& node, bool multiline, float fontSize) {
    auto snapshot = std::make_shared<uia::EditSnapshot>();
    auto& text = node.value;
    auto boundaries = graphemes(text);
    for (int i = 1; i <= int(text.size()); ++i)
      if (boundaries.empty() ? !IS_HIGH_SURROGATE(text[i - 1]) : boundaries[i])
        snapshot->stops.push_back(i);
    bool active = editor.id == node.id && editor.handle && !editor.composing;
    DWORD start = 0, end = 0;
    POINT origin{};
    if (active) {
      SendMessageW(editor.handle, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
      ClientToScreen(editor.handle, &origin);
    }
    auto& stops = snapshot->stops;
    auto stop = [&](DWORD pos) {
      return int(std::upper_bound(stops.begin(), stops.end(), int(std::min<size_t>(pos, text.size()))) -
                 stops.begin()) -
             1;
    };
    snapshot->first = stop(start);
    snapshot->last = stop(end);
    // Use native character positions where EDIT exposes them. DirectWrite
    // supplies fallback advances for unfocused controls and the final caret.
    ComPtr<IDWriteTextLayout> layout;
    if (!text.empty()) {
      check(target.d.dw->CreateTextLayout(
          text.data(),
          UINT32(text.size()),
          target.d.font.Get(),
          multiline ? std::max(1.f, float(node.bounds.width / scale) - 2 * hostMetrics::editorHorizontalPadding)
                    : hostMetrics::textExtent,
          multiline ? hostMetrics::textExtent : 100.f,
          &layout));
      if (fontSize > 0)
        check(layout->SetFontSize(fontSize, {0, UINT32(text.size())}));
      if (multiline) {
        check(layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP));
        check(layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR));
      }
    }
    double offset = node.bounds.left + hostMetrics::editorLeft * scale;
    double top = node.bounds.top + 4 * scale;
    if (multiline)
      snapshot->lineHeight = hostMetrics::editLineHeight * scale;
    for (int unit : stops) {
      float cx = 0, cy = 0;
      DWRITE_HIT_TEST_METRICS metrics{};
      if (layout)
        check(layout->HitTestTextPosition(UINT32(unit), FALSE, &cx, &cy, &metrics));
      auto pos = active ? SendMessageW(editor.handle, EM_POSFROMCHAR, unit, 0) : -1;
      if (pos != -1)
        offset = static_cast<float>(origin.x) + static_cast<float>(short(LOWORD(pos))) - cx * scale;
      snapshot->x.push_back(offset + cx * scale);
      if (multiline) {
        if (metrics.height > 0)
          snapshot->lineHeight = metrics.height * scale;
        if (pos != -1)
          top = static_cast<float>(origin.y) + static_cast<float>(short(HIWORD(pos))) - cy * scale;
        snapshot->y.push_back(top + cy * scale);
      }
    }
    node.edit = std::move(snapshot);
  }
  void publish(HWND hwnd) {
    RECT rect{};
    GetClientRect(hwnd, &rect);
    POINT origin{};
    ClientToScreen(hwnd, &origin);
    const bool offscreen = paused() || IsIconic(hwnd) || !IsWindowVisible(hwnd);
    bool focused = !offscreen && (GetFocus() == hwnd || (editor.handle && GetFocus() == editor.handle));
    auto accessibleFocus = window.scene.accessible_focus(window.focus);
    std::vector<uia::Node> nodes{{0,
                                  0,
                                  Role::label,
                                  display(desktop.valid() ? desktop.snapshot().title : view.title()),
                                  {},
                                  {double(origin.x), double(origin.y), double(rect.right), double(rect.bottom)},
                                  focused && !window.focus}};
    for (auto& item : window.scene.nodes) {
      if (!item.id || item.role == Role::label)
        continue;
      auto b = item.bounds;
      auto clip = item.clip.value_or(
          Rect{0, 0, static_cast<float>(rect.right) / scale, static_cast<float>(rect.bottom) / scale});
      auto x = std::max(b.x, clip.x), y = std::max(b.y, clip.y);
      auto w = std::min(b.x + b.w, clip.x + clip.w) - x, h = std::min(b.y + b.h, clip.y + clip.h) - y;
      if (w <= 0 || h <= 0)
        continue;
      auto pixels = device_bounds({x, y, w, h}, scale);
      if (pixels.w <= 0 || pixels.h <= 0)
        continue;
      nodes.push_back(
          {item.id,
           0,
           item.role,
           display(item.accessibleName.empty() ? item.text : item.accessibleName.str()),
           item.role == Role::edit ? Editor::nativeLines(display(item.text), item.wrap) : std::wstring{},
           {static_cast<float>(origin.x) + pixels.x, static_cast<float>(origin.y) + pixels.y, pixels.w, pixels.h},
           focused && accessibleFocus == item.id});
      if (item.role == Role::edit)
        publishEdit(nodes.back(), item.wrap, item.fontSize);
      nodes.back().parent = item.parent;
      nodes.back().checked = item.checked;
      nodes.back().selected = item.selected;
      if (item.range)
        nodes.back().range = *item.range;
      nodes.back().help = display(item.help);
      nodes.back().accelerator = display(item.accelerator);
      nodes.back().automationId = display(item.automationId);
      nodes.back().disabled = item.ariaDisabled;
      nodes.back().position = item.setPosition;
      nodes.back().setSize = item.setSize;
      auto& node = nodes.back();
      node.level = item.ariaLevel;
      node.orientation = item.orientation;
      if (!item.ariaValue.empty() && item.role != Role::edit)
        node.value = display(item.ariaValue);
      auto property = [&](const wchar_t* key, int value) {
        if (value > 0)
          node.ariaProperties += std::wstring(key) + L"=" + std::to_wstring(value) + L";";
      };
      property(L"rowcount", item.ariaRowCount);
      property(L"colcount", item.ariaColumnCount);
      property(L"rowindex", item.ariaRowIndex);
      property(L"colindex", item.ariaColumnIndex);
      if (item.expanded)
        node.ariaProperties += *item.expanded ? L"expanded=true;" : L"expanded=false;";
    }
    // Promote surviving descendants when clipping removed their parent.
    gpui::detail::IdIndex shown;
    shown.reserve(nodes.size());
    for (size_t i = 0; i < nodes.size(); ++i)
      shown.add(nodes[i].id, i);
    shown.sort();
    for (auto& n : nodes)
      if (n.parent && !shown.find(n.parent))
        n.parent = 0;
    std::optional<Id> current;
    for (const auto& node : nodes)
      if (node.focused)
        current = node.id;
    auto rootRect = nodes.front().bounds;
    auto changes = accessibility->publish(hwnd, std::move(nodes), window.scene.vertical, offscreen);
    Rect bounds{float(rootRect.left), float(rootRect.top), float(rootRect.width), float(rootRect.height)};
    // A UIA client can synchronously query focus during publication. Keep
    // the committed tree available, without reentering the view callback.
    if (notifyingBounds) {
      if (*notifyingBounds != bounds)
        PostMessageW(hwnd, uia::syncEdit, 0, 0);
    } else {
      notifyingBounds = bounds;
      gpui::detail::ScopeExit reset{[this] {
        notifyingBounds.reset();
      }};
      view.accessibility_bounds(bounds);
    }
    // Commit the complete snapshot before raising events. A client may
    // synchronously ask for the changed value or navigate the new tree.
    auto source = root;
    if (source && UiaClientsAreListening()) {
      if (changes.visibility) {
        VARIANT before{}, after{};
        before.vt = after.vt = VT_BOOL;
        before.boolVal = offscreen ? VARIANT_FALSE : VARIANT_TRUE;
        after.boolVal = offscreen ? VARIANT_TRUE : VARIANT_FALSE;
        UiaRaiseAutomationPropertyChangedEvent(source.Get(), UIA_IsOffscreenPropertyId, before, after);
      }
      if (changes.structure)
        UiaRaiseStructureChangedEvent(source.Get(), StructureChangeType_ChildrenInvalidated, nullptr, 0);
      for (auto& change : changes.ranges) {
        ComPtr<IRawElementProviderSimple> provider;
        provider = uia::make_owned<uia::Provider>(accessibility, change.id, change.generation);
        VARIANT before{}, after{};
        before.vt = after.vt = VT_R8;
        before.dblVal = change.before;
        after.dblVal = change.after;
        UiaRaiseAutomationPropertyChangedEvent(provider.Get(), UIA_RangeValueValuePropertyId, before, after);
      }
      for (auto& change : changes.selected) {
        ComPtr<IRawElementProviderSimple> provider;
        provider = uia::make_owned<uia::Provider>(accessibility, change.id, change.generation);
        VARIANT before{}, after{};
        before.vt = after.vt = VT_BOOL;
        before.boolVal = change.checked ? VARIANT_FALSE : VARIANT_TRUE;
        after.boolVal = change.checked ? VARIANT_TRUE : VARIANT_FALSE;
        UiaRaiseAutomationPropertyChangedEvent(provider.Get(), UIA_SelectionItemIsSelectedPropertyId, before, after);
        UiaRaiseAutomationEvent(provider.Get(),
                                change.checked ? UIA_SelectionItem_ElementSelectedEventId
                                               : UIA_SelectionItem_ElementRemovedFromSelectionEventId);
      }
      for (auto& change : changes.toggles) {
        ComPtr<IRawElementProviderSimple> provider;
        provider = uia::make_owned<uia::Provider>(accessibility, change.id, change.generation);
        VARIANT before{}, after{};
        before.vt = after.vt = VT_I4;
        before.lVal = change.checked ? ToggleState_Off : ToggleState_On;
        after.lVal = change.checked ? ToggleState_On : ToggleState_Off;
        UiaRaiseAutomationPropertyChangedEvent(provider.Get(), UIA_ToggleToggleStatePropertyId, before, after);
      }
      for (const auto& change : changes.properties) {
        ComPtr<IRawElementProviderSimple> provider;
        provider = uia::make_owned<uia::Provider>(accessibility, change.id, change.generation);
        VARIANT before{}, after{};
        before.vt = after.vt = VT_BSTR;
        before.bstrVal = SysAllocString(change.before.c_str());
        after.bstrVal = SysAllocString(change.after.c_str());
        if (before.bstrVal && after.bstrVal)
          UiaRaiseAutomationPropertyChangedEvent(provider.Get(), change.property, before, after);
        VariantClear(&before);
        VariantClear(&after);
        if (change.property == UIA_ValueValuePropertyId)
          UiaRaiseAutomationEvent(provider.Get(), UIA_Text_TextChangedEventId);
      }
      for (auto [key, version] : changes.selections) {
        ComPtr<IRawElementProviderSimple> provider;
        provider = uia::make_owned<uia::Provider>(accessibility, key, version);
        UiaRaiseAutomationEvent(provider.Get(), UIA_Text_TextSelectionChangedEventId);
      }
    }
    if (std::exchange(announced, current) != current && current && UiaClientsAreListening()) {
      unsigned generation = 0;
      {
        std::lock_guard guard(accessibility->lock);
        for (auto& node : accessibility->nodes)
          if (node.id == *current)
            generation = node.generation;
      }
      // A client can reenter the provider synchronously.
      ComPtr<IRawElementProviderSimple> provider;
      provider = uia::make_owned<uia::Provider>(accessibility, *current, generation);
      UiaRaiseAutomationEvent(provider.Get(), UIA_AutomationFocusChangedEventId);
    }
  }
  std::function<void(Lifecycle)> onLife = {};
  void changed(WindowChange kind) {
    desktop.notify(kind);
    if (closed)
      return;
    WindowsApplication::get(app).changed(kind);
    if (closed)
      return;
    view.changed(kind);
    if (!onLife || closed)
      return;
    if (kind == WindowChange::suspend)
      onLife(Lifecycle::suspended);
    if (kind == WindowChange::resume)
      onLife(Lifecycle::resumed);
  }
  TouchScroll pan;
  KeyboardActivation activation;
  std::optional<LPARAM> lastMouse;
  bool scrollTimer = false;
  void stop_scroll(HWND hwnd) {
    scrollTimer = false;
    if (!animating)
      frames.schedule(hwnd, false);
    pan.reset();
  }
  void wheel(HWND hwnd, WPARAM w, LPARAM l, bool horizontal) {
    stop_scroll(hwnd);
    POINT point{short(LOWORD(l)), short(HIWORD(l))};
    ScreenToClient(hwnd, &point);
    float delta = float(GET_WHEEL_DELTA_WPARAM(w)) / WHEEL_DELTA;
    Event e{horizontal ? Kind::horizontal_wheel : Kind::wheel, horizontal ? delta : 0.f, horizontal ? 0.f : delta};
    e.scroll = Event::Scroll{static_cast<float>(point.x) / scale,
                             static_cast<float>(point.y) / scale,
                             e.x,
                             e.y,
                             GET_WHEEL_DELTA_WPARAM(w) % WHEEL_DELTA != 0};
    e.control = (w & MK_CONTROL) != 0;
    e.shift = (w & MK_SHIFT) != 0;
    e.win = windows_down();
    e.alt = (GetKeyState(VK_MENU) & keyDownMask) != 0;
    UINT amount = 3;
    SystemParametersInfoW(horizontal ? SPI_GETWHEELSCROLLCHARS : SPI_GETWHEELSCROLLLINES, 0, &amount, 0);
    e.scroll->units = wheel_scroll_delta(horizontal || e.shift, delta, amount);
    send(hwnd, e);
  }
  void send(HWND hwnd, Event e) {
    if (e.kind == Kind::key_down || e.kind == Kind::key_up || e.kind == Kind::modifiers_changed)
      e.win = windows_down();
    if (e.kind == Kind::key_down)
      if (auto events = app.find_service<ApplicationEvents>(); events && events->dispatch_keystroke(app, e)) {
        activation.focus_changed();
        return;
      }
    if (closed)
      return;
    if (e.pointer == Pointer::mouse && (e.kind == Kind::wheel || e.kind == Kind::horizontal_wheel)) {
      INPUT_MESSAGE_SOURCE source{};
      if (GetCurrentInputMessageSource(&source)) {
        e.scrollSource = source.deviceType == IMDT_TOUCH      ? ScrollSource::touch
                         : source.deviceType == IMDT_PEN      ? ScrollSource::pen
                         : source.deviceType == IMDT_TOUCHPAD ? ScrollSource::touchpad
                         : source.deviceType == IMDT_MOUSE    ? ScrollSource::wheel
                                                              : ScrollSource::unknown;
      }
    }
    if (desktop.filter_input(e) || closed) {
      if (e.kind == Kind::key_down || e.kind == Kind::key_up || e.kind == Kind::cancel)
        activation.focus_changed();
      return;
    }
    auto beforeFocus = window.focus;
    bool fire = activation.feed(e, editor.id ? 0 : beforeFocus);
    bool stopped = false;
    auto id = window.route(e, [&](Id target, Phase phase, const Event& event) {
      stopped = view.on_route(target, phase, event);
      return stopped;
    });
    stopped = stopped || window.propagation_stopped() || window.default_prevented();
    if (!closed && !stopped)
      view.event(e, id);
    if (closed)
      return;
    if (window.focus != beforeFocus || stopped)
      activation.focus_changed();
    if (fire && !stopped && beforeFocus == window.focus) {
      for (auto& item : window.scene.nodes) {
        if (item.id != window.focus)
          continue;
        Event click{Kind::activate};
        click.code = e.code;
        click.click = KeyboardClick{e.code == VK_SPACE ? KeyboardButton::space : KeyboardButton::enter, item.bounds};
        send(hwnd, std::move(click));
        return;
      }
    }
    InvalidateRect(hwnd, nullptr, FALSE);
  }
  LRESULT message(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    // Child destruction and nested message loops can still send messages
    // after WM_DESTROY. Never reenter the view or recreate its provider.
    if (closed) {
      if (msg == WM_DROPFILES) {
        DragFinish(reinterpret_cast<HDROP>(w));
        return 0;
      }
      if (msg == WM_CLOSE || msg == WM_DESTROY)
        return 0;
      return DefWindowProcW(hwnd, msg, w, l);
    }
    auto [x, y] = logical_pointer({float(short(LOWORD(l))), float(short(HIWORD(l)))}, scale);
    if (desktop.valid()) {
      switch (msg) {
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
        case WM_KEYDOWN:
        case WM_KEYUP:
          if (w == VK_SHIFT || w == VK_CONTROL || w == VK_MENU || w == VK_CAPITAL || w == VK_LWIN || w == VK_RWIN) {
            send(hwnd,
                 {Kind::modifiers_changed,
                  0,
                  0,
                  {},
                  Pointer::mouse,
                  0,
                  0,
                  unsigned(w),
                  bool(GetKeyState(VK_CONTROL) & keyDownMask),
                  bool(GetKeyState(VK_SHIFT) & keyDownMask),
                  bool(GetKeyState(VK_MENU) & keyDownMask)});
            if (closed)
              return 0;
          } else if (msg == WM_SYSKEYDOWN && !native_system_key(msg, w, l)) {
            sendKey(hwnd, Kind::key_down, msg, w, l);
            if (closed)
              return 0;
          }
          break;
        case WM_ACTIVATEAPP:
          if (onLife)
            onLife(w ? Lifecycle::activated : Lifecycle::deactivated);
          break;
        case WM_ACTIVATE:
          dismissTip();
          changed(LOWORD(w) == WA_INACTIVE ? WindowChange::deactivated : WindowChange::activated);
          break;
        case WM_SHOWWINDOW:
          changed(w ? WindowChange::shown : WindowChange::hidden);
          break;
        case WM_MOVE:
          if (frames.armed)
            frames.refresh(hwnd);
          changed(WindowChange::moved);
          break;
        case WM_SIZE:
          changed(WindowChange::resized);
          break;
        case WM_DISPLAYCHANGE:
          frames.monitor = nullptr;
          if (frames.armed)
            frames.refresh(hwnd);
          changed(WindowChange::display);
          break;
        case WM_SETTINGCHANGE: {
          float next = windows_info().textScale;
          if (services::scale_changed(previousTextScale, next))
            changed(WindowChange::textScale);
          if (closed)
            return 0;
          [[fallthrough]];
        }
        case WM_THEMECHANGED:
          if (desktop.valid())
            desktop.dark_titlebar(WindowsApplication::get(app).window_appearance());
          changed(WindowChange::appearance);
          break;
        case WM_DPICHANGED:
          changed(WindowChange::scale);
          break;
        case WM_INPUTLANGCHANGE:
          changed(WindowChange::keyboard);
          break;
        case WM_POWERBROADCAST:
          changed(services::power_change(w));
          break;
        case WM_NCMOUSEMOVE: {
          // Returning to the same client coordinate is still a new movement.
          lastMouse.reset();
          TRACKMOUSEEVENT tracking{sizeof(TRACKMOUSEEVENT), TME_NONCLIENT | TME_LEAVE, hwnd, 0};
          TrackMouseEvent(&tracking);
          break;
        }
        case WM_NCMOUSELEAVE:
          lastMouse.reset();
          break;
        case WM_MOUSEMOVE:
          if (lastMouse != l)
            desktop.cursor_moved();
          lastMouse = l;
          if (!std::exchange(hovering, true))
            changed(WindowChange::hover);
          break;
        case WM_MOUSELEAVE:
          lastMouse.reset();
          if (std::exchange(hovering, false))
            changed(WindowChange::leave);
          break;
      }
      if (closed)
        return 0;
    }
    switch (msg) {
      case WM_INITMENUPOPUP:
        if (desktop.valid() && !HIWORD(l)) {
          auto& menuApp = WindowsApplication::get(app);
          menuApp.will_open_app_menu();
          if (closed)
            return 0;
          view.menu_opening();
          if (closed)
            return 0;
          auto menu = reinterpret_cast<HMENU>(w);
          auto entries = desktop.menu();
          auto update = [&](auto& self, const std::vector<MenuItem>& items) -> void {
            for (auto& item : items) {
              if (!item.children.empty())
                self(self, item.children);
              else if (item.id)
                EnableMenuItem(menu,
                               item.id,
                               MF_BYCOMMAND | (item.enabled && menuApp.validate_app_menu_command(item.id) && !closed &&
                                                       view.menu_enabled(item.id)
                                                   ? MF_ENABLED
                                                   : MF_GRAYED));
            }
          };
          update(update, entries);
        }
        break;
      case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT && desktop.cursor_hidden()) {
          set_cursor(Cursor::hidden);
          return TRUE;
        }
        if (LOWORD(l) == HTCLIENT) {
          POINT pt{};
          GetCursorPos(&pt);
          ScreenToClient(hwnd, &pt);
          if (auto style = window.cursor_style_at({float(pt.x) / scale, float(pt.y) / scale})) {
            set_cursor(*style);
            return TRUE;
          }
        }
        break;
      case WM_MOUSEHWHEEL:
        wheel(hwnd, w, l, true);
        return 0;
      case WM_XBUTTONDOWN:
        view.back_gesture(GesturePhase::begin, GET_XBUTTON_WPARAM(w) == XBUTTON2);
        return TRUE;
      case WM_XBUTTONUP:
        view.back_gesture(GesturePhase::end, GET_XBUTTON_WPARAM(w) == XBUTTON2);
        if (closed)
          return TRUE;
        send(hwnd, {GET_XBUTTON_WPARAM(w) == XBUTTON1 ? Kind::back : Kind::forward});
        return TRUE;
      case WM_RBUTTONDBLCLK:
      case WM_MBUTTONDBLCLK:
        send(hwnd,
             {Kind::mouse_double,
              x,
              y,
              {},
              Pointer::mouse,
              0,
              0,
              unsigned(msg == WM_RBUTTONDBLCLK ? VK_RBUTTON : VK_MBUTTON)});
        break;
      case WM_RBUTTONDOWN:
      case WM_RBUTTONUP:
      case WM_MBUTTONDOWN:
      case WM_MBUTTONUP: {
        Event e{msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN ? Kind::mouse_press : Kind::mouse_release, x, y};
        e.code = (msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP) ? VK_RBUTTON : VK_MBUTTON;
        send(hwnd, e);
        break;
      }
      case WM_KEYUP:
      case WM_SYSKEYUP:
        sendKey(hwnd, Kind::key_up, msg, w, l);
        break;
      case services::Tray::message:
        if (auto kind = tray.response(w, l)) {
          WindowsApplication::get(app).respond(desktop, *kind);
          if (!closed)
            send(hwnd, {*kind});
        }
        return 0;
      case FrameClock::message: {
        if (!frames.armed || closed)
          return 0;
        frames.armed = false;
        frames.schedule(hwnd, animating || scrollTimer);
        auto now = std::chrono::duration_cast<Tick>(std::chrono::steady_clock::now().time_since_epoch());
        if (scrollTimer) {
          if (auto motion = pan.advance(now))
            send(hwnd, *motion);
          if (closed)
            return 0;
          if (!pan.moving())
            stop_scroll(hwnd);
        }
        if (animating && !paused() && view.animating()) {
          view.tick(now);
          if (!closed)
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
      }
      case WM_GETMINMAXINFO: {
        auto limits = reinterpret_cast<MINMAXINFO*>(l);
        auto opts = view.options();
        limits->ptMinTrackSize.x = std::max(limits->ptMinTrackSize.x, LONG(opts.minimumWidth));
        limits->ptMinTrackSize.y = std::max(limits->ptMinTrackSize.y, LONG(opts.minimumHeight));
        return 0;
      }
      case WM_NCHITTEST: {
        auto result = DefWindowProcW(hwnd, msg, w, l);
        auto dragHeight = view.options().dragHeight;
        if (result == HTCLIENT && desktop.valid()) {
          auto [menuX, menuY] = menu_point(l);
          POINT at{menuX, menuY};
          ScreenToClient(hwnd, &at);
          auto control = view.hit_control(static_cast<float>(at.x) / scale, static_cast<float>(at.y) / scale);
          if (control == WindowControl::client)
            control = window.scene.hit_control(static_cast<float>(at.x) / scale, static_cast<float>(at.y) / scale);
          switch (control) {
            case WindowControl::close:
              return HTCLOSE;
            case WindowControl::maximize:
              return HTMAXBUTTON;
            case WindowControl::minimize:
              return HTMINBUTTON;
            case WindowControl::caption:
              return HTCAPTION;
            case WindowControl::system:
              return HTSYSMENU;
            default:
              break;
          }
        }
        if (result == HTCLIENT && dragHeight > 0) {
          POINT pt{short(LOWORD(l)), short(HIWORD(l))};
          ScreenToClient(hwnd, &pt);
          if (pt.y >= 0 && static_cast<float>(pt.y) / scale < static_cast<float>(dragHeight) &&
              !window.scene.hit(static_cast<float>(pt.x) / scale, static_cast<float>(pt.y) / scale))
            return HTCAPTION;
        }
        return result;
      }
      case services::queryAccessibilityFocus: {
        ComPtr<IRawElementProviderFragmentRoot> provider;
        ComPtr<IRawElementProviderFragment> focused;
        return root && SUCCEEDED(root.As(&provider)) && SUCCEEDED(provider->GetFocus(&focused)) && focused;
      }
      case WM_GETOBJECT:
        if (static_cast<LONG>(l) == OBJID_TITLEBAR && !view.options().decorated)
          return 0;
        if (static_cast<LONG>(l) == UiaRootObjectId) {
          if (!window.is_a11y_enabled() || !app.accessibility_enabled() ||
              app.service<ApplicationEvents>().inaccessible)
            return 0;
          if (!root) {
            root = uia::make_owned<uia::Provider>(accessibility);
            publish(hwnd);
            window.set_a11y_active(true);
            view.accessibility_active(true);
          }
          return UiaReturnRawElementProvider(hwnd, w, l, root.Get());
        }
        break;
      case WM_SETFOCUS:
        if (editor.id && editor.id == window.focus)
          InvalidateRect(hwnd, nullptr, FALSE);
        [[fallthrough]];
      case WM_MOVE:
        if (root)
          publish(hwnd);
        break;
      case WM_WINDOWPOSCHANGED:
        if (root && (reinterpret_cast<WINDOWPOS*>(l)->flags & SWP_HIDEWINDOW))
          publish(hwnd);
        break;
      case services::imeCandidatesChanged:
        changed(WindowChange::imeCandidates);
        return 0;
      case uia::syncEdit:
        if (root && !closed)
          publish(hwnd);
        return 0;
      case uia::dispatch:
        if (auto action = accessibility->pop()) {
          auto cmd = action->command.value_or(action->scroll   ? AccessibleAction::scroll
                                              : action->invoke ? AccessibleAction::invoke
                                              : action->value  ? AccessibleAction::replace
                                                               : AccessibleAction::focus);
          if (window.on_a11y_action(action->id, cmd, action->scroll ? double(*action->scroll) : action->argument) ||
              closed ||
              view.accessibility_action(action->id, cmd, action->scroll ? double(*action->scroll) : action->argument) ||
              action->command) {
            if (!closed) {
              if (IsWindowVisible(hwnd))
                InvalidateRect(hwnd, nullptr, FALSE);
              else
                paint(hwnd);
            }
            return 0;
          }
          if (closed)
            return 0;
          if (action->scroll) {
            send(hwnd, {Kind::scroll_to, 0, *action->scroll});
            // Hidden hosts never receive the ordinary visible paint cycle.
            if (!IsWindowVisible(hwnd))
              paint(hwnd);
            return 0;
          }
          window.focus = action->id;
          // Moving through the host fires WM_KILLFOCUS on EDIT, ending an
          // active composition and redirecting subsequent input to the host.
          if (IsWindowVisible(hwnd))
            SetFocus(editor.id == action->id ? editor.handle : hwnd);
          if (action->invoke)
            send(hwnd, {Kind::activate});
          if (action->selection) {
            editor.sync(hwnd, window, scale);
            if (editor.id == action->id && !editor.composing)
              SendMessageW(editor.handle, EM_SETSEL, action->selection->first, action->selection->second);
          }
          if (action->value) {
            editor.sync(hwnd, window, scale);
            if (editor.id == action->id)
              SetWindowTextW(
                  editor.handle,
                  Editor::nativeLines(*action->value, (GetWindowLongW(editor.handle, GWL_STYLE) & ES_MULTILINE) != 0)
                      .c_str());
          }
          if (IsWindowVisible(hwnd))
            InvalidateRect(hwnd, nullptr, FALSE);
          else
            paint(hwnd);
        }
        return 0;
      case WM_CONTEXTMENU: {
        if (!view.accepts_files() || reinterpret_cast<HWND>(w) != hwnd)
          break;
        auto [menuX, menuY] = menu_point(l);
        POINT at{menuX, menuY};
        if (l == -1) {
          at = {hostMetrics::dropInset, hostMetrics::dropInset};
          ClientToScreen(hwnd, &at);
        }
        auto menu = CreatePopupMenu();
        if (!menu)
          return 0;
        AppendMenuW(menu, MF_STRING, commands::open, L"&Open...\tCtrl+O");
        AppendMenuW(menu, MF_STRING, commands::refresh, L"&Refresh\tF5");
        auto action = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, 0, hwnd, nullptr);
        DestroyMenu(menu);
        if (action && !closed)
          SendMessageW(hwnd, WM_COMMAND, action, 0);
        return 0;
      }
      case WM_DROPFILES: {
        auto drop = reinterpret_cast<HDROP>(w);
        gpui::detail::ScopeExit guard{[drop] {
          DragFinish(drop);
        }};
        if (!view.accepts_files())
          return 0;
        std::vector<std::string> paths;
        UINT count = DragQueryFileW(drop, UINT_MAX, nullptr, 0);
        for (UINT i = 0; i < count; ++i) {
          UINT length = DragQueryFileW(drop, i, nullptr, 0);
          std::wstring path(length + 1, 0);
          if (length && DragQueryFileW(drop, i, path.data(), length + 1) == length)
            paths.push_back(win_graphics::utf8({path.data(), length}));
        }
        // Outside the client area the point is in screen coordinates.
        POINT point{};
        if (!DragQueryPoint(drop, &point))
          ScreenToClient(hwnd, &point);
        auto at = logical_pointer({float(point.x), float(point.y)}, scale);
        deliver(hwnd, std::move(paths), std::pair{at.x, at.y});
        return 0;
      }
      case WM_WTSSESSION_CHANGE:
        if (w == WTS_REMOTE_DISCONNECT || w == WTS_CONSOLE_DISCONNECT || w == WTS_SESSION_LOCK) {
          if (w == WTS_SESSION_LOCK)
            locked = true;
          else
            disconnected = true;
          if (root)
            publish(hwnd);
          shortcuts.reset();
          high = 0;
          send(hwnd, {Kind::cancel});
        } else if (w == WTS_REMOTE_CONNECT || w == WTS_CONSOLE_CONNECT || w == WTS_SESSION_UNLOCK) {
          if (w == WTS_SESSION_UNLOCK)
            locked = false;
          else
            disconnected = false;
          InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
      case WM_POWERBROADCAST:
        if (w == PBT_APMSUSPEND) {
          powerSuspended = true;
          if (root)
            publish(hwnd);
          shortcuts.reset();
          high = 0;
          send(hwnd, {Kind::cancel});
        }
        if (w == PBT_APMRESUMEAUTOMATIC || w == PBT_APMRESUMESUSPEND) {
          powerSuspended = false;
          InvalidateRect(hwnd, nullptr, FALSE);
        }
        return TRUE;
      case WM_DISPLAYCHANGE:
        InvalidateRect(hwnd, nullptr, FALSE);
        break;
      case WM_CLOSE:
        if (closeAfterPrompt)
          return 0;
        if ((desktop.valid() && !desktop.should_close()) || closed || !view.should_close() || closed)
          return 0;
        if (prompting) {
          // Let the common dialog finish before tearing down its owner.
          closeAfterPrompt = true;
          auto dialog = GetWindow(hwnd, GW_ENABLEDPOPUP);
          if (dialog && GetWindow(dialog, GW_OWNER) == hwnd)
            PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
          return 0;
        }
        break;
      case WM_DESTROY:
        stop_scroll(hwnd);
        dismissTip();
        closed = true;
        frames.stop();
        syncNotification(hwnd, {});
        lifetime.reset();
        if (sourceNotify)
          UnregisterPowerSettingNotification(sourceNotify);
        if (saverNotify)
          UnregisterPowerSettingNotification(saverNotify);
        if (sessionRegistered)
          WTSUnRegisterSessionNotification(hwnd);
        accessibility->close();
        if (root) {
          UiaReturnRawElementProvider(hwnd, 0, 0, nullptr);
          window.set_a11y_active(false);
          view.accessibility_active(false);
        }
        root.Reset();
        target.detach();
        WindowsApplication::get(app).unregister_window(reinterpret_cast<uintptr_t>(hwnd));
        desktop.notify_closed();
        view.closed();
        return 0;
      case WM_COMMAND:
        if (!l && LOWORD(w) > 0 && LOWORD(w) < hostMetrics::menuCommandLimit && GetMenu(hwnd)) {
          auto state = GetMenuState(GetMenu(hwnd), LOWORD(w), MF_BYCOMMAND);
          if (state == UINT(-1) || (state & (MF_DISABLED | MF_GRAYED)) ||
              !WindowsApplication::get(app).validate_app_menu_command(LOWORD(w)) || closed ||
              !view.menu_enabled(LOWORD(w)) || closed)
            return 0;
          WindowsApplication::get(app).dispatch_app_menu_action(LOWORD(w));
          if (!closed)
            view.menu_selected(LOWORD(w));
          if (!closed)
            InvalidateRect(hwnd, nullptr, FALSE);
          return 0;
        }
        if (root && reinterpret_cast<HWND>(l) == editor.handle &&
            (HIWORD(w) == EN_SETFOCUS || HIWORD(w) == EN_KILLFOCUS))
          publish(hwnd);
        if (!l && view.accepts_files()) {
          if (LOWORD(w) == commands::open)
            prompt(hwnd);
          if (LOWORD(w) == commands::refresh)
            send(hwnd, {Kind::refresh});
          return 0;
        }
        if (HIWORD(w) == EN_CHANGE && editor.id && reinterpret_cast<HWND>(l) == editor.handle && !editor.syncing &&
            !editor.composing) {
          std::string next;
          try {
            next = editor.modelValue();
          } catch (const std::invalid_argument&) {
            // EDIT may signal EN_CHANGE between UTF-16 surrogate halves.
            return 0;
          }
          if (editor.delivered == next)
            return 0;
          editor.delivered = next;
          ++editor.changes;
          view.event({Kind::replace_text, 0, 0, std::move(next)}, editor.id);
          InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
      case WM_DPICHANGED: {
        auto r = reinterpret_cast<RECT*>(l);
        SetWindowPos(
            hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
      }
      case WM_SIZE:
        suspended = w == SIZE_MINIMIZED;
        // Minimized hosts skip painting. Publish their visibility without
        // dropping live provider generations or the edit selection.
        if (root && suspended)
          publish(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
      case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        paint(hwnd);
        return 0;
      }
      case WM_MOUSEHOVER:
        showTip(hwnd, x, y);
        return 0;
      case WM_MOUSEMOVE: {
        dismissTip();
        TRACKMOUSEEVENT track{sizeof(TRACKMOUSEEVENT), TME_LEAVE | TME_HOVER, hwnd, HOVER_DEFAULT};
        auto hoveredId = window.scene.hit(x, y);
        for (auto& n : window.scene.nodes)
          if (n.id == hoveredId && detail::is_control(n) && n.tooltipDelay)
            track.dwHoverTime = static_cast<DWORD>(std::max<Tick::rep>(1, n.tooltipDelay->count()));
        TrackMouseEvent(&track);
        send(hwnd, {Kind::move, x, y, {}, Pointer::mouse, 0, 0, (w & MK_LBUTTON) ? 1u : 0u});
        return 0;
      }
      case WM_MOUSELEAVE:
        dismissTip();
        send(hwnd, {Kind::leave});
        return 0;
      case WM_LBUTTONDBLCLK:
      case WM_LBUTTONDOWN:
        dismissTip();
        SetFocus(hwnd);
        SetCapture(hwnd);
        send(hwnd, {Kind::down, x, y});
        if (!closed && msg == WM_LBUTTONDBLCLK)
          send(hwnd, {Kind::mouse_double, x, y, {}, Pointer::mouse, 0, 0, VK_LBUTTON});
        return 0;
      case WM_POINTERDOWN:
      case WM_POINTERUPDATE:
      case WM_POINTERUP: {
        POINTER_INFO info{};
        if (!GetPointerInfo(GET_POINTERID_WPARAM(w), &info) || info.pointerType == PT_MOUSE)
          break;
        auto pos = info.ptPixelLocation;
        ScreenToClient(hwnd, &pos);
        POINTER_PEN_INFO pen{};
        bool available = info.pointerType == PT_PEN && GetPointerPenInfo(info.pointerId, &pen);
        Event event = services::pointer_event(msg, info, pos, scale, available ? &pen : nullptr);
        if (event.kind == Kind::down)
          stop_scroll(hwnd);
        if (event.pointer == Pointer::touch && window.scene.vertical) {
          if (auto motion = pan.feed(
                  event, std::chrono::duration_cast<Tick>(std::chrono::steady_clock::now().time_since_epoch()))) {
            if (motion->phase == GesturePhase::begin)
              send(hwnd, {Kind::cancel});
            if (closed)
              return 0;
            send(hwnd, *motion);
            if (!closed && pan.moving()) {
              scrollTimer = true;
              frames.schedule(hwnd, true);
            }
            return 0;
          }
        }
        send(hwnd, event);
        return 0;
      }
      case WM_POINTERCAPTURECHANGED:
        if (pan.dragging())
          stop_scroll(hwnd);
        if (window.captured == GET_POINTERID_WPARAM(w))
          send(hwnd, {Kind::cancel, 0, 0, {}, window.device, window.captured});
        return 0;
      case WM_LBUTTONUP:
        send(hwnd, {Kind::up, x, y});
        ReleaseCapture();
        return 0;
      case WM_DEADCHAR:
        // Windows will send the committed character(s) separately.
        shortcuts.reset();
        high = 0;
        return 0;
      case WM_INPUTLANGCHANGE:
        shortcuts.reset();
        high = 0;
        break;
      case WM_CAPTURECHANGED:
        if (!window.pressed)
          return 0;
        [[fallthrough]];
      case WM_CANCELMODE:
        stop_scroll(hwnd);
        [[fallthrough]];
      case WM_KILLFOCUS:
        shortcuts.reset();
        high = 0;
        send(hwnd, {Kind::cancel});
        if (root && msg == WM_KILLFOCUS)
          publish(hwnd);
        return 0;
      case WM_VSCROLL:
        if (l)
          break;
        scrollByCommand(hwnd, LOWORD(w));
        return 0;
      case WM_MOUSEWHEEL:
        wheel(hwnd, w, l, false);
        return 0;
      case WM_KEYDOWN: {
        // Snapshot once before application callbacks can pump nested input.
        bool shiftDown = (GetKeyState(VK_SHIFT) & keyDownMask) != 0;
        if (w == VK_TAB && diagnostics::tabShift())
          shiftDown = *std::exchange(diagnostics::tabShift(), std::nullopt);
        Event key{Kind::key_down,
                  0,
                  0,
                  {},
                  Pointer::mouse,
                  0,
                  0,
                  unsigned(w),
                  bool(GetKeyState(VK_CONTROL) & keyDownMask),
                  shiftDown,
                  bool(GetKeyState(VK_MENU) & keyDownMask)};
        key.repeat = (l & keyRepeatMask) != 0;
        send(hwnd, std::move(key));
        if (closed)
          return 0;
        if (w == VK_PRIOR || w == VK_NEXT)
          scrollByCommand(hwnd, w == VK_PRIOR ? SB_PAGEUP : SB_PAGEDOWN);
        else if (w == VK_UP)
          send(hwnd, {Kind::previous_row});
        else if (w == VK_DOWN)
          send(hwnd, {Kind::next_row});
        else if (w == VK_HOME)
          send(hwnd, {Kind::first_row});
        else if (w == VK_END)
          send(hwnd, {Kind::last_row});
        else if (w == VK_TAB)
          send(hwnd, {shiftDown ? Kind::previous : Kind::next});
        else if (w == VK_RETURN || (w == VK_SPACE && window.focus && !editor.id)) {
          if (w == VK_RETURN && !window.focus && !editor.id)
            send(hwnd, {Kind::activate});
        } else if (w == VK_F5)
          send(hwnd, {Kind::refresh});
        else if (w == VK_BACK)
          send(hwnd, {Kind::backspace});
        else
          break;
        return 0;
      }
      case WM_UNICHAR: {
        if (w == UNICODE_NOCHAR)
          return TRUE;
        high = 0;
        if (w < hostMetrics::firstPrintable || w > maxScalar || (w >= highStart && w <= lowEnd))
          return 0;
        if (w < supplementaryStart)
          return message(hwnd, WM_CHAR, w, l);
        w -= supplementaryStart;
        high = wchar_t(highStart + (w >> payloadBits));
        return message(hwnd, WM_CHAR, lowStart + (w & payloadMask), l);
      }
      case WM_IME_CHAR:
        return message(hwnd, WM_CHAR, w, l);
      case WM_CHAR:
        if (w == VK_SPACE && window.focus && !editor.id)
          return 0;
        if (!IS_LOW_SURROGATE(w))
          high = 0;
        if (w >= hostMetrics::firstPrintable) {
          if (IS_HIGH_SURROGATE(w)) {
            high = wchar_t(w);
            return 0;
          }
          std::array<wchar_t, 2> text = {high, wchar_t(w)};
          std::array<char, 2 * hostMetrics::utf8ScalarBytes> bytes{};
          int n = WideCharToMultiByte(CP_UTF8,
                                      WC_ERR_INVALID_CHARS,
                                      std::span(text).subspan(high ? 0 : 1).data(),
                                      high ? 2 : 1,
                                      bytes.data(),
                                      int(bytes.size()),
                                      nullptr,
                                      nullptr);
          high = 0;
          if (n) {
            send(hwnd, {Kind::input, 0, 0, std::string(bytes.data(), n)});
            if (!closed && desktop.valid() && WindowsApplication::get(app).cursor_hide_mode() != CursorHideMode::never)
              desktop.hide_cursor_until_move();
          }
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, w, l);
  }
  static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE)
      SetWindowLongPtrW(
          h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto n = reinterpret_cast<Native*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!n)
      return DefWindowProcW(h, m, w, l);
    try {
      return n->message(h, m, w, l);
    } catch (...) {
      n->failure = std::current_exception();
      return 0;
    }
  }
};
// Drag, menu and dialog loops dispatch messages without returning to the
// host. This message-only window keeps the app queue running inside them. The
// host loop never dispatches to it and pumps the queue itself.
struct NestedPump {
  static constexpr UINT wake = WM_APP + 118;
  static constexpr UINT_PTR timer = 1;
  App& app;
  const std::exception_ptr& failure;
  std::function<void()> run;
  HWND hwnd = nullptr;
  Tick armed = Tick::max();
  NestedPump(App& a, const std::exception_ptr& error, std::function<void()> fn)
      : app(a), failure(error), run(std::move(fn)) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"GPUI.Pump";
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
      throw std::runtime_error("RegisterClass");
    hwnd = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    if (!hwnd)
      throw std::runtime_error("CreateWindow");
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
  }
  NestedPump(const NestedPump&) = delete;
  NestedPump& operator=(const NestedPump&) = delete;
  NestedPump(NestedPump&&) = delete;
  NestedPump& operator=(NestedPump&&) = delete;
  ~NestedPump() { DestroyWindow(hwnd); }
  // Keep a timer for the earliest job, in case a nested loop starts first.
  void arm(Tick now, Tick delay, bool force = false) {
    auto due = delay == Tick::max() ? delay : now + delay;
    if (due == armed && !force)
      return;
    armed = due;
    if (due == Tick::max())
      KillTimer(hwnd, timer);
    else
      SetTimer(
          hwnd, timer, UINT(std::clamp<Tick::rep>(delay.count(), USER_TIMER_MINIMUM, USER_TIMER_MAXIMUM)), nullptr);
  }
  void pump() {
    if (failure) {
      KillTimer(hwnd, timer);
      return;
    }
    // A callback that opened the loop may still hold an entity. Running jobs
    // now could reenter it, so retry shortly instead.
    if (app.borrow_origin()) {
      arm(Tick(GetTickCount64()), Tick(hostMetrics::timerPeriodMs), true);
      return;
    }
    run();
    auto now = Tick(GetTickCount64());
    arm(now, app.timeout(now), true);
  }
  static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == wake || (m == WM_TIMER && w == timer)) {
      if (auto self = reinterpret_cast<NestedPump*>(GetWindowLongPtrW(h, GWLP_USERDATA)))
        self->pump();
      return 0;
    }
    return DefWindowProcW(h, m, w, l);
  }
};
struct WinHost : Host {
  enum class RecoveryTest { none, fallback, terminal };
  RecoveryTest probe = RecoveryTest::none;
  bool smoke = false;
  bool hidden = false;
  bool ending = false;
  bool headless = false;
  std::optional<WindowingMode> requested;
  void initial_windowing(WindowingMode value) override {
    if (active)
      throw std::logic_error("host already running");
    headless = value == WindowingMode::headless;
    hidden = value != WindowingMode::visible;
  }
  void request_windowing(WindowingMode value) override {
    if (!active || headless || value == WindowingMode::headless)
      throw std::logic_error("unavailable window resources");
    active->check();
    requested = value;
    active->defer([] {});
  }
  void quit() override {
    if (!active)
      throw std::logic_error("inactive host");
    active->check();
    ending = true;
    active->defer([] {});
  }
  App* active = nullptr;
  std::vector<std::shared_ptr<View>> pending;
  void open(std::shared_ptr<View> view) override {
    if (!active || !view)
      throw std::logic_error("window requires a running host and view");
    active->check();
    active->defer([] {});
    pending.push_back(std::move(view));
  }
  int run(App& app, std::vector<std::shared_ptr<View>> views, Mode mode) override {
    app.check();
    if (active)
      throw std::logic_error("host already running");
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(initialized))
      throw std::runtime_error("Win32 host requires an STA thread");
    struct Apartment {
      Apartment() = default;
      Apartment(const Apartment&) = delete;
      Apartment& operator=(const Apartment&) = delete;
      Apartment(Apartment&&) = delete;
      Apartment& operator=(Apartment&&) = delete;
      ~Apartment() { CoUninitialize(); }
    } apartment;
    std::array<wchar_t, 2> validation{};
    bool debug = diagnostics::stress() &&
                 GetEnvironmentVariableW(L"GPUI_VALIDATE_CAPTURE", validation.data(), 2) == 1 && validation[0] == L'1';
    Device device(mode, false, debug);
    if (auto s = diagnostics::stress())
      s->initialWarp = s->finalWarp = device.software;
    std::cerr << "session=" << (GetSystemMetrics(SM_REMOTESESSION) ? "remote" : "local")
              << " renderer=" << (device.software ? "WARP" : "hardware") << "\n";
    auto wake = std::shared_ptr<void>(CreateEventW(nullptr, FALSE, FALSE, nullptr), [](HANDLE h) {
      if (h)
        CloseHandle(h);
    });
    if (!wake)
      throw std::runtime_error("CreateEvent");
    std::exception_ptr failure;
    WNDCLASSW wc{};
    wc.style |= CS_DBLCLKS;
    wc.lpfnWndProc = Native::proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"GPUI.Host";
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
      throw std::runtime_error("RegisterClass");
    std::vector<std::unique_ptr<Native>> states;
    std::vector<HWND> handles;
    gpui::detail::ScopeExit cleanup{[&handles] {
      for (HWND h : handles)
        if (IsWindow(h))
          DestroyWindow(h);
    }};
    NestedPump nested(app, failure, [&] {
      // Exceptions must not cross the system's window dispatch.
      try {
        if (app.pump(Tick(GetTickCount64())))
          for (auto h : handles)
            if (IsWindow(h))
              InvalidateRect(h, nullptr, FALSE);
      } catch (...) {
        failure = std::current_exception();
      }
    });
    app.set_waker([wake, pump = nested.hwnd] {
      SetEvent(wake.get());
      PostMessageW(pump, NestedPump::wake, 0, 0);
    });
    gpui::detail::ScopeExit clearWake{[&app] {
      app.set_waker({});
    }};
    unsigned recoveries = 0;
    auto recover = [&](bool fallback) {
      std::cerr << "recover device, reason=" << std::hex << device.gpu->GetDeviceRemovedReason() << std::dec << "\n";
      for (auto& state : states)
        state->target.detach();
      device.ctx->ClearState();
      device.ctx->Flush();
      // Reuse the startup adapter walk and its combined failure diagnostic.
      auto current = (device.software || fallback) ? Mode::warp : mode;
      if (debug)
        validateCapture(device);
      auto stress = diagnostics::stress();
      const bool rejectRetry = stress && stress->rejectSecondRecovery && recoveries == 1;
      device = Device(current, probe != RecoveryTest::none || rejectRetry, debug, probe == RecoveryTest::terminal);
      if (stress)
        stress->finalWarp = device.software;
      ++recoveries;
      if (diagnostics::stress())
        ++diagnostics::stress()->recovered;
      for (auto handle : handles)
        if (IsWindow(handle))
          InvalidateRect(handle, nullptr, FALSE);
    };
    gpui::detail::ScopeExit scope{[this] {
      active = nullptr;
      pending.clear();
      requested.reset();
    }};
    ending = false;
    active = &app;
    shutdownExpired = false;
    auto& servicesForApp = WindowsApplication::get(app);
    if (auto events = app.find_service<ApplicationEvents>())
      servicesForApp.set_clipboard_image_preferences(events->clipboardFormats);
    servicesForApp.connect(*this);
    gpui::detail::ScopeExit detachServices{[&] {
      servicesForApp.disconnect();
    }};
    auto announce = [this, &servicesForApp, phase = std::make_shared<std::optional<Lifecycle>>()](Lifecycle event) {
      if (*phase == event || *phase == Lifecycle::stopping)
        return;
      *phase = event;
      servicesForApp.announce(event);
      if (lifecycle)
        lifecycle(event);
    };
    announce(Lifecycle::running);
    auto create = [&](const std::shared_ptr<View>& v) {
      if (!v)
        throw std::invalid_argument("null window view");
      handles.reserve(handles.size() + 1);
      auto& n = states.emplace_back(std::make_unique<Native>(device, app, *v, failure));
      n->recover = recover;
      n->onLife = announce;
      n->automatic = mode == Mode::automatic;
      auto [width, height] = v->initial_size();
      auto opts = v->options();
      auto [left, top] = opts.origin.value_or(std::pair{CW_USEDEFAULT, CW_USEDEFAULT});
      DWORD style = opts.decorated ? WS_OVERLAPPEDWINDOW : WS_POPUP;
      if (opts.resizable)
        style |= WS_THICKFRAME;
      else
        style &= ~(WS_THICKFRAME | WS_MAXIMIZEBOX);
      HWND hwnd = CreateWindowExW(opts.kind == WindowKind::normal
                                      ? 0
                                      : WS_EX_TOOLWINDOW | (opts.kind == WindowKind::floating ? WS_EX_TOPMOST : 0),
                                  wc.lpszClassName,
                                  display(v->title()).c_str(),
                                  style | WS_CLIPCHILDREN,
                                  left,
                                  top,
                                  width,
                                  height,
                                  nullptr,
                                  nullptr,
                                  wc.hInstance,
                                  n.get());
      if (!hwnd)
        throw std::runtime_error("CreateWindow");
      handles.push_back(hwnd);
      n->sourceNotify = RegisterPowerSettingNotification(hwnd, &GUID_ACDC_POWER_SOURCE, DEVICE_NOTIFY_WINDOW_HANDLE);
      n->saverNotify = RegisterPowerSettingNotification(hwnd, &GUID_POWER_SAVING_STATUS, DEVICE_NOTIFY_WINDOW_HANDLE);
      n->sessionRegistered = WTSRegisterSessionNotification(hwnd, NOTIFY_FOR_THIS_SESSION) != FALSE;
      if (!n->sessionRegistered)
        std::cerr << "Session notification unavailable " << GetLastError() << "\n";
      if (v->accepts_files())
        DragAcceptFiles(hwnd, TRUE);
      n->desktop = DesktopWindow(hwnd, n->lifetime, [&device] {
        auto& info = device.adapterInfo;
        return GpuSpecs{win_graphics::utf8(std::data(info.Description)),
                        info.VendorId,
                        info.DeviceId,
                        device.software,
                        info.DedicatedVideoMemory};
      });
      n->desktop.dark_titlebar(servicesForApp.window_appearance());
      n->previousTextScale = windows_info().textScale;
      auto entries = v->menu();
      if (!entries.empty())
        n->desktop.install_menu(entries);
      servicesForApp.register_window(n->desktop);
      if (n->closed)
        return;
      v->opened(n->desktop);
      if (n->closed)
        return;
      if (!smoke && !hidden)
        ShowWindow(hwnd, SW_SHOW);
      if (hidden)
        n->paint(hwnd);
    };
    for (auto& v : views)
      create(v);
    if (probe != RecoveryTest::none) {
      states.at(0)->target.injectRemoval = true;
      for (size_t i = 0; i < states.size(); ++i) {
        states[i]->paint(handles[i]);
        if (!states[i]->target.atlas() || !device.software || recoveries != 1)
          throw std::runtime_error("failed to repopulate WARP target");
      }
      return 0;
    }
    if (smoke) {
      bool reject = mode == Mode::automatic && !device.software && !states.empty();
      if (reject)
        states.front()->target.rejectPresent = true;
      for (size_t i = 0; i < states.size(); ++i)
        states[i]->paint(handles[i]);
      if (reject && !device.software)
        throw std::runtime_error("presentation fallback failed");
      for (auto h : handles) {
        auto n = reinterpret_cast<Native*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        n->paint(h);
        {
          diagnostics::ReplayTab modifiers(false);
          SendMessageW(h, WM_KEYDOWN, VK_TAB, 0);
        }
        SendMessageW(h, WM_KEYDOWN, VK_RETURN, 0);
        SendMessageW(h, WM_KEYUP, VK_RETURN, 0);
        auto focus = n->window.focus;
        if (!n->target.atlas())
          throw std::runtime_error("expected populated atlas");
        n->frame.memory_warning(n->target);
        if (n->target.atlas() || n->target.upload.image || !n->target.labels.empty() || n->window.focus != focus)
          throw std::runtime_error("cache trim lost input state");
        n->paint(h);
        if (!n->target.atlas() || n->window.focus != focus)
          throw std::runtime_error("cache restore failed");
        for (size_t i = 0; i < handles.size(); ++i) {
          auto& sibling = *states[i];
          if (handles[i] == h || sibling.closed)
            continue;
          sibling.window.focus = 2;
          sibling.paint(handles[i]);
          SetWindowTextW(sibling.editor.handle, L"Task ");
          SendMessageW(sibling.editor.handle, EM_SETSEL, 1, 4);
          SendMessageW(handles[i], WM_KEYDOWN, VK_END, 0);
          sibling.paint(handles[i]);
          if (!sibling.window.scene.vertical || sibling.window.scene.vertical->position <= 0)
            throw std::runtime_error("missing sibling scroll");
        }
        SendMessageW(h, WM_SIZE, SIZE_MINIMIZED, 0);
        n->target.injectRemoval = true;
        n->paint(h);
        if (!n->target.injectRemoval)
          throw std::runtime_error("draw while minimized");
        SendMessageW(h, WM_SIZE, SIZE_RESTORED, 0);
        n->paint(h);
        for (size_t i = 0; i < handles.size(); ++i) {
          auto& sibling = *states[i];
          if (handles[i] == h || sibling.closed)
            continue;
          if (sibling.target.atlas() || sibling.target.texture)
            throw std::runtime_error("stale sibling textures");
          auto previous = sibling.window.focus;
          auto scroll = sibling.window.scene.vertical;
          sibling.paint(handles[i]);
          ComPtr<ID3D11Device> owner;
          if (sibling.target.atlas())
            sibling.target.atlas()->GetDevice(&owner);
          auto next = sibling.window.scene.vertical;
          if (owner.Get() != device.gpu.Get() || previous != sibling.window.focus || bool(scroll) != bool(next) ||
              (scroll && scroll->position != next->position))
            throw std::runtime_error("sibling recovery failed");
          if (sibling.editor.value() != "Task " ||
              SendMessageW(sibling.editor.handle, EM_GETSEL, 0, 0) != MAKELONG(1, 4))
            throw std::runtime_error("sibling selection lost");
          SetWindowTextW(sibling.editor.handle, L"");
          sibling.window.focus = 0;
          sibling.paint(handles[i]);
        }
        if (n->target.injectRemoval || focus != n->window.focus)
          throw std::runtime_error("state lost during recovery");
        ComPtr<ID3D11Texture2D> retainedAtlas = n->target.atlas();
        SetWindowPos(h, nullptr, 0, 0, 512, 480, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        n->paint(h);
        if (!retainedAtlas || n->target.atlas() != retainedAtlas.Get())
          throw std::runtime_error("atlas replaced on resize");
        retainedAtlas.Reset();
        if (failure)
          std::rethrow_exception(failure);
        if (!n->window.focus)
          throw std::runtime_error("focus missing");
        {
          diagnostics::ReplayTab modifiers(false);
          SendMessageW(h, WM_KEYDOWN, VK_TAB, 0);
        }
        n->paint(h);
        if (!n->editor.handle)
          throw std::runtime_error("missing search");
        {
          auto& field = n->window.scene.nodes.at(2);
          auto original = field;
          field.wrap = true;
          field.fontSize = 23;
          field.text = "a\n🚀\r\nb";
          n->editor.sync(h, n->window, 1);
          auto editHandle = n->editor.handle;
          DWORD caret = 0;
          SendMessageW(editHandle, EM_GETSEL, 0, reinterpret_cast<LPARAM>(&caret));
          if (n->editor.fontHeight != -23 || caret != 8 || n->editor.value() != "a\r\n🚀\r\nb" ||
              n->editor.modelValue() != field.text || SendMessageW(editHandle, EM_GETLINECOUNT, 0, 0) < 3)
            throw std::runtime_error("native multiline content, caret or font");
          field = std::move(original);
          n->editor.sync(h, n->window, 1);
        }

        for (float scale : {1.f, 1.25f, 1.5f, 2.f, 1.f}) {
          n->paint(h, scale);
          const auto& edit = n->window.scene.nodes.at(2);
          RECT client{}, child{};
          GetClientRect(h, &client);
          GetWindowRect(n->editor.handle, &child);
          mapBounds(nullptr, h, child);
          n->publish(h);
          {
            std::lock_guard guard(n->accessibility->lock);
            auto& nodes = n->accessibility->nodes;
            auto item = std::find_if(nodes.begin(), nodes.end(), [&](auto& node) {
              return node.id == edit.id;
            });
            if (item == nodes.end() || item->role != Role::edit || item->name != L"Search tasks" ||
                std::abs(item->bounds.left - nodes.front().bounds.left - edit.bounds.x * scale) > .01 ||
                std::abs(item->bounds.top - nodes.front().bounds.top - edit.bounds.y * scale) > .01 ||
                std::abs(item->bounds.width - edit.bounds.w * scale) > .01 ||
                std::abs(item->bounds.height - edit.bounds.h * scale) > .01)
              throw std::runtime_error("scaled semantic bounds");
          }
          if (std::abs((edit.bounds.w + 32) * scale - static_cast<float>(client.right)) > 1 ||
              child.left != int((edit.bounds.x + 6) * scale) || child.top != int((edit.bounds.y + 4) * scale) ||
              n->editor.fontHeight != -int(std::lround(16 * scale)))
            throw std::runtime_error("DPI replay geometry");
          SendMessageW(h, WM_MOUSEMOVE, 0, MAKELPARAM(child.left + 1, child.top + 1));
          if (n->window.hover != edit.id || n->window.focus != edit.id)
            throw std::runtime_error("DPI replay hit");
          SendMessageW(h, WM_MOUSEMOVE, 0, MAKELPARAM(1, 1));
          if (n->window.hover)
            throw std::runtime_error("stale DPI hit");
        }
        n->paint(h);
        std::cout << "DPI replay, edit placement and hit testing passed\n";
        SetWindowTextW(n->editor.handle, L"\u65e5\u672c\U0001f680");
        n->paint(h);
        if (n->window.scene.nodes.size() != 3 || n->editor.value() != n->window.scene.nodes.at(2).text)
          throw std::runtime_error("UTF-8 search");
        SetWindowTextW(n->editor.handle, L"Task 9999");
        n->paint(h);
        if (n->window.scene.nodes.size() != 4)
          throw std::runtime_error("filter");
        SendMessageW(n->editor.handle, EM_SETSEL, 5, 9);
        SendMessageW(h, WM_WTSSESSION_CHANGE, WTS_REMOTE_DISCONNECT, 0);
        if (!n->disconnected)
          throw std::runtime_error("disconnect ignored");
        // Keep each suspension reason independent. Use a resize as a
        // sentinel so a premature draw cannot pass unnoticed.
        auto previousWidth = n->target.width;
        RECT bounds{};
        GetWindowRect(h, &bounds);
        if (!SetWindowPos(h,
                          nullptr,
                          0,
                          0,
                          bounds.right - bounds.left + 8,
                          bounds.bottom - bounds.top,
                          SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER))
          throw std::runtime_error("session resize");
        auto paused = [&] {
          n->paint(h);
          if (n->target.width != previousWidth)
            throw std::runtime_error("premature session draw");
        };
        SendMessageW(h, WM_WTSSESSION_CHANGE, WTS_SESSION_LOCK, 0);
        SendMessageW(h, WM_WTSSESSION_CHANGE, WTS_SESSION_UNLOCK, 0);
        paused();
        SendMessageW(h, WM_POWERBROADCAST, PBT_APMSUSPEND, 0);
        SendMessageW(h, WM_DISPLAYCHANGE, 32, MAKELPARAM(1280, 720));
        SendMessageW(h, WM_WTSSESSION_CHANGE, WTS_REMOTE_CONNECT, 0);
        paused();
        SendMessageW(h, WM_WTSSESSION_CHANGE, WTS_SESSION_LOCK, 0);
        SendMessageW(h, WM_POWERBROADCAST, PBT_APMRESUMEAUTOMATIC, 0);
        paused();
        SendMessageW(h, WM_WTSSESSION_CHANGE, WTS_SESSION_UNLOCK, 0);
        n->paint(h);
        if (n->target.width == previousWidth || n->window.focus != 2 || n->disconnected ||
            n->editor.value() != "Task 9999" || SendMessageW(n->editor.handle, EM_GETSEL, 0, 0) != MAKELONG(5, 9))
          throw std::runtime_error("session edit lost");
        auto before = n->editor.changes;
        n->editor.begin();
        if (!n->editor.composing)
          throw std::runtime_error("missing text client");
        n->editor.composing->mark("仮");
        if (n->editor.composing->composition() != TextRange{5, 8})
          throw std::runtime_error("marked range");
        auto query = [&] {
          IMECHARPOSITION pos{};
          pos.dwSize = sizeof pos;
          if (!SendMessageW(n->editor.handle, WM_IME_REQUEST, IMR_QUERYCHARPOSITION, reinterpret_cast<LPARAM>(&pos)) ||
              !PtInRect(&pos.rcDocument, pos.pt) || pos.cLineHeight != DWORD(-n->editor.fontHeight))
            throw std::runtime_error("IME character geometry");
          return pos;
        };
        auto initial = query();
        n->editor.composing->mark("中文🚀");
        if (n->editor.composing->composition() != TextRange{5, 15})
          throw std::runtime_error("replacement marked range");
        IMECHARPOSITION split{};
        split.dwSize = sizeof split;
        split.dwCharPos = 3;
        if (n->editor.imePosition(split))
          throw std::runtime_error("split surrogate position");
        n->editor.composing->mark("仮");
        RECT frameRect{};
        GetWindowRect(h, &frameRect);
        SetWindowPos(
            h, nullptr, frameRect.left + 17, frameRect.top + 23, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        auto moved = query();
        if (moved.pt.x != initial.pt.x + 17 || moved.pt.y != initial.pt.y + 23)
          throw std::runtime_error("IME position after moving owner");
        n->paint(h, 1.5f);
        query();
        if (!n->editor.composing || n->editor.changes != before)
          throw std::runtime_error("composition lost on scale change");
        n->editor.finish();
        if (n->editor.delivered != "Task 9999" || n->editor.composing || n->editor.value() != "Task 9999")
          throw std::runtime_error("composition cancellation");
        n->editor.begin();
        if (!n->editor.composing)
          throw std::runtime_error("restart composition");
        n->editor.composing->mark("仮");
        SendMessageW(n->editor.handle, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"仮"));
        if (n->editor.delivered != "Task 9999")
          throw std::runtime_error("interim edit delivered");
        SendMessageW(n->editor.handle, WM_KILLFOCUS, reinterpret_cast<WPARAM>(h), 0);
        SendMessageW(n->editor.handle, WM_IME_ENDCOMPOSITION, 0, 0);
        if (n->editor.delivered != "Task 仮" || n->editor.changes != before + 1)
          throw std::runtime_error("composition commit");
        // The opposite notification order must also deliver exactly once.
        SendMessageW(n->editor.handle, EM_SETSEL, 5, 6);
        n->editor.begin();
        if (!n->editor.composing)
          throw std::runtime_error("Chinese composition");
        n->editor.composing->mark("中文");
        SendMessageW(n->editor.handle, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"中文"));
        SendMessageW(n->editor.handle, WM_IME_ENDCOMPOSITION, 0, 0);
        SendMessageW(n->editor.handle, WM_KILLFOCUS, reinterpret_cast<WPARAM>(h), 0);
        if (n->editor.delivered != "Task 中文" || n->editor.changes != before + 2)
          throw std::runtime_error("duplicate composition delivery");
        // UTF-16 indices from EDIT must select only the middle segment.
        // Exercise a supplementary character before it and retain the tail.
        SetWindowTextW(n->editor.handle, L"Task 🚀old!");
        SendMessageW(n->editor.handle, EM_SETSEL, 7, 10);
        before = n->editor.changes;
        n->editor.begin();
        if (!n->editor.composing)
          throw std::runtime_error("middle composition");
        n->editor.composing->mark("日本");
        if (n->editor.composing->composition() != TextRange{9, 15} || n->editor.composing->text() != "Task 🚀日本!")
          throw std::runtime_error("middle marked range");
        SendMessageW(n->editor.handle, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"日本"));
        IMECHARPOSITION second{};
        second.dwSize = sizeof second;
        second.dwCharPos = 1;
        if (!n->editor.imePosition(second) || second.pt.x <= query().pt.x || n->editor.changes != before)
          throw std::runtime_error("middle candidate placement");
        SendMessageW(n->editor.handle, WM_IME_ENDCOMPOSITION, 0, 0);
        if (n->editor.delivered != "Task 🚀日本!" || n->editor.changes != before + 1 ||
            !SendMessageW(n->editor.handle, EM_UNDO, 0, 0) || n->editor.delivered != "Task 🚀old!" ||
            n->editor.changes != before + 2)
          throw std::runtime_error("middle composition commit or undo");
        std::cout << "overlapping session, power and lock replay plus both IME "
                     "completion orders passed\n";
        SetWindowTextW(n->editor.handle, L"Task 9999");
        SendMessageW(n->editor.handle, EM_SETSEL, 5, 9);
        SendMessageW(n->editor.handle, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"\u65e5\u672c"));
        if (n->editor.value() != "Task 日本" || !SendMessageW(n->editor.handle, EM_UNDO, 0, 0) ||
            n->editor.value() != "Task 9999")
          throw std::runtime_error("edit replacement/undo");
        std::cout << "native resize and keyboard dispatch passed, nodes=" << n->window.scene.nodes.size() << "\n";
        SendMessageW(h, WM_KEYDOWN, VK_F5, 0);
        n->queuePaths(h, {"late.txt"});
        SendMessageW(h, WM_CLOSE, 0, 0);
        if (IsWindow(h))
          throw std::runtime_error("unexpected veto");
        app.pump();
      }
      if (recoveries != states.size() + unsigned(reject))
        throw std::runtime_error("unexpected recovery count");
      std::cout << "shared device recreations=" << recoveries << "\n";
      return 0;
    }
    // Memory resource notifications stay signalled until pressure subsides.
    // Watch the opposite threshold after each signal to avoid a busy loop.
    auto notification = [](MEMORY_RESOURCE_NOTIFICATION_TYPE type) {
      return std::shared_ptr<void>(CreateMemoryResourceNotification(type), [](HANDLE h) {
        if (h)
          CloseHandle(h);
      });
    };
    auto low = notification(LowMemoryResourceNotification);
    auto high = notification(HighMemoryResourceNotification);
    bool trimmed = false;
    while (!failure && !ending) {
      // Retire closed native objects before the OS can reuse their HWNDs.
      for (size_t i = states.size(); i-- > 0;)
        if (states[i]->closed) {
          handles.erase(handles.begin() + static_cast<std::ptrdiff_t>(i));
          states.erase(states.begin() + static_cast<std::ptrdiff_t>(i));
          views.erase(views.begin() + static_cast<std::ptrdiff_t>(i));
        }
      if (requested) {
        hidden = *requested == WindowingMode::hidden;
        requested.reset();
        for (auto h : handles)
          if (IsWindow(h))
            ShowWindow(h, hidden ? SW_HIDE : SW_SHOWNOACTIVATE);
      }
      auto opening = std::exchange(pending, {});
      for (auto& v : opening) {
        views.push_back(v);
        create(views.back());
      }
      if (handles.empty() && quitMode == QuitMode::lastWindow)
        break;
      std::array events = {wake.get(), trimmed ? high.get() : low.get()};
      auto now = Tick(GetTickCount64());
      auto delay = app.timeout(now);
      nested.arm(now, delay);
      DWORD timeout = delay == Tick::max() ? INFINITE : DWORD(std::min(delay, Tick(INFINITE - 1)).count());
      DWORD count = low && high ? 2 : 1;
      auto signal = MsgWaitForMultipleObjectsEx(count, events.data(), timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
      if (signal == WAIT_FAILED)
        throw std::runtime_error("window wait");
      if (count == 2 && signal == WAIT_OBJECT_0 + 1) {
        trimmed = !trimmed;
        if (trimmed)
          for (auto& state : states)
            if (!state->closed) {
              state->frame.memory_warning(state->target);
              state->changed(WindowChange::low_memory);
            }
      }
      MSG m{};
      bool dirty = false;
      if (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT)
          break;
        if (m.message == WM_KEYDOWN && (m.wParam == VK_TAB || m.wParam == VK_F5)) {
          auto parent = GetParent(m.hwnd);
          if (std::find(handles.begin(), handles.end(), parent) != handles.end()) {
            auto native = reinterpret_cast<Native*>(GetWindowLongPtrW(parent, GWLP_USERDATA));
            if (native && !native->editor.composing)
              m.hwnd = parent;
          }
        }
        // Reaching the loop is enough to wake it. Work is pumped below.
        bool consumed = m.hwnd == nested.hwnd;
        for (auto h : handles) {
          auto native = reinterpret_cast<Native*>(GetWindowLongPtrW(h, GWLP_USERDATA));
          if (m.hwnd && native && !native->closed && (m.hwnd == h || m.hwnd == native->editor.handle)) {
            consumed = native->filterKey(h, m);
            break;
          }
        }
        if (!consumed) {
          TranslateMessage(&m);
          DispatchMessageW(&m);
        }
        dirty = m.message == uia::dispatch || m.message == WM_LBUTTONUP || m.message == WM_KEYDOWN ||
                m.message == WM_SYSKEYDOWN || m.message == WM_POINTERUP;
      }
      if (app.pump(Tick(GetTickCount64())) || dirty)
        for (auto h : handles)
          if (IsWindow(h))
            InvalidateRect(h, nullptr, FALSE);
    }
    if (failure)
      std::rethrow_exception(failure);
    announce(Lifecycle::stopping);
    std::vector<std::shared_future<void>> tasks;
    auto deadline = std::chrono::steady_clock::now() + shutdown_timeout;
    auto callbacks = quitHandlers;
    for (auto& fn : callbacks)
      tasks.push_back(fn());
    for (auto& task : tasks) {
      while (task.wait_for(Tick(0)) != std::future_status::ready) {
        if (std::chrono::steady_clock::now() >= deadline) {
          shutdownExpired = true;
          break;
        }
        app.pump(Tick(GetTickCount64()));
        task.wait_for(Tick(1));
      }
      if (shutdownExpired)
        break;
      task.get();
    }
    if (debug)
      validateCapture(device);
    return 0;
  }
};
}  // namespace
std::string windows_app_path() {
  std::wstring path(hostMetrics::pathCapacity, 0);
  auto length = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
  if (!length || length >= path.size())
    throw std::runtime_error("executable path");
  path.resize(length);
  return win_graphics::utf8(path);
}
namespace {
// UUID v5 over the DNS namespace and the 32 UTF-16BE device-name units,
// including padding, matching WindowsDisplay in the pinned reference.
std::string monitor_uuid(std::span<const wchar_t, CCHDEVICENAME> name) {
  constexpr size_t uuidBytes = 16, sha1Bytes = 20;
  constexpr size_t versionIndex = 6, variantIndex = 8;
  constexpr UCHAR lowNibble = 0x0f, variantMask = 0x3f, v5 = 0x50, rfcVariant = 0x80;
  constexpr std::array<size_t, 4> groups{4, 6, 8, 10};
  constexpr std::array<UCHAR, uuidBytes> dnsNamespace = {
      0x6b, 0xa7, 0xb8, 0x10, 0x9d, 0xad, 0x11, 0xd1, 0x80, 0xb4, 0, 0xc0, 0x4f, 0xd4, 0x30, 0xc8};
  std::array<UCHAR, uuidBytes + 2 * CCHDEVICENAME> bytes{};
  std::ranges::copy(dnsNamespace, bytes.begin());
  for (size_t i = 0; i < name.size(); i++) {
    const auto offset = uuidBytes + 2 * i;
    bytes.at(offset) = UCHAR(name[i] >> uiDefaults::byteBits);
    bytes.at(offset + 1) = UCHAR(name[i]);
  }
  std::array<UCHAR, sha1Bytes> digest{};
  if (BCryptHash(
          BCRYPT_SHA1_ALG_HANDLE, nullptr, 0, bytes.data(), ULONG(bytes.size()), digest.data(), ULONG(digest.size())) <
      0)
    throw std::runtime_error("monitor UUID");
  digest[versionIndex] = (digest[versionIndex] & lowNibble) | v5;
  digest[variantIndex] = (digest[variantIndex] & variantMask) | rfcVariant;
  std::string id;
  constexpr std::string_view hex = "0123456789abcdef";
  for (size_t i = 0; i < uuidBytes; i++) {
    if (std::ranges::find(groups, i) != groups.end())
      id += '-';
    id += hex.at(digest.at(i) >> 4);
    id += hex.at(digest.at(i) & lowNibble);
  }
  return id;
}
}  // namespace
std::vector<Desktop> windows_displays() {
  struct Snapshot {
    std::vector<Desktop> entries;
    std::exception_ptr error;
  } snapshot;
  auto record = [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
    auto& out = *reinterpret_cast<Snapshot*>(data);
    try {
      MONITORINFOEXW m{};
      m.cbSize = sizeof(m);
      if (!GetMonitorInfoW(monitor, &m))
        return FALSE;
      auto rect = [](RECT r) {
        return Rect{float(r.left), float(r.top), float(r.right - r.left), float(r.bottom - r.top)};
      };
      out.entries.push_back({rect(m.rcMonitor),
                             rect(m.rcWork),
                             win_graphics::utf8(std::data(m.szDevice)),
                             bool(m.dwFlags & MONITORINFOF_PRIMARY)});
      auto& display = out.entries.back();
      display.uuid = monitor_uuid(m.szDevice);
      display.id = reinterpret_cast<uintptr_t>(monitor);
      DISPLAY_DEVICEW dev{};
      dev.cb = sizeof(dev);
      if (EnumDisplayDevicesW(std::data(m.szDevice), 0, &dev, EDD_GET_DEVICE_INTERFACE_NAME))
        display.deviceId = win_graphics::utf8(std::data(dev.DeviceID));
      DEVMODEW mode{};
      mode.dmSize = sizeof(mode);
      if (EnumDisplaySettingsW(std::data(m.szDevice), ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 1)
        display.refreshHz = mode.dmDisplayFrequency;
      return TRUE;
    } catch (...) {
      out.error = std::current_exception();
      return FALSE;
    }
  };
  if (!EnumDisplayMonitors(nullptr, nullptr, record, reinterpret_cast<LPARAM>(&snapshot))) {
    if (snapshot.error)
      std::rethrow_exception(snapshot.error);
    throw std::runtime_error("monitor enumeration");
  }
  return snapshot.entries;
}
std::vector<std::string> windows_fonts() {
  ComPtr<IDWriteFactory> factory;
  factory = writeFactory();
  ComPtr<IDWriteFontCollection> fonts;
  check(factory->GetSystemFontCollection(&fonts));
  std::vector<std::string> result;
  for (UINT32 i = 0; i < fonts->GetFontFamilyCount(); ++i) {
    ComPtr<IDWriteFontFamily> family;
    check(fonts->GetFontFamily(i, &family));
    ComPtr<IDWriteLocalizedStrings> names;
    check(family->GetFamilyNames(&names));
    UINT32 index = 0, length = 0;
    BOOL found = FALSE;
    check(names->FindLocaleName(L"en-us", &index, &found));
    if (!found)
      index = 0;
    check(names->GetStringLength(index, &length));
    std::wstring name(length + 1, 0);
    check(names->GetString(index, name.data(), length + 1));
    name.resize(length);
    result.push_back(win_graphics::utf8(name));
  }
  std::sort(result.begin(), result.end());
  return result;
}
std::unique_ptr<Host> windows(bool smoke, bool hidden) {
  auto host = std::make_unique<WinHost>();
  host->smoke = smoke;
  host->hidden = hidden;
  return host;
}
void win_graphics::check_exhaustion() {
  try {
    validateShader({});
    throw std::logic_error("accepted missing shader");
  } catch (const std::runtime_error&) {}
  struct ProbeView : View {
    int closes = 0;
    void event(const Event&, Id) override {}
    Scene render(float, float, Id) override {
      Scene scene;
      scene.add({1, {0, 0, 120, 40}, "Recovery"});
      return scene;
    }
    void closed() override { ++closes; }
  };
  for (auto recovery : {WinHost::RecoveryTest::fallback, WinHost::RecoveryTest::terminal}) {
    WinHost host;
    host.hidden = true;
    host.probe = recovery;
    App app;
    auto first = std::make_shared<ProbeView>(), second = std::make_shared<ProbeView>();
    try {
      host.run(app, {first, second}, Mode::automatic);
      if (recovery == WinHost::RecoveryTest::terminal)
        throw std::runtime_error("unexpected recovery");
    } catch (const GraphicsError&) {
      const auto& error = gpui::detail::caught<GraphicsError>();
      auto reason = std::string_view(error.what());
      if (recovery != WinHost::RecoveryTest::terminal || reason.find("WARP HRESULT") == reason.npos ||
          (reason.starts_with("hardware ") && reason.find("hardware HRESULT") == reason.npos))
        throw;
      std::cerr << "Expected recovery failure: " << reason << "\n";
    }
    if (first->closes != 1 || second->closes != 1)
      throw std::runtime_error("recovery cleanup");
  }
  Device unsupported(Mode::automatic, false, false, false, true);
  if (!unsupported.software)
    throw std::runtime_error("unsupported adapter selected");
  for (auto mode : {Mode::hardware, Mode::warp}) {
    try {
      Device missing(mode, true, false, true);
      throw std::runtime_error("forced backend silently replaced");
    } catch (const GraphicsError&) {}
  }
  std::string diagnostic;
  try {
    Device exhausted(Mode::automatic, true, false, true);
  } catch (const GraphicsError&) {
    const auto& error = gpui::detail::caught<GraphicsError>();
    diagnostic = error.what();
  }
  if (!diagnostic.starts_with("hardware HRESULT") || diagnostic.find("WARP HRESULT") == std::string::npos)
    throw std::runtime_error("missing terminal failure diagnostic: " + diagnostic);
  std::cerr << "Expected failure: " << diagnostic << "\n";
}
}  // namespace gpui
