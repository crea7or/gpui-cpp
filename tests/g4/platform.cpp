#include <array>
#define NOMINMAX
#include <gpui/scene_cache.h>
#include <gpui/scheduler.h>
#define G4_PRIVATE_DESKTOP
#include "suite.h"

// Load the test helpers before the Windows SDK defines the near macro.
#include <gpui/clipboard.h>
#include <gpui/frame_policy.h>
#include <gpui/window_policy.h>
#include <gpui/windows_input.h>
#include <windows.h>

// The following Windows SDK headers depend on windows.h.
#include <dwmapi.h>
#include <roapi.h>
#include <shellapi.h>
#include <wincred.h>
#include <winstring.h>
#include <wrl/client.h>

#include <cstdio>
#include <filesystem>
#include <string_view>
#include <system_error>
namespace g4 {
static bool approximately(double a, double b, double epsilon = 1e-4) {
  return std::abs(a - b) < epsilon;
}
static void desktop_error(const char* operation, DWORD error) noexcept {
  failed = true;
  std::fprintf(stderr, "%s failed (Win32 %lu)\n", operation, error);
}
[[noreturn]] static void throw_desktop_error(const char* operation, DWORD error) {
  throw std::system_error(static_cast<int>(error), std::system_category(), operation);
}
struct CloseTestDesktop {
  void operator()(HDESK handle) const noexcept {
    if (!CloseDesktop(handle))
      desktop_error("CloseDesktop", GetLastError());
  }
};
using TestDesktop = std::unique_ptr<std::remove_pointer_t<HDESK>, CloseTestDesktop>;
static std::wstring desktop_name() {
  return L"GPUI-test-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetCurrentThreadId());
}
static TestDesktop create_test_desktop() {
  auto name = desktop_name();
  TestDesktop handle(CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr));
  if (!handle)
    throw_desktop_error("CreateDesktopW", GetLastError());
  return handle;
}
static void select_test_desktop(HDESK desktop) {
  if (!SetThreadDesktop(desktop))
    throw_desktop_error("SetThreadDesktop", GetLastError());
}
struct PrivateDesktop {
  PrivateDesktop(const PrivateDesktop&) = delete;
  PrivateDesktop& operator=(const PrivateDesktop&) = delete;
  PrivateDesktop(PrivateDesktop&&) = delete;
  PrivateDesktop& operator=(PrivateDesktop&&) = delete;
  inline static thread_local HDESK active = nullptr;
  HDESK previous = nullptr;
  TestDesktop owned;
  HDESK desktop = active;
  PrivateDesktop() {
    if (active)
      return;
    previous = GetThreadDesktop(GetCurrentThreadId());
    if (!previous)
      throw_desktop_error("GetThreadDesktop", GetLastError());
    owned = create_test_desktop();
    select_test_desktop(owned.get());
    desktop = active = owned.get();
  }
  ~PrivateDesktop() noexcept {
    if (!owned)
      return;
    active = nullptr;
    if (!SetThreadDesktop(previous))
      desktop_error("SetThreadDesktop(restore)", GetLastError());
  }
};
// Hidden COM windows and driver threads may keep a desktop busy even
// after the UI thread exits. The parent owns the handle without ever
// switching desktops. All hosts in the child share its initial desktop.
void run_on_desktop(int id, const Test& test, std::string_view expected) {
  if (!expected.empty()) {
    REQUIRE(expected.starts_with("GPUI-test-"));
    auto current = GetThreadDesktop(GetCurrentThreadId());
    std::array<wchar_t, 128> name{};
    DWORD bytes{};
    REQUIRE(current && GetUserObjectInformationW(current, UOI_NAME, name.data(), sizeof(name), &bytes));
    REQUIRE(std::wstring(expected.begin(), expected.end()) == name.data());
    PrivateDesktop::active = current;
    // Only checks in the case itself satisfy the runner's assertion guard.
    assertions = 0;
    test.run();
    return;
  }
  auto desktop = create_test_desktop();
  auto name = desktop_name();
  std::wstring exe(32768, L'\0');
  const auto length = GetModuleFileNameW(nullptr, exe.data(), DWORD(exe.size()));
  REQUIRE(length && length < exe.size());
  exe.resize(length);
  auto args = L"\"" + exe + L"\" " + std::to_wstring(id) + L" " + name;
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  startup.lpDesktop = name.data();
  PROCESS_INFORMATION child{};
  if (!CreateProcessW(exe.c_str(), args.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &child))
    throw_desktop_error("CreateProcessW", GetLastError());
  gpui::detail::ScopeExit release{[&] {
    if (!CloseHandle(child.hThread))
      desktop_error("CloseHandle(thread)", GetLastError());
    if (!CloseHandle(child.hProcess))
      desktop_error("CloseHandle(process)", GetLastError());
  }};
  DWORD wait = WaitForSingleObject(child.hProcess, 25000);
  if (wait != WAIT_OBJECT_0) {
    const DWORD error = wait == WAIT_TIMEOUT ? ERROR_TIMEOUT : GetLastError();
    if (TerminateProcess(child.hProcess, 1))
      WaitForSingleObject(child.hProcess, 2000);
    throw_desktop_error("waiting for private desktop test", error);
  }
  DWORD result{};
  REQUIRE(GetExitCodeProcess(child.hProcess, &result));
  if (result)
    fail("private desktop child exited with code " + std::to_string(result));
}
struct Host {
  Host(const Host&) = delete;
  Host& operator=(const Host&) = delete;
  Host(Host&&) = delete;
  Host& operator=(Host&&) = delete;
  PrivateDesktop desk;
  std::shared_ptr<int> token = std::make_shared<int>(1);
  HWND h = CreateWindowExW(0,
                           L"STATIC",
                           L"Fixture",
                           WS_OVERLAPPEDWINDOW,
                           40,
                           50,
                           450,
                           300,
                           nullptr,
                           nullptr,
                           GetModuleHandleW(nullptr),
                           nullptr);
  DesktopWindow w{h, token, [] {
                    return GpuSpecs{"Test"};
                  }};
  Host() { REQUIRE(h && w.valid()); }
  ~Host() {
    if (IsWindow(h))
      DestroyWindow(h);
  }
};
struct NativeView : TestView {
  DesktopWindow window;
  std::vector<Event> input;
  Rect published{};
  std::function<void()> onBounds;
  void accessibility_bounds(Rect value) override {
    published = value;
    if (onBounds)
      onBounds();
  }
  bool active = false;
  bool decorated = true;
  WindowOptions options() const override {
    WindowOptions o;
    o.decorated = decorated;
    return o;
  }
  void accessibility_active(bool value) override { active = value; }
  NativeView() {
    scene.add(button());
    scene.add(button(2, 60));
  }
  void opened(DesktopWindow& w) override { window = w; }
  void event(const Event& e, Id id) override {
    TestView::event(e, id);
    input.push_back(e);
  }
  WindowControl hit_control(float x, float) const override {
    return x < 20   ? WindowControl::close
           : x < 40 ? WindowControl::minimize
           : x < 70 ? WindowControl::maximize
                    : WindowControl::caption;
  }
};
template <class F>
void native(F action) {
  PrivateDesktop desktop;
  App app;
  auto view = std::make_shared<NativeView>();
  bool done = false;
  std::exception_ptr failure;
  app.defer([&] {
    auto hwnd = static_cast<HWND>(view->window.native_handle());
    try {
      action(hwnd, *view);
      done = true;
    } catch (...) {
      failure = std::current_exception();
    }
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
  });
  auto result = windows(false, true)->run(app, {view}, Mode::warp);
  if (failure)
    std::rethrow_exception(failure);
  REQUIRE(done && !result && !view->window.valid());
}
PORT(455) {
  REQUIRE(!refresh_interval(0) && !refresh_interval(-1) && approximately(refresh_interval(59.94)->count(), 1. / 59.94));
}
PORT(475) {
  Host host;
  host.w.install_menu({{1, "File", true, false, {{2, "Save", false, true}}}});
  auto menu = host.w.menu();
  REQUIRE(menu.size() == 1 && menu[0].children[0].id == 2 && menu[0].children[0].checked &&
          !menu[0].children[0].enabled);

  MenuItem file{1, "File", true, false, {{2, "Save", false, true}}};
  REQUIRE(file.children[0].checked && !file.children[0].enabled);
}
PORT(783) {
  Host x;
  x.w.close();
  REQUIRE(x.w.valid());
  MSG m{};
  REQUIRE(PeekMessageW(&m, x.h, WM_CLOSE, WM_CLOSE, PM_REMOVE));
  DispatchMessageW(&m);
  REQUIRE(!x.w.valid());
}
PORT(788) {
  Host x;
  App app;
  Entity<int> e(app, 1);
  auto d = x.w.debug_state(app);
  REQUIRE(d.window.title == "Fixture" && d.entities.size() == 1 && d.entities[0] == e.id() && d.gpu.name == "Test");
}
PORT(790) {
  Host x;
  auto d = x.w.snapshot().display;
  REQUIRE(d == reinterpret_cast<uintptr_t>(MonitorFromWindow(x.h, MONITOR_DEFAULTTONEAREST)));
}
PORT(791) {
  Host host;
  auto display = host.w.snapshot().display;
  for (int i = 0; i < 3; ++i) {
    Rect box{60.f + static_cast<float>(i), 70, 440, 300};
    host.w.bounds(box);
    REQUIRE(host.w.snapshot().outer == box && host.w.snapshot().display == display);
  }

  Host x;
  auto d = x.w.snapshot().display;
  x.w.bounds({60, 70, 440, 300});
  REQUIRE(x.w.snapshot().display == d);
}
PORT(806) {
  Host x;
  auto b = x.w.snapshot().outer;
  x.w.fullscreen(true);
  REQUIRE(x.w.snapshot().fullscreen);
  x.w.fullscreen(false);
  REQUIRE(!x.w.snapshot().fullscreen && x.w.snapshot().outer == b);
}
PORT(807) {
  Host x;
  App app;
  auto wake = x.w.frame_waker(app);
  REQUIRE(wake());
  app.pump();
  REQUIRE(x.w.consume_request().source == FrameSource::worker);
  x.token.reset();
  REQUIRE(!wake());
}
PORT(809) {
  Host host;
  REQUIRE(try_handle(host.w) == host.h && !try_handle(DesktopWindow{}));
  DestroyWindow(host.h);
  REQUIRE(!try_handle(host.w));

  DesktopWindow w;
  REQUIRE(!w.valid());
  reject([&] {
    w.native_handle();
  });
}
PORT(811) {
  Host host;
  App ui;
  auto wake = host.w.frame_waker(ui);
  auto posted = std::async(std::launch::async, wake);
  REQUIRE(posted.get() && ui.pump() && host.w.consume_request().source == FrameSource::worker);

  Host x;
  App app;
  int wakes = 0;
  app.set_waker([&] {
    ++wakes;
  });
  REQUIRE(x.w.frame_waker(app)() && wakes == 1);
  app.pump();
}
PORT(898) {
  Host host;
  auto edit = OwnedChild::create(host.h, L"EDIT");
  host.w.position_child(edit.get(), {0, 0, 100, 24});
  SetFocus(edit.get());
  SendMessageW(edit.get(), WM_CHAR, 'z', 1);
  REQUIRE(GetFocus() == edit.get() && GetWindowTextLengthW(edit.get()) == 1);

  Host x;
  auto c = CreateWindowW(L"EDIT", L"", WS_CHILD, 0, 0, 1, 1, x.h, nullptr, nullptr, nullptr);
  x.w.position_child(c, {0, 0, 120, 30});
  SetFocus(c);
  REQUIRE(GetFocus() == c);
}
PORT(901) {
  Host host;
  auto buttonChild = OwnedChild::create(host.h, L"BUTTON");
  host.w.position_child(buttonChild.get(), {0, 0, 50, 50});
  ChildPlacement layers;
  layers.append(1, {0, 0, 50, 50});
  layers.append(2, {0, 0, 20, 20}, false);
  REQUIRE(layers.hit(30, 30) == 1 && !layers.hit(10, 10));

  Host x;
  auto c = CreateWindowW(L"EDIT", L"", WS_CHILD, 0, 0, 1, 1, x.h, nullptr, nullptr, nullptr);
  x.w.position_child(c, {0, 0, 120, 30}, false);
  REQUIRE(!(GetWindowLongW(c, GWL_STYLE) & WS_VISIBLE));
}
PORT(910) {
  Host x;
  auto other = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, nullptr, nullptr);
  auto child = CreateWindowW(L"EDIT", L"", WS_CHILD, 0, 0, 1, 1, other, nullptr, nullptr, nullptr);
  reject([&] {
    x.w.position_child(child, {0, 0, 1, 1});
  });
  DestroyWindow(other);
}
ClipboardData content() {
  return {
      "hello", {"C:\\one.txt", "C:\\two.txt"}, std::make_shared<Image>(1, 1, std::vector<unsigned char>{3, 2, 1, 255})};
}
PORT(932) {
  auto data = content();
  ClipboardPacket p(data);
  REQUIRE(p.size() == 3 && p.contains(CF_UNICODETEXT) && p.contains(CF_HDROP) && p.contains(CF_DIBV5));
  auto r = p.read();
  REQUIRE(r.text == data.text && r.paths == data.paths && r.image && r.image->bgra == data.image->bgra);
}
PORT(933) {
  auto data = content();
  for (auto path : {std::string("a\0b", 3), std::string(), std::string("\xff")}) {
    data.paths.back() = path;
    reject([&] {
      ClipboardPacket p(data);
    });
  }
}
PORT(934) {
  auto data = content();
  data.paths.clear();
  ClipboardPacket p(data);
  REQUIRE(!p.contains(CF_HDROP) && p.size() == 2 && p.read().text == "hello" && p.read().image);
  REQUIRE(ClipboardPacket(ClipboardData{}).size() == 0);
}
PORT(935) {
  auto data = content();
  data.paths = {"file.txt"};
  auto r = ClipboardPacket(data).read(false);
  REQUIRE(r.paths.size() == 1 && std::filesystem::path(r.paths[0]) == std::filesystem::absolute("file.txt"));
}
PORT(936) {
  HGLOBAL accepted = nullptr;
  {
    ClipboardPacket p(content());
    reject([&] {
      p.transfer([&](unsigned, void* h) {
        if (accepted)
          return false;
        accepted = h;
        return true;
      });
    });
    REQUIRE(accepted && p.size() == 2);
  }
  REQUIRE(GlobalSize(accepted) > 0);
  GlobalFree(accepted);
}
static void isolated_clipboard() {
  auto previous = GetProcessWindowStation();
  // Let Windows allocate a noninteractive station in the current logon session.
  SetLastError(ERROR_SUCCESS);
  auto station = CreateWindowStationW(nullptr, 0, WINSTA_ALL_ACCESS, nullptr);
  if (!station)
    throw_desktop_error("CreateWindowStationW", GetLastError());
  REQUIRE(GetLastError() != ERROR_ALREADY_EXISTS && station != previous);
  if (!SetProcessWindowStation(station))
    throw_desktop_error("SetProcessWindowStation", GetLastError());
  auto worker = std::async(std::launch::async, [&] {
    Host host;
    USEROBJECTFLAGS flags{};
    DWORD bytes = 0;
    REQUIRE(GetProcessWindowStation() == station && GetThreadDesktop(GetCurrentThreadId()) == host.desk.desktop &&
            GetUserObjectInformationW(station, UOI_FLAGS, &flags, sizeof flags, &bytes) &&
            !(flags.dwFlags & WSF_VISIBLE));
    REQUIRE(CountClipboardFormats() == 0);
    if (!OpenClipboard(host.h)) {
      auto error = GetLastError();
      throw std::runtime_error("private OpenClipboard error " + std::to_string(error));
    }
    CloseClipboard();
    auto item = content();
    for (auto [source, native, expected] : std::vector<std::tuple<std::string, std::wstring, std::string>>{
             {std::string("before\0after", 12), L"before after", "before after"},
             {"a\nb\nc", L"a\r\nb\r\nc", "a\nb\nc"},
             {"a\r\nb\nc\rd", L"a\r\nb\r\nc\rd", "a\nb\nc\rd"}}) {
      item.text = source;
      host.w.clipboard(item);
      REQUIRE(OpenClipboard(host.h));
      auto handle = GetClipboardData(CF_UNICODETEXT);
      auto wide = static_cast<const wchar_t*>(GlobalLock(handle));
      std::wstring raw = wide ? wide : L"";
      if (wide)
        GlobalUnlock(handle);
      CloseClipboard();
      REQUIRE(raw == native && host.w.clipboard().text == expected);
    }
    item.metadata = "[3,4]";
    item.text = "héllo\n世界 🦀";
    item.paths = {"C:\\Temp\\雪.txt", "C:\\Temp\\🦀 folder"};
    host.w.clipboard(item);
    auto copy = host.w.clipboard();
    REQUIRE(copy.text == item.text && copy.metadata == item.metadata && copy.paths == item.paths && copy.image &&
            copy.image->bgra == item.image->bgra);
    host.w.clipboard(ClipboardData{"", {}, item.image});
    auto imageOnly = host.w.clipboard();
    REQUIRE(imageOnly.paths.empty() && imageOnly.text.empty() && imageOnly.image &&
            imageOnly.image->bgra == item.image->bgra);
    host.w.clipboard(ClipboardData{"", item.paths, {}});
    auto filesOnly = host.w.clipboard();
    REQUIRE(filesOnly.paths == item.paths && !filesOnly.image && filesOnly.text.empty());
    host.w.clipboard(item);
    auto invalid = item;
    invalid.paths.push_back(std::string("bad\0path", 8));
    reject([&] {
      host.w.clipboard(invalid);
    });
    REQUIRE(host.w.clipboard().paths == item.paths);
    host.w.clipboard(ClipboardData{"replacement", {}, {}});
    auto replaced = host.w.clipboard();
    REQUIRE(!replaced.image && replaced.paths.empty() && replaced.text == "replacement");
    host.w.clipboard(ClipboardData{});
    REQUIRE(CountClipboardFormats() == 0);
  });
  worker.wait();
  REQUIRE(SetProcessWindowStation(previous));
  REQUIRE(CloseWindowStation(station));
  worker.get();
}
PART(937) {
  if (GetEnvironmentVariableW(L"GPUI_TEST_PRIVATE_CLIPBOARD", nullptr, 0))
    isolated_clipboard();
  for (auto [text, native, expected] : std::vector<std::tuple<std::string, std::wstring, std::string>>{
           {std::string("before\0after", 12), L"before after", "before after"},
           {"a\nb\nc", L"a\r\nb\r\nc", "a\nb\nc"},
           {"a\r\nb\nc\rd", L"a\r\nb\r\nc\rd", "a\nb\nc\rd"}}) {
    ClipboardPacket packet(ClipboardData{text, {}, {}});
    REQUIRE(packet.read().text == expected);
    std::wstring raw;
    packet.transfer([&](unsigned type, void* block) {
      REQUIRE(type == CF_UNICODETEXT);
      auto value = static_cast<const wchar_t*>(GlobalLock(block));
      REQUIRE(value);
      raw = value;
      GlobalUnlock(block);
      GlobalFree(block);
      return true;
    });
    REQUIRE(raw == native);
  }
  auto data = content();
  data.text = "α😀";
  auto copy = ClipboardPacket(data).read();
  REQUIRE(copy.text == data.text && copy.paths == data.paths && copy.image && copy.image->bgra == data.image->bgra);
  REQUIRE(!ClipboardPacket(data).read(false).image);
}
PORT(968) {
  auto keyboard = KeyboardLayout::current();
  for (unsigned code : {65u, 66u, 90u, 48u, 57u})
    REQUIRE(keyboard.remap(code, keyboard) == code);

  auto k = KeyboardLayout::current();
  REQUIRE(k.handle && k.remap('A', k) == 'A');
  reject([&] {
    k.translate(256);
  });
}
PORT(969) {
  App clean;
  REQUIRE(clean.live_snapshot().empty() && windows_stack().empty() && !try_handle(DesktopWindow{}));

  App a;
  REQUIRE(a.live_snapshot().empty() && windows_info().textScale > 0);
}
PORT(970) {
  WindowWake wake;
  int messages = 0;
  auto post = [&] {
    ++messages;
  };
  for (int i = 0; i < 8; ++i)
    wake.request(post);
  REQUIRE(messages == 1);
  wake.dispatch(
      [&] {
        wake.request(post);
        wake.request(post);
      },
      post);
  REQUIRE(messages == 2);
  wake.dispatch([] {}, post);
  REQUIRE(!wake.posted);

  Host x;
  x.w.schedule_frame({FrameSource::worker, true});
  x.w.schedule_frame({FrameSource::resize, false});
  auto r = x.w.consume_request();
  REQUIRE(r.source == FrameSource::resize && r.force && !x.w.consume_request().force);
}
PORT(975) {
  native([](HWND hwnd, NativeView& v) {
    int notifications = 0;
    auto sub = v.window.observe(WindowChange::appearance, [&](auto) {
      ++notifications;
    });
    PostMessageW(hwnd, WM_THEMECHANGED, 0, 0);
    MSG m{};
    REQUIRE(PeekMessageW(&m, hwnd, WM_THEMECHANGED, WM_THEMECHANGED, PM_REMOVE) && !notifications);
    DispatchMessageW(&m);
    REQUIRE(notifications == 1);
  });

  Host x;
  int n = 0;
  auto p = x.w.observe(WindowChange::appearance, [&](auto) {
    ++n;
  });
  x.w.notify(WindowChange::appearance);
  p.reset();
  x.w.notify(WindowChange::appearance);
  REQUIRE(n == 1);
}
PORT(978) {
  native([](HWND hwnd, NativeView& v) {
    int calls = 0;
    auto token = v.window.observe(WindowChange::power, [&](auto) {
      ++calls;
    });
    SendMessageW(hwnd, WM_POWERBROADCAST, PBT_APMPOWERSTATUSCHANGE, 0);
    REQUIRE(calls == 1);
  });

  Host x;
  int n = 0;
  auto p = x.w.observe(WindowChange::power, [&](auto) {
    ++n;
  });
  x.w.notify(WindowChange::power);
  REQUIRE(n == 1);
}
PORT(979) {
  native([](HWND hwnd, NativeView& v) {
    int calls = 0;
    auto token = v.window.observe(WindowChange::power, [&](auto) {
      ++calls;
    });
    token.reset();
    SendMessageW(hwnd, WM_POWERBROADCAST, PBT_APMPOWERSTATUSCHANGE, 0);
    REQUIRE(!calls);
  });

  Host x;
  int n = 0;
  auto p = x.w.observe(WindowChange::power, [&](auto) {
    ++n;
  });
  p.reset();
  x.w.notify(WindowChange::power);
  REQUIRE(n == 0);
}
PORT(980) {
  REQUIRE(compositor_interval(240000, 14400000, 120, 1).count() == 16666);
}
PORT(981) {
  for (auto p : {60, 10000001})
    REQUIRE(compositor_interval(p, 10000000, 60000, 1001).count() == 16683);
}
PORT(982) {
  REQUIRE(compositor_interval(10000000, 10000000, 0, 0).count() == 1000000 &&
          compositor_interval(0, 0, 0, 0).count() == 16666);
}
PORT(1041) {
  ClickState a;
  REQUIRE(a.update(1, 0, 0, {}) == 1 && a.update(1, 0, 0, Tick(20)) == 2 && a.update(1, 0, 0, Tick(720)) == 1);
}
PORT(1042) {
  ClickState a;
  REQUIRE(a.update(1, -3, 0, {}) == 1 && a.update(1, 0, 3, {}) == 2 && a.update(2, 3, 2, {}) == 1 &&
          a.update(2, 10, 0, {}) == 1);
}
PORT(989) {
  Host host;
  App ui;
  auto snap = host.w.debug_state(ui);
  host.w.title("Current");
  REQUIRE(snap.window.title == "Fixture" && host.w.debug_state(ui).window.title == "Current");
  DestroyWindow(host.h);
  REQUIRE(!host.w.valid() && snap.window.title == "Fixture");

  Host x;
  App a;
  REQUIRE(x.w.debug_state(a).window.title == "Fixture");
  DestroyWindow(x.h);
  REQUIRE(!x.w.valid());
  reject([&] {
    x.w.debug_state(a);
  });
}
PORT(991) {
  Host host;
  for (auto command : {Show::show, Show::restore}) {
    host.w.show(command);
    REQUIRE(host.w.consume_request().source == FrameSource::application);
    host.w.show(Show::minimize);
  }

  Host x;
  x.w.show(Show::show);
  REQUIRE(x.w.snapshot().visible);
  x.w.show(Show::minimize);
  x.w.show(Show::restore);
  REQUIRE(!x.w.snapshot().minimized);
}
PORT(1004) {
  Host host;
  App ui;
  bool activated = false;
  ui.defer([&] {
    activated = activation_target(host.h) != nullptr;
  });
  DestroyWindow(host.h);
  REQUIRE(ui.pump() && !activated);

  Host x;
  DestroyWindow(x.h);
  reject([&] {
    x.w.activate();
  });
}
PORT(1005) {
  Host x;
  bool called = false;
  auto p = x.w.observe(WindowChange::activated, [&](auto) {
    called = true;
  });
  DestroyWindow(x.h);
  x.w.notify(WindowChange::activated);
  REQUIRE(!called);
}
PORT(1006) {
  Host x;
  int n = 0;
  auto p = x.w.observe(WindowChange::resized, [&](auto) {
    DestroyWindow(x.h);
  });
  auto q = x.w.observe(WindowChange::resized, [&](auto) {
    ++n;
  });
  x.w.notify(WindowChange::resized);
  REQUIRE(!n);
}
PORT(903) {
  Host host;
  host.w.show(Show::show);
  auto child = OwnedChild::create(host.h, L"STATIC");
  host.w.position_child(child.get(), {0, 0, 10, 10});
  for (uint32_t rgb : {0xff0000u, 0x00ff00u}) {
    host.w.child_background(child.get(), rgb);
    REQUIRE(GetUpdateRect(child.get(), nullptr, FALSE));
    auto display = GetDC(nullptr);
    auto memory = CreateCompatibleDC(display);
    auto bitmap = CreateCompatibleBitmap(display, 10, 10);
    auto previous = SelectObject(memory, bitmap);
    SendMessageW(child.get(), WM_PRINTCLIENT, reinterpret_cast<WPARAM>(memory), PRF_CLIENT);
    auto pixel = GetPixel(memory, 5, 5);
    SelectObject(memory, previous);
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, display);
    REQUIRE(pixel == RGB(rgb >> 16, rgb >> 8, rgb));
    ValidateRect(child.get(), nullptr);
  }
  SceneCache cache;
  uint32_t color = 0xff0000;
  auto render = [&](Scene& s, auto&) {
    auto item = button();
    item.color = color;
    s.add(item);
  };
  cache.draw(1, {1}, render);
  cache.commit();
  color = 0x00ff00;
  cache.invalidate(1);
  REQUIRE(cache.draw(1, {1}, render).nodes.at(0).color == color);
}
PORT(1016) {
  Host host;
  host.w.titlebar(false);
  RECT outer{};
  GetWindowRect(host.h, &outer);
  POINT p{};
  ClientToScreen(host.h, &p);
  REQUIRE(p.y >= outer.top);
  UINT thickness = 0;
  if (SUCCEEDED(DwmGetWindowAttribute(host.h, 37, &thickness, sizeof thickness))) {
    WINDOWINFO info{};
    info.cbSize = sizeof(info);
    REQUIRE(GetWindowInfo(host.h, &info));
    REQUIRE(info.rcClient.top - info.rcWindow.top == LONG(thickness));
    VisibleFrame frame{float(info.rcClient.left - info.rcWindow.left), float(thickness)};
    Rect requested{80, 90, 480, 360};
    host.w.bounds(frame.window(requested));
    REQUIRE(GetWindowInfo(host.h, &info));
    REQUIRE(frame.frame(host.w.snapshot().outer) == requested && info.rcClient.top == 90 + LONG(thickness));
  }

  Host x;
  x.w.titlebar(false);
  REQUIRE(!(GetWindowLongW(x.h, GWL_STYLE) & WS_CAPTION) && x.w.snapshot().client.h > 0);
}
PORT(1017) {
  VisibleFrame frame{8, 1};
  auto desired = Rect{100, 100, 400, 300};
  Host host;
  host.w.bounds(frame.window(desired));
  REQUIRE(frame.frame(host.w.snapshot().outer) == desired);

  host.w.bounds({60, 70, 440, 360});
  auto snap = host.w.snapshot();
  REQUIRE(snap.display && snap.outer == Rect{60, 70, 440, 360});

  Host x;
  x.w.bounds({25, 30, 480, 340});
  REQUIRE(x.w.snapshot().outer == Rect{25, 30, 480, 340});
}
PORT(1018) {
  Host x;
  auto r = x.w.snapshot().outer;
  x.w.bounds({90, 80, 500, 400});
  x.w.bounds(r);
  REQUIRE(x.w.snapshot().outer == r);
}
PORT(1019) {
  Host host;
  Rect target{40, 40, 560, 360};
  host.w.bounds(target);
  host.w.show(Show::show);
  for (int j = 0; j < 2; ++j) {
    host.w.show(Show::maximize);
    host.w.show(Show::restore);
    REQUIRE(host.w.snapshot().outer == target);
  }

  Host x;
  x.w.show(Show::show);
  auto r = x.w.snapshot().outer;
  x.w.show(Show::maximize);
  REQUIRE(x.w.snapshot().maximized);
  x.w.show(Show::restore);
  REQUIRE(x.w.snapshot().outer == r);
}
PORT(1020) {
  Host host;
  host.w.show(Show::show);
  auto initial = host.w.snapshot().outer;
  auto token = host.w.observe(WindowChange::resized, [&](auto) {
    auto state = host.w.snapshot();
    REQUIRE(state.maximized == bool(IsZoomed(host.h)));
    if (!state.maximized)
      REQUIRE(state.outer == initial);
  });
  for (auto command : {Show::maximize, Show::restore}) {
    host.w.show(command);
    host.w.notify(WindowChange::resized);
  }

  Host x;
  std::vector<bool> states;
  auto p = x.w.observe(WindowChange::resized, [&](auto) {
    states.push_back(x.w.snapshot().maximized);
  });
  for (auto s : {Show::maximize, Show::restore}) {
    x.w.show(s);
    x.w.notify(WindowChange::resized);
  }
  REQUIRE(states == std::vector<bool>{true, false});
}
PORT(1022) {
  Host x;
  auto a = x.w.snapshot();
  x.w.resize(550, 430);
  auto b = x.w.snapshot();
  REQUIRE(a.outer.x == b.outer.x && a.outer.y == b.outer.y && b.client.w > a.client.w && b.client.h > a.client.h);
}
PORT(1023) {
  Host x;
  x.w.show(Show::show);
  auto d = x.w.snapshot().display;
  x.w.show(Show::maximize);
  x.w.show(Show::restore);
  REQUIRE(d == x.w.snapshot().display);
}
PORT(1024) {
  Host x;
  x.w.resize(80, 60);
  RECT r{};
  GetClientRect(x.h, &r);
  REQUIRE(x.w.snapshot().client.w == r.right && x.w.snapshot().client.h == r.bottom);
}
PORT(1025) {
  Host host;
  host.w.fullscreen(true);
  REQUIRE(host.w.consume_request().force);
  host.w.fullscreen(false);
  REQUIRE(host.w.consume_request().force);

  Host x;
  x.w.fullscreen(true);
  auto b = x.w.snapshot();
  x.w.fullscreen(true);
  REQUIRE(b.outer == x.w.snapshot().outer);
  x.w.fullscreen(false);
}
PORT(1026) {
  Host x;
  x.w.bounds({-390, 80, 450, 300});
  REQUIRE(x.w.snapshot().outer.x == -390);
}
PORT(1027) {
  Host host;
  host.w.show(Show::show);
  auto saved = host.w.snapshot().outer;
  host.w.fullscreen(true);
  SendMessageW(host.h, WM_SETTINGCHANGE, 0, 0);
  SendMessageW(host.h, WM_THEMECHANGED, 0, 0);
  host.w.fullscreen(false);
  REQUIRE(host.w.snapshot().outer == saved);

  Host x;
  auto r = x.w.snapshot().outer;
  x.w.fullscreen(true);
  SendMessageW(x.h, WM_SETTINGCHANGE, 0, 0);
  x.w.fullscreen(false);
  REQUIRE(x.w.snapshot().outer == r);
}
PORT(1031) {
  native([](HWND h, NativeView& v) {
    auto dark = windows_info().dark;
    if (v.window.dark_titlebar(!dark)) {
      SendMessageW(h, WM_THEMECHANGED, 0, 0);
      BOOL read = FALSE;
      if (SUCCEEDED(DwmGetWindowAttribute(h, 20, &read, sizeof(read))))
        REQUIRE(bool(read) == dark);
    }
  });

  Host x;
  bool dark = windows_info().dark;
  x.w.dark_titlebar(dark);
  REQUIRE(windows_info().dark == dark);
}
PORT(1034) {
  BackdropState current;
  int transitions = 0;
  for (auto next : {Backdrop::mica, Backdrop::acrylic, Backdrop::tabbed, Backdrop::none, Backdrop::none})
    REQUIRE(current.change(next, [&](auto) {
      ++transitions;
      return true;
    }));
  REQUIRE(transitions == 4 && current.current == Backdrop::none);

  Host x;
  for (auto b : {Backdrop::mica, Backdrop::none}) {
    if (x.w.backdrop(b)) {
      auto r = x.w.backdrop();
      REQUIRE(!r || *r == b);
    } else
      REQUIRE(x.w.valid());
  }
}
PORT(1039) {
  Host x;
  auto b = x.w.snapshot();
  auto i = x.w.client_insets();
  REQUIRE(approximately(b.outer.w, b.client.w + i.x + i.w) && approximately(b.outer.h, b.client.h + i.y + i.h));
}
PORT(1040) {
  ClipboardData data{"", {"C:\\folder\\é.txt", "C:\\😀.bmp"}, {}};
  auto copy = ClipboardPacket(data).read(false);
  REQUIRE(copy.paths == data.paths);
  data.paths = {std::string("bad\0file", 8)};
  reject([&] {
    ClipboardPacket p(data);
  });
}
PORT(20) {
  native([](HWND hwnd, NativeView& v) {
    REQUIRE(v.window.snapshot().display ==
            reinterpret_cast<uintptr_t>(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST)));
  });
}
PORT(1010) {
  native([](HWND hwnd, NativeView& v) {
    int offset = 10;
    for (int code : {HTCLOSE, HTMINBUTTON, HTMAXBUTTON}) {
      POINT p{LONG(static_cast<float>(offset) * v.window.snapshot().scale), 10};
      ClientToScreen(hwnd, &p);
      REQUIRE(SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(p.x, p.y)) == code);
      offset += 20;
    }
  });
}
PORT(1044) {
  native([](HWND hwnd, NativeView& v) {
    for (int key : {VK_F1, VK_F2, VK_F12}) {
      SendMessageW(hwnd, WM_KEYDOWN, key, 0);
      SendMessageW(hwnd, WM_KEYUP, key, 0);
    }
    std::vector<unsigned> keys;
    for (auto& e : v.input)
      if (e.kind == Kind::key_down || e.kind == Kind::key_up)
        keys.push_back(e.code);
    REQUIRE(keys == std::vector<unsigned>{VK_F1, VK_F1, VK_F2, VK_F2, VK_F12, VK_F12});
  });
}
PORT(1045) {
  native([](HWND hwnd, NativeView& v) {
    SendMessageW(hwnd, WM_LBUTTONDOWN, 0, MAKELPARAM(5, 5));
    REQUIRE(GetCapture() == hwnd);
    SendMessageW(hwnd, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(45, 7));
    SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(45, 7));
    REQUIRE(GetCapture() != hwnd);
    POINT p{16, 24};
    ClientToScreen(hwnd, &p);
    SendMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), MAKELPARAM(p.x, p.y));
    auto it = std::find_if(v.input.begin(), v.input.end(), [](auto& e) {
      return e.kind == Kind::wheel;
    });
    auto scale = v.window.snapshot().scale;
    REQUIRE(it != v.input.end() && it->scroll && approximately(it->scroll->originX * scale, 16) &&
            approximately(it->scroll->originY * scale, 24));
  });
}
PORT(1046) {
  native([](HWND hwnd, NativeView& v) {
    SendMessageW(hwnd, WM_IME_CHAR, L'漢', 0);
    REQUIRE(std::any_of(v.input.begin(), v.input.end(), [](auto& e) {
      return e.kind == Kind::input && e.text == "漢";
    }));
  });
}
}  // namespace g4

namespace g4 {
void command_round_trip(const RestartCommand& c) {
  int n = 0;
  auto p = CommandLineToArgvW(c.encode().c_str(), &n);
  REQUIRE(p);
  gpui::detail::ScopeExit releaseArgs{[p] {
    LocalFree(p);
  }};
  const std::span items(p, static_cast<size_t>(n));
  std::vector<std::wstring> decoded(items.begin(), items.end());
  REQUIRE(decoded.front() == c.executable);
  decoded.erase(decoded.begin());
  REQUIRE(decoded == c.args);
}
PORT(28) {
  command_round_trip({L"C:\\Program Files\\a.exe", {L"file name", L"-s", L"C:\\工作"}});
}
PORT(29) {
  RestartCommand cmd{L"C:\\test.exe", {}};
  auto before = cmd.encode();
  cmd.args = {L"--new", L"new file"};
  REQUIRE(before != cmd.encode());
  command_round_trip(cmd);
}
PORT(1224) {
  command_round_trip({L"C:\\Tools\\gpui.exe", {L"", L"file name", L"embedded\"quote", L"tail\\", L"雪"}});
}
PORT(1231) {
  native([](HWND hwnd, NativeView& v) {
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(6, 7));
    v.window.hide_cursor_until_move();
    SendMessageW(hwnd, WM_NCMOUSEMOVE, HTCAPTION, MAKELPARAM(100, 100));
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(6, 7));
    REQUIRE(!v.window.cursor_hidden());
    REQUIRE(!v.input.empty() && v.input.back().kind == Kind::move);
  });
}
PORT(1232) {
  native([](HWND hwnd, NativeView& v) {
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(4, 3));
    SendMessageW(hwnd, WM_MOUSELEAVE, 0, 0);
    SendMessageW(hwnd, WM_NCMOUSEMOVE, HTCAPTION, MAKELPARAM(100, 100));
    SendMessageW(hwnd, WM_NCMOUSELEAVE, 0, 0);
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(4, 3));
    REQUIRE(std::count_if(v.input.begin(), v.input.end(), [](const Event& e) {
              return e.kind == Kind::move;
            }) >= 2);
  });
}
PORT(1235) {
  native([](HWND hwnd, NativeView& v) {
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(1, 1));
    POINT pt{LONG(82 * v.window.snapshot().scale), 10};
    REQUIRE(ClientToScreen(hwnd, &pt));
    REQUIRE(SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y)) == HTCAPTION);
  });
}
PORT(976) {
  command_round_trip({L"C:\\app.exe", {L"", L"abc", L"a\"b", L"end\\", L"a\\\"b", L"中文 😀", L"\t"}});
}
PORT(45) {
  native([](HWND hwnd, NativeView& v) {
    v.window.hide_cursor_until_move();
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(4, 5));
    REQUIRE(!v.window.cursor_hidden());
  });
}
PORT(406) {
  native([](HWND hwnd, NativeView& v) {
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(8, 9));
    SendMessageW(hwnd, WM_CHAR, 'z', 0);
    REQUIRE(v.window.cursor_hidden());
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(8, 9));
    REQUIRE(v.window.cursor_hidden());
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(9, 9));
    REQUIRE(!v.window.cursor_hidden());
  });

  native([](HWND hwnd, NativeView& v) {
    v.window.hide_cursor_until_move();
    SendMessageW(hwnd, WM_CHAR, 'a', 0);
    REQUIRE(v.window.cursor_hidden());
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(2, 5));
    REQUIRE(!v.window.cursor_hidden());
  });
}
PORT(1013) {
  native([](HWND hwnd, NativeView& v) {
    auto p = MAKELPARAM(10, 10);
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, p);
    v.window.hide_cursor_until_move();
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, p);
    REQUIRE(v.window.cursor_hidden());
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(11, 10));
    REQUIRE(!v.window.cursor_hidden());
  });
}
PORT(473) {
  Host x;
  std::vector<MenuItem> m{{0, "File", true, false, {{1, "Open"}, {2, "Save", false, true}}}};
  x.w.install_menu(m);
  m.front().children.clear();
  auto snap = x.w.menu();
  x.w.install_menu({});
  REQUIRE(snap.size() == 1 && snap.front().children.size() == 2 && snap.front().children.back().checked &&
          x.w.menu().empty());
}
PORT(474) {
  Host x;
  x.w.install_menu({{1, "Open"}, {2, "Save", false}});
  auto menu = GetMenu(x.h);
  REQUIRE(GetMenuItemCount(menu) == 2 && (GetMenuState(menu, 2, MF_BYCOMMAND) & MF_GRAYED));
  reject([&] {
    x.w.install_menu({{1, "Open"}, {1, "Again"}});
  });
  REQUIRE(GetMenu(x.h) == menu);
}
PORT(792) {
  Host host;
  HWND owned = nullptr;
  auto listener = host.w.observe(WindowChange::resized, [&](auto) {
    auto outer = host.w.snapshot().outer;
    owned = CreateWindowW(
        L"STATIC", L"", WS_POPUP, int(outer.x) + 25, int(outer.y) + 25, 100, 100, host.h, nullptr, nullptr, nullptr);
  });
  host.w.bounds({60, 70, 400, 300});
  host.w.notify(WindowChange::resized);
  RECT frame{};
  REQUIRE(owned && GetWindowRect(owned, &frame) && frame.left == 85 && frame.top == 95);
  DestroyWindow(owned);

  Host x;
  Rect seen;
  auto p = x.w.observe(WindowChange::resized, [&](auto) {
    seen = x.w.snapshot().outer;
  });
  x.w.bounds({60, 60, 400, 320});
  x.w.notify(WindowChange::resized);
  REQUIRE(seen == Rect{60, 60, 400, 320});
}
PORT(810) {
  native([](HWND h, NativeView& view) {
    App app;
    int value = 0;
    auto p = view.window.observe(WindowChange::appearance, [&](auto) {
      app.defer([&] {
        ++value;
      });
    });
    SendMessageW(h, WM_THEMECHANGED, 0, 0);
    REQUIRE(!value && app.pump() && value == 1);
  });

  native([](HWND hwnd, NativeView& v) {
    int count = 0;
    auto token = v.window.observe(WindowChange::appearance, [&](auto) {
      ++count;
    });
    SendMessageW(hwnd, WM_THEMECHANGED, 0, 0);
    REQUIRE(count == 1);
  });
}
PORT(860) {
  native([](HWND hwnd, NativeView& v) {
    SendMessageW(hwnd, WM_GETOBJECT, 0, -25);
    for (auto mode : {WA_ACTIVE, WA_INACTIVE, WA_ACTIVE}) {
      SendMessageW(hwnd, WM_ACTIVATE, mode, 0);
      REQUIRE(v.active);
    }
  });

  native([](HWND hwnd, NativeView& v) {
    SendMessageW(hwnd, WM_GETOBJECT, 0, -25);
    REQUIRE(v.active);
    SendMessageW(hwnd, WM_ACTIVATE, WA_INACTIVE, 0);
    REQUIRE(v.active);
  });
}
PORT(899) {
  Host host;
  auto edit = OwnedChild::create(host.h, L"EDIT");
  host.w.position_child(edit.get(), {0, 0, 100, 24});
  Window model;
  model.scene.add(button(1));
  model.scene.add(button(2));
  auto childHandle = model.handle(2);
  REQUIRE(model.request_focus(model.handle(1)));
  REQUIRE(!host.w.sync_child_focus(edit.get(), model, childHandle));
  SetFocus(edit.get());
  REQUIRE(IsChild(host.h, GetFocus()) && GetFocus() == edit.get());
  REQUIRE(host.w.sync_child_focus(edit.get(), model, childHandle));
  REQUIRE(model.focus == 2);
}
PORT(902) {
  Host host;
  auto first = OwnedChild::create(host.h, L"BUTTON"), front = OwnedChild::create(host.h, L"BUTTON");
  for (auto child : {first, front})
    host.w.position_child(child.get(), {0, 0, 50, 50});
  SetWindowPos(front.get(), HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  REQUIRE(ChildWindowFromPoint(host.h, {1, 1}) == front.get());

  Host x;
  auto child = CreateWindowW(L"STATIC", L"", WS_CHILD, 0, 0, 10, 10, x.h, nullptr, nullptr, nullptr);
  x.w.position_child(child, {0, 0, 120, 30});
  REQUIRE(ChildWindowFromPoint(x.h, POINT{2, 2}) == child);
}
PORT(908) {
  Host host;
  auto first = OwnedChild::create(host.h, L"STATIC"), second = OwnedChild::create(host.h, L"STATIC");
  for (auto& owner : {first, second, first}) {
    SetWindowPos(owner.get(), HWND_TOP, 0, 0, 30, 30, SWP_NOACTIVATE);
    REQUIRE(GetTopWindow(host.h) == owner.get());
  }

  Host x;
  auto a = CreateWindowW(L"STATIC", L"", WS_CHILD, 0, 0, 10, 10, x.h, nullptr, nullptr, nullptr);
  auto b = CreateWindowW(L"STATIC", L"", WS_CHILD, 0, 0, 10, 10, x.h, nullptr, nullptr, nullptr);
  x.w.position_child(a, {0, 0, 100, 30});
  x.w.position_child(b, {0, 0, 100, 30});
  REQUIRE(GetTopWindow(x.h) == ChildWindowFromPoint(x.h, POINT{3, 3}));
}
PORT(909) {
  Host host;
  auto owner = OwnedChild::create(host.h, L"EDIT");
  auto copyHandle = owner;
  HWND id = owner.get();
  owner.reset();
  REQUIRE(IsWindow(id));
  copyHandle.reset();
  REQUIRE(!IsWindow(id));

  Host x;
  auto child = CreateWindowW(L"EDIT", L"", WS_CHILD, 0, 0, 1, 1, x.h, nullptr, nullptr, nullptr);
  x.w.position_child(child, {0, 0, 80, 40});
  REQUIRE(IsWindow(child));
  DestroyWindow(x.h);
  REQUIRE(!IsWindow(child));
}
PORT(999) {
  {
    PrivateDesktop desktop;
    auto first = std::make_shared<NativeView>();
    auto second = std::make_shared<NativeView>();
    App ui;
    bool matched = false;
    ui.defer([&] {
      auto a = static_cast<HWND>(first->window.native_handle());
      auto b = static_cast<HWND>(second->window.native_handle());
      SetWindowPos(b, HWND_TOP, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
      auto order = windows_stack();
      matched = order.size() == 2 && order.front() == reinterpret_cast<uintptr_t>(b);
      PostMessageW(a, WM_CLOSE, 0, 0);
      PostMessageW(b, WM_CLOSE, 0, 0);
    });
    windows(false, true)->run(ui, {first, second}, Mode::warp);
    REQUIRE(matched && windows_stack().empty());
  }

  native([](HWND hwnd, NativeView&) {
    auto stack = windows_stack();
    REQUIRE(std::find(stack.begin(), stack.end(), reinterpret_cast<uintptr_t>(hwnd)) != stack.end());
  });
  REQUIRE(windows_stack().empty());
}
PORT(1043) {
  native([](HWND hwnd, NativeView& v) {
    v.decorated = false;
    REQUIRE(SendMessageW(hwnd, WM_GETOBJECT, 0, OBJID_TITLEBAR) == 0);
  });
}
PORT(1008) {
  native([](HWND hwnd, NativeView& v) {
    SendMessageW(hwnd, WM_LBUTTONDOWN, 0, MAKELPARAM(5, 5));
    v.input.clear();
    ReleaseCapture();
    SendMessageW(hwnd, WM_CAPTURECHANGED, 0, 0);
    REQUIRE(std::count_if(v.input.begin(), v.input.end(), [](auto& e) {
              return e.kind == Kind::cancel;
            }) == 1);
  });

  native([](HWND hwnd, NativeView& v) {
    SendMessageW(hwnd, WM_LBUTTONDOWN, 0, MAKELPARAM(4, 4));
    ReleaseCapture();
    REQUIRE(std::any_of(v.input.begin(), v.input.end(), [](auto& e) {
      return e.kind == Kind::cancel;
    }));
  });
}
PORT(1012) {
  native([](HWND hwnd, NativeView& v) {
    v.window.hide_cursor_until_move();
    SendMessageW(hwnd, WM_SETCURSOR, reinterpret_cast<WPARAM>(hwnd), MAKELPARAM(HTRIGHT, WM_MOUSEMOVE));
    REQUIRE(v.window.cursor_hidden());
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(10, 10));
    REQUIRE(!v.window.cursor_hidden());
  });

  native([](HWND hwnd, NativeView& v) {
    v.window.hide_cursor_until_move();
    SendMessageW(hwnd, WM_SETCURSOR, reinterpret_cast<WPARAM>(hwnd), MAKELPARAM(HTLEFT, WM_MOUSEMOVE));
    REQUIRE(v.window.cursor_hidden());
  });
}
PORT(1032) {
  BackdropState state{Backdrop::mica};
  int clears = 0;
  REQUIRE(state.change(Backdrop::none, [&](auto) {
    ++clears;
    return true;
  }));
  REQUIRE(state.current == Backdrop::none && clears == 1);

  Host x;
  if (x.w.backdrop(Backdrop::mica)) {
    REQUIRE(x.w.backdrop(Backdrop::none));
    auto value = x.w.backdrop();
    REQUIRE(!value || *value == Backdrop::none);
  } else
    REQUIRE(!x.w.backdrop() || *x.w.backdrop() != Backdrop::mica);
}
PORT(1038) {
  for (auto [scale, border, thickness] :
       std::vector<std::tuple<float, float, float>>{{1.f, 8.f, 1.f}, {1.5f, 12.f, 2.f}, {2.f, 16.f, 2.f}}) {
    VisibleFrame f{border, thickness};
    Rect r{100 * scale, 100 * scale, 400 * scale, 300 * scale};
    auto window = f.window(r);
    REQUIRE(window.y == r.y && window.x == r.x - border + thickness && window.w == r.w + 2 * (border - thickness) &&
            f.frame(window) == r);
  }

  Host x;
  auto b = x.w.snapshot();
  auto frame = x.w.client_insets();
  REQUIRE(frame.x >= 0 && frame.w >= 0 && frame.y >= 0 && b.outer.w >= b.client.w);
}
}  // namespace g4

#include <gpui/window_policy.h>

namespace g4 {
struct Popup {
  Popup(const Popup&) = delete;
  Popup& operator=(const Popup&) = delete;
  Popup(Popup&&) = delete;
  Popup& operator=(Popup&&) = delete;
  HWND handle;
  explicit Popup(HWND owner)
      : handle(CreateWindowExW(WS_EX_TOOLWINDOW,
                               L"STATIC",
                               L"Popup",
                               WS_POPUP | WS_VISIBLE,
                               0,
                               0,
                               90,
                               90,
                               owner,
                               nullptr,
                               GetModuleHandleW(nullptr),
                               nullptr)) {
    REQUIRE(handle);
  }
  ~Popup() { DestroyWindow(handle); }
};
PORT(1000) {
  Host host;
  host.w.show(Show::show);
  host.w.show(Show::minimize);
  auto target = activation_target(host.h);
  REQUIRE(target == host.h);
  ShowWindow(target, SW_RESTORE);
  REQUIRE(!IsIconic(host.h));
  EnableWindow(host.h, FALSE);
  REQUIRE(!activation_target(host.h));

  Host h;
  REQUIRE(!activation_target(h.h));
  ShowWindow(h.h, SW_SHOWNA);
  REQUIRE(activation_target(h.h) == h.h);
  EnableWindow(h.h, FALSE);
  REQUIRE(!activation_target(h.h));
}
PORT(1001) {
  Host host;
  Popup floating(host.h);
  Popup independent(nullptr);
  ShowWindow(host.h, SW_SHOW);
  ShowWindow(host.h, SW_MINIMIZE);
  ShowWindow(host.h, SW_RESTORE);
  REQUIRE(GetWindow(floating.handle, GW_OWNER) == host.h);
  DestroyWindow(host.h);
  REQUIRE(IsWindow(independent.handle) && !IsWindow(floating.handle));

  Host h;
  Popup p(h.h);
  REQUIRE(GetWindow(p.handle, GW_OWNER) == h.h && !(GetWindowLongPtrW(p.handle, GWL_EXSTYLE) & WS_EX_TOPMOST));
  DestroyWindow(h.h);
  REQUIRE(!IsWindow(p.handle));
}
PORT(1002) {
  Host host;
  {
    ModalScope outer(host.h);
    Popup d(host.h);
    {
      ModalScope inner(d.handle);
      Popup floating(d.handle);
      DestroyWindow(floating.handle);
      REQUIRE(!IsWindowEnabled(host.h) && !IsWindowEnabled(d.handle));
    }
    REQUIRE(IsWindowEnabled(d.handle) && !IsWindowEnabled(host.h));
  }
  REQUIRE(IsWindowEnabled(host.h));

  Host h;
  {
    ModalScope outer(h.h);
    Popup dialog(h.h);
    {
      ModalScope nested(dialog.handle);
      {
        Popup floating(dialog.handle);
        REQUIRE(!IsWindowEnabled(dialog.handle));
      }
      REQUIRE(!IsWindowEnabled(dialog.handle));
    }
    REQUIRE(IsWindowEnabled(dialog.handle) && !IsWindowEnabled(h.h));
  }
  REQUIRE(IsWindowEnabled(h.h));
}
PORT(1003) {
  // Hidden COM windows can keep a thread from leaving its desktop, so both
  // hosts share one.
  PrivateDesktop desk;
  REQUIRE(desk.desktop == GetThreadDesktop(GetCurrentThreadId()));
  {
    Host host;
    REQUIRE(host.desk.desktop == desk.desktop);
    host.w.show(Show::show);
    Popup dialog(host.h);
    {
      ModalScope modal(host.h);
      REQUIRE(activation_target(host.h) == dialog.handle);
      ShowWindow(dialog.handle, SW_HIDE);
      REQUIRE(!activation_target(host.h));
    }
    REQUIRE(activation_target(host.h) == host.h);
  }
  Host h;
  REQUIRE(h.desk.desktop == desk.desktop);
  ShowWindow(h.h, SW_SHOWNA);
  Popup dialog(h.h);
  REQUIRE(activation_target(h.h) == h.h);
  ModalScope lock(h.h);
  REQUIRE(activation_target(h.h) == dialog.handle);
  ShowWindow(dialog.handle, SW_HIDE);
  REQUIRE(!activation_target(h.h));
}
PORT(1007) {
  Host parent;
  auto alive = parent.w;
  auto victim = OwnedChild::create(parent.h, L"STATIC");
  auto life = std::make_shared<int>();
  DesktopWindow creating(victim.get(), life, [] {
    return GpuSpecs{};
  });
  std::vector<DesktopWindow> registry{alive};
  victim.reset();
  if (try_handle(creating))
    registry.push_back(creating);
  REQUIRE(registry.size() == 1 && registry[0].valid());

  Host owner;
  auto other = OwnedChild::create(owner.h, L"STATIC");
  DestroyWindow(other.get());
  REQUIRE(!IsWindow(other.get()) && owner.w.valid());

  Host h;
  Popup child(h.h);
  auto lifetime = std::make_shared<int>();
  DesktopWindow pending(child.handle, lifetime, [] {
    return GpuSpecs{};
  });
  DestroyWindow(child.handle);
  REQUIRE(!pending.valid() && h.w.valid());
}
PORT(1011) {
  Host host;
  Cursor selected = Cursor::arrow;
  host.w.set_input_handler([&](auto&) {
    set_cursor(selected);
    return true;
  });
  selected = Cursor::hand;
  host.w.filter_input(Event{Kind::move});
  REQUIRE(GetCursor() == LoadCursorW(nullptr, MAKEINTRESOURCEW(32649)));

  Host h;
  h.w.set_input_handler([](const Event&) {
    set_cursor(Cursor::hand);
    return true;
  });
  REQUIRE(h.w.filter_input(Event{Kind::move}) && GetCursor() == LoadCursorW(nullptr, MAKEINTRESOURCEW(32649)));
}
PORT(1014) {
  native([](HWND hwnd, NativeView& v) {
    bool during = false;
    set_cursor(Cursor::arrow);
    v.window.set_input_handler([&](const Event& e) {
      if (e.kind == Kind::input)
        during = GetCursor() != nullptr;
      return false;
    });
    SendMessageW(hwnd, WM_CHAR, 'a', 0);
    REQUIRE(during && v.window.cursor_hidden() && !GetCursor());
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(12, 12));
    REQUIRE(!v.window.cursor_hidden());
  });

  Host h;
  set_cursor(Cursor::arrow);
  bool during = false;
  h.w.set_input_handler([&](const Event&) {
    during = GetCursor() != nullptr;
    return true;
  });
  h.w.filter_input(Event{Kind::move});
  h.w.hide_cursor_until_move();
  REQUIRE(during && !GetCursor());
  h.w.cursor_moved();
  REQUIRE(GetCursor() != nullptr);
}
PORT(1015) {
  CursorPolicy p{Cursor::hand};
  REQUIRE(p.select(false, true) == Cursor::hand && p.select(false, false) == Cursor::arrow);
  p.hidden = true;
  REQUIRE(p.select(true, false) == Cursor::hidden);
  p.moved();
  REQUIRE(p.select(true, false) == Cursor::hand);
}
PORT(1021) {
  Host host;
  host.w.bounds({50, 50, 450, 300});
  auto rect = host.w.snapshot().outer;
  RestoreFrame savedFrame{{LONG(rect.x), LONG(rect.y), LONG(rect.x + rect.w), LONG(rect.y + rect.h)}, 1.5f};
  auto logical = savedFrame.logical();
  host.w.show(Show::maximize);
  REQUIRE(savedFrame.logical() == logical && logical.w == 300);

  RestoreFrame stored{{200, 200, 1000, 800}, 2};
  REQUIRE(stored.logical() == Rect{100, 100, 400, 300});

  Host h;
  WINDOWPLACEMENT before{}, after{};
  before.length = after.length = sizeof(WINDOWPLACEMENT);
  REQUIRE(GetWindowPlacement(h.h, &before));
  h.w.show(Show::maximize);
  REQUIRE(GetWindowPlacement(h.h, &after) && EqualRect(&before.rcNormalPosition, &after.rcNormalPosition));
}
static LRESULT CALLBACK command_probe(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  if (m == WM_SYSCOMMAND) {
    SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(wp));
    return 0;
  }
  return DefWindowProcW(h, m, wp, lp);
}
PORT(1029) {
  Host h;
  SetWindowLongPtrW(h.h, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(command_probe));
  h.w.begin_move();
  REQUIRE((GetWindowLongPtrW(h.h, GWLP_USERDATA) & 0xfff0) == SC_MOVE);
  for (unsigned i = 1; i <= 8; ++i) {
    h.w.begin_resize(ResizeEdge(i));
    REQUIRE(GetWindowLongPtrW(h.h, GWLP_USERDATA) == (SC_SIZE | i));
  }
}
PORT(1030) {
  auto pos = MAKELPARAM(-3, 17);
  REQUIRE(!caption_menu(pos, true, false) && !caption_menu(pos, false, true));
  auto menu = caption_menu(pos, false, false);
  REQUIRE(menu && menu->x == -3 && menu->y == 17);
  REQUIRE(menu_point(MAKELPARAM(-3, 17)) == std::pair{-3, 17});
}
PORT(1035) {
  auto r = RestoreFrame{{2400, 200, 3200, 800}, 2}.logical();
  REQUIRE(r.x == 1200 && r.y == 100 && r.w == 400 && r.h == 300);
}
PORT(1036) {
  std::array<WorkArea, 2> monitors{
      {{{-1920, 0, 0, 1080}, {-1920, 0, 0, 1040}}, {{0, 0, 1920, 1080}, {0, 40, 1920, 1080}}}};
  REQUIRE(WorkArea::resolve({-300, 100, 100, 400}, monitors, 1) == 1 &&
          WorkArea::resolve({-300, 100, 100, 400}, monitors, 0) == 0 &&
          WorkArea::resolve({-1600, 100, -1200, 400}, monitors, 1) == 0);
}
PORT(1037) {
  WorkArea a{{-1600, 0, 0, 900}, {-1560, 30, 0, 900}};
  RECT input{-1500, 10, -1400, 100};
  auto r = a.convert(input, false, true);
  REQUIRE(r.left == -1460 && r.top == 40);
  auto original = a.convert(r, false, false), tool = a.convert(input, true, true);
  REQUIRE(EqualRect(&input, &original) && EqualRect(&tool, &input));
}
}  // namespace g4

#include <gpui/session.h>
namespace g4 {
static std::wstring thread_label() {
  PWSTR raw = nullptr;
  REQUIRE(SUCCEEDED(GetThreadDescription(GetCurrentThread(), &raw)));
  std::wstring label(raw);
  LocalFree(raw);
  return label;
}
PORT(315) {
  TestScheduler shared;
  auto one = shared.session(), two = shared.session();
  one.scheduler->cpus = 4;
  bool mainThread = true;
  two.post([&] {
    mainThread = one.foreground();
  });
  shared.advance({});
  REQUIRE(two.scheduler->cpus == 4 && !mainThread && !shared.running);

  TestSession session;
  auto main = GetCurrentThreadId();
  auto worker = dedicated(L"background", false, [] {
    return GetCurrentThreadId();
  });
  REQUIRE(worker != main && main == GetCurrentThreadId());
}
PORT(486) {
  auto parent = GetCurrentThreadId();
  dedicated(L"local-work", true, [&] {
    App local;
    auto id = GetCurrentThreadId();
    int calls = 0;
    auto job = [&] {
      REQUIRE(GetCurrentThreadId() == id && id != parent &&
              GetThreadPriority(GetCurrentThread()) == THREAD_PRIORITY_ABOVE_NORMAL);
      ++calls;
    };
    local.defer(job);
    local.when_idle(job);
    local.pump();
    REQUIRE(calls == 2);
  });

  auto child = dedicated(L"pinned", true, [] {
    App app;
    DWORD thread = 0;
    app.defer([&] {
      thread = GetCurrentThreadId();
    });
    app.pump();
    return thread == GetCurrentThreadId();
  });
  REQUIRE(child);

  DWORD main = GetCurrentThreadId();
  dedicated(L"high", true, [&] {
    REQUIRE(GetCurrentThreadId() != main && GetThreadPriority(GetCurrentThread()) == THREAD_PRIORITY_ABOVE_NORMAL);
  });
}
PORT(491) {
  REQUIRE(dedicated(L"named-dedicated", false, thread_label) == L"named-dedicated");
}
PORT(492) {
  REQUIRE(dedicated(L"named-executor", true, [] {
            REQUIRE(GetThreadPriority(GetCurrentThread()) == THREAD_PRIORITY_ABOVE_NORMAL);
            return thread_label();
          }) == L"named-executor");
}
PORT(816) {
  // Compare the published UIA root against both resized client areas below.

  native([](HWND hwnd, NativeView& v) {
    SendMessageW(hwnd, WM_GETOBJECT, 0, -25);
    RECT r{};
    GetClientRect(hwnd, &r);
    auto c = v.window.snapshot().client;
    REQUIRE(v.active && r.right == c.w && r.bottom == c.h);
    for (auto dimensions : {Size{400, 300}, Size{250, 500}}) {
      v.window.resize(int(dimensions.width), int(dimensions.height));
      SendMessageW(hwnd, WM_MOVE, 0, 0);
      GetClientRect(hwnd, &r);
      REQUIRE(v.published.w == r.right && v.published.h == r.bottom);
    }
  });
}
PORT(848) {
  native([](HWND hwnd, NativeView& v) {
    v.window.set_input_handler([](auto& e) {
      if (e.kind == Kind::move)
        set_cursor(Cursor::resizeX);
      return false;
    });
    SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(12, 11));
    REQUIRE(GetCursor() == LoadCursorW(nullptr, MAKEINTRESOURCEW(32644)));
  });

  Host h;
  h.w.set_input_handler([](const Event&) {
    set_cursor(Cursor::resizeX);
    return true;
  });
  h.w.filter_input(Event{Kind::move});
  REQUIRE(GetCursor() == LoadCursorW(nullptr, MAKEINTRESOURCEW(32644)));
}
PORT(943) {
  for (auto mime : {L"PNG", L"image/jpeg", L"image/webp", L"image/custom"}) {
    auto id = RegisterClipboardFormatW(mime);
    std::array<wchar_t, 64> name{};
    REQUIRE(id && GetClipboardFormatNameW(id, name.data(), static_cast<int>(name.size())) &&
            RegisterClipboardFormatW(name.data()) == id);
  }

  REQUIRE(RegisterClipboardFormatW(L"image/webp") != RegisterClipboardFormatW(L"image/png"));

  for (auto mime : {L"PNG", L"image/avif", L"image/custom"}) {
    auto id = RegisterClipboardFormatW(mime);
    std::array<wchar_t, 128> text{};
    REQUIRE(id && GetClipboardFormatNameW(id, text.data(), static_cast<int>(text.size())) &&
            std::wstring(text.data()) == mime && RegisterClipboardFormatW(mime) == id);
  }
}
PORT(972) {
  native([](HWND hwnd, NativeView& v) {
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    SetFocus(hwnd);
    REQUIRE(GetFocus() == hwnd && IsWindowVisible(hwnd));
    SendMessageW(hwnd, WM_LBUTTONDOWN, 0, MAKELPARAM(4, 4));
    SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(4, 4));
    bool focused = false;
    int entered = 0;
    bool busy = false, reentered = false;
    v.onBounds = [&] {
      if (busy)
        reentered = true;
      if (++entered == 1) {
        busy = true;
        SendMessageW(hwnd, WM_GETOBJECT, 0, -25);
        focused = v.window.accessibility_has_focus();
        busy = false;
      }
    };
    if (v.active)
      SendMessageW(hwnd, WM_MOVE, 0, 0);
    else
      SendMessageW(hwnd, WM_GETOBJECT, 0, -25);
    v.onBounds = {};
    REQUIRE(v.active);
    std::cout << "notifications=" << entered << " reentry=" << reentered << " focus=" << focused << "\n";
    REQUIRE(entered >= 1 && !reentered);
    REQUIRE(focused);
  });
  native([](HWND hwnd, NativeView& v) {
    PostMessageW(hwnd, WM_PAINT, 0, 0);
    SendMessageW(hwnd, WM_GETOBJECT, 0, -25);
    REQUIRE(v.active);
  });
}
static void credential_fixture(const wchar_t* name) {
  GUID id{};
  REQUIRE(SUCCEEDED(CoCreateGuid(&id)));
  std::array<wchar_t, 40> unique{};
  REQUIRE(StringFromGUID2(id, unique.data(), static_cast<int>(unique.size())));
  auto target = std::wstring(L"GPUI/fixture/") + unique.data();
  std::vector<BYTE> value{'s', 'e', 'c', 'r', 'e', 't'};
  CREDENTIALW fixture{};
  fixture.Type = CRED_TYPE_GENERIC;
  fixture.TargetName = target.data();
  fixture.Persist = CRED_PERSIST_SESSION;
  std::wstring user(name ? name : L"");
  fixture.UserName = name ? user.data() : nullptr;
  fixture.CredentialBlob = value.data();
  fixture.CredentialBlobSize = DWORD(value.size());
  REQUIRE(CredWriteW(&fixture, 0));
  struct Cleanup {
    Cleanup(const wchar_t* target) : key(target) {}
    Cleanup(const Cleanup&) = delete;
    Cleanup& operator=(const Cleanup&) = delete;
    Cleanup(Cleanup&&) = delete;
    Cleanup& operator=(Cleanup&&) = delete;
    const wchar_t* key;
    ~Cleanup() {
      if (key)
        CredDeleteW(key, CRED_TYPE_GENERIC, 0);
    }
  } cleanup{target.c_str()};
  PCREDENTIALW record = nullptr;
  REQUIRE(CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &record));
  std::unique_ptr<CREDENTIALW, decltype(&CredFree)> owner(record, CredFree);
  auto copy = StoredCredential::copy(record->UserName, {record->CredentialBlob, record->CredentialBlobSize});
  REQUIRE(CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0));
  cleanup.key = nullptr;
  REQUIRE(copy.user == (name ? name : L"") && copy.bytes == value);
}
PORT(973) {
  credential_fixture(L"alice");

  std::vector<unsigned char> bytes{0, 1, 2, 0};
  auto c = StoredCredential::copy(L"user", bytes);
  bytes.clear();
  REQUIRE(c.user == L"user" && c.bytes == std::vector<unsigned char>{0, 1, 2, 0});
}
PORT(974) {
  credential_fixture(nullptr);

  std::vector<unsigned char> bytes{1, 0, 3};
  auto c = StoredCredential::copy(nullptr, bytes);
  REQUIRE(c.user.empty() && c.bytes == bytes);
}
PORT(977) {
  for (int round = 0; round < 2; ++round) {
    dedicated(L"winrt", false, [] {
      auto hr = RoInitialize(RO_INIT_MULTITHREADED);
      REQUIRE(SUCCEEDED(hr));
      struct Cleanup {
        Cleanup() = default;
        Cleanup(const Cleanup&) = delete;
        Cleanup& operator=(const Cleanup&) = delete;
        Cleanup(Cleanup&&) = delete;
        Cleanup& operator=(Cleanup&&) = delete;
        ~Cleanup() { RoUninitialize(); }
      } cleanup;
      HSTRING name{};
      constexpr std::wstring_view title = L"Windows.Foundation.Uri";
      REQUIRE(SUCCEEDED(WindowsCreateString(title.data(), UINT(title.size()), &name)));
      Microsoft::WRL::ComPtr<IUnknown> factory;
      auto result = RoGetActivationFactory(name, IID_PPV_ARGS(factory.GetAddressOf()));
      WindowsDeleteString(name);
      REQUIRE(SUCCEEDED(result) && factory);
    });
  }

  for (int i = 0; i < 2; ++i) {
    auto app = windows(false, true);
    REQUIRE(app && windows_text()->shape("a", 20, false, 14)->bounds().w > 0);
  }
}
PORT(998) {
  NativeDrag gesture;
  Host host;
  gesture.begin(host.w);
  for (int i = 0; i < 3; ++i) {
    REQUIRE(host.w.consume_request().source == FrameSource::animation);
    gesture.frame(host.w);
  }
  gesture.end();
  host.w.consume_request();
  gesture.frame(host.w);
  REQUIRE(host.w.consume_request().source == FrameSource::paint);

  Host h;
  for (int i = 0; i < 3; ++i) {
    h.w.schedule_frame();
    auto request = h.w.consume_request();
    REQUIRE(request.source == FrameSource::application);
  }
}
PORT(1009) {
  for (auto p : {Point{1, 50}, Point{50, 1}, Point{99, 50}, Point{50, 99}, Point{50, 50}}) {
    CaptionCapture c{HTCLOSE};
    bool accepted = c.release(HTCLOSE, {0, 0, 100, 100}, 4, p.x, p.y);
    REQUIRE(accepted == (p.x == 50 && p.y == 50) && !c.release(HTCLOSE, {0, 0, 100, 100}, 4, 50, 50));
  }
}
PORT(1028) {
  REQUIRE(!native_system_key(WM_SYSCHAR, 'v') && !native_system_key(WM_SYSKEYUP, VK_MENU) &&
          !native_system_key(WM_SYSKEYUP, VK_F10) && !native_system_key(WM_SYSCOMMAND, SC_KEYMENU) &&
          native_system_key(WM_SYSCHAR, VK_SPACE) && native_system_key(WM_SYSCOMMAND, SC_KEYMENU, VK_SPACE));

  REQUIRE(native_system_key(WM_SYSCOMMAND, SC_CLOSE) && native_system_key(WM_SYSKEYDOWN, VK_SPACE) &&
          !native_system_key(WM_SYSKEYDOWN, 'Z') && !native_system_key(WM_SYSCOMMAND, SC_SCREENSAVE));
}
PORT(1033) {
  BackdropState b{Backdrop::mica};
  REQUIRE(!b.change(Backdrop::none, [](Backdrop) {
    return false;
  }) && b.current == Backdrop::mica);
  REQUIRE(b.change(Backdrop::none, [](Backdrop) {
    return true;
  }) && b.current == Backdrop::none);
}
}  // namespace g4

namespace g4 {
PART(1215) {
  for (bool corruptSize : {true, false}) {
    ClipboardPacket packet(ClipboardData{"", {}, content().image});
    bool changed = false;
    reject([&] {
      packet.transfer([&](unsigned kind, void* h) {
        REQUIRE(kind == CF_DIBV5);
        auto header = static_cast<BITMAPV5HEADER*>(GlobalLock(h));
        REQUIRE(header);
        if (corruptSize)
          header->bV5Size = MAXDWORD;
        else
          header->bV5ClrUsed = MAXDWORD;
        GlobalUnlock(h);
        changed = true;
        return false;
      });
    });
    REQUIRE(changed && !packet.read().image);
  }
}
}  // namespace g4
namespace g4 {
PORT(1148) {
  Host host;
  auto initial = host.w.window_bounds();
  host.w.fullscreen(true);
  auto full = host.w.window_bounds();
  host.w.set_bounds({50, 60, 360, 200});
  REQUIRE(host.w.is_fullscreen() && host.w.window_bounds() == full);
  host.w.fullscreen(false);
  REQUIRE(host.w.window_bounds() == initial);
}
static void check_viewport(const Host& host) {
  RECT client{};
  REQUIRE(GetClientRect(host.h, &client));
  auto state = host.w.snapshot();
  auto content = host.w.content_size();
  REQUIRE(approximately(content.width * state.scale, client.right - client.left));
  REQUIRE(approximately(content.height * state.scale, client.bottom - client.top));
}
PORT(1385) {
  Host host;
  host.w.set_bounds({40, 40, 320, 64});
  check_viewport(host);
}
PORT(1386) {
  for (bool titlebar : {false, true}) {
    Host host;
    host.w.titlebar(titlebar);
    auto before = host.w.content_size();
    host.w.resize(480, 320);
    check_viewport(host);
    REQUIRE(host.w.content_size() != before);
  }
}
PORT(1390) {
  auto saved = [] {
    Host host;
    host.w.set_bounds({80, 80, 520, 360});
    auto state = host.w.native_window_state();
    REQUIRE(approximately(state.outer.w, 520 * state.scale, 1));
    REQUIRE(approximately(state.outer.h, 360 * state.scale, 1));
    return state;
  }();
  Host reopened;
  reopened.w.restore_native_window_state(saved);
  REQUIRE(reopened.w.snapshot().outer == saved.outer);
  check_viewport(reopened);
}
PORT(1393) {
  Host host;
  auto initial = host.w.window_bounds();
  host.w.toggle_fullscreen();
  REQUIRE(host.w.is_fullscreen() && host.w.window_bounds() != initial);
  host.w.toggle_fullscreen();
  REQUIRE(!host.w.is_fullscreen() && host.w.window_bounds() == initial);
}
PORT(1394) {
  Host host;
  host.w.show(Show::show);
  auto initial = host.w.window_bounds();
  host.w.zoom();
  REQUIRE(host.w.is_maximized());
  host.w.zoom();
  REQUIRE(!host.w.is_maximized() && host.w.window_bounds() == initial);
}
}  // namespace g4
