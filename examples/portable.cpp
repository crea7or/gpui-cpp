#include <gpui/application.h>
struct Welcome final : gpui::View {
  gpui::Scene render(float w, float h, gpui::Id) override {
    gpui::Scene scene;
    scene.nodes.push_back({1, {0, 0, w, h}, "Hello from GPUI"});
    return scene;
  }
  void event(const gpui::Event&, gpui::Id) override {}
};
int main() {
  return gpui::application().run({std::make_shared<Welcome>()});
}
