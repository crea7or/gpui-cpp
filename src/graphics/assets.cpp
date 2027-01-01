#include "../core/caught.h"
#include <gpui/extended_images.h>
#include <cstring>
namespace gpui {
Bitmap decode_platform_image(std::span<const unsigned char>, std::stop_token, DecodeLimits);
Bitmap decode_image(std::span<const unsigned char> bytes, std::stop_token stop, DecodeLimits limits) {
  if (stop.stop_requested())
    return {};
  if (bytes.size() > limits.bytes)
    throw std::length_error("compressed bytes");
  if (bytes.size() >= 4 && !memcmp(bytes.data(), "DDS ", 4))
    return decode_bc1(bytes, limits);
  if (bytes.size() > 2 && bytes[0] == 'P' && bytes[1] >= '1' && bytes[1] <= '6') {
    unsigned type = bytes[1] - '0';
    size_t at = 2;
    auto take = [&]() -> unsigned {
      if (at == bytes.size())
        throw std::invalid_argument("short PNM");
      return bytes[at++];
    };
    auto skip = [&] {
      while (at < bytes.size()) {
        if (bytes[at] == '#') {
          while (at < bytes.size() && bytes[at] != '\n')
            ++at;
        } else if (bytes[at] <= 32)
          ++at;
        else
          break;
      }
    };
    auto number = [&]() {
      skip();
      size_t start = at;
      unsigned value = 0;
      while (at < bytes.size() && bytes[at] >= '0' && bytes[at] <= '9') {
        value = 10 * value + take() - '0';
        if (value > 65535)
          throw std::invalid_argument("PNM component");
      }
      if (at == start)
        throw std::invalid_argument("PNM header");
      return value;
    };
    unsigned w = number(), h = number();
    if (!w || !h || w > Image::maxEdge || h > Image::maxEdge || size_t(w) * h > Image::maxPixels)
      throw std::invalid_argument("invalid image dimensions");
    if (w > limits.dimension || h > limits.dimension || size_t(w) * h > limits.pixels)
      throw std::length_error("decoded pixels");
    unsigned max = (type == 1 || type == 4) ? 1 : number();
    if (!max)
      throw std::invalid_argument("PNM range");
    if (type >= 4) {
      unsigned delim = take();
      if (delim > 32)
        throw std::invalid_argument("PNM separator");
      if (delim == '\r' && at < bytes.size() && bytes[at] == '\n')
        ++at;
    }
    std::vector<unsigned char> pixels(size_t(w) * h * 4, 255);
    auto channel = [&]() {
      unsigned v = 0;
      if (type == 1) {
        // Plain bitmaps need no separator between their one-digit samples.
        skip();
        v = take() - '0';
      } else
        v = type < 4 ? number() : take();
      if (type >= 4 && max > 255)
        v = v * 256 + take();
      if (v > max)
        throw std::invalid_argument("PNM sample");
      return static_cast<unsigned char>((v * 255 + max / 2) / max);
    };
    for (unsigned y = 0; y < h; ++y) {
      if (stop.stop_requested())
        return {};
      unsigned bits = 0;
      for (unsigned x = 0; x < w; ++x) {
        auto p = std::span(pixels).subspan(4 * (size_t(y) * w + x), 4);
        if (type == 6 || type == 3) {
          p[2] = channel();
          p[1] = channel();
          p[0] = channel();
        } else if (type == 4) {
          if (x % 8 == 0)
            bits = take();
          p[0] = p[1] = p[2] = (bits & (128u >> (x % 8))) ? 0 : 255;
        } else {
          auto sample = channel();
          p[0] = p[1] = p[2] = type == 1 ? static_cast<unsigned char>(255 - sample) : sample;
        }
      }
    }
    return std::make_shared<Image>(w, h, std::move(pixels));
  }
  return decode_platform_image(bytes, stop, limits);
}
Bitmap ImageAssets::load(std::string uri, std::stop_token stop) {
  if (stop.stop_requested())
    return {};
  if (!reader || uri.empty())
    throw std::invalid_argument("asset source");
  auto key = cache_key(uri);
  if (logger)
    logger(uri, cache.contains(key));
  try {
    return cache.get_or_insert(key, [&] {
      auto bytes = reader(uri, stop);
      auto decoded = decoder.decode(bytes, mime, stop);
      if (!decoded || stop.stop_requested())
        throw std::system_error(std::make_error_code(std::errc::operation_canceled));
      return decoded;
    });
  } catch (const std::system_error&) {
    const auto& error = gpui::detail::caught<std::system_error>();
    if (error.code() == std::errc::operation_canceled)
      return {};
    throw;
  }
}
Resource<Bitmap> ImageAssets::request(BackgroundExecutor& pool,
                                      ResourceCache<Bitmap>& resources,
                                      std::string uri) const {
  if (!reader || uri.empty())
    throw std::invalid_argument("asset source");
  return resources.request(
      pool, cache_key(uri), [source = reader, uri, codec = decoder, type = mime](std::stop_token stop) {
        if (stop.stop_requested())
          return Bitmap{};
        auto bytes = source(uri, stop);
        return codec.decode(bytes, type, stop);
      });
}
std::optional<std::string> image_mime(std::string_view value) {
  auto base = value.substr(0, value.find(';'));
  auto first = base.find_first_not_of(" \t\r\n");
  if (first == base.npos)
    return {};
  std::string mime(base.substr(first, base.find_last_not_of(" \t\r\n") - first + 1));
  for (char& c : mime)
    if (c >= 'A' && c <= 'Z')
      c = char(c + 'a' - 'A');
  if (!mime.starts_with("image/") || mime.size() < 7 || mime.size() > 133)
    return {};
  for (size_t i = 6; i < mime.size(); ++i) {
    auto c = mime[i];
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
      continue;
    if (i == 6 || std::string_view("!#$&-^_.+").find(c) == value.npos)
      return {};
  }
  if (mime == "image/jpg")
    return "image/jpeg";
  if (mime == "image/tif")
    return "image/tiff";
  if (mime == "image/x-icon" || mime == "image/vnd.microsoft.icon")
    return "image/ico";
  return mime;
}
Bitmap ImageDecoder::decode(std::span<const unsigned char> bytes,
                            std::string_view mime,
                            std::stop_token stop,
                            DecodeLimits limits) const {
  if (stop.stop_requested())
    return {};
  if (bytes.size() > limits.bytes)
    throw std::length_error("compressed bytes");
  auto type = image_mime(mime);
  if (!mime.empty() && !type)
    throw std::invalid_argument("image media type");
  if (!type && bytes.size() >= 12 && !memcmp(bytes.data(), "RIFF", 4) && !memcmp(bytes.data() + 8, "WEBP", 4))
    type = "image/webp";
  if (type) {
    if (auto it = extensions.find(*type); it != extensions.end()) {
      auto result = it->second(bytes, stop, limits);
      if (stop.stop_requested())
        return {};
      if (!result)
        throw std::runtime_error("empty decoder result");
      if (result->width > limits.dimension || result->height > limits.dimension ||
          size_t(result->width) * result->height > limits.pixels)
        throw std::length_error("decoded pixels");
      return result;
    }
  }
  return decode_image(bytes, stop, limits);
}
}  // namespace gpui
