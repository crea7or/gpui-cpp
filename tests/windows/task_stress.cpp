#include <iostream>

#include "../../src/timing.h"
#include "task_host.h"
using Clock = std::chrono::steady_clock;
#include <limits>
namespace workload {
inline constexpr int secondSmokeResize = 6;
inline constexpr int resizeWidth = 480, resizeHeight = 360;
inline constexpr int widthCycle = 64, heightCycle = 49;
inline constexpr auto wheelTarget = 82;
inline constexpr auto recoveryInterval = 500;
inline constexpr auto directionInterval = 40;
inline constexpr auto resizeInterval = 50;
inline constexpr auto stressSeconds = 60;
inline constexpr auto smokeFrames = 8;
}  // namespace workload
void stress(gpui::App& app, bool longRun, bool reverse, std::function<void()> verifyInput) {
  app.defer([longRun, reverse, verifyInput] {
    std::vector<HWND> windows;
    EnumThreadWindows(GetCurrentThreadId(), collect, reinterpret_cast<LPARAM>(&windows));
    if (windows.size() != 2)
      throw std::runtime_error("expected two windows");
    HWND first = windows.front(), second = windows.back();
    auto paint = [](HWND h) {
      SendMessageW(h, WM_PAINT, 0, 0);
    };
    if (longRun && !reverse) {
      // Exercise pointer activation on the long interaction path.
      auto center = MulDiv(workload::wheelTarget, static_cast<int>(GetDpiForWindow(first)), USER_DEFAULT_SCREEN_DPI);
      SendMessageW(first, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(center, center));
      SendMessageW(first, WM_LBUTTONUP, 0, MAKELPARAM(center, center));
    } else {
      {
        gpui::diagnostics::ReplayTab modifiers(reverse);
        SendMessageW(first, WM_KEYDOWN, VK_TAB, 0);
      }
      SendMessageW(first, WM_KEYDOWN, VK_RETURN, 0);
      SendMessageW(first, WM_KEYUP, VK_RETURN, 0);
    }
    verifyInput();
    SendMessageW(second, WM_KEYDOWN, VK_END, 0);
    paint(second);
    const auto start = Clock::now();
    auto before = memory();
    int frames = 0;
    for (;;) {
      auto probe = gpui::diagnostics::stress();
      if (probe && probe->rejectSecondRecovery && probe->finalWarp != (probe->initialWarp || probe->recovered >= 2))
        throw std::runtime_error("unexpected renderer transition");
      if (probe && (frames == 2 || frames == workload::secondSmokeResize ||
                    (longRun && frames > 0 && frames % workload::recoveryInterval == 0)))
        probe->removeAfterUpload = true;
      if (!SetWindowPos(first,
                        nullptr,
                        0,
                        0,
                        workload::resizeWidth + frames % workload::widthCycle,
                        workload::resizeHeight + frames % workload::heightCycle,
                        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE))
        throw std::runtime_error("stress resize");
      paint(first);
      auto delta = (frames / workload::directionInterval) % 2 ? -WHEEL_DELTA : WHEEL_DELTA;
      SendMessageW(second, WM_MOUSEWHEEL, MAKEWPARAM(0, WORD(delta)), 0);
      paint(second);
      if (probe && (probe->removeAfterUpload || probe->injected != probe->recovered))
        throw std::runtime_error("upload recovery did not finish in frame pair");
      if (frames % workload::resizeInterval == 0) {
        SendMessageW(first, WM_SIZE, SIZE_MINIMIZED, 0);
        paint(first);
        SendMessageW(first, WM_SIZE, SIZE_RESTORED, 0);
      }
      ++frames;
      if (longRun ? Clock::now() - start >= std::chrono::seconds(workload::stressSeconds)
                  : frames >= workload::smokeFrames)
        break;
    }
    SendMessageW(first, WM_KEYDOWN, VK_F5, 0);
    SendMessageW(first, WM_CLOSE, 0, 0);
    if (IsWindow(first) || !IsWindow(second))
      throw std::runtime_error("wrong surviving window");
    SendMessageW(second, WM_KEYDOWN, VK_HOME, 0);
    paint(second);
    SendMessageW(second, WM_KEYDOWN, VK_END, 0);
    paint(second);
    std::cout << "resize pairs=" << frames << " private KiB " << before << " -> " << memory() << "\n";
    PostMessageW(second, WM_CLOSE, 0, 0);
  });
}
