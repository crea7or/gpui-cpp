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
  App app;
  Entity<int> value(app, 1);
  measure("unobserved", [&] {
    for (int i = 0; i < 100000; ++i)
      value.notify(app);
    ensure(app.idle());
    return 100000;
  });
  int n = 0;
  auto token = value.observe(app, [&] {
    ++n;
  });
  measure("one_observer", [&] {
    n = 0;
    for (int i = 0; i < 10000; ++i) {
      value.notify(app);
      app.pump();
    }
    ensure(n == 10000);
    return n;
  });
  Keymap keys;
  for (int i = 0; i < 512; ++i)
    keys.bind("Pane" + std::to_string(i), {{'A'}}, Id(i + 1));
  keys.bind("Editor", {{'B'}}, 513);
  measure("key_press", [&] {
    int sum = 0;
    for (int i = 0; i < 3000; ++i)
      sum += int(keys.press("Editor", {'B'}, {}).value_or(0));
    ensure(sum == 3000 * 513);
    return sum;
  });
}
