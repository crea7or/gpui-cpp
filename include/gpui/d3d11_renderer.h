#pragma once
#include <gpui/renderer.h>
#ifdef GPUI_HAS_WINDOWS
namespace gpui {
class D3D11Renderer;
// Offscreen targets on a session share the immediate context. Call from its creating thread.
class D3D11Session {
  struct State;
  std::shared_ptr<State> state;
  friend class D3D11Renderer;

 public:
  explicit D3D11Session(Mode mode = Mode::automatic);
  bool same_session(const D3D11Session& other) const { return state == other.state; }
  bool uses_direct_composition() const { return false; }
  bool device_removed() const;
  std::function<bool()> device_monitor(std::function<void(const D3D11Session&)> recovered = {}) const;
  GpuSpecs gpu_specs() const;
  std::unique_ptr<D3D11Renderer> create_renderer(unsigned width, unsigned height) const;
  void recover_renderer(D3D11Renderer& renderer);
};
// Only render_scene submissions participate. A disjoint clock omits the
// duration, while both invocation counters still have one value per frame.
struct GpuStats {
  std::vector<std::chrono::nanoseconds> frame_times;
  std::vector<uint64_t> vertex_shader_invocations, fragment_shader_invocations;
};
class D3D11Renderer final : public SurfaceRenderer {
  friend class D3D11Session;
  struct Data;
  std::unique_ptr<Data> data;
  explicit D3D11Renderer(const D3D11Session&);

 public:
  ~D3D11Renderer() override;
  D3D11Renderer(const D3D11Renderer&) = delete;
  D3D11Renderer& operator=(const D3D11Renderer&) = delete;
  void mark_drawable();
  // Off by default. Disabling discards pending results. Drain on the owner thread.
  void enable_gpu_stats(bool enabled);
  GpuStats take_gpu_stats();
  SpriteAtlas& sprite_atlas();
  void trim() override;
  void resize(unsigned width, unsigned height) override;
  void draw(const Scene&, float scale) override;
  std::vector<unsigned char> render_to_image(const Scene&, float scale = 1) override;
  // Overwrite a caller-owned, tightly packed BGRA buffer. Reuse capacity across frames.
  void render_into(const Scene&, std::vector<unsigned char>& bgra, float scale = 1);
  // Headless frames use opaque black independently of the window theme.
  void render_scene(const Scene&, unsigned width, unsigned height);
  BgraImage render_scene_to_image(const Scene&, unsigned width, unsigned height);
  GpuSpecs gpu_specs() const override;
};
class D3D11HeadlessRenderer {
  std::unique_ptr<D3D11Renderer> renderer;

 public:
  explicit D3D11HeadlessRenderer(Mode mode = Mode::automatic) : renderer(D3D11Session(mode).create_renderer(1, 1)) {}
  void enable_gpu_stats(bool enabled) { renderer->enable_gpu_stats(enabled); }
  GpuStats take_gpu_stats() { return renderer->take_gpu_stats(); }
  void render_scene(const Scene& scene, unsigned width, unsigned height) {
    renderer->render_scene(scene, width, height);
  }
  BgraImage render_scene_to_image(const Scene& scene, unsigned width, unsigned height) {
    return renderer->render_scene_to_image(scene, width, height);
  }
  SpriteAtlas& sprite_atlas() { return renderer->sprite_atlas(); }
};
inline auto current_headless_renderer(Mode mode = Mode::automatic) {
  return std::make_unique<D3D11HeadlessRenderer>(mode);
}
}  // namespace gpui
#endif
