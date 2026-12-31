#pragma once

#include <gpui/ui.h>

#include <span>

namespace gpui::detail {
// Both spans describe the same row or sequence of wrapped rows.
void layout_into(float width, Flow flow, std::span<const Style> items, std::span<Rect> out);
}  // namespace gpui::detail
