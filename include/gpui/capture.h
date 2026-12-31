#pragma once
#include <gpui/frame.h>
namespace gpui {
#ifdef GPUI_HAS_WINDOWS
// Create, use and destroy on one thread. Extents are physical pixels.
// draw() returns tightly packed RGBA8, stride width*4, with the target's
// alpha (the default window background is opaque). Resize preserves routing
// through the last successfully submitted frame until the next presentation.
class NativeCapture final {
  struct State;
  std::unique_ptr<State> state;

 public:
  NativeCapture(unsigned width, unsigned height, Mode mode = Mode::automatic);
  ~NativeCapture();
  NativeCapture(const NativeCapture&) = delete;
  NativeCapture& operator=(const NativeCapture&) = delete;
  void resize(unsigned width, unsigned height);
  void draw(View&, std::vector<unsigned char>& rgba, float scale = 1);
  Frame& frame() &;
};
#endif
}  // namespace gpui
