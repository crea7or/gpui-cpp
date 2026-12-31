#pragma once
#include <gpui/graphics.h>

#include <array>
#include <cstring>
namespace gpui {
namespace imageFormat {
inline constexpr unsigned fourCCOffset = 84, pixelFormatOffset = 76;
inline constexpr unsigned ddsWidthOffset = 16, ddsHeightOffset = 12;
inline constexpr unsigned pixelFormatBytes = 32;
inline constexpr unsigned blockBytes = 8, blockSide = 4;
inline constexpr unsigned frameWidthOffset = 14, frameHeightOffset = 17, frameDurationOffset = 20;
inline constexpr auto ddsHeaderBytes = 128;
inline constexpr auto riffHeaderBytes = 12;
inline constexpr auto chunkHeaderBytes = 8;
inline constexpr auto framePayloadOffset = 24;
inline constexpr auto maxWebFrames = 1024;
}  // namespace imageFormat
inline constexpr auto detectable_images =
    std::to_array<std::string_view>({"png", "jpeg", "jpg", "bmp", "tiff", "gif", "ico", "webp", "svg", "pnm", "dds"});
inline Bitmap decode_bc1(std::span<const unsigned char> bytes, DecodeLimits limits = {}) {
  if (bytes.size() > limits.bytes || bytes.size() < imageFormat::ddsHeaderBytes ||
      std::memcmp(bytes.data(), "DDS ", 4) || std::memcmp(bytes.subspan(imageFormat::fourCCOffset).data(), "DXT1", 4))
    throw std::invalid_argument("expected DDS DXT1");
  auto read = [&](size_t offset) {
    uint32_t v{};
    std::memcpy(&v, bytes.subspan(offset).data(), 4);
    return v;
  };
  unsigned w = read(imageFormat::ddsWidthOffset), h = read(imageFormat::ddsHeightOffset);
  if (read(4) != imageFormat::ddsHeaderBytes - 4 ||
      read(imageFormat::pixelFormatOffset) != imageFormat::pixelFormatBytes || !w || !h || w > Image::maxEdge ||
      h > Image::maxEdge || w > limits.dimension || h > limits.dimension ||
      size_t(w) * h > std::min(limits.pixels, size_t(Image::maxPixels)) ||
      bytes.size() < imageFormat::ddsHeaderBytes + ((w + 3) / 4) * ((h + 3) / 4) * imageFormat::blockBytes)
    throw std::invalid_argument("invalid DDS size");
  using Color = std::array<unsigned char, 4>;
  auto color = [](unsigned n) -> Color {
    // RGB565 endpoints are stored little-endian. Output is opaque BGRA.
    constexpr unsigned greenShift = 5, redShift = 11;
    constexpr unsigned greenMask = 63, outerMask = 31;
    constexpr auto opaque = std::numeric_limits<unsigned char>::max();
    auto expand = [](unsigned value, unsigned mask) {
      return static_cast<unsigned char>((value & mask) * opaque / mask);
    };
    return {expand(n, outerMask), expand(n >> greenShift, greenMask), expand(n >> redShift, outerMask), opaque};
  };
  std::vector<unsigned char> data(size_t(w) * h * 4);
  size_t offset = imageFormat::ddsHeaderBytes;
  for (unsigned y = 0; y < h; y += 4)
    for (unsigned x = 0; x < w; x += 4, offset += imageFormat::blockBytes) {
      auto v = read(offset), bits = read(offset + 4);
      constexpr unsigned endpointBits = 16;
      unsigned a = v & UINT16_MAX, b = v >> endpointBits;
      std::array<Color, 4> c{color(a), color(b), Color{}, Color{}};
      for (unsigned k = 0; k < 4; ++k) {
        c[2].at(k) =
            static_cast<unsigned char>(a > b ? (2 * c[0].at(k) + c[1].at(k)) / 3 : (c[0].at(k) + c[1].at(k)) / 2);
        if (a > b)
          c[3].at(k) = static_cast<unsigned char>((c[0].at(k) + 2 * c[1].at(k)) / 3);
      }
      for (unsigned i = 0; i < imageFormat::blockSide * imageFormat::blockSide; ++i) {
        auto px = x + i % 4, py = y + i / 4;
        if (px < w && py < h)
          std::memcpy(std::span(data).subspan(4 * (py * w + px)).data(), c.at((bits >> (2 * i)) & 3).data(), 4);
      }
    }
  return std::make_shared<Image>(w, h, std::move(data));
}
struct WebFrame {
  unsigned width, height;
  Tick duration;
  std::vector<unsigned char> riff;
};
inline std::vector<WebFrame> web_frames(std::span<const unsigned char> data) {
  if (data.size() < imageFormat::riffHeaderBytes || data.size() > Image::maxBytes ||
      std::memcmp(data.data(), "RIFF", 4) || std::memcmp(data.subspan(imageFormat::chunkHeaderBytes).data(), "WEBP", 4))
    throw std::invalid_argument("WebP");
  constexpr unsigned byteBits = 8;
  auto u24 = [&](size_t i) {
    return unsigned(data[i]) | (unsigned(data[i + 1]) << byteBits) | (unsigned(data[i + 2]) << (2 * byteBits));
  };
  auto u32 = [&](size_t i) {
    return u24(i) | (unsigned(data[i + 3]) << (3 * byteBits));
  };
  if (u32(4) != data.size() - imageFormat::chunkHeaderBytes)
    throw std::invalid_argument("RIFF length");
  std::vector<WebFrame> out;
  for (size_t at = imageFormat::riffHeaderBytes; at < data.size();) {
    if (data.size() - at < imageFormat::chunkHeaderBytes)
      throw std::invalid_argument("short chunk");
    size_t len = u32(at + 4);
    size_t end = at + imageFormat::chunkHeaderBytes + len;
    if (end + (len % 2) > data.size())
      throw std::invalid_argument("chunk overrun");
    if (!std::memcmp(data.data() + at, "ANMF", 4)) {
      if (len < imageFormat::framePayloadOffset || out.size() >= imageFormat::maxWebFrames)
        throw std::invalid_argument("animation frame");
      WebFrame f{1 + u24(at + imageFormat::frameWidthOffset),
                 1 + u24(at + imageFormat::frameHeightOffset),
                 Tick(u24(at + imageFormat::frameDurationOffset)),
                 {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'E', 'B', 'P'}};
      f.riff.insert(f.riff.end(),
                    data.begin() + static_cast<std::ptrdiff_t>(at) + imageFormat::framePayloadOffset,
                    data.begin() + static_cast<std::ptrdiff_t>(end));
      uint32_t n = uint32_t(f.riff.size() - imageFormat::chunkHeaderBytes);
      std::memcpy(std::span(f.riff).subspan(4).data(), &n, 4);
      out.push_back(std::move(f));
    }
    at = end + (len % 2);
  }
  return out;
}
}  // namespace gpui
