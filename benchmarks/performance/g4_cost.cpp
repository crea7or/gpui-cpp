#include <chrono>
#include <iostream>
#include <numeric>

#include "cost.h"
using namespace g4_cost;
using Clock = std::chrono::steady_clock;
template <class F>
double measure(F body) {
  auto start = Clock::now();
  body();
  return std::chrono::duration<double, std::nano>(Clock::now() - start).count();
}
int main() {
  constexpr int warmups = 5, iterations = 40;
  constexpr double nanosecondsPerMs = 1e6;
  for (auto [items, depth] : {std::pair{500u, 4u}, {500u, 12u}, {2000u, 12u}}) {
    std::vector<double> samples;
    for (int n = -warmups; n < iterations; ++n) {
      double elapsed = measure([&] {
        auto s = tree(items, depth);
        if (s.nodes.size() != items * (depth + 2))
          throw std::logic_error("tree size");
      });
      if (n >= 0)
        samples.push_back(elapsed);
    }
    std::sort(samples.begin(), samples.end());
    std::cout << "T0119 scene " << items << " x " << depth
              << " median_ms=" << samples[iterations / 2] / nanosecondsPerMs
              << " ns_per_element=" << samples[iterations / 2] / (items * (depth + 2)) << '\n';
  }
  constexpr size_t pathLength = 12;
  constexpr int firstId = 7;
  std::vector<Id> ids(pathLength);
  std::iota(ids.begin(), ids.end(), firstId);
  ElementPath path(ids);
  constexpr int count = 1000000;
  // Read through volatile pointers to prevent invariant loop hoisting.
  auto* volatile input = &ids;
  auto* volatile key = &path;
  size_t sum = 0;
  auto run = [&](auto hash) {
    return measure([&] {
             for (int i = 0; i < count; ++i)
               sum += hash();
           }) /
           count;
  };
  auto walk = run([&] {
    return ElementPath::hash_parts(*input);
  });
  auto cached = run([&] {
    return ElementPath::Hash{}(*key);
  });
  auto build = run([&] {
    return ElementPath::Hash{}(ElementPath(*input));
  });
  std::cout << "T0120 walk_ns=" << walk << " cached_ns=" << cached << " build_ns=" << build << " checksum=" << sum
            << '\n';
  return sum == 3ull * count * ElementPath::hash_parts(ids) ? 0 : 1;
}