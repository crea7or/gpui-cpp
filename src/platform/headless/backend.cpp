#include <gpui/platform.h>
#include <gpui/frame.h>
#include <gpui/clipboard.h>
#include "../common/window_state.h"
#include <deque>
namespace gpui {
namespace {
struct PrivateClipboard {
  explicit PrivateClipboard(App&) {}
  std::shared_ptr<ClipboardData> value = std::make_shared<ClipboardData>();
};
void check_kind(ClipboardKind kind) {
  if (kind != ClipboardKind::standard)
    throw std::invalid_argument("clipboard kind");
}
}  // namespace
std::optional<ClipboardItem> App::read_clipboard(ClipboardKind kind) {
  check_kind(kind);
  return ClipboardItem::from_native(*service<PrivateClipboard>().value);
}
std::future<std::optional<ClipboardItem>> App::read_clipboard_async(ClipboardKind kind) {
  std::promise<std::optional<ClipboardItem>> result;
  result.set_value(read_clipboard(kind));
  return result.get_future();
}
void App::write_clipboard(ClipboardKind kind, ClipboardItem item) {
  check_kind(kind);
  *service<PrivateClipboard>().value = item.native();
}

// A finite event loop for CI and non-graphical consumers. No simulated time
// advances, waiting for input, native handles or implicit GPU initialization.
class RecordingHost final : public Host {
  struct Root {
    std::shared_ptr<View> view;
    std::shared_ptr<int> life = std::make_shared<int>();
    DesktopWindow desktop;
    Frame frame;
    Recorder renderer;
    explicit Root(std::shared_ptr<View> input)
        : view(std::move(input)), desktop(nullptr, life, [] {
            return GpuSpecs{"Recording renderer", 0, 0, true};
          }) {}
    void finish() {
      if (!life)
        return;
      life.reset();
      desktop.notify_closed();
      view->closed();
    }
  };
  std::deque<std::shared_ptr<View>> awaiting;
  bool running = false, stopping = false;
  const std::thread::id owner = std::this_thread::get_id();
  void check_thread() const {
    if (owner != std::this_thread::get_id())
      throw std::logic_error("recording host thread affinity");
  }

 public:
  void initial_windowing(WindowingMode mode) override {
    check_thread();
    if (mode == WindowingMode::visible)
      throw std::logic_error("no native window system");
  }
  void request_windowing(WindowingMode mode) override { initial_windowing(mode); }
  void quit() override {
    check_thread();
    if (!running)
      throw std::logic_error("inactive recording host");
    stopping = true;
  }
  void open(std::shared_ptr<View> view) override {
    check_thread();
    if (!running || stopping || !view)
      throw std::logic_error("inactive recording host");
    awaiting.push_back(std::move(view));
  }
  int run(App& app, std::vector<std::shared_ptr<View>> views, Mode mode) override {
    check_thread();
    app.check();
    if (running)
      throw std::logic_error("nested recording host");
    if (mode != Mode::automatic)
      throw std::invalid_argument("GPU mode unavailable on recording backend");
    std::vector<std::unique_ptr<Root>> roots;
    running = true;
    stopping = false;
    detail::ScopeExit cleanup{[&] {
      stopping = true;
      awaiting.clear();
      for (auto& root : roots)
        try {
          root->finish();
        } catch (...) {}
      running = false;
    }};
    for (auto& view : views)
      open(std::move(view));
    if (lifecycle)
      lifecycle(Lifecycle::running);
    for (unsigned turn = 0; !stopping; ++turn) {
      if (turn == 10000)
        throw std::runtime_error("recording host did not settle");
      auto count = awaiting.size();
      for (size_t i = 0; i < count && !stopping; ++i) {
        auto& root = *roots.emplace_back(std::make_unique<Root>(std::move(awaiting.front())));
        awaiting.pop_front();
        auto& state = *root.desktop.state;
        auto [width, height] = root.view->initial_size();
        if (width <= 0 || height <= 0)
          throw std::invalid_argument("window dimensions");
        auto options = root.view->options();
        auto origin = options.origin.value_or(std::pair{0, 0});
        state.snapshot.outer = {float(origin.first), float(origin.second), float(width), float(height)};
        state.snapshot.client = state.snapshot.outer;
        state.snapshot.scale = 1;
        state.snapshot.display = 1;
        state.snapshot.visible = true;
        state.snapshot.title = root.view->title();
        state.decorated = options.decorated;
        state.board = app.service<PrivateClipboard>().value;
        root.view->opened(root.desktop);
      }
      bool progressed = app.pump(monotonic_now());
      for (auto& owned : roots) {
        auto& root = *owned;
        if (!root.life || stopping)
          continue;
        auto& state = *root.desktop.state;
        if (std::exchange(state.closing, false) && root.desktop.should_close() && root.view->should_close()) {
          root.finish();
          continue;
        }
        if (!std::exchange(state.pending, false) || !root.desktop.is_visible())
          continue;
        progressed = true;
        auto request = root.desktop.consume_request();
        root.desktop.prepare_frame(request);
        root.view->prepare_frame(request);
        auto size = root.desktop.content_size();
        if (root.frame.present(*root.view, root.renderer, {size.width, size.height, 1, {}, {}}))
          root.view->drawn({request, 1, true});
      }
      if (!progressed && awaiting.empty() && std::none_of(roots.begin(), roots.end(), [](auto& root) {
            return root->life && (root->desktop.state->pending || root->desktop.state->closing);
          }))
        break;
    }
    stopping = true;
    if (lifecycle)
      lifecycle(Lifecycle::stopping);
    for (auto& root : roots)
      root->finish();
    auto deadline = std::chrono::steady_clock::now() + shutdown_timeout;
    shutdownExpired = false;
    auto handlers = quitHandlers;
    for (auto& callback : handlers) {
      auto task = callback();
      if (task.valid() && task.wait_until(deadline) == std::future_status::timeout)
        shutdownExpired = true;
    }
    return 0;
  }
};
namespace {
class HeadlessBackend final : public PlatformBackend {
 public:
  PlatformCapabilities capabilities() const noexcept override {
    return {RendererBackend::recording, false, false, false, false, false};
  }
  PlatformInfo info() const override {
    PlatformInfo result;
    result.target = PlatformTarget::headless;
    return result;
  }
  std::vector<Desktop> displays() const override {
    Rect bounds{0, 0, 1536, 1095};
    return {{bounds, bounds, "Headless", true, 1, "headless", 0, "headless"}};
  }
  std::unique_ptr<Host> create_host() const override { return std::make_unique<RecordingHost>(); }
  std::unique_ptr<TextSystem> create_text_system() const override { return std::make_unique<NoopTextSystem>(); }
  std::unique_ptr<SurfaceRenderer> create_renderer(unsigned width, unsigned height, Mode mode) const override {
    if (mode != Mode::automatic)
      throw std::invalid_argument("recording backend requires automatic mode");
    return std::make_unique<RecordingRenderer>(width, height);
  }
  std::string auxiliary_executable(std::string_view) const override {
    throw std::logic_error("no executable provider");
  }
  bool open_url(std::string_view) const override { return false; }
  void launch(const std::string&, const std::vector<std::string>&) const override {
    throw std::logic_error("no process launcher");
  }
};
}  // namespace
const PlatformBackend& default_backend() noexcept {
  static const HeadlessBackend backend;
  return backend;
}
}  // namespace gpui
