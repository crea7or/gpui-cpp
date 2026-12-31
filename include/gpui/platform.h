#pragma once
#include <gpui/renderer.h>
#include <gpui/text.h>

namespace gpui {
struct PlatformCapabilities {
  RendererBackend renderer;
  bool native_windows;
  bool pixel_readback;
  bool native_text;
  bool system_clipboard;
  bool software_fallback;
};

// One stateless factory per linked backend. Hosts and renderers own their
// per-application and per-device state. No mutable process-wide registration.
class PlatformBackend {
 public:
  virtual ~PlatformBackend() = default;
  virtual PlatformCapabilities capabilities() const noexcept = 0;
  virtual PlatformInfo info() const = 0;
  virtual std::vector<Desktop> displays() const = 0;
  virtual std::unique_ptr<Host> create_host() const = 0;
  virtual std::unique_ptr<TextSystem> create_text_system() const = 0;
  virtual std::unique_ptr<SurfaceRenderer> create_renderer(unsigned width, unsigned height, Mode mode) const = 0;
  virtual std::string auxiliary_executable(std::string_view name) const = 0;
  virtual bool open_url(std::string_view url) const = 0;
  virtual void launch(const std::string& executable, const std::vector<std::string>& arguments) const = 0;
};
const PlatformBackend& default_backend() noexcept;
inline PlatformCapabilities platform_capabilities() noexcept {
  return default_backend().capabilities();
}
inline PlatformInfo platform_info() {
  return default_backend().info();
}
inline std::vector<Desktop> displays() {
  return default_backend().displays();
}
inline std::unique_ptr<SurfaceRenderer> create_renderer(unsigned width, unsigned height, Mode mode = Mode::automatic) {
  if (!width || !height || width > Image::maxEdge || height > Image::maxEdge ||
      size_t(width) * height > Image::maxPixels)
    throw std::invalid_argument("invalid renderer extent");
  return default_backend().create_renderer(width, height, mode);
}
}  // namespace gpui
