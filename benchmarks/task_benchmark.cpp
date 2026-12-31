#include <span>

#include "../examples/task_view.h"
#include "../src/timing.h"

using namespace task_example;
using namespace gpui;
using diagnostics::comparisonHeight;
using diagnostics::comparisonWidth;

void measure(App&, std::chrono::steady_clock::time_point);
std::shared_ptr<void> measure_visible(App&, std::chrono::steady_clock::time_point, bool, int&);
#ifdef GPUI_Q01
#include "performance/q01/behaviors.h"
static int compare_scroll() {
  App app;
  Entity<Model> shared(app, {});
  Tasks first(app, shared), second(app, shared);
  auto draw = comparison_window(first), other = comparison_window(second);
  draw();
  other();
  std::vector<double> samples;
  uint64_t checksum = 0;
  using Clock = std::chrono::steady_clock;

  constexpr int warmup = 30, measured = 900;
  constexpr int p95Index = measured * 95 / 100 - 1;
  constexpr int p99Index = measured * 99 / 100 - 1;
  constexpr unsigned scanTop = 164, scanColumn = 600, rowBlue = 0x3c;
  constexpr unsigned hashFactor = 31;
  constexpr uint64_t referenceSignature = 9689056168046628128ULL;
  for (int i = 1; i <= warmup + measured; ++i) {
    const auto begin = Clock::now();
    first.event({Kind::wheel, 0, -1}, 0);
    auto pixels = draw();
    auto elapsed = std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
    if (i > warmup)
      samples.push_back(elapsed);
    if (first.list.scroll != static_cast<float>(i) * taskScene::wheelStep ||
        pixels.size() != comparisonWidth * comparisonHeight * 4)
      throw std::runtime_error("bad scroll frame");
    for (unsigned y = scanTop; y < comparisonHeight; ++y)
      checksum = checksum * hashFactor + unsigned(pixels[(y * comparisonWidth + scanColumn) * 4] == rowBlue);
  }
  if (checksum != referenceSignature)
    throw std::runtime_error("reference row coverage mismatch");
  std::sort(samples.begin(), samples.end());
  std::cout << "rows=" << checksum << " p50=" << samples[measured / 2 - 1] << " p95=" << samples[p95Index]
            << " p99=" << samples[p99Index] << " max=" << samples.back() << "\n";
  return 0;
}
#endif
int main(int argc, char** argv) {
  const std::span<char* const> arguments(argv, static_cast<size_t>(argc));
  auto start = std::chrono::steady_clock::now();
  try {
#ifdef GPUI_Q01
    if (argc == 2 && std::string_view(arguments[1]) == "--reference-scroll")
      return compare_scroll();
    if (argc == 2 && std::string_view(arguments[1]) == "--reference-dashboard")
      return comparisons::run(true);
    if (argc == 2 && std::string_view(arguments[1]) == "--reference-split")
      return comparisons::run(false);
#endif
    Mode mode = Mode::automatic;
    bool logTrial = false, qualify = false, benchmark = false;
    bool visible = false, foreground = false;
    for (int i = 1; i < argc; i++) {
      std::string_view arg = arguments[i];
      if (arg == "--warp")
        mode = Mode::warp;
      else if (arg == "--hardware")
        mode = Mode::hardware;
      else if (arg == "--measure")
        benchmark = true;
      else if (arg == "--measure-visible")
        visible = true;
      else if (arg == "--measure-foreground")
        foreground = visible = true;
      else if (arg == "--qualify")
        qualify = foreground = visible = true;
      else if (arg == "--log-trial")
        logTrial = true;
      else
        return 2;
    }
    if (benchmark == visible || (qualify && mode == Mode::automatic))
      return 2;
    if (logTrial) {
      if (!qualify)
        return 2;
      FILE* stream = nullptr;
      if (freopen_s(&stream, mode == Mode::warp ? "paired-warp.txt" : "paired-hardware.txt", "w", stdout) ||
          freopen_s(&stream, mode == Mode::warp ? "paired-warp.err" : "paired-hardware.err", "w", stderr))
        return 1;
      std::cout.clear();
      std::cerr.clear();
    }
    int outcome = 0;
    for (int trial = 0; trial < (qualify ? 2 : 1); ++trial) {
      if (trial)
        start = std::chrono::steady_clock::now();
      App app;
      Entity<Model> model(app, {});
      if (benchmark)
        measure(app, start);
      int measurement = 1;
      std::shared_ptr<void> session;
      if (visible)
        session = measure_visible(app, start, foreground, measurement);
      auto [a, b] = make_views(app, model);
      int result = windows(false, benchmark)->run(app, {a, b}, mode);
      if (visible && !result) {
        if (measurement != 0 && measurement != diagnostics::focusLostExit)
          return measurement;
        if (measurement)
          outcome = measurement;
        continue;
      }
      return result;
    }
    return outcome;
  } catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
  }
}
