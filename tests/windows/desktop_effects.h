#include <array>
#pragma once
// Included by services.cpp inside the fixture namespace.
namespace effects {
void ok(HRESULT hr, const char* what) {
  if (FAILED(hr))
    throw std::runtime_error(std::string(what) + " HRESULT=" + std::to_string(hr));
}
struct PrivateKey {
  PrivateKey(const PrivateKey&) = delete;
  PrivateKey& operator=(const PrivateKey&) = delete;
  PrivateKey(PrivateKey&&) = delete;
  PrivateKey& operator=(PrivateKey&&) = delete;
  std::wstring name = L"Software\\" + widen(unique());
  HKEY key = nullptr;
  PrivateKey() {
    DWORD disposition = 0;
    expect(RegCreateKeyExW(HKEY_CURRENT_USER,
                           name.c_str(),
                           0,
                           nullptr,
                           REG_OPTION_VOLATILE,
                           KEY_ALL_ACCESS,
                           nullptr,
                           &key,
                           &disposition) == ERROR_SUCCESS &&
               disposition == REG_CREATED_NEW_KEY,
           "new volatile fixture");
  }
  ~PrivateKey() {
    RegDeleteTreeW(key, nullptr);
    RegCloseKey(key);
    RegDeleteKeyW(HKEY_CURRENT_USER, name.c_str());
  }
};
void scale(Receiver& view, HWND h) {
  auto initial = windows_info().textScale;
  PrivateKey root;
  HKEY settings = nullptr;
  expect(RegCreateKeyExW(root.key,
                         L"Software\\Microsoft\\Accessibility",
                         0,
                         nullptr,
                         REG_OPTION_VOLATILE,
                         KEY_SET_VALUE,
                         nullptr,
                         &settings,
                         nullptr) == ERROR_SUCCESS,
         "isolated scale key");
  struct Close {
    Close(HKEY k) : key(k) {}
    Close(const Close&) = delete;
    Close& operator=(const Close&) = delete;
    Close(Close&&) = delete;
    Close& operator=(Close&&) = delete;
    HKEY key;
    ~Close() { RegCloseKey(key); }
  } close{settings};
  std::vector<float> observed;
  auto observer = view.w.observe(WindowChange::textScale, [&](auto) {
    observed.push_back(windows_info().textScale);
  });
  {
    // Writes always use the volatile child handle. Only the host's read of
    // HKCU is redirected, in this short-lived test process.
    expect(RegOverridePredefKey(HKEY_CURRENT_USER, root.key) == ERROR_SUCCESS, "private HKCU");
    struct Undo {
      Undo() = default;
      Undo(const Undo&) = delete;
      Undo& operator=(const Undo&) = delete;
      Undo(Undo&&) = delete;
      Undo& operator=(Undo&&) = delete;
      ~Undo() { RegOverridePredefKey(HKEY_CURRENT_USER, nullptr); }
    } undo;
    auto set = [&](DWORD value) {
      expect(RegSetValueExW(
                 settings, L"TextScaleFactor", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value)) ==
                 ERROR_SUCCESS,
             "private scale");
      SendMessageW(h, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"Accessibility"));
    };
    view.updates.clear();
    DWORD first = initial == 1.25f ? 140 : 125;
    set(first);
    set(first);
    SendMessageW(h, WM_THEMECHANGED, 0, 0);
    set(175);
    observer.reset();
    set(100);
    expect(observed == std::vector<float>{static_cast<float>(first) / 100.f, 1.75f} &&
               std::count(view.updates.begin(), view.updates.end(), WindowChange::textScale) == 3,
           "host scale callbacks");
  }
  expect(windows_info().textScale == initial, "original HKCU restored");
}
class CancelSource final
    : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDropSource> {
 public:
  bool called = false;
  HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL, DWORD) override {
    called = true;
    return DRAGDROP_S_CANCEL;
  }
  HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
};
void shell_drop() {
  Files source;
  struct Destination {
    Destination(const Destination&) = delete;
    Destination& operator=(const Destination&) = delete;
    Destination(Destination&&) = delete;
    Destination& operator=(Destination&&) = delete;
    std::filesystem::path dir = std::filesystem::current_path() / unique();
    std::filesystem::path output = dir / L"sample.txt";
    Destination() { expect(std::filesystem::create_directory(dir), "drop destination"); }
    ~Destination() {
      std::error_code ec;
      std::filesystem::remove(output, ec);
      std::filesystem::remove(dir, ec);
    }
  } dest;
  std::vector<std::string> paths{source.file.string()};
  WindowFixture owner;
  auto cancel = Microsoft::WRL::Make<CancelSource>();
  PostMessageW(owner.hwnd, WM_LBUTTONUP, 0, 0);
  expect(cancel && !services::drag(owner.hwnd, paths, cancel.Get()) && cancel->called, "OLE source cancelled");
  auto data = services::file_data(paths);
  ComPtr<IShellItem> item;
  ok(SHCreateItemFromParsingName(dest.dir.c_str(), nullptr, IID_PPV_ARGS(&item)), "destination item");
  ComPtr<IDropTarget> target;
  ok(item->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(&target)), "shell folder target");
  for (bool commit : {false, true}) {
    DWORD effect = DROPEFFECT_COPY;
    POINTL pt{0, 0};
    ok(target->DragEnter(data.Get(), MK_CONTROL | MK_LBUTTON, pt, &effect), "shell drag enter");
    expect(effect & DROPEFFECT_COPY, "copy permitted");
    effect = DROPEFFECT_COPY;
    ok(target->DragOver(MK_CONTROL | MK_LBUTTON, pt, &effect), "shell drag over");
    if (!commit) {
      ok(target->DragLeave(), "cancel copy");
      expect(!std::filesystem::exists(dest.output), "cancel must not copy");
      continue;
    }
    effect = DROPEFFECT_COPY;
    ok(target->Drop(data.Get(), MK_CONTROL, pt, &effect), "shell drop");
    expect(effect & DROPEFFECT_COPY, "shell copy result");
  }
  for (unsigned attempt = 0; attempt < 100; ++attempt) {
    std::ifstream in(dest.output);
    std::string value;
    if (in >> value && value == "local" && std::filesystem::exists(source.file))
      return;
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
      DispatchMessageW(&msg);
    MsgWaitForMultipleObjects(0, nullptr, FALSE, 25, QS_ALLINPUT);
  }
  throw std::runtime_error("destination content");
}
void jump() {
  auto id = unique();
  auto w = widen(id);
  set_app_identity(id);
  ComPtr<ICustomDestinationList> list;
  ok(CoCreateInstance(CLSID_DestinationList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&list)), "destination list");
  struct Cleanup {
    Cleanup(ICustomDestinationList* l, LPCWSTR key) : list(l), id(key) {}
    Cleanup(const Cleanup&) = delete;
    Cleanup& operator=(const Cleanup&) = delete;
    Cleanup(Cleanup&&) = delete;
    Cleanup& operator=(Cleanup&&) = delete;
    ICustomDestinationList* list;
    LPCWSTR id;
    ~Cleanup() {
      if (id)
        list->DeleteList(id);
    }
  } cleanup{list.Get(), w.c_str()};
  std::vector<MenuItem> tasks{{1, "First"}, {2, "Second"}};
  update_jump_list(id, tasks, false);
  tasks.push_back(tasks.front());
  rejected([&] {
    update_jump_list(id, tasks, false);
  });
  tasks.erase(tasks.begin());
  tasks.pop_back();
  update_jump_list(id, tasks, false);
  ok(list->DeleteList(w.c_str()), "delete test jump list");
  cleanup.id = nullptr;
}
struct Loop {
  int entered = 0, exited = 0;
  WPARAM command = 0;
  static LRESULT CALLBACK observe(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR value) {
    auto& self = *reinterpret_cast<Loop*>(value);
    if (msg == WM_SYSCOMMAND)
      self.command = w;
    if (msg == WM_ENTERSIZEMOVE) {
      ++self.entered;
      PostMessageW(h, WM_KEYDOWN, VK_ESCAPE, 1);
    }
    if (msg == WM_EXITSIZEMOVE)
      ++self.exited;
    return DefSubclassProc(h, msg, w, l);
  }
};
template <class F>
void private_desktop(F task) {
  auto name = widen(unique());
  auto desk = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  expect(desk != nullptr, "private desktop");
  std::promise<void> result;
  std::thread thread([&] {
    try {
      expect(SetThreadDesktop(desk) != FALSE, "test desktop");
      task();
      result.set_value();
    } catch (...) {
      result.set_exception(std::current_exception());
    }
  });
  thread.join();
  CloseDesktop(desk);
  result.get_future().get();
}
void loops() {
  private_desktop([] {
    WindowFixture f;
    Loop loop;
    f.w.show(Show::show);
    expect(SetWindowSubclass(f.hwnd, Loop::observe, 1, reinterpret_cast<DWORD_PTR>(&loop)) != FALSE,
           "observe move loop");
    auto start = f.w.snapshot().outer;
    for (unsigned edge = 0; edge <= 8; ++edge) {
      loop = {};
      if (edge)
        f.w.begin_resize(ResizeEdge(edge));
      else
        f.w.begin_move();
      auto r = f.w.snapshot().outer;
      std::cout << "edge=" << edge << " cmd=" << loop.command << " entered=" << loop.entered
                << " exited=" << loop.exited << " capture=" << (GetCapture() == f.hwnd) << std::endl;
      expect((edge ? loop.command == (SC_SIZE | edge) : (loop.command & 0xfff0) == SC_MOVE) && loop.entered == 1 &&
                 loop.exited == 1 && GetCapture() != f.hwnd,
             "native move/resize loop");
      expect(start.x == r.x && start.y == r.y && start.w == r.w && start.h == r.h, "cancel geometry");
    }
    RemoveWindowSubclass(f.hwnd, Loop::observe, 1);
  });
}
void candidate() {
  WindowFixture f;
  f.w.show(Show::show);
  auto edit = CreateWindowW(
      L"EDIT", L"", WS_CHILD | WS_VISIBLE, 8, 17, 280, 120, f.hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
  expect(edit != nullptr, "IME edit");
  SetFocus(edit);
  HIMC imc = ImmCreateContext();
  expect(imc != nullptr, "IME context");
  auto old = ImmAssociateContext(edit, imc);
  struct Release {
    Release(HWND window, HIMC previous, HIMC current) : h(window), old(previous), imc(current) {}
    Release(const Release&) = delete;
    Release& operator=(const Release&) = delete;
    Release(Release&&) = delete;
    Release& operator=(Release&&) = delete;
    HWND h;
    HIMC old, imc;
    ~Release() {
      ImmAssociateContext(h, old);
      ImmDestroyContext(imc);
    }
  } release{edit, old, imc};
  for (int i = 0; i < 3; i++) {
    f.w.bounds({float(100 + i * 12), float(90 + i * 10), 560, 460});
    expect(MoveWindow(edit, 8 + i * 4, 17 + i * 8, 280, 120, FALSE) != FALSE, "move child");
    Rect caret{float(40 + 10 * i), float(55 + i * 15), 2, 19};
    expect(f.w.update_ime_position(caret), "update candidate");
    CANDIDATEFORM form{};
    auto dpi = GetDpiForWindow(f.hwnd) / 96.;
    POINT point{LONG(caret.x * dpi), LONG((caret.y + caret.h) * dpi)};
    MapWindowPoints(f.hwnd, edit, &point, 1);
    expect(ImmGetCandidateWindow(imc, 0, &form) && form.dwStyle == CFS_CANDIDATEPOS && form.ptCurrentPos.x == point.x &&
               form.ptCurrentPos.y == point.y,
           "candidate reprojection");
  }
  WindowFixture peer;
  peer.w.show(Show::show);
  SetFocus(peer.hwnd);
  expect(!f.w.update_ime_position({}), "foreign focus");
}
void stylus() {
  POINTER_INFO info{};
  info.pointerId = 7;
  info.pointerType = PT_PEN;
  POINTER_PEN_INFO pen{};
  pen.penMask = PEN_MASK_PRESSURE;
  Gestures gestures;
  auto feed = [&](UINT msg, LONG x, UINT raw) {
    pen.pressure = raw;
    auto e = services::pointer_event(msg, info, {x, 120}, 1.5f, &pen);
    expect(e.pointer == Pointer::pen && e.pointerId == 7 && e.y == 80 && e.x == static_cast<float>(x) / 1.5f,
           "pen identity and DPI");
    return gestures.feed(e, Tick(x));
  };
  feed(WM_POINTERDOWN, 30, 0);
  for (auto [x, raw] : {std::pair{60, 256u}, std::pair{90, 768u}, std::pair{120, 1024u}}) {
    auto g = feed(WM_POINTERUPDATE, x, raw);
    expect(g && g->type == Gesture::Type::drag && g->pressure == static_cast<float>(raw) / 1024.f, "pressure sequence");
  }
  info.pointerFlags = POINTER_FLAG_CANCELED;
  auto cancel = feed(WM_POINTERUP, 150, 0);
  expect(cancel && cancel->type == Gesture::Type::cancel, "pen cancellation");
  info.pointerFlags = POINTER_FLAG_NONE;
  expect(!feed(WM_POINTERUP, 160, 0), "no duplicate drop");
  expect(services::pointer_event(WM_POINTERUPDATE, info, {}, 1, nullptr).force == 0, "missing pressure");
  info.pointerType = PT_TOUCH;
  pen.pressure = 512;
  expect(services::pointer_event(WM_POINTERUPDATE, info, {}, 1, &pen).force == 0, "touch isolation");
}
void energy(Receiver& view, HWND h) {
  SYSTEM_POWER_STATUS actual{};
  expect(GetSystemPowerStatus(&actual) != FALSE, "live power sample");
  auto sample = windows_info();
  expect(sample.onBattery == (actual.ACLineStatus == 0) && sample.powerSaver == (actual.SystemStatusFlag == 1),
         "power flags");
  auto token = RegisterPowerSettingNotification(h, &GUID_ACDC_POWER_SOURCE, DEVICE_NOTIFY_WINDOW_HANDLE);
  expect(token != nullptr, "register power source");
  struct Unregister {
    Unregister(HPOWERNOTIFY t) : token(t) {}
    Unregister(const Unregister&) = delete;
    Unregister& operator=(const Unregister&) = delete;
    Unregister(Unregister&&) = delete;
    Unregister& operator=(Unregister&&) = delete;
    HPOWERNOTIFY token;
    ~Unregister() { UnregisterPowerSettingNotification(token); }
  } release{token};
  std::vector<WindowChange> events;
  auto observe = [&](WindowChange change) {
    return view.w.observe(change, [&](auto c) {
      events.push_back(c);
    });
  };
  auto sleep = observe(WindowChange::suspend), wake = observe(WindowChange::resume),
       mode = observe(WindowChange::power);
  auto send = [&](WPARAM action) {
    SendMessageW(h, WM_POWERBROADCAST, action, 0);
  };
  send(PBT_APMSUSPEND);
  send(PBT_APMRESUMESUSPEND);
  send(PBT_APMPOWERSTATUSCHANGE);
  expect(events == std::vector<WindowChange>{WindowChange::suspend, WindowChange::resume, WindowChange::power},
         "power transition ordering");
  sleep.reset();
  wake.reset();
  mode.reset();
  send(PBT_APMSUSPEND);
  send(PBT_APMRESUMEAUTOMATIC);
  expect(events.size() == 3, "removed power observers");
}
struct Status {
  int shown = 0, clicks = 0, timeouts = 0;
  services::Tray tray;
  static LRESULT CALLBACK procedure(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR value) {
    auto& self = *reinterpret_cast<Status*>(value);
    if (m == services::Tray::message) {
      if (w == 1 && l == NIN_BALLOONSHOW)
        ++self.shown;
      if (auto kind = self.tray.response(w, l)) {
        if (*kind == Kind::notification_clicked)
          ++self.clicks;
        if (*kind == Kind::notification_closed)
          ++self.timeouts;
      }
      return 0;
    }
    return DefSubclassProc(h, m, w, l);
  }
};
void icon() {
  Status state;
  WindowFixture f;
  expect(SetWindowSubclass(f.hwnd, Status::procedure, 1, reinterpret_cast<DWORD_PTR>(&state)) != FALSE, "tray handler");
  struct Remove {
    Remove(HWND window) : h(window) {}
    Remove(const Remove&) = delete;
    Remove& operator=(const Remove&) = delete;
    Remove(Remove&&) = delete;
    Remove& operator=(Remove&&) = delete;
    HWND h;
    ~Remove() {
      NOTIFYICONDATAW item{};
      item.cbSize = sizeof(item);
      item.hWnd = h;
      item.uID = 1;
      Shell_NotifyIconW(NIM_DELETE, &item);
      RemoveWindowSubclass(h, Status::procedure, 1);
    }
  } remove{f.hwnd};
  // Register a temporary icon with Explorer. Never post a user notification.
  // Translate the balloon into a tooltip at the shell boundary.
  auto quiet = [](DWORD cmd, NOTIFYICONDATAW* data) {
    if (cmd == NIM_MODIFY) {
      data->uFlags = NIF_TIP;
      wcscpy_s(data->szTip, std::data(data->szInfo));
      data->szInfo[0] = 0;
    }
    return Shell_NotifyIconW(cmd, data) != FALSE;
  };
  auto set = [&](const wchar_t* text) {
    return state.tray.sync(f.hwnd, text, L"GPUI", quiet);
  };
  NOTIFYICONIDENTIFIER id{};
  id.cbSize = sizeof(id);
  id.hWnd = f.hwnd;
  id.uID = 1;
  RECT rect{};
  expect(set(L"GPUI temporary icon"), "tray registration");
  bool visible = SUCCEEDED(Shell_NotifyIconGetRect(&id, &rect));
  std::cout << "icon geometry available=" << visible << std::endl;
  expect(set(L"GPUI replacement"), "tray update");
  auto inject = [&](LPARAM code) {
    SendMessageW(f.hwnd, services::Tray::message, 1, code);
  };
  inject(NIN_BALLOONUSERCLICK);
  inject(NIN_BALLOONTIMEOUT);
  expect(state.clicks == 1 && state.timeouts == 1, "callback dispatch");
  expect(set(L"") && !state.tray.added, "delete icon");
  inject(NIN_BALLOONUSERCLICK);
  expect(state.clicks == 1 && FAILED(Shell_NotifyIconGetRect(&id, &rect)), "removed icon");
}
void routes() {
  shell();
  // Ask Windows for handlers without executing a browser or recording history.
  for (auto protocol : {L"https", L"http"}) {
    DWORD length = 0;
    auto flags = ASSOCF_IS_PROTOCOL;
    auto hr = AssocQueryStringW(flags, ASSOCSTR_EXECUTABLE, protocol, L"open", nullptr, &length);
    if (hr == S_FALSE && length) {
      std::vector<wchar_t> executable(length);
      ok(AssocQueryStringW(flags, ASSOCSTR_EXECUTABLE, protocol, L"open", executable.data(), &length),
         "protocol association");
      expect(executable.front() != 0, "protocol executable");
    } else
      std::cout << "protocol association unavailable " << std::hex << hr << std::endl;
  }
  Files files;
  ComPtr<IShellItem> item;
  ok(SHCreateItemFromParsingName(files.file.c_str(), nullptr, IID_PPV_ARGS(&item)), "file shell item");
  ComPtr<IShellItem> parent;
  ok(item->GetParent(&parent), "file parent");
  PWSTR path = nullptr;
  ok(parent->GetDisplayName(SIGDN_FILESYSPATH, &path), "folder path");
  auto directory = std::filesystem::path(path);
  CoTaskMemFree(path);
  expect(std::filesystem::equivalent(files.folder, directory), "reveal target");
  // Verify that the recent-item link can be persisted and reopened privately.
  auto file = files.folder / L"fixture.lnk";
  struct Remove {
    Remove(std::filesystem::path path) : p(std::move(path)) {}
    Remove(const Remove&) = delete;
    Remove& operator=(const Remove&) = delete;
    Remove(Remove&&) = delete;
    Remove& operator=(Remove&&) = delete;
    std::filesystem::path p;
    ~Remove() {
      std::error_code ec;
      std::filesystem::remove(p, ec);
    }
  } remove{file};
  auto link = []() {
    ComPtr<IShellLinkW> p;
    ok(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&p)), "shortcut");
    return p;
  };
  auto first = link();
  ok(first->SetPath(files.file.c_str()), "shortcut target");
  ComPtr<IPersistFile> save;
  ok(first.As(&save), "persist");
  ok(save->Save(file.c_str(), TRUE), "save private link");
  auto loaded = link();
  ComPtr<IPersistFile> read;
  ok(loaded.As(&read), "read");
  ok(read->Load(file.c_str(), STGM_READ), "load private link");
  std::array<wchar_t, MAX_PATH> target{};
  ok(loaded->GetPath(target.data(), static_cast<int>(target.size()), nullptr, SLGP_RAWPATH), "shortcut path");
  expect(std::filesystem::equivalent(target.data(), files.file), "recent link roundtrip");
  // Inspect whether the Windows event has an assigned sound. Never play it.
  DWORD size = 0;
  auto code = RegGetValueW(HKEY_CURRENT_USER,
                           L"AppEvents\\Schemes\\Apps\\.Default\\.Default\\.Current",
                           nullptr,
                           RRF_RT_REG_SZ,
                           nullptr,
                           nullptr,
                           &size);
  std::cout << "system event sound configured=" << (code == ERROR_SUCCESS && size > sizeof(wchar_t)) << std::endl;
}
}  // namespace effects
