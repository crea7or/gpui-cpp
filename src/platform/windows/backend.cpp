#include <gpui/platform.h>
#include <gpui/d3d11_renderer.h>
namespace gpui {
namespace {
class WindowsBackend final : public PlatformBackend {
 public:
  PlatformCapabilities capabilities() const noexcept override {
    return {RendererBackend::d3d11, true, true, true, true, true};
  }
  PlatformInfo info() const override { return windows_info(); }
  std::vector<Desktop> displays() const override { return windows_displays(); }
  std::unique_ptr<Host> create_host() const override { return windows(); }
  std::unique_ptr<TextSystem> create_text_system() const override { return windows_text(); }
  std::unique_ptr<SurfaceRenderer> create_renderer(unsigned w, unsigned h, Mode mode) const override {
    return D3D11Session(mode).create_renderer(w, h);
  }
  std::string auxiliary_executable(std::string_view name) const override { return auxiliary_path(name); }
  bool open_url(std::string_view url) const override { return gpui::open_url(url); }
  void launch(const std::string& exe, const std::vector<std::string>& args) const override {
    launch_replacement(exe, args);
  }
};
}  // namespace
const PlatformBackend& default_backend() noexcept {
  static const WindowsBackend backend;
  return backend;
}
}  // namespace gpui
