#include <array>
#include <span>
#define NOMINMAX
#include <windows.h>

// The following Windows SDK headers depend on windows.h.
#include <commdlg.h>
#include <dlgs.h>
#include <gpui/ui.h>
#include <shlobj.h>

#include <filesystem>
#include <iostream>
#include <latch>
#include <optional>
#include <system_error>

#include "../../src/platform/windows/commands.h"
using namespace gpui;

struct LifecycleView : View {
  std::vector<std::string> files;
  bool accepts_files() const override { return true; }
  void files_received(std::vector<std::string> paths) override {
    if (closes)
      throw std::runtime_error("late file delivery");
    files = std::move(paths);
  }
  Task pending;
  HWND closingHost = nullptr;
  bool lateEvent = false;
  int vetoes = 0, closes = 0, frames = 0;
  Scene render(float w, float h, Id) override {
    ++frames;
    Scene s;
    s.add({1, {0, 0, w, h}, "Test window"});
    return s;
  }
  std::vector<std::string> committed;
  void event(const Event& e, Id) override {
    if (closes)
      lateEvent = true;
    if (e.kind == Kind::input)
      committed.push_back(e.text);
  }
  bool should_close() override { return ++vetoes > 1; }
  void closed() override {
    pending.cancel();
    ++closes;
    if (closingHost) {
      // WM_DESTROY precedes destruction of the child controls. A nested
      // dispatch must no longer call back into the disposed view.
      SendMessageW(closingHost, WM_CHAR, 'Z', 1);
      SendMessageW(closingHost, WM_COMMAND, commands::refresh, 0);
    }
  }
};
static BOOL CALLBACK find(HWND hwnd, LPARAM data) {
  std::array<wchar_t, 64> name{};
  if (GetClassNameW(hwnd, name.data(), static_cast<int>(name.size())) &&
      std::wstring_view(name.data()) == L"GPUI.Host") {
    *reinterpret_cast<HWND*>(data) = hwnd;
    return FALSE;
  }
  return TRUE;
}
struct PickerState {
  bool cancelled = false;
  int attempts = 0;
  std::array<wchar_t, MAX_PATH> selection{};
};
static constexpr auto pickerProperty = L"GPUI.PickerState";
static void CALLBACK cancelOwnedDialog(HWND owner, UINT, UINT_PTR timer, DWORD) {
  auto* state = static_cast<PickerState*>(GetPropW(owner, pickerProperty));
  if (!state)
    return;
  auto& [cancelled, attempts, selection] = *state;
  auto dialog = GetWindow(owner, GW_ENABLEDPOPUP);
  std::array<wchar_t, 64> name{};
  if (!dialog || GetWindow(dialog, GW_OWNER) != owner ||
      !GetClassNameW(dialog, name.data(), static_cast<int>(name.size())) || std::wstring_view(name.data()) != L"#32770")
    return;
  if (timer == 19) {
    if (++attempts > 25) {
      KillTimer(owner, timer);
      PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
    } else if (attempts == 3) {
      HWND combo = GetDlgItem(dialog, cmb13);
      auto edit = combo ? FindWindowExW(combo, nullptr, L"Edit", nullptr) : nullptr;
      if (!edit && combo) {
        auto child = FindWindowExW(combo, nullptr, L"ComboBox", nullptr);
        if (child)
          edit = FindWindowExW(child, nullptr, L"Edit", nullptr);
      }
      if (!edit)
        edit = GetDlgItem(dialog, edt1);
      if (edit)
        SetWindowTextW(edit, selection.data());
      else
        SendMessageW(dialog, CDM_SETCONTROLTEXT, edt1, reinterpret_cast<LPARAM>(selection.data()));
      std::array<wchar_t, MAX_PATH> value{};
      if (edit)
        GetWindowTextW(edit, value.data(), static_cast<int>(value.size()));
      else
        SendMessageW(dialog, CDM_GETFILEPATH, MAX_PATH, reinterpret_cast<LPARAM>(value.data()));
      std::cerr << "owned filename edit=" << bool(edit)
                << " exact selection=" << (!_wcsicmp(selection.data(), value.data())) << "\n";
      if (!_wcsicmp(selection.data(), value.data()))
        PostMessageW(dialog, WM_COMMAND, IDOK, 0);
    }
    return;
  }
  cancelled = timer == 18 ? PostMessageW(owner, WM_CLOSE, 0, 0) != FALSE
                          : PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0) != FALSE;
  if (cancelled)
    KillTimer(owner, timer);
}
namespace {
constexpr int sampleInterval = 20, normalCycles = 100, verifyCycles = 200, extendedCycles = 1000;
struct ResourceSeries {
  const char* name;
  DWORD tolerance, ceiling;
  std::array<DWORD, extendedCycles / sampleInterval> samples{};
  size_t count = 0;
  bool elevated = false;

  void record(DWORD value) {
    samples.at(count++) = value;
    if (value > ceiling)
      throw std::runtime_error(std::string(name) + " exceeded absolute ceiling " + std::to_string(ceiling));
    if (value > samples[0] + tolerance)
      elevated = true;
  }
  bool needs_verification() const {
    // Also investigate slow steady growth below the handle jitter allowance.
    return elevated || (count >= 4 && samples[count - 4] < samples[count - 3] &&
                        samples[count - 3] < samples[count - 2] && samples[count - 2] < samples[count - 1]);
  }
  bool growing() const {
    if (!elevated || count < 4)
      return elevated;
    const DWORD limit = samples[0] + tolerance;
    // A spike followed by a return to baseline is not persistent growth.
    // Compare the first sustained elevation with subsequent samples. Never
    // advance the reference repeatedly as that would hide gradual leaks.
    std::optional<DWORD> plateau;
    size_t since = 0;
    for (size_t i = 1; i < count; ++i) {
      if (samples[i] <= limit)
        continue;
      if (samples[i - 1] > limit) {
        plateau = std::min(samples[i - 1], samples[i]);
        since = i - 1;
        break;
      }
    }
    if (samples[count - 1] <= limit && samples[count - 2] <= limit)
      return false;
    if (!plateau || count - since < 3)
      return true;  // no proven plateau
    const auto last = count - 1;
    const auto high = *plateau + tolerance;
    return (samples[last] > high && samples[last - 1] > high) ||
           (samples[last] > limit && samples[last] > samples[last - 1] && samples[last - 1] > samples[last - 2] &&
            samples[last - 2] > samples[last - 3]);
  }
  void verify() const {
    if (growing())
      throw std::runtime_error(std::string(name) + " continued growing or did not stabilize");
    if (elevated)
      std::cerr << "WARNING: " << name << " stabilized after warmup; baseline=" << samples[0]
                << " last=" << samples[count - 1] << '\n';
  }
};
DWORD gui_count(HANDLE process, DWORD kind) {
  SetLastError(ERROR_SUCCESS);
  const DWORD value = GetGuiResources(process, kind);
  const DWORD error = GetLastError();
  if (!value && error)
    throw std::system_error(error, std::system_category(), "GetGuiResources");
  return value;
}
void check_resource_policy() {
  auto check = [](ResourceSeries series, std::initializer_list<DWORD> samples, bool extend, bool fail) {
    for (auto sample : samples) {
      series.record(sample);
      if (series.count == normalCycles / sampleInterval && series.needs_verification() != extend)
        throw std::runtime_error("unexpected stress extension");
    }
    if (series.growing() != fail)
      throw std::runtime_error("wrong growth verdict");
  };
  ResourceSeries gui{"GUI", 2, 64};
  check(gui, {2, 3, 4, 3, 2}, false, false);
  check(gui, {2, 7, 7, 7, 7, 7, 7, 7, 7, 7}, true, false);
  check(gui, {2, 2, 2, 2, 9, 2, 2, 2, 2, 2}, true, false);
  check(gui, {2, 2, 2, 2, 7, 7}, true, true);
  check(gui, {2, 2, 2, 2, 7, 7, 7, 7}, true, false);
  check(gui, {2, 6, 6, 6, 6, 8, 10, 12, 14, 16}, true, true);
  check({"handles", 8, 1024}, {200, 201, 202, 203, 204, 205, 206, 207, 208, 209}, true, true);
  try {
    gui.record(65);
  } catch (const std::runtime_error&) {
    return;
  }
  throw std::runtime_error("missed resource ceiling");
}
}  // namespace
int main(int argc, char** argv) try {
  const std::span args(argv, static_cast<size_t>(argc));
  if (argc == 2 && std::string_view(args[1]) == "--check-policy") {
    check_resource_policy();
    return 0;
  }
  App app;
  bool accept = argc == 2 && std::string_view(args[1]) == "--accept-dialog";
  bool stale = argc == 2 && std::string_view(args[1]) == "--late-dialog";
  if (argc == 2 &&
      (accept || stale || std::string_view(args[1]) == "--dialog" || std::string_view(args[1]) == "--close-dialog")) {
    PickerState state;
    auto& cancelled = state.cancelled;
    auto& selection = state.selection;
    bool closeOwner = std::string_view(args[1]) == "--close-dialog";
    auto view = std::make_shared<LifecycleView>();
    view->vetoes = 1;
    app.defer([&] {
      HWND h = nullptr;
      EnumThreadWindows(GetCurrentThreadId(), find, reinterpret_cast<LPARAM>(&h));
      auto timer = accept || stale ? 19u : closeOwner ? 18u : 17u;
      if (timer == 19) {
        auto length = GetModuleFileNameW(nullptr, selection.data(), MAX_PATH);
        if (!length || length >= MAX_PATH)
          throw std::runtime_error("fixture path");
      }
      if (!h || !SetPropW(h, pickerProperty, &state))
        throw std::runtime_error("dialog state");
      gpui::detail::ScopeExit remove{[h] {
        if (IsWindow(h))
          RemovePropW(h, pickerProperty);
      }};
      if (!SetTimer(h, timer, 100, cancelOwnedDialog))
        throw std::runtime_error("dialog timer");
      SendMessageW(h, WM_COMMAND, commands::open, 0);
      if (timer == 19) {
        KillTimer(h, timer);
        if (!view->files.empty() || app.timeout({}) != Tick::zero())
          throw std::runtime_error("expected queued picker callback");
        if (stale)
          SendMessageW(h, WM_CLOSE, 0, 0);
        else
          app.defer([h] {
            PostMessageW(h, WM_CLOSE, 0, 0);
          });
      } else if (closeOwner) {
        if (IsWindow(h) || view->closes != 1)
          throw std::runtime_error("owner still live");
      } else {
        KillTimer(h, timer);
        if (!IsWindow(h) || view->closes)
          throw std::runtime_error("cancel closed owner");
        PostMessageW(h, WM_CLOSE, 0, 0);
      }
    });
    auto result = windows(false, true)->run(app, {view}, Mode::warp);
    app.pump();
    if (accept || stale) {
      std::cout << "picker paths=" << view->files.size() << " closed=" << view->closes << "\n";
      if (result || view->closes != 1 || cancelled)
        return 1;
      if (stale)
        return !view->files.empty();
      if (view->files.size() != 1)
        return 1;
      auto& file = view->files.front();
      return !std::filesystem::equivalent(std::u8string(file.begin(), file.end()), selection.data());
    }
    std::cout << "owned dialog cancelled=" << cancelled << " closes=" << view->closes << "\n";
    return result || !cancelled || view->vetoes != 2 || view->closes != 1 || !view->files.empty();
  }
  if (argc > 1) {
    const bool extended = std::string_view(args[1]) == "--extended";
    if (argc != 2 || (!extended && std::string_view(args[1]) != "--stress"))
      return 2;
    int delivered = 0;
    ResourceSeries gdi{"GDI", 2, 64}, user{"USER", 2, 128}, processHandles{"handles", 8, 1024};
    int cycles = extended ? extendedCycles : normalCycles;
    const auto begin = GetTickCount64();
    for (int i = 0; i < cycles; ++i) {
      auto view = std::make_shared<LifecycleView>();
      view->vetoes = 1;
      std::latch started(1);
      view->pending.start(
          app,
          [&](std::stop_token token) {
            started.count_down();
            while (!token.stop_requested())
              std::this_thread::sleep_for(std::chrono::milliseconds(1));
            return 1;
          },
          [&](int value) {
            delivered += value;
          });
      started.wait();
      Task wake;
      wake.start(
          app,
          [](std::stop_token) {
            return 1;
          },
          [&](int value) {
            app.check();
            delivered += value;
            HWND h = nullptr;
            EnumThreadWindows(GetCurrentThreadId(), find, reinterpret_cast<LPARAM>(&h));
            if (!h || !PostMessageW(h, WM_CLOSE, 0, 0))
              throw std::runtime_error("close failed");
          });
      if (windows(false, true)->run(app, {view}, i % 2 ? Mode::warp : Mode::hardware))
        return 1;
      view->pending.wait();
      app.pump();
      if (view->closes != 1 || delivered != i + 1)
        return 1;
      std::weak_ptr<LifecycleView> retired = view;
      view.reset();
      if (!retired.expired())
        throw std::runtime_error("view retained after close");
      if ((i + 1) % sampleInterval == 0) {
        const auto process = GetCurrentProcess();
        auto objects = gui_count(process, GR_GDIOBJECTS);
        auto windowsUsed = gui_count(process, GR_USEROBJECTS);
        DWORD handles{};
        if (!GetProcessHandleCount(process, &handles)) {
          const DWORD error = GetLastError();
          throw std::system_error(error, std::system_category(), "GetProcessHandleCount");
        }
        std::cout << "cycle=" << i + 1 << " GDI=" << objects << " USER=" << windowsUsed << " handles=" << handles
                  << " elapsed_ms=" << GetTickCount64() - begin << std::endl;
        gdi.record(objects);
        user.record(windowsUsed);
        processHandles.record(handles);
        // A helper can first appear in the final sample. Require fresh evidence
        // before accepting a late plateau, retaining the original reference and ceilings.
        if (!extended && i + 1 == verifyCycles && (gdi.growing() || user.growing() || processHandles.growing())) {
          cycles = verifyCycles + 4 * sampleInterval;
          std::cout << "Checking late growth through cycle " << cycles << '\n';
        }
        if (!extended && i + 1 == normalCycles &&
            (gdi.needs_verification() || user.needs_verification() || processHandles.needs_verification())) {
          cycles = verifyCycles;
          std::cout << "Verifying resource stability through cycle " << cycles << '\n';
        }
      }
    }
    gdi.verify();
    user.verify();
    processHandles.verify();
    std::cout << delivered << " completions before close, no deliveries after close\n";
    return 0;
  }
  auto view = std::make_shared<LifecycleView>();
  app.defer([&] {
    HWND h = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), find, reinterpret_cast<LPARAM>(&h));
    if (!h)
      throw std::runtime_error("no native host");
    SendMessageW(h, WM_KEYDOWN, 'E', 0);
    SendMessageW(h, WM_DEADCHAR, 0xb4, 0);
    SendMessageW(h, WM_CHAR, L'é', 0);
    SendMessageW(h, WM_CHAR, 0xd83d, 0);
    SendMessageW(h, WM_CHAR, 'x', 0);
    SendMessageW(h, WM_CHAR, 0xd83d, 0);
    SendMessageW(h, WM_INPUTLANGCHANGE, 0, reinterpret_cast<LPARAM>(GetKeyboardLayout(0)));
    SendMessageW(h, WM_CHAR, 0xde80, 0);
    SendMessageW(h, WM_CHAR, 0xd83d, 0);
    SendMessageW(h, WM_CHAR, 0xde80, 0);
    if (!SendMessageW(h, WM_UNICHAR, UNICODE_NOCHAR, 0))
      throw std::runtime_error("Unicode input unavailable");
    SendMessageW(h, WM_UNICHAR, 0x110000, 0);
    SendMessageW(h, WM_UNICHAR, 0xd800, 0);
    SendMessageW(h, WM_UNICHAR, 0x1f680, 0);
    SendMessageW(h, WM_DEADCHAR, '^', 0);
    SendMessageW(h, WM_CHAR, '^', 0);
    SendMessageW(h, WM_CHAR, 'q', 0);
    if (view->committed != std::vector<std::string>{"é", "x", "🚀", "🚀", "^", "q"})
      throw std::runtime_error("character dispatch");
    std::vector<HKL> layouts(GetKeyboardLayoutList(0, nullptr));
    int count = GetKeyboardLayoutList(int(layouts.size()), layouts.data());
    if (count < 1)
      throw std::runtime_error("keyboard inventory");
    for (int i = 0; i < count; ++i) {
      auto layout = layouts[i];
      std::array<BYTE, 256> keys{};
      std::array<wchar_t, 8> text{};
      auto scan = MapVirtualKeyExW('A', MAPVK_VK_TO_VSC, layout);
      if (ToUnicodeEx('A', scan, keys.data(), text.data(), static_cast<int>(text.size()), 4, layout) != 1)
        continue;
      SendMessageW(h, WM_INPUTLANGCHANGE, 0, reinterpret_cast<LPARAM>(layout));
      auto before = view->committed.size();
      SendMessageW(h, WM_KEYDOWN, 'A', 0);
      SendMessageW(h, WM_CHAR, text[0], 0);
      if (view->committed.size() != before + 1)
        throw std::runtime_error("layout replay");
      std::cout << "layout " << LOWORD(reinterpret_cast<UINT_PTR>(layout)) << " character " << unsigned(text[0])
                << "\n";
    }
    constexpr auto paths = std::to_array(L"C:\\a.txt\0C:\\日本.txt\0C:\\two words 🚀.txt\0");
    constexpr auto payload = sizeof(DROPFILES) + paths.size() * sizeof(wchar_t);
    auto memory = GlobalAlloc(GHND, payload);
    auto data = static_cast<std::byte*>(GlobalLock(memory));
    if (!data) {
      if (memory)
        GlobalFree(memory);
      throw std::runtime_error("allocation failed");
    }
    DROPFILES header{};
    header.pFiles = sizeof(header);
    header.fWide = TRUE;
    std::memcpy(data, &header, sizeof(header));
    auto names = std::span(data, payload).subspan(sizeof(header));
    std::memcpy(names.data(), paths.data(), names.size());
    GlobalUnlock(memory);
    SendMessageW(h, WM_DROPFILES, reinterpret_cast<WPARAM>(memory), 0);
    if (view->files != std::vector<std::string>{"C:\\a.txt", "C:\\日本.txt", "C:\\two words 🚀.txt"})
      throw std::runtime_error("Unicode file drop");
    auto frames = view->frames;
    SendMessageW(h, WM_POWERBROADCAST, PBT_APMSUSPEND, 0);
    SendMessageW(h, WM_DISPLAYCHANGE, 0, 0);
    SendMessageW(h, WM_PAINT, 0, 0);
    if (view->frames != frames)
      throw std::runtime_error("paint while suspended");
    SendMessageW(h, WM_POWERBROADCAST, PBT_APMRESUMEAUTOMATIC, 0);
    SendMessageW(h, WM_PAINT, 0, 0);
    if (view->frames <= frames)
      throw std::runtime_error("resume failed");
    SendMessageW(h, WM_CLOSE, 0, 0);
    if (!IsWindow(h) || view->vetoes != 1 || view->closes)
      throw std::runtime_error("veto failed");
    // Exercise the native suggested-rectangle path without changing monitor
    // settings. Only the desktop probe can establish a real scale transition.
    RECT original{};
    if (!GetWindowRect(h, &original))
      throw std::runtime_error("window rect");
    for (UINT dpi : {144u, 192u, 96u}) {
      RECT proposed{original.left + 4,
                    original.top + 8,
                    original.left + 4 + MulDiv(360, static_cast<int>(dpi), 96),
                    original.top + 8 + MulDiv(260, static_cast<int>(dpi), 96)};
      SendMessageW(h, WM_DPICHANGED, MAKELONG(dpi, dpi), reinterpret_cast<LPARAM>(&proposed));
      RECT actual{};
      if (!GetWindowRect(h, &actual) || !EqualRect(&actual, &proposed))
        throw std::runtime_error("DPI suggestion ignored");
    }
    std::cout << "Three suggested DPI rectangles applied (message replay)\n";
    for (int w : {320, 400, 640}) {
      SetWindowPos(h, nullptr, 0, 0, w, 330, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
      SendMessageW(h, WM_PAINT, 0, 0);
    }
    view->closingHost = h;
    PostMessageW(h, WM_CLOSE, 0, 0);
  });
  auto result = windows(false, true)->run(app, {view}, Mode::automatic);
  if (view->lateEvent)
    throw std::runtime_error("event delivered during teardown");
  std::cout << "close requests " << view->vetoes << " closed " << view->closes << " frames " << view->frames << "\n";
  return result || view->vetoes != 2 || view->closes != 1 || view->frames < 3;
} catch (const std::exception& error) {
  std::cerr << error.what() << "\n";
  return 1;
}
