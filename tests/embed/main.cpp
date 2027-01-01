#include <gpui/ui.h>
int main() {
  gpui::Scene scene;
  scene.add({1, {0, 0, 20, 20}, "ok"});
  return scene.hit(1, 1) != 1;
}
