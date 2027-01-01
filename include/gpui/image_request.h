#pragma once
#include <gpui/graphics.h>
namespace gpui {
struct ImageRequest {
  static constexpr unsigned httpOk = 200;
  static constexpr size_t statusPreviewBytes = 256;
  static constexpr int timeoutMs = 5000;
  static constexpr int deadlineMs = 60000;
  static constexpr size_t maxBytes = 16 * 1024 * 1024;
  static void check_size(uint64_t n) {
    if (n > maxBytes)
      throw std::length_error("image exceeds 16 MiB");
  }
  static void check_status(unsigned status, std::string_view body) {
    if (status == httpOk)
      return;
    auto first = body.substr(0, std::min(statusPreviewBytes, body.find_first_of("\r\n")));
    std::string line;
    constexpr unsigned firstPrintable = 32, deleteCode = 127;
    for (unsigned char c : first)
      if (c >= firstPrintable && c != deleteCode)
        line += char(c);
    throw std::runtime_error("image response status " + std::to_string(status) + " " + line);
  }
};
struct ImageSequence {
  std::vector<ImageFrame> frames;
  size_t current = 0;
  struct RawFrame {
    unsigned width, height;
    std::vector<unsigned char> rgba;
    Tick delay{};
  };
  static ImageSequence from_rgba_frames(std::vector<RawFrame> input) {
    std::vector<ImageFrame> decoded;
    for (auto& frame : input) {
      if (!frame.width || !frame.height)
        continue;
      decoded.push_back(ImageFrame::from_rgba(frame.width, frame.height, std::move(frame.rgba), frame.delay));
    }
    return from_frames(std::move(decoded));
  }
  static ImageSequence from_frames(std::vector<ImageFrame> input) {
    for (auto& frame : input)
      if (!frame.image || frame.duration.count() < 0)
        throw std::invalid_argument("invalid image frame");
    return {std::move(input)};
  }
  size_t frame_count() const { return frames.size(); }
  Tick delay(size_t index) const { return frames.at(index).duration; }
  Tick frame_duration(size_t index) const { return delay(index); }
  auto size(size_t index) const { return frames.at(index).size(); }
  std::optional<std::span<const unsigned char>> as_bytes(size_t index) const& {
    if (index >= frames.size())
      return {};
    return frames[index].as_bytes();
  }
  Bitmap image() const { return frames.empty() ? Bitmap{} : frames[std::min(current, frames.size() - 1)].image; }
};
inline Size image_size(Size intrinsic,
                       std::optional<float> w,
                       std::optional<float> h,
                       std::optional<float> ratio = {}) {
  if (!(intrinsic.width > 0 && intrinsic.height > 0))
    throw std::invalid_argument("image dimensions");
  float scale = ratio.value_or(intrinsic.width / intrinsic.height);
  if (!(scale > 0 && std::isfinite(scale)))
    throw std::invalid_argument("aspect ratio");
  if (w && !h)
    return {*w, *w / scale};
  if (!w && h)
    return {*h * scale, *h};
  return {w.value_or(intrinsic.width), h.value_or(intrinsic.height)};
}
}  // namespace gpui
