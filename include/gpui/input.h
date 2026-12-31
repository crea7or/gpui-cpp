#pragma once
#include <gpui/interaction.h>
namespace gpui {
inline Point logical_pointer(Point pixels, float scale) {
  if (!(scale > 0) || !std::isfinite(scale))
    throw std::invalid_argument("invalid pointer scale");
  return {pixels.x / scale, pixels.y / scale};
}
inline ScrollDelta wheel_scroll_delta(bool horizontal, float notches, uint32_t amount) {
  const bool page = amount == std::numeric_limits<uint32_t>::max();
  const float n = page ? notches : notches * static_cast<float>(amount);
  return {page ? ScrollDelta::Unit::pages : ScrollDelta::Unit::lines, horizontal ? Point{n, 0} : Point{0, n}};
}
// ImmGetCompositionStringW returns a signed byte count. Avoid alignment
// assumptions for buffers supplied by an input method.
inline std::optional<std::u16string> ime_composition_text(std::span<const unsigned char> bytes, long written) {
  if (written < 0 || (written % 2) != 0 || static_cast<size_t>(written) > bytes.size())
    return {};
  std::u16string result(static_cast<size_t>(written) / 2, u'\0');
  for (size_t i = 0; i < result.size(); ++i)
    result[i] = static_cast<char16_t>(bytes[i * 2] | (unsigned(bytes[i * 2 + 1]) << 8));
  return result;
}
}  // namespace gpui
