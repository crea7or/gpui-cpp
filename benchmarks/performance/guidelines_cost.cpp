#include <gpui/interaction.h>
#include <gpui/session.h>
#include <gpui/text.h>

#include <iostream>
#include <numeric>
using namespace gpui;
using Clock = std::chrono::steady_clock;
void ensure(bool condition) {
  if (!condition)
    throw std::runtime_error("benchmark invariant");
}
template <class F>
void measure(const char* name, F fn) {
  std::vector<double> times;
  uint64_t checksum = 0;
  constexpr int warmup = 5, batches = 30;
  for (int i = -warmup; i < batches; ++i) {
    auto start = Clock::now();
    checksum += fn();
    double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    if (i >= 0)
      times.push_back(ms);
  }
  std::sort(times.begin(), times.end());
  std::cout << name << " " << times[batches / 2] << " " << times.back() << " " << checksum << std::endl;
}
int main() {
  constexpr int deliveryCount = 100000, cycleCount = 10000;
  constexpr int tweenSamples = 1000000, priorities = 4;
  constexpr int maxProducers = 4, replaceEvery = 10;
  for (int count : {1, maxProducers}) {
    measure(count == 1 ? "queue1" : "queue4", [=] {
      PriorityChannel<int> q;
      std::vector<std::jthread> producers;
      for (int j = 0; j < count; ++j)
        producers.emplace_back([&, j] {
          for (int i = j; i < deliveryCount; i += count)
            q.send(i, (i / count) % priorities);
        });
      std::vector<bool> seen(deliveryCount);
      std::array<std::array<int, priorities>, maxProducers> last{};
      for (int i = 0; i < deliveryCount; i++) {
        int id = q.receive().value();
        auto& prev = last.at(id % count).at((id / count) % priorities);
        ensure(!seen.at(id) && id + 1 > prev);
        prev = id + 1;
        seen[id] = true;
      }
      return deliveryCount;
    });
    measure(count == 1 ? "dialog1" : "dialog4", [=] {
      DialogOwner owner;
      int n = 0;
      std::vector<std::jthread> callers;
      for (int j = 0; j < count; ++j)
        callers.emplace_back([&, j] {
          auto r = owner.request();
          for (int i = j; i < cycleCount; i += count)
            r.run([&](auto&) {
              ++n;
            });
        });
      callers.clear();
      ensure(n == cycleCount);
      return n;
    });
  }
  measure("wake", [] {
    App a;
    int n = 0;
    for (int i = 0; i < deliveryCount; ++i) {
      if (i % replaceEvery == 0)
        a.set_waker([&] {
          ++n;
        });
      a.defer([] {});
      a.pump();
    }
    ensure(n == deliveryCount);
    return n;
  });
  measure("entity", [] {
    App a;
    int n = 0;
    for (int i = 0; i < cycleCount; ++i) {
      Entity<int> e(a, i);
      auto sub = e.observe(a, [&] {
        ++n;
      });
      e.notify(a);
      a.pump();
    }
    ensure(n == cycleCount && a.live_snapshot().empty());
    return n;
  });
  measure("tween", [] {
    constexpr int target = 100, durationMs = 1000, phases = 5;
    constexpr double increment = 0.25;
    Tween t{0, target, Tick(durationMs)};
    uint64_t sum = 0;
    for (int i = 0; i < tweenSamples; ++i)
      sum += uint64_t(std::round(t.sample(Tick(i % (durationMs + 1))) * (1 + increment * (i % phases))));
    return sum;
  });
  auto system = windows_text();
  measure("shape", [&] {
    uint64_t n = 0;
    constexpr int passes = 40, lineWidth = 200;
    for (int i = 0; i < passes; ++i)
      for (auto s : {"English", "日本語", "بَ", "😀"})
        n += system->shape(s, lineWidth, false)->stops().size();
    return n;
  });
  const std::string label = "Repeated label";
  measure("repeat-label", [&] {
    uint64_t stops = 0;
    for (int i = 0; i < 10000; ++i)
      stops += system->shape(label, 200, false)->stops().size();
    ensure(stops == 10000 * (label.size() + 1));
    return stops;
  });
  measure("icon-set", [] {
    uint64_t total = 0;
    for (int pass = 0; pass < 10; ++pass)
      for (int width = 1; width <= 8; ++width) {
        auto source = R"(<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16"><rect width=")" +
                      std::to_string(width) + R"(" height="16" fill="red"/></svg>)";
        auto image = rasterize_svg(source, 16, 16);
        ensure(image->bgra[4 * (width - 1) + 2] == 255 && image->bgra[4 * width + 3] == 0);
        total += image->bgra.size();
      }
    return total;
  });
  measure("svg", [] {
    constexpr int iconSize = 16;
    auto image = rasterize_svg(
        R"(<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16"><rect width="16" height="16" fill="red"/></svg>)",
        iconSize,
        iconSize);
    ensure(image->bgra[2] == 255);
    return image->bgra.size();
  });
}
