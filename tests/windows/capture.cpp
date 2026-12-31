#include <gpui/capture.h>
#include <gpui/d3d11_renderer.h>
#include <gpui/text.h>
#include "../../src/timing.h"
using namespace gpui;
namespace desktop_case {
inline constexpr auto second_row_y = 40.f;
inline constexpr auto radius = 4.f;
inline constexpr auto atlas_height = 80;
inline constexpr auto row_height = 40;
inline constexpr auto pixel_threshold = 80;
inline constexpr auto min_pixels = 10;
inline constexpr auto green = 0x00ff00;
inline constexpr auto long_label_length = 300;
inline constexpr auto blue = 0x0000ff;
inline constexpr auto red = 0xff0000;
inline constexpr auto wrap_width = 154;
inline constexpr auto atlas_width = 160;
}  // namespace desktop_case
void check(bool result, const char* message) {
  if (!result)
    throw std::runtime_error(message);
}
int atlas_test(Mode mode) {
  struct Labels final : View {
    std::string text = "Shared label";
    unsigned ink = 0xff0000;
    float width = 160;
    bool colored = false, rounded = false, placeholder = false;
    std::string title() const override { return "Atlas"; }
    void event(const Event&, Id) override {}
    Scene render(float, float, Id) override {
      Scene scene;
      // Rounded corners expose the backdrop. Keep it black for channel checks.
      scene.add(Element{3, {0, 0, desktop_case::atlas_width, desktop_case::atlas_height}, "", Role::group, 0, 0});
      for (Id id : {1, 2}) {
        Element e{id,
                  {0, id == 1 ? 0.f : desktop_case::second_row_y, width, desktop_case::row_height},
                  text,
                  Role::group,
                  0,
                  rounded ? desktop_case::radius : 0.f};
        e.foreground = id == 1 ? ink : desktop_case::blue;
        if (colored) {
          TextRun run{0, text.size()};
          run.color = desktop_case::green;
          e.runs.push_back(run);
        }
        if (placeholder) {
          e.role = Role::edit;
          e.accessibleName = std::exchange(e.text, {});
        }
        scene.add(std::move(e));
      }
      return scene;
    }
  } view;
  NativeCapture draw(desktop_case::atlas_width, desktop_case::atlas_height, mode);
  std::vector<unsigned char> pixels;
  auto capture = [&](unsigned expected) {
    diagnostics::Timings stats;
    auto& slot = diagnostics::recording();
    struct Restore {
      explicit Restore(diagnostics::Timings* t) : previous(t) {}
      Restore(const Restore&) = delete;
      Restore& operator=(const Restore&) = delete;
      Restore(Restore&&) = delete;
      Restore& operator=(Restore&&) = delete;

      diagnostics::Timings* previous;
      ~Restore() { diagnostics::recording() = previous; }
    } restore{std::exchange(slot, &stats)};
    draw.draw(view, pixels);
    check(stats.textLayouts == expected, "unexpected atlas misses");
  };
  auto verify = [&](int top, int bottom) {
    for (int row = 0; row < 2; ++row) {
      int channel = row ? bottom : top;
      unsigned lit = 0;
      for (int i = row * desktop_case::atlas_width * desktop_case::row_height * 4;
           i < (row + 1) * desktop_case::atlas_width * desktop_case::row_height * 4;
           i += 4) {
        if (pixels[i + channel] > desktop_case::pixel_threshold)
          ++lit;
        check(!pixels[i + (channel + 1) % 3] && !pixels[i + (channel + 2) % 3], "unexpected text tint");
      }
      check(lit > desktop_case::min_pixels, "missing label");
    }
  };
  capture(1);
  verify(0, 2);
  const auto initial = pixels;
  view.ink = desktop_case::green;
  capture(0);
  verify(1, 2);
  view.rounded = true;
  capture(0);
  verify(1, 2);
  view.rounded = false;
  view.ink = desktop_case::red;
  view.placeholder = true;
  capture(0);
  verify(0, 2);
  view.placeholder = false;
  view.colored = true;
  capture(2);
  verify(1, 1);
  view.colored = false;
  view.text = "Mixed \xf0\x9f\x98\x80";
  capture(1);
  capture(0);
  view.text.assign(desktop_case::long_label_length, 'X');
  capture(2);
  capture(0);
  view.text = "Identical";
  view.ink = desktop_case::blue;
  capture(1);
  verify(2, 2);
  view.ink = desktop_case::red;
  view.text = "Shared label";
  view.width = desktop_case::wrap_width;
  capture(1);
  view.width = desktop_case::atlas_width;
  capture(0);
  check(initial == pixels, "stale atlas content");
  draw.resize(desktop_case::atlas_width + 7, desktop_case::atlas_height + 1);
  capture(0);
  check(pixels.size() == size_t(desktop_case::atlas_width + 7) * (desktop_case::atlas_height + 1) * 4,
        "capture resize");
  draw.resize(desktop_case::atlas_width, desktop_case::atlas_height);
  capture(0);
  check(initial == pixels, "reused tiles after resize");
  return 0;
}
// Explicit zero-width edges select the general shader while preserving
// geometry. Compare complete frames across state changes and atlas pages.
void compare_batches() {
  D3D11Session session(Mode::hardware);
  auto renderer = session.create_renderer(347, 237);
  Scene scene;
  for (Id i = 0; i < 150; ++i) {
    Element e{i + 1,
              {float(i % 15) * 21 + .25f, float(i / 15) * 21, 25, 23},
              "",
              Role::label,
              i % 2 ? 0xff3050u : 0x2080ffu,
              float(i % 6)};
    e.fillOpacity = .75f;
    e.opacity = .875f;
    scene.add(std::move(e));
  }
  for (Id i = 0; i < 72; ++i) {
    Element e{200 + i,
              {float(i % 3) * 105, float(i % 7) * 30, 130, 38},
              "changing " + std::to_string(i),
              Role::label,
              0x408030,
              0};
    if (i % 9 == 1)
      e.clip = Rect{20, 20, 290, 180};
    if (i % 11 == 4)
      e.gradient = 0xf02030;
    scene.add(std::move(e));
  }
  auto compare = [&] {
    auto reference = scene;
    for (auto& node : reference.nodes)
      node.borderWidths = Edges{};
    auto expected = renderer->render_to_image(reference);
    auto actual = renderer->render_to_image(scene);
    check(actual == expected, "hardware batch order, clip, opacity or tile");
  };
  compare();
  std::reverse(scene.nodes.begin(), scene.nodes.end());
  compare();
  renderer->resize(301, 181);
  compare();
}
int main(int argc, char** argv) {
  auto mode = argc == 2 && std::string_view(argv[1]) == "hardware" ? Mode::hardware : Mode::warp;
  struct Probe : View {
    bool fail = false;
    Scene render(float w, float h, Id) override {
      if (fail)
        throw std::runtime_error("render");
      Scene s;
      s.add({7, {0, 0, w, h}, "", Role::button, 0xff0000, 0});
      s.focus_on_commit(7);
      return s;
    }
    void event(const Event&, Id) override {}
  } view;
  NativeCapture capture(37, 19, mode);
  std::vector<unsigned char> bytes;
  capture.draw(view, bytes);
  check(bytes.size() == 37 * 19 * 4 && bytes[0] == 255 && bytes[2] == 0 && bytes.back() == 255, "capture format");
  capture.resize(55, 23);
  view.fail = true;
  try {
    capture.draw(view, bytes);
  } catch (const std::runtime_error&) {
    view.fail = false;
  }
  check(!view.fail && capture.frame().window.focus == 7 && capture.frame().window.scene.hit(1, 1) == 7,
        "failed draw routing");
  capture.draw(view, bytes, 2);
  check(bytes.size() == 55 * 23 * 4 && capture.frame().window.scene.nodes.at(0).bounds.w == 27.5f, "scale");
  auto system = windows_text();
  std::string value = "A B";
  std::vector<TextRun> runs{{1, 2}};
  runs[0].object = InlineMetrics{22, 21, 16};
  auto shaped = system->shape_styled({value, 100, true, 15, false, runs});
  check(shaped->selection(1, 2).at(0).w >= 21 && shaped->baseline() >= 16, "inline measurement");
  shaped->runs();
  if (mode == Mode::hardware)
    compare_batches();
  return atlas_test(mode);
}
