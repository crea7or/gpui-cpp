#include <array>
#include <span>
// Opt-in desktop probe. Read a single composited pixel over our own client.
#define NOMINMAX
#include <windows.h>

// The following Windows SDK headers depend on windows.h.
#include <dwmapi.h>
#include <gpui/ui.h>

#include <iostream>
#include <set>
using namespace gpui;
struct Counter final : View {
  int count = 0;
  float width = 0, height = 0;
  Scene render(float w, float h, Id) override {
    width = w;
    height = h;
    Scene scene;
    scene.add(
        {1, {8, 8, w - 16, h - 16}, "Count " + std::to_string(count), Role::button, count ? 0x006d65u : 0x226688u});
    return scene;
  }
  void event(const Event& e, Id target) override {
    if (target == 1 && (e.kind == Kind::up || e.kind == Kind::activate))
      ++count;
  }
};
static BOOL CALLBACK findWindow(HWND h, LPARAM data) {
  std::array<wchar_t, 64> name{};
  GetClassNameW(h, name.data(), static_cast<int>(name.size()));
  if (std::wstring_view(name.data()) != L"GPUI.Host")
    return TRUE;
  *reinterpret_cast<HWND*>(data) = h;
  return FALSE;
}
static BOOL CALLBACK collect(HMONITOR m, HDC, LPRECT, LPARAM data) {
  MONITORINFO info{sizeof(MONITORINFO), {}, {}, 0};
  if (GetMonitorInfoW(m, &info))
    reinterpret_cast<std::vector<RECT>*>(data)->push_back(info.rcWork);
  return TRUE;
}
int main(int argc, char** argv) {
  const std::span args(argv, static_cast<size_t>(argc));
  const bool local = argc == 2 && std::string_view(args[1]) == "--local";
  if (argc > 1 && !local)
    return 2;
  bool unavailable = false;
  std::set<UINT> scales;
  try {
    for (auto mode : {Mode::hardware, Mode::warp}) {
      App app;
      auto view = std::make_shared<Counter>();
      app.defer([&] {
        HWND h = nullptr;
        EnumThreadWindows(GetCurrentThreadId(), findWindow, reinterpret_cast<LPARAM>(&h));
        if (!h)
          throw std::runtime_error("missing window");
        std::vector<RECT> monitors;
        EnumDisplayMonitors(nullptr, nullptr, collect, reinterpret_cast<LPARAM>(&monitors));
        if (monitors.empty())
          throw std::runtime_error("no monitor");
        for (auto bounds : monitors) {
          if (!SetWindowPos(
                  h, HWND_TOPMOST, bounds.left + 40, bounds.top + 48, 520, 280, SWP_NOACTIVATE | SWP_SHOWWINDOW) ||
              !IsWindowVisible(h))
            throw std::runtime_error("show failed");
          auto sample = [&](COLORREF expected) {
            SendMessageW(h, WM_PAINT, 0, 0);
            if (FAILED(DwmFlush()))
              throw std::runtime_error("desktop compositor");
            RECT r{};
            GetClientRect(h, &r);
            UINT dpi = GetDpiForWindow(h);
            scales.insert(dpi);
            if (std::abs(view->width * static_cast<float>(dpi) / 96 - static_cast<float>(r.right)) > .1f ||
                std::abs(view->height * static_cast<float>(dpi) / 96 - static_cast<float>(r.bottom)) > .1f)
              throw std::runtime_error("logical/physical size mismatch");
            POINT point{r.right / 2, r.bottom / 2};
            ClientToScreen(h, &point);
            COLORREF color = CLR_INVALID;
            auto deadline = GetTickCount64() + 2000;
            // Wait for DWM's window-show transition to finish.
            while (GetTickCount64() < deadline) {
              if (WindowFromPoint(point) == h) {
                HDC dc = GetDC(nullptr);
                color = GetPixel(dc, point.x, point.y);
                ReleaseDC(nullptr, dc);
                if (color == expected)
                  break;
              }
              // Keep the compositor and WM_DPICHANGED handoff responsive
              // while waiting for the test window to become unobscured.
              MSG message{};
              while (PeekMessageW(&message, h, 0, 0, PM_REMOVE)) {
                DispatchMessageW(&message);
                if (!IsWindow(h))
                  throw std::runtime_error("probe closed early");
              }
              MsgWaitForMultipleObjectsEx(0, nullptr, 16, QS_PAINT, MWMO_INPUTAVAILABLE);
            }
            std::cout << "dpi=" << dpi << " client=" << r.right << "x" << r.bottom << " color=" << std::hex << color
                      << std::dec << " count=" << view->count << "\n";
            if (color == CLR_INVALID) {
              unavailable = true;
              std::cerr << "Client pixel unavailable or obscured\n";
            } else if (color != expected)
              throw std::runtime_error("visible pixel mismatch");
          };
          sample(view->count ? RGB(0, 109, 101) : RGB(34, 102, 136));
          int before = view->count;
          SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(100, 80));
          SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(100, 80));
          SendMessageW(h, WM_KEYDOWN, VK_RETURN, 0);
          SendMessageW(h, WM_KEYUP, VK_RETURN, 0);
          if (view->count != before + 2)
            throw std::runtime_error("native counter activation");
          sample(RGB(0, 109, 101));
        }
        PostMessageW(h, WM_CLOSE, 0, 0);
      });
      if (windows(false, true)->run(app, {view}, mode))
        return 1;
    }
    std::cout << "Distinct DPI settings observed=" << scales.size() << "\n";
    if (unavailable)
      return 78;
    if (scales.empty() || (!local && scales.size() < 2))
      return 78;
  } catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
  }
}
