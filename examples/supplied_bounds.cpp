#include <gpui/layout.h>
// An external layout engine supplies parent-relative logical rectangles.
int main() {
  gpui::Layout root;
  root.bounds = {0, 0, 160, 80};
  auto& button = root.children.emplace_back();
  button.element = gpui::Element{1, {}, "Save"};
  button.bounds = {8, 12, 96, 32};
  button.ascent = 20;
  auto scene = std::move(root).compose_bounds(160, 80);
  return scene.hit(20, 20) == 1 ? 0 : 1;
}
