#include <iostream>

#include "../src/timing.h"
#include "../tests/windows/task_host.h"
using Clock = std::chrono::steady_clock;
#include <limits>
namespace workload {
inline constexpr auto fileTimeUnitsPerMs = 10000.;
inline constexpr auto frameIntervalMs = 16;
inline constexpr auto visibleFrames = 900;
inline constexpr auto memoryInterval = 30;
inline constexpr auto visibleP95 = 854;
inline constexpr auto visibleP50 = 449;
inline constexpr auto visibleP99 = 890;
inline constexpr auto frameBudgetMs = 16.67;
inline constexpr auto warmupFrames = 30;
inline constexpr auto sampleFrames = 300;
inline constexpr auto sampleP50 = 149;
inline constexpr auto sampleP95 = 284;
inline constexpr auto sampleP99 = 296;
inline constexpr auto idleSampleMs = 1000;
}  // namespace workload
static double cpu() {
  FILETIME creation, exit, kernel, user;
  if (!GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user))
    throw std::runtime_error("process time");
  auto ms = [](FILETIME t) {
    return static_cast<double>(((uint64_t(t.dwHighDateTime) << std::numeric_limits<DWORD>::digits) | t.dwLowDateTime)) /
           workload::fileTimeUnitsPerMs;
  };
  return ms(kernel) + ms(user);
}
namespace {
constexpr UINT sampleMessage = WM_APP + 120;
// The host queue uses coarse Windows ticks, but the idle interval is
// measured with steady_clock. Re-arm on an early tick without blocking UI.
void afterIdle(gpui::App& app, Clock::time_point deadline, std::function<void()> done) {
  const auto remaining = deadline - Clock::now();
  if (remaining <= Clock::duration::zero()) {
    done();
    return;
  }
  app.defer(
      [&app, deadline, done = std::move(done)]() mutable {
        afterIdle(app, deadline, std::move(done));
      },
      gpui::Tick(GetTickCount64()) + std::chrono::ceil<gpui::Tick>(remaining) + gpui::Tick(workload::frameIntervalMs));
}
struct VisibleRun {
  VisibleRun() = default;
  VisibleRun(const VisibleRun&) = delete;
  VisibleRun& operator=(const VisibleRun&) = delete;
  VisibleRun(VisibleRun&&) = delete;
  VisibleRun& operator=(VisibleRun&&) = delete;
  gpui::diagnostics::Startup startup;
  ~VisibleRun() {
    if (gpui::diagnostics::startup() == &startup)
      gpui::diagnostics::startup() = nullptr;
  }
  std::vector<double> queue, draw, present;
  size_t peak = 0;
  std::optional<size_t> peakLocal;
  size_t layouts = 0, textures = 0;
  void sampleMemory() {
    peak = std::max(peak, memory());
    if (startup.localMemoryKiB)
      if (auto current = startup.localMemoryKiB())
        peakLocal = std::max(peakLocal.value_or(0), *current);
  }
  bool requireForeground = false;
  int* status = nullptr;
  std::vector<HWND> hosts;
  std::vector<double> elapsed;
  Clock::time_point queued;
  double beginCPU = 0;
  size_t initialMemory = 0;
  static constexpr unsigned warmupFrames = 30;
  unsigned warmup = warmupFrames, foreground = 0, visible = 0, presented = 0;
};
LRESULT CALLBACK measureMessage(HWND hwnd, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
  auto& run = *reinterpret_cast<VisibleRun*>(data);
  if (message == WM_NCDESTROY) {
    RemoveWindowSubclass(hwnd, measureMessage, id);
    return DefSubclassProc(hwnd, message, w, l);
  }
  if (message != sampleMessage)
    return DefSubclassProc(hwnd, message, w, l);
  if (run.elapsed.size() == workload::visibleFrames)
    return 0;
  try {
    auto dispatch = Clock::now();
    gpui::diagnostics::Timings frame;
    bool active = GetForegroundWindow() == hwnd;
    gpui::diagnostics::recording() = &frame;
    SendMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, WORD(-WHEEL_DELTA)), 0);
    UpdateWindow(hwnd);
    gpui::diagnostics::recording() = nullptr;
    auto ms = std::chrono::duration<double, std::milli>(Clock::now() - run.queued).count();
    if (run.warmup) {
      --run.warmup;
    } else {
      run.elapsed.push_back(ms);
      if (frame.successful == 1)
        ++run.presented;
      auto millis = [](Clock::duration time) {
        return std::chrono::duration<double, std::milli>(time).count();
      };
      run.queue.push_back(millis(dispatch - run.queued));
      run.draw.push_back(millis(frame.draw));
      run.present.push_back(millis(frame.present));
      run.layouts += frame.textLayouts;
      run.textures += frame.textureAllocations;
      if (run.elapsed.size() % workload::memoryInterval == 0)
        run.sampleMemory();
      if (active && GetForegroundWindow() == hwnd)
        ++run.foreground;
      if (IsWindowVisible(hwnd) && !IsIconic(hwnd))
        ++run.visible;
    }
    if (run.elapsed.size() == workload::visibleFrames) {
      const auto used = cpu() - run.beginCPU;
      auto& times = run.elapsed;
      auto p95 = [](auto& samples) {
        std::sort(samples.begin(), samples.end());
        return samples[workload::visibleP95];
      };
      std::sort(times.begin(), times.end());
      if (run.visible == workload::visibleFrames && run.presented == workload::visibleFrames &&
          run.startup.first != Clock::time_point{})
        *run.status =
            run.requireForeground && run.foreground != workload::visibleFrames ? gpui::diagnostics::focusLostExit : 0;
      std::cout << "queued_wheel_to_paint_ms p50=" << times[workload::visibleP50]
                << " p95=" << times[workload::visibleP95] << " p99=" << times[workload::visibleP99]
                << " max=" << times.back() << " foreground=" << run.foreground << "/900 visible=" << run.visible
                << " presented=" << run.presented << " over_16ms67="
                << (times.end() - std::upper_bound(times.begin(), times.end(), workload::frameBudgetMs))
                << " cpu_ms=" << used << " queue_p95=" << p95(run.queue) << " draw_p95=" << p95(run.draw)
                << " present_p95=" << p95(run.present) << " peak_KiB=" << run.peak
                << " dxgi_local_KiB=" << (run.peakLocal ? std::to_string(*run.peakLocal) : "unavailable")
                << " label_layouts=" << run.layouts << " asset_textures=" << run.textures
                << " private_KiB=" << run.initialMemory << "->" << memory() << "\n";
      for (auto h : run.hosts)
        if (GetWindowThreadProcessId(h, nullptr) == GetCurrentThreadId())
          PostMessageW(h, WM_CLOSE, 0, 0);
    } else {
      if (!run.warmup && run.elapsed.empty()) {
        run.beginCPU = cpu();
        run.initialMemory = memory();
        run.peak = run.initialMemory;
        run.sampleMemory();
      }
      run.queued = Clock::now();
      if (!PostMessageW(hwnd, sampleMessage, 0, 0))
        throw std::runtime_error("benchmark queue");
    }
  } catch (...) {
    gpui::diagnostics::recording() = nullptr;
    *run.status = 1;
    for (auto h : run.hosts)
      PostMessageW(h, WM_CLOSE, 0, 0);
  }
  return 0;
}
}  // namespace
std::shared_ptr<void> measure_visible(gpui::App& app, Clock::time_point start, bool requireForeground, int& status) {
  auto run = std::make_shared<VisibleRun>();
  gpui::diagnostics::startup() = &run->startup;
  run->requireForeground = requireForeground;
  run->status = &status;
  app.defer([&app, start, run] {
    EnumThreadWindows(GetCurrentThreadId(), collect, reinterpret_cast<LPARAM>(&run->hosts));
    if (run->hosts.size() != 2)
      throw std::runtime_error("expected two visible windows");
    if (run->requireForeground)
      std::cout << "activation_request=" << SetForegroundWindow(run->hosts.front()) << "\n";
    bool first = true;
    for (auto h : run->hosts) {
      if (!IsWindowVisible(h))
        ShowWindow(h, SW_SHOWNOACTIVATE);
      UpdateWindow(h);
      if (first) {
        std::cout << "first_window_ready_ms=" << std::chrono::duration<double, std::milli>(Clock::now() - start).count()
                  << "\n";
        first = false;
      }
    }
    auto ready = Clock::now();
    if (run->startup.first == Clock::time_point{})
      throw std::runtime_error("missing startup presentation");
#ifdef NDEBUG
    std::cout << "configuration=Release\n";
#else
    std::cout << "configuration=Debug\n";
#endif
    std::cout << "first_present_ms=" << std::chrono::duration<double, std::milli>(run->startup.first - start).count()
              << " mode=" << (run->startup.warp ? "warp" : "hardware") << "\n";
    auto idle = cpu();
    std::cout << "visible_startup_ms=" << std::chrono::duration<double, std::milli>(ready - start).count() << "\n";
    afterIdle(app, ready + std::chrono::seconds(3), [run = std::move(run), idle, ready]() mutable {
      std::cout << "idle_ms=" << std::chrono::duration<double, std::milli>(Clock::now() - ready).count()
                << " idle_cpu_ms=" << cpu() - idle << "\n";
      run->elapsed.reserve(workload::visibleFrames);
      run->queue.reserve(workload::visibleFrames);
      run->draw.reserve(workload::visibleFrames);
      run->present.reserve(workload::visibleFrames);
      auto foreground = GetForegroundWindow();
      auto h = std::find(run->hosts.begin(), run->hosts.end(), foreground) != run->hosts.end() ? foreground
                                                                                               : run->hosts.front();
      if (!SetWindowSubclass(h, measureMessage, 1, reinterpret_cast<DWORD_PTR>(run.get())))
        throw std::runtime_error("benchmark subclass");
      run->queued = Clock::now();
      if (!PostMessageW(h, sampleMessage, 0, 0))
        throw std::runtime_error("benchmark queue");
    });
  });
  return run;
}
void measure(gpui::App& app, Clock::time_point start) {
  app.defer([&app, start] {
    auto ready = Clock::now();
    auto idleCPU = cpu();
    app.defer(
        [start, ready, idleCPU] {
          auto elapsed = [](auto since) {
            return std::chrono::duration<double, std::milli>(Clock::now() - since).count();
          };
          auto startup = std::chrono::duration<double, std::milli>(ready - start).count();
          std::cout << "idle_ms=" << elapsed(ready) << " idle_cpu_ms=" << cpu() - idleCPU
                    << " idle_private_KiB=" << memory() << "\n";
          std::vector<HWND> windows;
          EnumThreadWindows(GetCurrentThreadId(), collect, reinterpret_cast<LPARAM>(&windows));
          if (windows.size() != 2)
            throw std::runtime_error("expected two windows");
          auto scroll = [&] {
            auto now = Clock::now();
            SendMessageW(windows.front(), WM_MOUSEWHEEL, MAKEWPARAM(0, WORD(-WHEEL_DELTA)), 0);
            SendMessageW(windows.front(), WM_PAINT, 0, 0);
            return elapsed(now);
          };
          for (int i = 0; i < workload::warmupFrames; ++i)
            scroll();
          for (int batch = 1; batch <= 3; ++batch) {
            auto before = memory();
            auto handles = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
            double begin = cpu();
            std::vector<double> samples;
            using namespace gpui::diagnostics;
            Timings worst;
            double longest = 0;
            for (int i = 0; i < workload::sampleFrames; ++i) {
              Timings frame;
              gpui::detail::ScopeExit reset{[] {
                gpui::diagnostics::recording() = nullptr;
              }};
              recording() = &frame;
              auto duration = scroll();
              samples.push_back(duration);
              if (duration > longest) {
                longest = duration;
                worst = frame;
              }
            }
            auto ms = [](Timings::Duration d) {
              return std::chrono::duration<double, std::milli>(d).count();
            };
            double cpuTime = cpu() - begin;
            std::sort(samples.begin(), samples.end());
            std::cout << "batch=" << batch << " two_windows_ms=" << startup
                      << " p50_ms=" << samples[workload::sampleP50] << " p95_ms=" << samples[workload::sampleP95]
                      << " p99_ms=" << samples[workload::sampleP99] << " cpu_ms=" << cpuTime
                      << " private_KiB=" << before << "->" << memory() << " max_ms=" << longest
                      << " assets_ms=" << ms(worst.assets) << " draw_other_ms=" << ms(worst.draw - worst.assets)
                      << " present_ms=" << ms(worst.present) << " GDI=" << handles << "->"
                      << GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS) << "\n";
          }
          for (auto h : windows)
            PostMessageW(h, WM_CLOSE, 0, 0);
        },
        gpui::Tick(GetTickCount64() + workload::idleSampleMs));
  });
}
