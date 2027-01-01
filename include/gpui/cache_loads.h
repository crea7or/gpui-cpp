#pragma once
#include <cstddef>
#include <stdexcept>
namespace gpui::detail {
// A user loader can call the same cache before the original miss is published.
// Only probe the key again if another load actually completed in between.
class CacheLoads {
  std::size_t completed = 0;

 public:
  template <class Load, class Contains>
  auto load(Load&& make, Contains&& contains) {
    const auto before = completed;
    auto value = make();
    if (completed != before && contains())
      throw std::logic_error("recursive cache insertion");
    ++completed;
    return value;
  }
};
}  // namespace gpui::detail
