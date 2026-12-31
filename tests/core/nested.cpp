#include <gpui/layout.h>

#include <cmath>
#include <fstream>
#include <iostream>
#include <span>
using namespace gpui;

namespace {
// Two ten-pixel lines, a four-pixel gap and two pixels of padding on
// each side leave 60 pixels of vertical space in an 88-pixel container.
bool wrapped_lines() {
  Layout box;
  box.display = Display::row;
  box.wrap = true;
  box.padding = 2;
  box.gap = 4;
  box.minimumHeight = 88;
  box.children.resize(2);
  for (auto& item : box.children)
    item.style = {30, 10};
  auto check = [&](Align content, float first, float second, float height) {
    box.alignContent = content;
    box.compute(44);
    return box.children[0].bounds == Rect{2, first, 30, height} &&
           box.children[1].bounds == Rect{2, second, 30, height};
  };
  if (!check(Align::start, 2, 16, 10) || !check(Align::end, 62, 76, 10) || !check(Align::center, 32, 46, 10) ||
      !check(Align::spaceBetween, 2, 76, 10) || !check(Align::spaceAround, 17, 61, 10) ||
      !check(Align::spaceEvenly, 22, 56, 10))
    return false;
  box.align = Align::stretch;
  if (!check(Align::stretch, 2, 46, 40))
    return false;
  box.children[0].selfAlign = Align::center;
  box.children[1].selfAlign = Align::end;
  return check(Align::stretch, 17, 76, 10);
}
}  // namespace

int main(int argc, char** argv) {
  const std::span args(argv, static_cast<size_t>(argc));
  if (argc != 2)
    return 1;
  std::ifstream input(args[1]);
  Layout root;
  root.display = Display::grid;
  root.columns = 2;
  root.padding = 4;
  root.children.resize(2);
  root.children[1].style.height = 20;
  auto& block = root.children[0];
  block.display = Display::block;
  block.children.resize(1);
  auto& row = block.children[0];
  row.display = Display::row;
  row.children.resize(2);
  row.children[0].style = {16, 10};
  row.children[1].style.grow = 1;
  float width{}, chars{}, scale{};
  int count = 0;
  row.children[1].measure = [&](float available) {
    float lines = std::ceil(chars / std::max(1.f, std::floor(available / (8 * scale))));
    return Metrics{12 * scale * lines, 9 * scale};
  };
  while (count < 36) {
    if (!(input >> width >> chars >> scale))
      return 3;
    root.compute(width);
    count++;
    for (auto* node : {&root, &block, &row, &row.children[0], &row.children[1], &root.children[1]}) {
      auto b = node->bounds;
      for (float v : {b.x, b.y, b.w, b.h}) {
        float expected{};
        if (!(input >> expected) || !std::isfinite(v) || !std::isfinite(expected) || std::abs(expected - v) > .001f) {
          std::cerr << "fixture " << count << " expected " << expected << " got " << v << "\n";
          return 2;
        }
      }
    }
  }
  if (!(input >> std::ws).eof())
    return 3;
  row.baseline = true;
  scale = 2;
  chars = 7;
  row.compute(200);
  if (row.children[0].bounds.y != 8 || row.ascent != 18)
    return 4;
  if (!wrapped_lines()) {
    std::cerr << "wrapped line alignment or item height mismatch\n";
    return 5;
  }
  std::cout << count << " nested Taffy layouts passed\n";
}
