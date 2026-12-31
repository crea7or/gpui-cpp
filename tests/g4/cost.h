#pragma once
#include <gpui/layout_cache.h>
namespace g4_cost {
using namespace gpui;
inline Scene tree(unsigned items, unsigned depth) {
  constexpr float nodeWidth = 40;
  Scene scene;
  scene.nodes.reserve(items * (depth + 2));
  Id id = 0;
  for (unsigned i = 0; i < items; ++i) {
    Id parent = 0;
    for (unsigned d = 0; d < depth + 2; ++d) {
      Element e{};
      e.id = ++id;
      e.parent = parent;
      e.bounds = {float(d), float(i), nodeWidth, 1};
      parent = id;
      scene.add(std::move(e));
    }
  }
  scene.prepare();
  return scene;
}
}  // namespace g4_cost