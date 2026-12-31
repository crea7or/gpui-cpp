// Isolated Release probe. Global allocation instrumentation belongs only here.
#define NOMINMAX
#include <windows.h>

// The following Windows SDK headers depend on windows.h.
#include <gpui/interaction.h>
#include <gpui/layout.h>
#include <gpui/text.h>
#include <psapi.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <numeric>
#include "allocations.h"
using namespace gpui;
template <class F>
void time_batch(const char* name, int loops, F body) {
  using Clock = std::chrono::steady_clock;
  std::array<double, 21> samples{};
  Counts c;
  uint64_t sum = 0;
  for (int i = -4; i < int(samples.size()); ++i) {
    const auto t = Clock::now();
    if (i == 0)
      counter = &c;
    for (int j = 0; j < loops; ++j)
      sum += body(j);
    counter = nullptr;
    if (i >= 0)
      samples[i] = std::chrono::duration<double, std::micro>(Clock::now() - t).count();
  }
  std::sort(samples.begin(), samples.end());
  std::printf("%s %.4f %.4f %zu %zu %llu\n", name, samples[10], samples[19], c.calls, c.bytes, sum);
}
int main() {
  for (int n : {6, 70}) {
    Layout row;
    row.display = Display::row;
    row.wrap = true;
    row.children.resize(n);
    for (auto& c : row.children)
      c.style = {30, 20, 1, 1, 10};
    time_batch(n == 6 ? "flex6" : "flex70", n == 6 ? 1500 : 180, [&](int j) {
      row.compute(208.f + float(j % 8));
      auto r = row.children.back().bounds;
      return uint64_t(r.y * 100 + r.x + r.w);
    });
    std::vector<Style> items(n, Style{30, 20, 1, 1, 10});
    time_batch(n == 6 ? "flat6" : "flat70", 1000, [&](int j) {
      auto r = layout(210.f + float(j % 8), Flow::row, items);
      return uint64_t(r.back().x * 100 + r.back().w);
    });
  }
  for (int n : {1, 6, 48}) {
    Keymap map;
    for (int i = 0; i < n; ++i)
      map.bind("Editor", {{'B'}}, i + 1);
    time_batch(n == 1   ? "input1"
               : n == 6 ? "input6"
                        : "input48",
               2000,
               [&](int) {
                 auto result = map.press("Editor", {'B'}, {});
                 if (result != Id(n))
                   throw std::logic_error("wrong action");
                 return *result;
               });
  }
  ListViewport v;
  v.uniform(5000, 20, 600);
  v.overflowX = true;
  const Rect viewport{0, 0, 400, 600};
  auto measure = [](Id key, float) {
    return Rect{0, 0, float(400 + key % 999), 20};
  };
  v.arrange(viewport, measure, true);
  time_batch("list5000", 240, [&](int j) {
    v.scroll_to(float(j * 20), 600);
    auto items = v.arrange(viewport, measure, false, 3);
    if (items.front().bounds.w != 1398)
      throw std::logic_error("cached width");
    return uint64_t(items.back().key + items.size());
  });
  auto text = windows_text();
  std::vector<std::string> keys;
  for (int i = 0; i < 512; ++i)
    keys.push_back("label for cached value " + std::to_string(i));
  time_batch("dwrite", 4096, [&](int j) {
    return text->shape(keys[j % 512], 300, false)->stops().size();
  });
  PROCESS_MEMORY_COUNTERS_EX pm{};
  if (!GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pm), sizeof pm))
    return 2;
  std::printf("memory %zu %zu\n", pm.PrivateUsage, pm.PeakWorkingSetSize);
}
