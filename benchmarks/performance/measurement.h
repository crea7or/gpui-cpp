#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>
namespace benchmark {
using Clock = std::chrono::steady_clock;
inline void ensure(bool condition) {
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
}  // namespace benchmark
