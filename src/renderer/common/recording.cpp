#include <gpui/renderer.h>
namespace gpui {
void RecordingRenderer::resize(unsigned w, unsigned h) {
  if (!w || !h || w > Image::maxEdge || h > Image::maxEdge || size_t(w) * h > Image::maxPixels)
    throw std::invalid_argument("invalid recording extent");
  extent = {float(w), float(h)};
}
void RecordingRenderer::draw(const Scene& scene, float scale) {
  if (!(scale > 0) || !std::isfinite(scale))
    throw std::invalid_argument("invalid scale");
  recorder.draw(scene, scale);
}
std::vector<unsigned char> RecordingRenderer::render_to_image(const Scene&, float) {
  throw std::logic_error("recording renderer does not rasterize pixels");
}
}  // namespace gpui
