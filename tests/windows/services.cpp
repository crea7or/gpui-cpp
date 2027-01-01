#include <span>
#define NOMINMAX
#include <windows.h>

// The following Windows SDK headers depend on windows.h.
#include <commctrl.h>
#include <dwmapi.h>
#include <gpui/interaction.h>
#include <imm.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wrl/implements.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>

#include "../../src/platform/windows/windows_services.h"
using namespace gpui;
using Microsoft::WRL::ComPtr;
namespace {
void expect(bool ok, const char* message) {
  if (!ok)
    throw std::runtime_error(message);
}
template <class E = std::invalid_argument, class F>
void rejected(F fn) {
  try {
    fn();
  } catch (const E&) {
    return;
  }
  throw std::runtime_error("expected rejection");
}
std::string unique() {
  GUID guid{};
  expect(SUCCEEDED(CoCreateGuid(&guid)), "fixture id");
  std::array<wchar_t, 40> text{};
  expect(StringFromGUID2(guid, text.data(), static_cast<int>(text.size())) == 39, "format GUID");
  std::string result = "GPUI.Fixture.";
  for (int i = 1; i <= 36; ++i)
    result.push_back(static_cast<char>(text.at(i)));
  return result;
}
std::wstring widen(std::string_view value) {
  return std::wstring(value.begin(), value.end());
}
LPCWSTR fixture_class() {
  static auto name = L"GPUI.ServiceChecks";
  WNDCLASSW c{};
  c.lpfnWndProc = DefWindowProcW;
  c.hInstance = GetModuleHandleW(nullptr);
  c.style = CS_DBLCLKS;
  c.lpszClassName = name;
  expect(RegisterClassW(&c) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS, "fixture class");
  return name;
}
struct WindowFixture {
  WindowFixture(const WindowFixture&) = delete;
  WindowFixture& operator=(const WindowFixture&) = delete;
  WindowFixture(WindowFixture&&) = delete;
  WindowFixture& operator=(WindowFixture&&) = delete;
  std::shared_ptr<int> life = std::make_shared<int>(1);
  HWND hwnd = CreateWindowExW(0,
                              fixture_class(),
                              L"GPUI local fixture",
                              WS_OVERLAPPEDWINDOW,
                              70,
                              70,
                              520,
                              340,
                              nullptr,
                              nullptr,
                              GetModuleHandleW(nullptr),
                              nullptr);
  DesktopWindow w{hwnd, life, [] {
                    return GpuSpecs{};
                  }};
  WindowFixture() { expect(w.valid(), "fixture HWND"); }
  ~WindowFixture() { DestroyWindow(hwnd); }
};
struct Files {
  Files(const Files&) = delete;
  Files& operator=(const Files&) = delete;
  Files(Files&&) = delete;
  Files& operator=(Files&&) = delete;
  std::filesystem::path folder = std::filesystem::current_path() / unique();
  std::filesystem::path file = folder / L"sample.txt";
  Files() {
    expect(std::filesystem::create_directory(folder), "fixture folder");
    std::ofstream out(file);
    out << "local";
    expect(out.good(), "sample file");
  }
  ~Files() {
    std::error_code ec;
    std::filesystem::remove(file, ec);
    std::filesystem::remove(folder, ec);
  }
};
void board() {
  // A noninteractive window station has its own clipboard. Never
  // fall back to a user's station, even when desktop creation is denied.
  auto old = GetProcessWindowStation();
  auto name = widen(unique());
  auto station = CreateWindowStationW(nullptr, 0, WINSTA_ALL_ACCESS, nullptr);
  expect(station && station != old, "create private station");
  expect(SetProcessWindowStation(station) != FALSE, "select private station");
  auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  expect(desktop != nullptr, "private desktop");
  auto worker = std::async(std::launch::async, [=] {
    expect(SetThreadDesktop(desktop) != FALSE, "select private desktop");
    USEROBJECTFLAGS flags{};
    DWORD n = 0;
    expect(GetProcessWindowStation() == station && GetThreadDesktop(GetCurrentThreadId()) == desktop &&
               GetUserObjectInformationW(station, UOI_FLAGS, &flags, sizeof(flags), &n) &&
               !(flags.dwFlags & WSF_VISIBLE),
           "isolated station");
    WindowFixture source, reader;
    expect(CountClipboardFormats() == 0, "private clipboard must start empty");
    struct ReleaseClipboard {
      ReleaseClipboard(HWND window) : owner(window) {}
      ReleaseClipboard(const ReleaseClipboard&) = delete;
      ReleaseClipboard& operator=(const ReleaseClipboard&) = delete;
      ReleaseClipboard(ReleaseClipboard&&) = delete;
      ReleaseClipboard& operator=(ReleaseClipboard&&) = delete;
      HWND owner;
      ~ReleaseClipboard() {
        if (GetClipboardOwner() == owner && OpenClipboard(owner)) {
          EmptyClipboard();
          CloseClipboard();
        }
      }
    } cleanup{source.hwnd};
    ClipboardData data{"GPUI Ω 🙂",
                       {"C:\\例.txt", "C:\\GP UI\\second.txt"},
                       std::make_shared<Image>(2, 1, std::vector<unsigned char>{0, 64, 128, 128, 0, 0, 0, 0})};
    source.w.write_clipboard(ClipboardKind::standard, data);
    expect(IsClipboardFormatAvailable(CF_UNICODETEXT) && IsClipboardFormatAvailable(CF_DIBV5) &&
               IsClipboardFormatAvailable(CF_HDROP),
           "native formats");
    auto text = reader.w.read_clipboard(ClipboardKind::standard, false);
    expect(!text.image && text.text == data.text && text.paths == data.paths, "opt out");
    App app;
    auto result = reader.w.read_clipboard_async(app, ClipboardKind::standard);
    expect(result.wait_for(std::chrono::seconds(0)) == std::future_status::timeout, "read deferred");
    app.pump();
    auto received = result.get();
    expect(received.image && received.image->bgra == data.image->bgra && received.text == data.text &&
               received.paths == data.paths,
           "board round trip");
    std::promise<bool> acquired;
    auto locked = acquired.get_future();
    auto holder = std::async(std::launch::async, [&] {
      bool ok = SetThreadDesktop(desktop) && OpenClipboard(nullptr);
      acquired.set_value(ok);
      if (ok) {
        Sleep(12);
        CloseClipboard();
      }
    });
    expect(locked.get(), "temporary private clipboard lock");
    expect(reader.w.read_clipboard(ClipboardKind::standard, false).text == data.text, "retry transient clipboard lock");
    holder.get();
    expect(OpenClipboard(source.hwnd) != FALSE, "lock private board");
    auto blocked = reader.w.read_clipboard_async(app);
    app.pump();
    CloseClipboard();
    rejected<std::runtime_error>([&] {
      blocked.get();
    });
    source.w.clipboard(ClipboardData{"GPUI test replacement", {}, {}});
    auto next = reader.w.clipboard();
    expect(next.text == "GPUI test replacement" && !next.image && next.paths.empty(), "replace");
    source.w.clipboard(ClipboardData{});
    expect(CountClipboardFormats() == 0, "release fixture formats");
  });
  worker.wait();
  SetProcessWindowStation(old);
  CloseDesktop(desktop);
  CloseWindowStation(station);
  worker.get();
}
void credentials() {
  CredentialStore store(unique());
  std::vector<unsigned char> first{2, 0, 4}, second{8, 1};
  expect(!store.read("test") && store.write("test", first, false), "conditional creation");
  struct Cleanup {
    Cleanup(CredentialStore& s) : store(s) {}
    Cleanup(const Cleanup&) = delete;
    Cleanup& operator=(const Cleanup&) = delete;
    Cleanup(Cleanup&&) = delete;
    Cleanup& operator=(Cleanup&&) = delete;
    CredentialStore& store;
    ~Cleanup() {
      try {
        store.erase("test");
      } catch (...) {}
    }
  } cleanup{store};
  expect(!store.write("test", second, false) && store.read("test") == first, "preserve existing");
  expect(store.write("test", second) && store.read("test") == second, "overwrite");
  expect(store.erase("test") && !store.read("test") && !store.erase("test"), "erase and missing");
}
void guards() {
  rejected([] {
    TimerResolution invalid(0);
  });
  {
    TimerResolution period;
    TimerResolution nested;
  }
  {
    IdleGuard guard("GPUI local lifecycle check");
    IdleGuard nested("GPUI nested request");
  }
  rejected([] {
    IdleGuard invalid(std::string("bad\0reason", 10));
  });
}
void restart(bool document = false) {
  auto key = widen(unique());
  auto event = CreateEventW(nullptr, TRUE, FALSE, key.c_str());
  expect(event && GetLastError() != ERROR_ALREADY_EXISTS, "restart event");
  expect(SetEnvironmentVariableW(L"GPUI_FIXTURE_EVENT", key.c_str()) != FALSE, "restart environment");
  if (document)
    expect(open_document(windows_app_path()), "open fixture executable");
  else
    relaunch();
  SetEnvironmentVariableW(L"GPUI_FIXTURE_EVENT", nullptr);
  auto code = WaitForSingleObject(event, 10000);
  CloseHandle(event);
  expect(code == WAIT_OBJECT_0, "child startup");
}
HRESULT WINAPI record_select(PCIDLIST_ABSOLUTE item, UINT count, PCUITEMID_CHILD_ARRAY, DWORD flags) {
  std::array<wchar_t, MAX_PATH> path{};
  return !count && !flags && SHGetPathFromIDListW(item, path.data()) &&
                 std::filesystem::path(path.data()).filename() == L"sample.txt"
             ? S_OK
             : E_FAIL;
}
HINSTANCE WINAPI record_execute(HWND, LPCWSTR action, LPCWSTR uri, LPCWSTR, LPCWSTR, int mode) {
  return reinterpret_cast<HINSTANCE>(INT_PTR(
      mode == SW_SHOWNORMAL && !wcscmp(action, L"open") && !wcscmp(uri, L"https://example.invalid/") ? 33 : 31));
}
void shell() {
  bool beepRequested = false;
  std::wstring recentPath;
  services::Shell mock{record_execute,
                       record_select,
                       [&](UINT type, LPCVOID path) {
                         if (type == SHARD_PATHW)
                           recentPath = static_cast<LPCWSTR>(path);
                       },
                       [&](UINT type) {
                         beepRequested = type == MB_OK;
                         return TRUE;
                       }};
  Files files;
  mock.bell();
  mock.remember(files.file.string());
  expect(beepRequested && recentPath == files.file.wstring() && mock.reveal(files.file.string()), "shell requests");
  expect(mock.url("https://example.invalid/") && !mock.url("https://example.invalid/reject"), "URL dispatch");
  restart(true);
  auto id = unique();
  set_app_identity(id);
  PWSTR name = nullptr;
  expect(SUCCEEDED(GetCurrentProcessExplicitAppUserModelID(&name)), "process identity");
  std::wstring actual(name);
  CoTaskMemFree(name);
  expect(actual == widen(id), "app id");
  std::vector<MenuItem> tasks{{7, "Show Ω"}, {8, "Disabled", false}, {21, "Next"}};
  auto links = services::jump_links(tasks);
  UINT n = 0;
  expect(SUCCEEDED(links->GetCount(&n)) && n == 2, "enabled shell tasks");
  for (UINT i = 0; i < n; ++i) {
    ComPtr<IShellLinkW> link;
    expect(SUCCEEDED(links->GetAt(i, IID_PPV_ARGS(&link))), "shell link");
    std::array<wchar_t, 100> arg{};
    std::array<wchar_t, 32768> path{};
    expect(SUCCEEDED(link->GetArguments(arg.data(), static_cast<int>(arg.size()))) &&
               SUCCEEDED(link->GetPath(path.data(), static_cast<int>(path.size()), nullptr, SLGP_RAWPATH)) &&
               *path.data(),
           "link fields");
    expect(jump_action(std::filesystem::path(arg.data()).string()) == (i ? 21u : 7u), "task activation");
  }
  tasks.push_back(tasks[0]);
  rejected([&] {
    services::jump_links(tasks);
  });
  rejected([] {
    open_url("file:///invalid");
  });
  rejected([] {
    open_document("relative.txt");
  });
  rejected([] {
    reveal_path("relative.txt");
  });
  rejected([] {
    recent_document("relative.txt");
  });
  rejected([] {
    open_url(std::string("https://a\0b", 11));
  });
}
void tray() {
  services::Shell shell;
  std::wstring recorded;
  unsigned callsToBell = 0;
  shell.beep = [&](UINT type) -> BOOL {
    if (type == MB_OK)
      ++callsToBell;
    return TRUE;
  };
  shell.recent = [&](UINT type, LPCVOID path) {
    if (type == SHARD_PATHW)
      recorded = static_cast<LPCWSTR>(path);
  };
  shell.bell();
  shell.remember("C:\\gpui\\example.txt");
  expect(recorded == L"C:\\gpui\\example.txt" && callsToBell == 1, "mock recent document and system bell");
  rejected([&] {
    shell.remember("relative");
  });
  rejected([] {
    TimerResolution invalid(0);
  });
  services::Tray state;
  std::vector<DWORD> calls;
  std::wstring message;
  auto send = [&](DWORD op, NOTIFYICONDATAW* data) {
    expect(data->uID == 1 && data->cbSize == sizeof(*data), "tray identity");
    calls.push_back(op);
    if (op == NIM_ADD)
      expect(data->uCallbackMessage == services::Tray::message && data->hIcon, "tray callback");
    if (op == NIM_MODIFY) {
      expect((data->dwInfoFlags & NIIF_NOSOUND) && std::wstring(std::data(data->szInfoTitle)) == L"GPUI", "balloon");
      message = std::data(data->szInfo);
    }
    return true;
  };
  auto set = [&](std::wstring value) {
    expect(state.sync(nullptr, value, L"GPUI", send), "tray transition");
  };
  expect(!state.sync(nullptr,
                     L"first",
                     L"GPUI",
                     [](auto, auto) {
                       return false;
                     }),
         "add failure");
  set(L"first");
  set(L"first");
  set(L"second");
  expect(calls == std::vector<DWORD>{NIM_ADD, NIM_MODIFY, NIM_MODIFY} && message == L"second", "replace");
  expect(state.response(1, NIN_BALLOONSHOW) == Kind::notification_shown && !state.response(2, NIN_BALLOONUSERCLICK) &&
             state.response(1, NIN_BALLOONUSERCLICK) == Kind::notification_clicked &&
             state.response(1, NIN_BALLOONTIMEOUT) == Kind::notification_closed,
         "tray response");
  set(L"");
  set(L"");
  expect(calls.size() == 4 && calls.back() == NIM_DELETE && !state.response(1, NIN_BALLOONUSERCLICK), "dismiss");

  calls.clear();
  auto refuse = [&](DWORD op, NOTIFYICONDATAW* data) {
    send(op, data);
    return op == NIM_ADD;
  };
  expect(!state.sync(nullptr, L"new", L"GPUI", refuse) && state.added && state.published.empty() &&
             !state.response(1, NIN_BALLOONSHOW),
         "failed publish");
  set(L"new");
  expect(!state.sync(nullptr, L"", L"GPUI", refuse) && state.added && state.published == L"new",
         "failed removal retains state");
  set(L"");
  expect(calls == std::vector<DWORD>{NIM_ADD, NIM_MODIFY, NIM_MODIFY, NIM_DELETE, NIM_DELETE} && !state.added,
         "retry without a second add");
}
void conversions() {
  expect(services::power_change(PBT_APMSUSPEND) == WindowChange::suspend &&
             services::power_change(PBT_APMRESUMEAUTOMATIC) == WindowChange::resume &&
             services::power_change(PBT_APMRESUMESUSPEND) == WindowChange::resume &&
             services::power_change(PBT_POWERSETTINGCHANGE) == WindowChange::power,
         "power event conversion");
  float scale = 1;
  expect(!services::scale_changed(scale, 1) && services::scale_changed(scale, 1.25f) && scale == 1.25f &&
             !services::scale_changed(scale, 1.25f) && services::scale_changed(scale, 1) && scale == 1,
         "scale change detection");
}
void pen() {
  POINTER_PEN_INFO info{};
  info.pressure = 768;
  expect(services::pressure(info) == 0, "pressure unavailable");
  info.penMask = PEN_MASK_PRESSURE;
  Gestures g;
  g.feed({Kind::down, 10, 10, "", Pointer::pen, 2}, Tick{});
  auto event = g.feed({Kind::move, 40, 10, "", Pointer::pen, 2, services::pressure(info)}, Tick(16));
  expect(event && event->type == Gesture::Type::drag && event->pressure == .75f, "pen pressure");
  info.pressure = 2048;
  expect(services::pressure(info) == 1, "pressure clamp");
  g.feed({Kind::cancel}, Tick(17));
  expect(!g.feed({Kind::up, 40, 10, "", Pointer::pen, 2}, Tick(18)), "cancelled pen");
}
// Modal loops pump the calling thread. Only answer owned dialogs from this
// fixture. Never synthesize keyboard or mouse input into the desktop.
struct Modal {
  Modal(const Modal&) = delete;
  Modal& operator=(const Modal&) = delete;
  Modal(Modal&&) = delete;
  Modal& operator=(Modal&&) = delete;
  static inline HWND owner = nullptr;
  static inline int answer = 0, ticks = 0;
  static inline bool handled = false;
  static BOOL CALLBACK find(HWND h, LPARAM) {
    std::array<wchar_t, 64> cls{};
    GetClassNameW(h, cls.data(), static_cast<int>(cls.size()));
    if (GetWindow(h, GW_OWNER) != owner || !IsWindowVisible(h) || wcscmp(cls.data(), L"#32770"))
      return TRUE;
    if (ticks > 60)
      PostMessageW(h, WM_CLOSE, 0, 0);
    else if (!handled && ticks >= 3) {
      PostMessageW(h, WM_COMMAND, MAKEWPARAM(answer, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(h, answer)));
      handled = true;
    }
    return FALSE;
  }
  static void CALLBACK poll(HWND, UINT, UINT_PTR, DWORD) {
    ++ticks;
    if (!answer) {
      if (EndMenu())
        handled = true;
    } else
      EnumThreadWindows(GetCurrentThreadId(), find, 0);
  }
  UINT_PTR timer;
  Modal(HWND hwnd, int command) : timer(SetTimer(nullptr, 0, 80, poll)) {
    owner = hwnd;
    answer = command;
    ticks = 0;
    handled = false;
    expect(timer != 0, "modal timer");
  }
  ~Modal() {
    KillTimer(nullptr, timer);
    owner = nullptr;
  }
};
void dialogs() {
  WindowFixture f;
  f.w.show(Show::show);
  for (int response : {IDOK, IDCANCEL}) {
    Modal driver(f.hwnd, response);
    auto result = f.w.prompt("GPUI automatic check", "Temporary confirmation", response == IDCANCEL);
    expect(driver.handled && result == (response == IDOK), "prompt result");
  }
}
void paths() {
  WindowFixture f;
  Files files;
  f.w.show(Show::show);
  for (auto options : {PathOptions{"Open", files.file.string(), false, false, true},
                       PathOptions{"Save", (files.folder / "new.txt").string(), true, false, false},
                       PathOptions{"Folder", files.folder.string(), false, true, false}}) {
    {
      Modal cancel(f.hwnd, IDCANCEL);
      expect(f.w.paths(options).empty() && cancel.handled, "cancel chooser");
    }

    Modal accept(f.hwnd, IDOK);
    auto picked = f.w.paths(options);
    expect(accept.handled && picked.size() == 1 &&
               (options.save ? std::filesystem::path(picked.front()) == std::filesystem::path(options.initialName)
                             : std::filesystem::equivalent(picked.front(), options.initialName)),
           "selected fixture path");
  }
  expect(!std::filesystem::exists(files.folder / "new.txt"), "save chooser must not write");
  rejected([&] {
    f.w.paths({"", "", true, true, false});
  });
  rejected([&] {
    f.w.paths({"", "", true, false, true});
  });
}
void menu() {
  WindowFixture f;
  f.w.show(Show::show);
  f.w.install_menu({{0, "File", true, false, {{12, "Open"}, {0, ""}, {13, "Closed", false, true}}}});
  auto menu = GetMenu(f.hwnd), sub = GetSubMenu(menu, 0);
  expect(sub && GetMenuItemCount(sub) == 3 && GetMenuItemID(sub, 0) == 12 &&
             (GetMenuState(sub, 2, MF_BYPOSITION) & MF_CHECKED) && (GetMenuState(sub, 2, MF_BYPOSITION) & MF_GRAYED),
         "native menu");
  rejected([&] {
    f.w.install_menu({{7, "A"}, {7, "B"}});
  });
  expect(GetMenu(f.hwnd) == menu && f.w.menu()[0].children.size() == 3, "atomic install");
  f.w.post_menu(12);
  MSG msg{};
  expect(PeekMessageW(&msg, f.hwnd, WM_COMMAND, WM_COMMAND, PM_REMOVE) && msg.wParam == 12, "menu action");
  f.w.install_menu({});
  expect(!IsMenu(menu) && !GetMenu(f.hwnd), "release menu");
  expect(GetSystemMenu(f.hwnd, FALSE) && GetMenuState(GetSystemMenu(f.hwnd, FALSE), SC_CLOSE, MF_BYCOMMAND) != UINT(-1),
         "system command");
  Modal cancel(f.hwnd, 0);
  f.w.system_menu(90, 100);
  expect(cancel.handled && f.w.valid(), "dismiss native menu");
}
LRESULT CALLBACK capture(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
  if (m == WM_SYSCOMMAND && ((w & 0xfff0) == SC_MOVE || (w & 0xfff0) == SC_SIZE)) {
    *reinterpret_cast<WPARAM*>(data) = w;
    return 0;
  }
  return DefSubclassProc(h, m, w, l);
}
void window() {
  WindowFixture f;
  auto& w = f.w;
  w.show(Show::show);
  expect(w.snapshot().visible, "show");
  w.show(Show::hide);
  expect(!w.snapshot().visible, "hide");
  w.show(Show::show);
  w.show(Show::minimize);
  expect(w.snapshot().minimized, "minimize");
  w.show(Show::restore);
  w.show(Show::maximize);
  expect(w.snapshot().maximized, "zoom");
  w.show(Show::restore);
  auto before = w.snapshot().outer;
  w.fullscreen(true);
  expect(w.snapshot().fullscreen && !(GetWindowLongPtrW(f.hwnd, GWL_STYLE) & WS_CAPTION), "enter fullscreen");
  w.fullscreen(false);
  auto after = w.snapshot();
  expect(!after.fullscreen && before.x == after.outer.x && before.y == after.outer.y && before.w == after.outer.w &&
             before.h == after.outer.h,
         "restore placement");
  w.titlebar(false);
  expect(!(GetWindowLongPtrW(f.hwnd, GWL_STYLE) & WS_CAPTION), "hide caption");
  w.titlebar(true);
  expect((GetWindowLongPtrW(f.hwnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION, "restore caption");
  SendMessageW(f.hwnd, WM_NCLBUTTONDBLCLK, HTCAPTION, MAKELPARAM(230, 85));
  MSG msg{};
  while (PeekMessageW(&msg, f.hwnd, WM_SYSCOMMAND, WM_SYSCOMMAND, PM_REMOVE))
    DispatchMessageW(&msg);
  expect(w.snapshot().maximized, "caption double click");
  w.show(Show::restore);
  WPARAM command = 0;
  expect(SetWindowSubclass(f.hwnd, capture, 1, reinterpret_cast<DWORD_PTR>(&command)) != FALSE, "observe commands");
  SetCapture(f.hwnd);
  w.begin_move();
  expect(
      command == WPARAM((GetKeyState(VK_LBUTTON) & 0x8000) ? (SC_MOVE | HTCAPTION) : SC_MOVE) && GetCapture() != f.hwnd,
      "move command");
  for (unsigned edge = 1; edge <= 8; ++edge) {
    SetCapture(f.hwnd);
    w.begin_resize(ResizeEdge(edge));
    expect(command == (SC_SIZE | edge) && GetCapture() != f.hwnd, "resize command");
  }
  rejected([&] {
    w.begin_resize(ResizeEdge(0));
  });
  RemoveWindowSubclass(f.hwnd, capture, 1);
  w.attention();
  FlashWindow(f.hwnd, FALSE);
}
void activation() {
  WindowFixture f;
  f.w.show(Show::show);
  WindowFixture other;
  other.w.show(Show::show);
  SetActiveWindow(other.hwnd);
  expect(other.w.snapshot().active && !f.w.snapshot().active, "activation precondition");
  f.w.attention();
  GUITHREADINFO info{};
  info.cbSize = sizeof(info);
  expect(GetGUIThreadInfo(GetCurrentThreadId(), &info) && info.hwndActive == other.hwnd, "attention must not activate");
  FLASHWINFO stop{sizeof(stop), f.hwnd, FLASHW_STOP, 0, 0};
  FlashWindowEx(&stop);
  bool activated = f.w.activate();
  std::cout << "requested=" << activated << " foreground=" << (GetForegroundWindow() == f.hwnd)
            << " active=" << f.w.snapshot().active << std::endl;
  // A background CTest worker cannot grant itself foreground rights.
  // Check the OS decision independently of activation within this thread.
  expect(activated == (GetForegroundWindow() == f.hwnd), "foreground result");
  if (!activated)
    SetActiveWindow(f.hwnd);
  expect(f.w.snapshot().active && !other.w.snapshot().active, "thread activation");
}
void appearance() {
  WindowFixture f;
  f.w.show(Show::show);
  for (BOOL value : {TRUE, FALSE}) {
    BOOL actual = !value;
    expect(f.w.dark_titlebar(value != FALSE) && SUCCEEDED(DwmGetWindowAttribute(f.hwnd, 20, &actual, sizeof(actual))) &&
               bool(actual) == bool(value),
           "DWM titlebar");
  }
  auto initial = f.w.backdrop();
  expect(initial.has_value(), "DWM read");
  for (auto style : {Backdrop::none, Backdrop::mica, Backdrop::acrylic, Backdrop::tabbed, *initial})
    expect(f.w.backdrop(style) && f.w.backdrop() == style, "DWM backdrop");
}
void ime() {
  WindowFixture f;
  f.w.show(Show::show);
  auto edit = CreateWindowW(
      L"EDIT", L"", WS_CHILD | WS_VISIBLE, 11, 15, 240, 90, f.hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
  expect(edit != nullptr, "native editor");
  SetFocus(edit);
  auto context = ImmCreateContext();
  expect(context != nullptr, "private IMM context");
  auto old = ImmAssociateContext(edit, context);
  bool result = f.w.update_ime_position({35, 50, 3, 20});
  CANDIDATEFORM form{};
  bool read = ImmGetCandidateWindow(context, 0, &form) != FALSE;
  ImmAssociateContext(edit, old);
  ImmDestroyContext(context);
  auto scale = GetDpiForWindow(f.hwnd) / 96.;
  POINT point{LONG(35 * scale), LONG(70 * scale)};
  MapWindowPoints(f.hwnd, edit, &point, 1);
  expect(result && read && form.dwStyle == CFS_CANDIDATEPOS && point.x == form.ptCurrentPos.x &&
             point.y == form.ptCurrentPos.y,
         "IME child position");
  SetFocus(nullptr);
  expect(!f.w.update_ime_position({}), "unfocused IME");
}
struct Receiver : View {
  DesktopWindow w;
  std::vector<std::string> received;
  std::vector<WindowChange> updates;
  WindowControl control = WindowControl::client;
  void opened(DesktopWindow& handle) override { w = handle; }
  std::vector<std::pair<Id, Point>> drops;
  void event(const Event&, Id) override {}
  bool accepts_files() const override { return true; }
  void files_received(std::vector<std::string> paths) override { received = std::move(paths); }
  void changed(WindowChange c) override { updates.push_back(c); }
  WindowControl hit_control(float, float) const override { return control; }
  Scene render(float, float, Id) override {
    Scene s;
    s.add({1, {0, 0, 180, 100}, "Hint"});
    s.nodes[0].help = "Fixture help";
    for (auto [id, bounds] : {std::pair<Id, Rect>{2, {0, 0, 20, 20}}, {3, {90, 50, 90, 50}}}) {
      Element target{id, bounds, "", Role::button};
      target.on_drop([this, id](const Event& e) {
        drops.push_back({id, {e.x, e.y}});
        return false;
      });
      s.add(std::move(target));
    }
    return s;
  }
};
void drag(Receiver& view, HWND hwnd) {
  expect(view.w.can_drag_files(), "STA drag support");
  rejected([&] {
    view.w.drag_files({});
  });
  Files files;
  std::vector<std::string> paths{files.file.string(), windows_app_path()};
  auto data = services::file_data(paths);
  FORMATETC request{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
  STGMEDIUM medium{};
  expect(SUCCEEDED(data->GetData(&request, &medium)), "HDROP medium");
  auto copy = OleDuplicateData(medium.hGlobal, CF_HDROP, 0);
  ReleaseStgMedium(&medium);
  expect(copy != nullptr, "duplicate drop");
  SendMessageW(hwnd, WM_DROPFILES, reinterpret_cast<WPARAM>(copy), 0);
  expect(view.received.size() == 2 && std::filesystem::equivalent(view.received[0], paths[0]) &&
             std::filesystem::equivalent(view.received[1], paths[1]),
         "shell paths");
}
void drop(Receiver& view, HWND hwnd) {
  const float scale = float(GetDpiForWindow(hwnd)) / 96.f;
  const POINT target{LONG(std::lround(100 * scale)), LONG(std::lround(70 * scale))};
  static constexpr std::wstring_view plain = L"C:\\fixture.txt";
  auto send = [&](POINT point, bool outside, std::initializer_list<std::wstring_view> names = {plain}) {
    std::wstring paths;
    for (auto name : names)
      paths.append(name).push_back(L'\0');
    auto memory = GlobalAlloc(GHND, sizeof(DROPFILES) + (paths.size() + 1) * sizeof(wchar_t));
    expect(memory != nullptr, "drop memory");
    auto header = static_cast<DROPFILES*>(GlobalLock(memory));
    expect(header != nullptr, "drop header");
    *header = {sizeof(DROPFILES), point, outside, TRUE};
    std::memcpy(header + 1, paths.data(), paths.size() * sizeof(wchar_t));
    GlobalUnlock(memory);
    // The host releases the memory.
    SendMessageW(hwnd, WM_DROPFILES, reinterpret_cast<WPARAM>(memory), 0);
  };
  auto on_target = [&] {
    auto [target, at] = view.drops.back();
    return target == 3 && std::abs(at.x - 100) < 1 && std::abs(at.y - 70) < 1;
  };
  SendMessageW(hwnd, WM_PAINT, 0, 0);  // Events need a drawn frame.
  send(target, false);
  expect(view.drops.size() == 1 && on_target(), "drop position without a pointer");
  SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(5, 5));
  send(target, false);
  expect(view.drops.size() == 2 && on_target(), "drop position beats the last pointer");
  auto screen = target;
  ClientToScreen(hwnd, &screen);
  send(screen, true);
  expect(view.drops.size() == 3 && on_target(), "drop position in screen coordinates");
  expect(view.received == std::vector<std::string>{"C:\\fixture.txt"}, "dropped path");
  // Windows allows names that UTF-8 cannot represent.
  constexpr std::wstring_view unusual = L"C:\\a\xd800.txt";
  view.received.clear();
  send(target, false, {unusual, plain});
  expect(view.drops.size() == 4 && view.received == std::vector<std::string>{"C:\\fixture.txt"},
         "drop keeps the representable paths");
  view.received.clear();
  send(target, false, {unusual});
  expect(view.drops.size() == 4 && view.received.empty() && view.w.valid(), "drop without a usable path");
}
void power(Receiver& view, HWND h) {
  auto signal = [&](WPARAM reason, WindowChange change) {
    view.updates.clear();
    SendMessageW(h, WM_POWERBROADCAST, reason, 0);
    expect(std::count(view.updates.begin(), view.updates.end(), change) == 1, "power event");
  };
  signal(PBT_APMSUSPEND, WindowChange::suspend);
  signal(PBT_APMRESUMEAUTOMATIC, WindowChange::resume);
  signal(PBT_APMPOWERSTATUSCHANGE, WindowChange::power);
  int count = 0;
  auto observer = view.w.observe(WindowChange::textScale, [&](auto) {
    ++count;
  });
  SendMessageW(h, WM_SETTINGCHANGE, 0, 0);
  expect(!count, "unchanged setting");
  float previous = 1;
  for (float next : {1.25f, 1.25f, 1.f})
    if (services::scale_changed(previous, next))
      view.w.notify(WindowChange::textScale);
  observer.reset();
  view.w.notify(WindowChange::textScale);
  expect(count == 2, "setting transitions");
}
void controls(Receiver& view, HWND h) {
  POINT p{45, 35};
  ClientToScreen(h, &p);
  for (auto [control, result] : {std::pair{WindowControl::caption, HTCAPTION},
                                 std::pair{WindowControl::system, HTSYSMENU},
                                 std::pair{WindowControl::close, HTCLOSE},
                                 std::pair{WindowControl::maximize, HTMAXBUTTON},
                                 std::pair{WindowControl::minimize, HTMINBUTTON}}) {
    view.control = control;
    expect(SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(p.x, p.y)) == result, "caption hit");
  }
  view.control = WindowControl::client;
  constexpr auto cursors = std::to_array<WORD>({32512, 32649, 32513, 32515, 32514, 32644, 32645, 32646});
  for (unsigned i = 0; i < std::size(cursors); ++i) {
    set_cursor(Cursor(i));
    expect(GetCursor() && GetCursor() == LoadCursorW(nullptr, MAKEINTRESOURCEW(cursors.at(i))), "cursor shape");
  }
  rejected([] {
    set_cursor(Cursor(100));
  });
  view.w.hide_cursor_until_move();
  expect(view.w.cursor_hidden() && !GetCursor(), "hide cursor");
  SendMessageW(h, WM_MOUSEMOVE, 0, MAKELPARAM(30, 30));
  expect(!view.w.cursor_hidden() && GetCursor(), "restore cursor");
  CURSORINFO ci{};
  ci.cbSize = sizeof(ci);
  expect(GetCursorInfo(&ci) && cursor_visible() == bool(ci.flags & CURSOR_SHOWING), "cursor query");
  view.w.show(Show::show);
  UpdateWindow(h);
  SendMessageW(h, WM_MOUSEHOVER, 0, MAKELPARAM(30, 30));
  HWND tip = nullptr;
  while ((tip = FindWindowExW(nullptr, tip, TOOLTIPS_CLASSW, nullptr)) && GetWindow(tip, GW_OWNER) != h) {}
  std::cout << "tip created=" << bool(tip) << " visible=" << IsWindowVisible(tip)
            << " tools=" << (tip ? SendMessageW(tip, TTM_GETTOOLCOUNT, 0, 0) : 0) << std::endl;
  expect(tip && IsWindowVisible(tip) && SendMessageW(tip, TTM_GETTOOLCOUNT, 0, 0) == 1, "tooltip visible");
  SendMessageW(h, WM_MOUSELEAVE, 0, 0);
  expect(!IsWindow(tip), "tooltip dismissed");
}
void host_test(void (*fn)(Receiver&, HWND)) {
  App app;
  auto host = windows(false, true);
  host->initial_windowing(WindowingMode::hidden);
  auto view = std::make_shared<Receiver>();
  bool ran = false;
  app.defer([&] {
    auto h = static_cast<HWND>(view->w.native_handle());
    fn(*view, h);
    ran = true;
    view->w.close();
  });
  expect(host->run(app, {view}, Mode::warp) == 0 && ran, "service host");
}
#include "desktop_effects.h"
// No SwitchDesktop. The worker owns all windows and input state on a
// non-interactive desktop, leaving the user's foreground window alone.
void isolated_window_contracts() {
  CURSORINFO info{};
  info.cbSize = sizeof(info);
  if (GetCursorInfo(&info))
    expect(cursor_visible() == bool(info.flags & CURSOR_SHOWING), "cursor visibility query");
  effects::private_desktop([] {
    WindowFixture f;
    auto& w = f.w;
    w.show(Show::show);
    auto saved = w.native_window_state();
    expect(saved.visible && !saved.maximized, "initial placement");
    w.zoom_window();
    expect(w.is_maximized(), "maximize");
    w.titlebar_double_click();
    expect(!w.is_maximized(), "titlebar restore");
    w.bounds({100, 120, 420, 280});
    w.restore_native_window_state(saved);
    expect(w.window_bounds() == saved.outer.scale(1.f / saved.scale) && w.visibility(), "restored bounds");
    set_cursor(Cursor::hand);
    expect(GetCursor() == LoadCursorW(nullptr, MAKEINTRESOURCEW(32649)), "cursor selection");
    w.hide_cursor_until_move();
    expect(!GetCursor() && w.cursor_hidden(), "cursor suppressed");
    w.cursor_moved();
    expect(GetCursor() == LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)) && !w.cursor_hidden(), "cursor restored");
    WindowFixture other;
    other.w.show(Show::show);
    SetActiveWindow(other.hwnd);
    expect(other.w.is_active(), "sibling activation");
    w.request_attention();
    expect(other.w.is_active() && !w.is_active(), "attention without activation");
    FLASHWINFO stop{sizeof(stop), f.hwnd, FLASHW_STOP, 0, 0};
    FlashWindowEx(&stop);
    bool foreground = w.activate_window();
    expect(foreground == (GetForegroundWindow() == f.hwnd), "foreground result");
    SetActiveWindow(f.hwnd);
    expect(w.is_active() && !other.w.is_active(), "local activation");
  });
}
}  // namespace
int main(int argc, char** argv) try {
  const std::span args(argv, static_cast<size_t>(argc));
  if (argc == 1) {
    std::array<wchar_t, 128> name{};
    auto length = GetEnvironmentVariableW(L"GPUI_FIXTURE_EVENT", name.data(), static_cast<int>(name.size()));
    if (!length || length >= 128 || !std::wstring_view(name.data()).starts_with(L"GPUI.Fixture."))
      return 2;
    auto event = OpenEventW(EVENT_MODIFY_STATE, FALSE, name.data());
    if (!event)
      return 3;
    bool ok = SetEvent(event) != FALSE;
    CloseHandle(event);
    return ok ? 0 : 4;
  }
  std::string name = args[1];
  if (name == "clipboard") {
    board();
    return 0;
  }
  if (name == "scale")
    host_test(effects::scale);
  else if (name == "energy")
    host_test(effects::energy);
  else if (name == "drag")
    host_test(drag);
  else if (name == "drop")
    host_test(drop);
  else if (name == "power")
    host_test(power);
  else if (name == "controls")
    host_test(controls);
  else {
    expect(SUCCEEDED(OleInitialize(nullptr)), "OLE initialization");
    struct Cleanup {
      Cleanup() = default;
      Cleanup(const Cleanup&) = delete;
      Cleanup& operator=(const Cleanup&) = delete;
      Cleanup(Cleanup&&) = delete;
      Cleanup& operator=(Cleanup&&) = delete;
      ~Cleanup() { OleUninitialize(); }
    } cleanup;
    if (name == "isolated")
      isolated_window_contracts();
    else if (name == "shell-drop")
      effects::shell_drop();
    else if (name == "jump")
      effects::jump();
    else if (name == "loops")
      effects::loops();
    else if (name == "candidate")
      effects::private_desktop(effects::candidate);
    else if (name == "conversions")
      conversions();
    else if (name == "stylus")
      effects::stylus();
    else if (name == "icon")
      effects::icon();
    else if (name == "routes")
      effects::routes();
    else if (name == "credentials")
      credentials();
    else if (name == "guards")
      guards();
    else if (name == "shell")
      shell();
    else if (name == "restart")
      restart();
    else if (name == "tray")
      tray();
    else if (name == "pen")
      pen();
    else if (name == "dialogs")
      dialogs();
    else if (name == "paths")
      paths();
    else if (name == "menu")
      menu();
    else if (name == "window")
      window();
    else if (name == "activation")
      activation();
    else if (name == "appearance")
      appearance();
    else if (name == "ime")
      ime();
    else
      return 2;
  }
  return 0;
} catch (const std::exception& e) {
  std::cerr << e.what() << " Win32=" << GetLastError() << "\n";
  return 1;
}
