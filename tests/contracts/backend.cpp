#include <gpui/application.h>
#include <gpui/graphics.h>
#include <gpui/input.h>
#include <gpui/clipboard.h>
using namespace gpui;
namespace {
void require(bool condition, const char* message) {
  if (!condition)
    throw std::runtime_error(message);
}
template <class F>
void rejects(F f) {
  try {
    f();
  } catch (const std::logic_error&) {
    return;
  }
  throw std::runtime_error("operation should be rejected");
}
struct Probe final : View {
  int frames = 0, closes = 0, notifications = 0, checks = 0;
  std::shared_ptr<DesktopWindow::CloseHandler> closedHandler;
  std::shared_ptr<DesktopWindow::CloseCheck> veto;
  DesktopWindow window;
  void opened(DesktopWindow& w) override {
    window = w;
    w.set_title("Test");
    closedHandler = w.on_close([this] {
      require(!window.valid(), "invalidate before callbacks");
      ++notifications;
    });
    veto = w.on_should_close([this] {
      return ++checks > 1;
    });
    int resized = 0;
    auto observation = w.on_resize([&](WindowChange) {
      ++resized;
    });
    w.resize(220, 110);
    require(resized == 1 && w.content_size().width == 220, "resize notification");
    w.clipboard({"text", {}, {}});
    require(w.clipboard(false).text == "text", "window clipboard");
    require(w.get_title() == "Test", "title");
  }
  Scene render(float, float, Id) override {
    window.close();
    if (++frames == 1)
      window.schedule_frame();
    return {};
  }
  void event(const Event&, Id) override {}
  void closed() override { ++closes; }
};
}  // namespace
int main() {
  require(current_platform() && current_text_system(), "factories");
  require(Keystroke::parse_with_os("primary-a", "Linux").as_keystroke().ctrl, "Linux shortcut");
  auto stroke = Keystroke::parse_with_os("cmd-option-a", "macOS").as_keystroke();
  require(stroke.win && stroke.alt, "macOS shortcut");
  rejects([] {
    Keystroke::parse_with_os("cmd-a", "Windows");
  });
  require(logical_pointer({-10, 20}, 2) == Point{-5, 10}, "logical coordinates");
  rejects([] {
    logical_pointer({}, 0);
  });
  auto wheel = wheel_scroll_delta(true, -2, 3);
  require(wheel.unit == ScrollDelta::Unit::lines && wheel.delta == Point{-6, 0}, "wheel");
  unsigned char ime[] = {65, 0, 66, 0};
  require(ime_composition_text(ime, 4) == u"AB" && !ime_composition_text(ime, 3), "composition");
  const std::string ppm = "P3 1 1 255 255 0 0";
  auto image = ImageDecoder{}.decode({reinterpret_cast<const unsigned char*>(ppm.data()), ppm.size()});
  require(image && image->bgra == std::vector<unsigned char>{0, 0, 255, 255}, "red pixel");
  std::stop_source cancelled;
  cancelled.request_stop();
  require(!ImageDecoder{}.decode({}, {}, cancelled.get_token()), "cancelled decode");
  rejects([] {
    create_renderer(0, 1);
  });
  Scene scene;
  scene.nodes.push_back({1, {0, 0, 16, 16}, "", Role::button, 0xff0000, 0});
  auto caps = platform_capabilities();
#ifdef GPUI_HAS_WINDOWS
  require(caps.native_windows && caps.pixel_readback && caps.renderer == RendererBackend::d3d11,
          "Windows capabilities");
  auto surface = create_renderer(8, 8, Mode::warp);
  surface->resize(16, 16);
  auto pixels = surface->render_to_image(scene);
  require(pixels.size() == 1024 && pixels[544 + 2] > 240 && pixels[544] < 10, "WARP red pixel");
#else
  require(!caps.native_windows && !caps.pixel_readback && caps.renderer == RendererBackend::recording,
          "headless capabilities");
  auto surface = create_renderer(8, 8);
  surface->resize(16, 16);
  surface->draw(scene, 1);
  auto& recording = dynamic_cast<RecordingRenderer&>(*surface);
  require(recording.scene().nodes.at(0).id == 1, "recorded scene");
  surface->trim();
  require(recording.scene().nodes.empty(), "trim");
  rejects([&] {
    surface->render_to_image(scene);
  });
  rejects([] {
    create_renderer(1, 1, Mode::warp);
  });
  auto host = current_platform();
  rejects([&] {
    host->quit();
  });
  rejects([&] {
    host->initial_windowing(WindowingMode::visible);
  });
  App first, second;
  first.write_clipboard(ClipboardKind::standard, ClipboardItem::new_string("private"));
  auto copy = first.read_clipboard_async(ClipboardKind::standard).get();
  require(copy && copy->text() == "private" && !second.read_clipboard(ClipboardKind::standard), "clipboard isolation");
  auto view = std::make_shared<Probe>();
  require(application().with_platform(host).run({view}) == 0 && view->frames == 2 && view->closes == 1 &&
              !view->window.valid(),
          "recording lifecycle");
  require(view->checks == 2 && view->notifications == 1, "close veto and delivery");
  rejects([&] {
    view->window.get_title();
  });
#endif
}
