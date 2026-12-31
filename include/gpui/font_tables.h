#pragma once
#include <gpui/text_geometry.h>

#include <charconv>
namespace gpui {
struct FontTable {
  static constexpr uint32_t pngSignature = 0x89504e47;
  static constexpr size_t pngHeaderBytes = 24;
  static constexpr unsigned directoryHeader = 12, directoryEntry = 16;
  static constexpr unsigned paletteHeader = 12;
  static constexpr unsigned colorHeader = 14, layerRecord = 6;
  static constexpr unsigned bitmapHeader = 8;
  std::span<const unsigned char> bytes;
  static constexpr unsigned byteBits = 8;
  static constexpr unsigned recordOffset = 8, recordLength = 12;
  static constexpr unsigned paletteCountOffset = 6, paletteDataOffset = 8;
  static constexpr unsigned layerCountOffset = 12;
  unsigned word(size_t i) const {
    if (i >= bytes.size() || bytes.size() - i < 2)
      throw std::invalid_argument("short font table");
    return (unsigned(bytes[i]) << byteBits) + bytes[i + 1];
  }
  uint32_t offset(size_t i) const { return (word(i) << (2 * byteBits)) | word(i + 2); }
  FontTable slice(size_t i, size_t len) const {
    if (i > bytes.size() || len > bytes.size() - i)
      throw std::invalid_argument("font offset");
    return {bytes.subspan(i, len)};
  }
  FontTable find(uint32_t tag) const {
    unsigned count = word(4);
    for (unsigned i = 0; i < count; ++i) {
      size_t p = directoryHeader + i * directoryEntry;
      if (offset(p) == tag)
        return slice(offset(p + recordOffset), offset(p + recordLength));
    }
    return {};
  }
  bool palette() const {
    if (bytes.size() < colorHeader)
      return false;
    auto colors = word(2), palettes = word(4), records = word(paletteCountOffset), start = offset(paletteDataOffset);
    if (!colors || !palettes || paletteHeader + 2 * palettes > bytes.size() || start < paletteHeader + 2 * palettes ||
        start > bytes.size() || records * 4 > bytes.size() - start)
      return false;
    for (unsigned i = 0; i < palettes; ++i)
      if (word(paletteHeader + i * 2) + colors <= records)
        return true;
    return false;
  }
  bool color(unsigned glyph, FontTable cpal, bool paintGraphs) const {
    if (!cpal.palette() || bytes.size() < colorHeader)
      return false;
    for (unsigned i = 0; i < word(2); ++i) {
      size_t at = size_t(offset(4)) + layerRecord * i;
      if (word(at) == glyph && word(at + 4) > 0 && word(at + 2) + word(at + 4) <= word(layerCountOffset))
        return true;
    }
    if (!paintGraphs || word(0) != 1 || bytes.size() < colorHeader + sizeof(uint32_t) || !offset(colorHeader))
      return false;
    size_t base = offset(colorHeader);
    auto count = offset(base);
    if (count > (bytes.size() - base - 4) / layerRecord)
      throw std::invalid_argument("paint count");
    for (size_t i = 0; i < count; ++i) {
      auto at = base + 4 + layerRecord * i;
      if (word(at) == glyph) {
        auto paint = offset(at + 2);
        return paint && paint < bytes.size() - base;
      }
    }
    return false;
  }
  static constexpr size_t offsetofPngWidth = 16;
  bool sbix(unsigned glyph, unsigned count) const {
    if (bytes.size() < bitmapHeader || count > (bytes.size() - bitmapHeader) / 4)
      return false;
    constexpr uint32_t duplicateTag = 0x64757065u, pngTag = 0x706e6720u;
    for (unsigned step = 0; step < count && glyph < count; ++step) {
      auto start = offset(4 + glyph * 4), end = offset(bitmapHeader + glyph * 4);
      if (end < start || end - start < bitmapHeader + sizeof(uint16_t) || end > bytes.size())
        return false;
      auto record = slice(start, end - start);
      if (record.offset(4) == duplicateTag) {
        glyph = record.word(bitmapHeader);
        continue;
      }
      return record.offset(4) == pngTag && record.bytes.size() >= bitmapHeader + pngHeaderBytes &&
             record.offset(bitmapHeader) == pngSignature && record.offset(bitmapHeader + offsetofPngWidth) &&
             record.offset(bitmapHeader + offsetofPngWidth + sizeof(uint32_t));
    }
    return false;
  }
  bool bitmap17(unsigned a, unsigned b) const {
    constexpr size_t metricsBytes = 5, dataStart = metricsBytes + sizeof(uint32_t);
    if (b <= a || b > bytes.size() || b - a < dataStart + pngHeaderBytes)
      return false;
    auto record = slice(a, b - a);
    return record.offset(metricsBytes) >= pngHeaderBytes &&
           record.offset(metricsBytes) <= record.bytes.size() - dataStart && record.offset(dataStart) == pngSignature;
  }
};
inline std::vector<FontFeature> feature_object(std::string_view json) {
  std::vector<FontFeature> features;
  auto trim = [&] {
    json.remove_prefix(std::min(json.size(), json.find_first_not_of(" \t\r\n")));
  };
  auto consume = [&](char c) {
    trim();
    if (json.empty() || json.front() != c)
      throw std::invalid_argument("font feature object");
    json.remove_prefix(1);
  };
  consume('{');
  trim();
  if (!json.starts_with('}'))
    for (;;) {
      consume('"');
      auto end = json.find('"');
      if (end == json.npos)
        throw std::invalid_argument("tag");
      auto tag = json.substr(0, end);
      json.remove_prefix(end + 1);
      consume(':');
      trim();
      unsigned value = 0;
      if (json.starts_with("true")) {
        value = 1;
        json.remove_prefix(4);
      } else if (json.starts_with("false"))
        json.remove_prefix(std::string_view("false").size());
      else {
        auto num = std::from_chars(json.data(), json.data() + json.size(), value);
        if (num.ec != std::errc{})
          throw std::invalid_argument("font feature value");
        json.remove_prefix(size_t(num.ptr - json.data()));
      }
      features.push_back({std::string(tag), value});
      trim();
      if (json.starts_with('}'))
        break;
      consume(',');
    }
  consume('}');
  trim();
  if (!json.empty())
    throw std::invalid_argument("trailing data");
  return valid_features(features);
}
inline std::string feature_json(std::span<const FontFeature> features) {
  std::string out = "{";
  for (auto& feature : valid_features(features)) {
    if (out.size() > 1)
      out += ',';
    out += '"' + feature.tag + "\":" + std::to_string(feature.value);
  }
  return out + "}";
}
}  // namespace gpui