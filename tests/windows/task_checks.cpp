#include <span>

#include "../../examples/task_view.h"
#include "../../src/timing.h"

using namespace task_example;
using namespace gpui;
using diagnostics::comparisonHeight;
using diagnostics::comparisonWidth;

// Independent smoke-test limits for the 10,000-row workload.
inline constexpr Id expectedLastId = 10002;
inline constexpr size_t visibleLimit = 20;
inline constexpr float minScrollRange = 400000;

void stress(App&, bool, bool, std::function<void()>);
static void check_views() {
  App app;
  Entity<Model> shared(app, {});
  Tasks first(app, shared), second(app, shared);
  auto verify = [](bool valid) {
    if (!valid)
      throw std::runtime_error("task view state");
  };
  auto initial = first.render(comparisonWidth, comparisonHeight, 0);
  verify(initial.nodes.size() < visibleLimit && initial.vertical && initial.vertical->limit() > minScrollRange);
  second.render(comparisonWidth, comparisonHeight, 0);
  first.event({Kind::scroll_to, 0, initial.vertical->limit()}, 0);
  auto bottom = first.render(comparisonWidth, comparisonHeight, 0);
  verify(bottom.nodes.back().id == expectedLastId && bottom.nodes.size() < visibleLimit);
  first.event({Kind::activate}, expectedLastId);
  auto other = second.render(comparisonWidth, comparisonHeight, 0);
  verify(other.nodes[3].id == 3 && other.vertical->position == 0);
  second.event({Kind::last_row}, 0);
  other = second.render(comparisonWidth, comparisonHeight, 0);
  verify(other.nodes.back().id == expectedLastId && other.nodes.back().color == 0x006d65u);
  for (float scale : {1.f, 1.25f, 1.5f, 2.f}) {
    unsigned w = unsigned(comparisonWidth * scale), h = unsigned(comparisonHeight * scale);
    auto gpu = render_bgra(other, w, h, scale, Mode::hardware);
    auto warp = render_bgra(other, w, h, scale, Mode::warp);
    verify(gpu.size() == size_t(w) * h * 4 && gpu.size() == warp.size());
    int peak = 0;
    for (size_t i = 0; i < gpu.size(); ++i)
      peak = std::max(peak, std::abs(int(gpu[i]) - int(warp[i])));
    std::cout << "Task frame " << scale << "x max channel delta " << peak << "\n";
    verify(peak <= 1);
    auto row = other.nodes.back().bounds;
    auto physical = unsigned((row.y + row.h / 2) * scale);
    verify(other.hit(100, static_cast<float>(physical) / scale) == expectedLastId);
  }
  first.event({Kind::replace_text, 0, 0, "Task 9999"}, 2);
  verify(first.render(comparisonWidth, comparisonHeight, 2).nodes.size() == 4 && second.query.empty());
  first.event({Kind::refresh}, 0);
  first.refresh.wait();
  first.closed();
  second.event({Kind::refresh}, 0);
  second.refresh.wait();
  app.pump();
  shared.read(app, [&](auto& state) {
    verify(state.revision == 1 && state.selected == expectedLastId);
  });
  verify(second.render(comparisonWidth, comparisonHeight, 0).nodes.back().id == expectedLastId);
  std::cout << "Two views, 10000-row navigation and close during refresh passed\n";
}

int main(int argc, char** argv) {
  const std::span<char* const> arguments(argv, static_cast<size_t>(argc));
  try {
    if (argc == 2 && std::string_view(arguments[1]) == "--check-views") {
      check_views();
      return 0;
    }
    Mode mode = Mode::automatic;
    bool reverse = false, check = false, smoke = false;
    bool exercise = false, longRun = false;
    const char* reference = nullptr;
    for (int i = 1; i < argc; i++) {
      std::string_view arg = arguments[i];
      if (arg == "--compare" && i + 1 < argc) {
        reference = arguments[++i];
        check = true;
      } else if (arg == "--warp")
        mode = Mode::warp;
      else if (arg == "--hardware")
        mode = Mode::hardware;
      else if (arg == "--check")
        check = true;
      else if (arg == "--reverse-tab")
        reverse = true;
      else if (arg == "--exercise" || arg == "--stress") {
        exercise = true;
        longRun = arg == "--stress";
      } else if (arg == "--smoke")
        smoke = true;
      else
        return 2;
    }
    if (reverse && (!exercise || check || smoke))
      return 2;
    if (check) {
      render_check(mode, reference);
      return 0;
    }
    App app;
    Entity<Model> model(app, {});
    auto [a, b] = make_views(app, model);
    if (exercise)
      stress(app, longRun, reverse, [&] {
        model.read(app, [&](const Model& state) {
          std::cout << "initial activation count=" << state.count << " selected=" << state.selected << "\n";
          if (reverse ? (state.count != 0 || state.selected < 3) : (state.count != 1 || state.selected != 0))
            throw std::runtime_error("unexpected activation before scrolling");
        });
      });
    diagnostics::Stress probe;
    gpui::detail::ScopeExit clear{[] {
      diagnostics::stress() = nullptr;
    }};
    if (exercise) {
      probe.rejectSecondRecovery = mode == Mode::automatic;
      diagnostics::stress() = &probe;
    }
    int result = windows(smoke, exercise)->run(app, {a, b}, mode);
    if (exercise) {
      std::cout << "frames=" << probe.frames << " uploads=" << probe.uploads << " injected=" << probe.injected
                << " recovered=" << probe.recovered << " peak_labels=" << probe.labels
                << " peak_sprite_bytes=" << probe.spriteBytes << " peak_upload_bytes=" << probe.uploadBytes << "\n";
      if (probe.rejectSecondRecovery && !probe.finalWarp)
        throw std::runtime_error("hardware retry did not fall back to WARP");
      if (probe.injected < 2 || probe.recovered != probe.injected)
        throw std::runtime_error("incomplete recovery exercise");
      a->refresh.wait();
      b->refresh.wait();
      app.pump();
      model.read(app, [&](const Model& state) {
        if (reverse)
          std::cout << "reverse close: closed=" << a->isClosed << "," << b->isClosed << " revision=" << state.revision
                    << " count=" << state.count << " selected=" << state.selected << "\n";
        if (!a->isClosed || !b->isClosed || state.revision != 0 || state.count != (reverse ? 0 : 1) ||
            state.selected != expectedLastId)
          throw std::runtime_error("two-window close state: closed=" + std::to_string(a->isClosed) + "," +
                                   std::to_string(b->isClosed) + " revision=" + std::to_string(state.revision) +
                                   " count=" + std::to_string(state.count) +
                                   " selected=" + std::to_string(state.selected));
      });
    }
    return result;
  } catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
  }
}
