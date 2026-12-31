#pragma once
#include <gpui/desktop.h>

namespace gpui {
enum class RendererBackend { recording, d3d11, vulkan, metal };

// Pixel dimensions belong to the target. Scene coordinates remain logical.
// Rendering and readback stay on the thread that created the surface.
struct SurfaceRenderer : Renderer {
  virtual void resize(unsigned width, unsigned height) = 0;
  virtual GpuSpecs gpu_specs() const = 0;
  virtual std::vector<unsigned char> render_to_image(const Scene&, float scale = 1) = 0;
};
class RecordingRenderer final : public SurfaceRenderer {
  Size extent{};
  Recorder recorder;

 public:
  RecordingRenderer(unsigned width, unsigned height) { resize(width, height); }
  void resize(unsigned width, unsigned height) override;
  GpuSpecs gpu_specs() const override { return {"Recording renderer", 0, 0, true}; }
  void draw(const Scene&, float scale) override;
  void trim() override { recorder.last = {}; }
  const Scene& scene() const& { return recorder.last; }
  Size size() const { return extent; }
  std::vector<unsigned char> render_to_image(const Scene&, float = 1) override;
};
}  // namespace gpui
