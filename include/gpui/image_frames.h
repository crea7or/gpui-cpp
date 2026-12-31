#pragma once
#include <gpui/extended_images.h>
#include <gpui/image_request.h>
namespace gpui {
inline constexpr int defaultFrameMs = 100;
// Resolve premultiplied samples into one straight-alpha BGRA pixel.
inline std::array<unsigned char, 4> resolve_coverage(const Image& image) {
  std::array<uint64_t, 4> sums{};
  for (size_t i = 0; i < image.bgra.size(); ++i)
    sums.at(i % 4) += image.bgra[i];
  std::array<unsigned char, 4> result{};
  auto count = image.bgra.size() / 4;
  result[3] = static_cast<unsigned char>((sums[3] + count / 2) / count);
  if (sums[3])
    for (int i = 0; i < 3; ++i)
      result.at(i) = static_cast<unsigned char>(
          std::min<uint64_t>(uiDefaults::channelMax, (sums.at(i) * uiDefaults::channelMax + sums[3] / 2) / sums[3]));
  return result;
}
std::vector<unsigned char> png_bytes(const Image& image);
inline std::vector<unsigned char> clipboard_png(std::span<const unsigned char> encoded) {
  constexpr size_t screenOffset = 6;
  if (encoded.size() >= screenOffset + 4 && memcmp(encoded.data(), "GIF", 3) == 0) {
    auto word = [&](size_t offset) {
      return unsigned(encoded[offset]) | (unsigned(encoded[offset + 1]) << uiDefaults::byteBits);
    };
    unsigned w = word(screenOffset), h = word(screenOffset + 2);
    if (w > Image::maxEdge || h > Image::maxEdge || size_t(w) * h > Image::maxPixels)
      throw std::length_error("GIF canvas exceeds image limits");
  }
  return png_bytes(*decode_image(encoded));
}
inline void swap_channels(std::span<unsigned char> rgba) {
  if (rgba.size() % 4)
    throw std::invalid_argument("rgba");
  for (size_t i = 0; i < rgba.size(); i += 4)
    std::swap(rgba[i], rgba[i + 2]);
}
struct TextureFrames {
  struct Entry {
    Bitmap bitmap;
    size_t charge;
    size_t stamp;
    bool active;
  };
  size_t budget;
  size_t serial = 0;
  std::map<Id, Entry> items;
  explicit TextureFrames(size_t bytes) : budget(bytes) {}
  void begin() {
    for (auto& [id, e] : items)
      e.active = false;
  }
  void paint(Id id, Bitmap value, size_t allocated) {
    if (!value || allocated < value->bgra.size())
      throw std::invalid_argument("texture allocation");
    items.insert_or_assign(id, Entry{value, allocated, ++serial, true});
  }
  void end() {
    size_t remaining = budget;
    std::vector<Id> order;
    for (auto& [id, e] : items)
      if (!e.active)
        order.push_back(id);
    std::sort(order.begin(), order.end(), [&](auto a, auto b) {
      return items.at(a).stamp > items.at(b).stamp;
    });
    for (auto id : order) {
      auto charge = items.at(id).charge;
      if (charge > remaining)
        items.erase(id);
      else
        remaining -= charge;
    }
  }
};
struct ReadbackBuffer {
  std::vector<unsigned char> pixels;
  void copy(const Image& image) {
    pixels.resize(image.bgra.size());
    std::copy(image.bgra.begin(), image.bgra.end(), pixels.begin());
  }
};
inline Tick frame_duration(const ImageSequence& sequence) {
  return sequence.frames.empty() ? Tick(defaultFrameMs)
                                 : sequence.frames.at(std::min(sequence.current, sequence.frames.size() - 1)).duration;
}
}  // namespace gpui
