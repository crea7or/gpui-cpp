#include <array>
#include <span>
// Deliberately outside CTest. Requires explicit opt-in on an interactive desktop.
#define NOMINMAX
#include <windows.h>

// The following Windows SDK headers depend on windows.h.
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <imm.h>
#include <mmdeviceapi.h>
#include <shlwapi.h>
#include <wrl/client.h>

#include <filesystem>
#include <iostream>

#include "../../src/platform/windows/windows_services.h"
using Microsoft::WRL::ComPtr;
namespace {
constexpr int pollAttempts = 100;
constexpr DWORD pollIntervalMs = 15, readyIntervalMs = 10;
constexpr int unavailable = 77;
float peak(IAudioSessionManager2* manager) {
  ComPtr<IAudioSessionEnumerator> list;
  int n = 0;
  if (FAILED(manager->GetSessionEnumerator(&list)) || FAILED(list->GetCount(&n)))
    return -1;
  for (int i = 0; i < n; ++i) {
    ComPtr<IAudioSessionControl> control;
    ComPtr<IAudioSessionControl2> session;
    ComPtr<IAudioMeterInformation> meter;
    float value = 0;
    if (SUCCEEDED(list->GetSession(i, &control)) && SUCCEEDED(control.As(&session)) &&
        session->IsSystemSoundsSession() == S_OK && SUCCEEDED(control.As(&meter)) &&
        SUCCEEDED(meter->GetPeakValue(&value)))
      return value;
  }
  return -1;
}
int sound() {
  ComPtr<IMMDeviceEnumerator> devices;
  ComPtr<IMMDevice> output;
  ComPtr<IAudioSessionManager2> manager;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices))) ||
      FAILED(devices->GetDefaultAudioEndpoint(eRender, eConsole, &output)) ||
      FAILED(output->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, &manager)))
    return unavailable;
  for (int i = 0; i < 10; ++i) {
    if (peak(manager.Get()) > 0)
      return unavailable;
    Sleep(20);
  }
  gpui::system_bell();
  for (int i = 0; i < pollAttempts; ++i) {
    Sleep(pollIntervalMs);
    if (peak(manager.Get()) > 0)
      return 0;
  }
  return unavailable;
}
int flash(std::wstring token) {
  if (token.size() != 32 || token.find_first_not_of(L"0123456789abcdef") != std::wstring::npos)
    return 2;
  auto make = [](const wchar_t* title, int x, DWORD style) {
    return CreateWindowExW(style,
                           L"STATIC",
                           title,
                           WS_OVERLAPPEDWINDOW,
                           x,
                           90,
                           300,
                           150,
                           nullptr,
                           nullptr,
                           GetModuleHandleW(nullptr),
                           nullptr);
  };
  gpui::set_app_identity("GPUI.Attention." + std::to_string(GetCurrentProcessId()));
  auto title = L"GPUI attention " + std::to_wstring(GetCurrentProcessId());
  auto original = GetForegroundWindow();
  if (!original)
    return unavailable;
  HWND target = make(title.c_str(), 80, WS_EX_APPWINDOW | WS_EX_NOACTIVATE),
       other = make(L"GPUI focus check", 400, WS_EX_TOOLWINDOW);
  UINT shell = RegisterWindowMessageW(L"SHELLHOOK");
  if (!target || !other || !shell || !RegisterShellHookWindow(other))
    return unavailable;
  // Request a taskbar button without ever asking for keyboard focus.
  ShowWindow(target, SW_SHOWMINNOACTIVE);
  if (!IsWindowVisible(target))
    ShowWindow(target, SW_SHOWMINNOACTIVE);
  bool interrupted = false, activated = false;
  auto pump = [&](int steps) {
    bool seen = false;
    for (int i = 0; i < steps; ++i) {
      auto current = GetForegroundWindow();
      activated |= current == target;
      interrupted |= current != original;
      MSG m{};
      while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        if (m.hwnd == other && m.message == shell && m.wParam == HSHELL_FLASH &&
            reinterpret_cast<HWND>(m.lParam) == target)
          seen = true;
        DispatchMessageW(&m);
      }
      Sleep(readyIntervalMs);
    }
    return seen;
  };
  // Begin only after the test button has a stable visual baseline.
  auto ready = OpenEventW(SYNCHRONIZE, FALSE, (L"Local\\GPUI.Flash." + token).c_str());
  if (!ready)
    return unavailable;
  for (int i = 0; i < pollAttempts && WaitForSingleObject(ready, 0) != WAIT_OBJECT_0; ++i)
    pump(10);
  CloseHandle(ready);
  int result = unavailable;
  if (!interrupted && GetForegroundWindow() == original) {
    auto lifetime = std::make_shared<int>(1);
    gpui::DesktopWindow(target, lifetime, {}).attention();
    bool signal = pump(380);
    if (GetForegroundWindow() == target)
      result = 1;
    else if (signal && !interrupted && GetForegroundWindow() == original)
      result = 0;
  }
  if (activated)
    result = 1;
  else if (interrupted)
    result = 78;
  DeregisterShellHookWindow(other);
  DestroyWindow(target);
  DestroyWindow(other);
  return result;
}
// Only inject over the foreground gallery launched by this runner.
int pen(DWORD pid) {
  auto hwnd = GetForegroundWindow();
  DWORD actual{};
  GetWindowThreadProcessId(hwnd, &actual);
  if (!pid || pid != actual)
    return unavailable;
  auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!process)
    return unavailable;
  std::array<wchar_t, MAX_PATH> path{};
  DWORD length = MAX_PATH;
  bool ok = QueryFullProcessImageNameW(process, 0, path.data(), &length) != 0;
  CloseHandle(process);
  if (!ok || std::filesystem::path(path.data()).filename() != L"gallery.exe")
    return unavailable;
  RECT rc{};
  if (!GetClientRect(hwnd, &rc))
    return unavailable;
  POINT pt{rc.right * 2 / 3, rc.bottom / 2};
  if (!ClientToScreen(hwnd, &pt))
    return unavailable;
  auto device = CreateSyntheticPointerDevice(PT_PEN, 1, POINTER_FEEDBACK_NONE);
  if (!device)
    return unavailable;
  for (int i = 0; i < 4; ++i) {
    if (GetForegroundWindow() != hwnd || WindowFromPoint(pt) != hwnd) {
      ok = false;
      break;
    }
    POINTER_TYPE_INFO sample{};
    sample.type = PT_PEN;
    auto& p = sample.penInfo;
    p.pointerInfo.pointerType = PT_PEN;
    p.pointerInfo.ptPixelLocation = pt;
    p.pointerInfo.pointerFlags =
        POINTER_FLAG_INRANGE |
        (i == 3 ? POINTER_FLAG_UP : POINTER_FLAG_INCONTACT | (i == 0 ? POINTER_FLAG_DOWN : POINTER_FLAG_UPDATE));
    p.penMask = PEN_MASK_PRESSURE;
    p.pressure = i == 3 ? 0 : i < 2 ? 256 : 768;
    if (!InjectSyntheticPointerInput(device, &sample, 1)) {
      ok = false;
      break;
    }
    pt.x += 8;
    Sleep(80);
  }
  DestroySyntheticPointerDevice(device);
  return ok ? 0 : unavailable;
}
// Report capabilities only, never device identities, audio or candidate text.
int devices() {
  UINT count = 0;
  if (GetPointerDevices(&count, nullptr)) {
    std::vector<POINTER_DEVICE_INFO> list(count);
    if (!count || GetPointerDevices(&count, list.data())) {
      int pens = 0;
      for (UINT i = 0; i < count; i++)
        if (list[i].pointerDeviceType == POINTER_DEVICE_TYPE_INTEGRATED_PEN ||
            list[i].pointerDeviceType == POINTER_DEVICE_TYPE_EXTERNAL_PEN)
          ++pens;
      std::cout << "pens=" << pens << '\n';
    }
  }
  std::vector<HKL> layouts(GetKeyboardLayoutList(0, nullptr));
  int n = GetKeyboardLayoutList(static_cast<int>(layouts.size()), layouts.data()), imes = 0;
  for (int i = 0; i < n; i++)
    if (ImmIsIME(layouts[i]))
      ++imes;
  std::cout << "imm-layouts=" << imes << '\n';
  ComPtr<IMMDeviceEnumerator> enumerator;
  ComPtr<IMMDevice> endpoint;
  ComPtr<IAudioEndpointVolume> volume;
  BOOL muted{};
  float level{};
  if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator))) &&
      SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &endpoint)) &&
      SUCCEEDED(endpoint->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, &volume)) &&
      SUCCEEDED(volume->GetMute(&muted)) && SUCCEEDED(volume->GetMasterVolumeLevelScalar(&level)))
    std::cout << "output-enabled=" << (!muted && level > 0) << '\n';
  return 0;
}
HINSTANCE WINAPI browser_request(HWND, LPCWSTR verb, LPCWSTR url, LPCWSTR args, LPCWSTR cwd, int show) {
  if (!verb || wcscmp(verb, L"open") || !url || args || cwd || show != SW_SHOWNORMAL)
    return nullptr;
  std::wcout << url << std::endl;
  return reinterpret_cast<HINSTANCE>(INT_PTR(33));
}
static std::filesystem::path recent_link(std::filesystem::path file) {
  file += L".lnk";
  return file;
}
void WINAPI save_recent(UINT kind, LPCVOID data) {
  if (kind != SHARD_PATHW || !data)
    return;
  ComPtr<IShellLinkW> link;
  ComPtr<IPersistFile> persist;
  if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) &&
      SUCCEEDED(link->SetPath(static_cast<LPCWSTR>(data))) && SUCCEEDED(link.As(&persist)))
    persist->Save(recent_link(static_cast<LPCWSTR>(data)).c_str(), TRUE);
}
int private_recent(std::filesystem::path file) {
  if (!file.is_absolute() || !std::filesystem::is_regular_file(file))
    return 2;
  const auto privateLink = recent_link(file);
  if (std::filesystem::exists(privateLink))
    return 2;
  auto bytes = file.u8string();
  gpui::services::Shell request;
  request.recent = save_recent;
  request.remember(std::string(bytes.begin(), bytes.end()));
  return std::filesystem::exists(privateLink) ? 0 : 1;
}

static constexpr auto trayProperty = L"GPUI.PassiveTray";
LRESULT CALLBACK passive_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
  if (msg == WM_POWERBROADCAST) {
    auto change = gpui::services::power_change(w);
    if (change == gpui::WindowChange::suspend)
      std::cout << "system-suspend" << std::endl;
    else if (change == gpui::WindowChange::resume)
      std::cout << "system-resume" << std::endl;
    else {
      SYSTEM_POWER_STATUS s{};
      if (GetSystemPowerStatus(&s) && s.ACLineStatus <= 1 && s.SystemStatusFlag <= 1)
        std::cout << "power battery=" << (s.ACLineStatus == 0) << " saver=" << int(s.SystemStatusFlag) << std::endl;
    }
    return TRUE;
  }
  if (msg == gpui::services::Tray::message) {
    auto* tray = static_cast<gpui::services::Tray*>(GetPropW(hwnd, trayProperty));
    if (!tray)
      return 0;
    if (auto kind = tray->response(w, l)) {
      if (*kind == gpui::Kind::notification_shown)
        std::cout << "tray-shown" << std::endl;
      if (*kind == gpui::Kind::notification_clicked)
        std::cout << "tray-click" << std::endl;
      if (*kind == gpui::Kind::notification_closed)
        std::cout << "tray-timeout" << std::endl;
    }
    return 0;
  }
  return DefWindowProcW(hwnd, msg, w, l);
}
int passive(std::wstring token) {
  if (token.size() != 32 || token.find_first_not_of(L"0123456789abcdef") != std::wstring::npos)
    return 2;
  WNDCLASSW wc{};
  wc.lpfnWndProc = passive_proc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"GPUIPassiveObserver";
  if (!RegisterClassW(&wc))
    return 1;
  // A hidden top-level window receives system broadcasts without activation.
  HWND h = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                           wc.lpszClassName,
                           L"",
                           0,
                           0,
                           0,
                           0,
                           0,
                           nullptr,
                           nullptr,
                           wc.hInstance,
                           nullptr);
  if (!h)
    return 1;
  gpui::services::Tray tray;
  if (!SetPropW(h, trayProperty, &tray)) {
    DestroyWindow(h);
    return 1;
  }
  auto ac = RegisterPowerSettingNotification(h, &GUID_ACDC_POWER_SOURCE, DEVICE_NOTIFY_WINDOW_HANDLE);
  auto saver = RegisterPowerSettingNotification(h, &GUID_POWER_SAVING_STATUS, DEVICE_NOTIFY_WINDOW_HANDLE);
  if (ac && saver)
    std::cout << "power-registered" << std::endl;
  bool ok = tray.sync(h, L"GPUI test " + token, L"GPUI local check", Shell_NotifyIconW);
  auto until = GetTickCount64() + 14500;
  while (GetTickCount64() < until) {
    MSG m{};
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE))
      DispatchMessageW(&m);
    MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_ALLINPUT);
  }
  bool cleared = tray.sync(h, L"", L"", Shell_NotifyIconW);
  RemovePropW(h, trayProperty);
  if (ac)
    UnregisterPowerSettingNotification(ac);
  if (saver)
    UnregisterPowerSettingNotification(saver);
  DestroyWindow(h);
  return ok && cleared ? 0 : unavailable;
}
int run(int argc, wchar_t** argv) {
  const std::span args(argv, static_cast<size_t>(argc));
  if (argc < 2)
    return 2;
  std::wstring_view option = args[1];
  if (option == L"devices")
    return devices();
  if (option == L"bell")
    return sound();
  if (option == L"flash" && argc == 3)
    return flash(args[2]);
  if (argc != 3)
    return 2;
  if (option == L"passive")
    return passive(args[2]);
  if (option == L"private-recent")
    return private_recent(args[2]);
  if (option == L"pen")
    return pen(std::stoul(args[2]));
  auto raw = std::filesystem::path(args[2]).u8string();
  std::string value(raw.begin(), raw.end());
  if (option == L"browser-request" && value.starts_with("http://127.0.0.1:") &&
      value.find_first_not_of("0123456789abcdef/", 17) == std::string::npos) {
    gpui::services::Shell request;
    request.execute = browser_request;
    return request.url(value) ? 0 : 1;
  }
  if (option == L"url" && value.starts_with("http://127.0.0.1:") &&
      value.find_first_not_of("0123456789abcdef/", 17) == std::string::npos)
    return gpui::open_url(value) ? 0 : 1;
  if (option == L"reveal")
    return gpui::reveal_path(value) ? 0 : 1;
  if (option == L"recent") {
    gpui::recent_document(value);
    return 0;
  }
  return 2;
}
}  // namespace
int wmain(int argc, wchar_t** argv) {
  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
    return unavailable;
  int result = run(argc, argv);
  CoUninitialize();
  return result;
}
