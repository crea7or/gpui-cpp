#pragma once
#include <gpui/frame.h>
#include <gpui/graphics.h>
#include <gpui/layout_cache.h>
namespace gpui {
struct ScrollView {
  ListViewport rows;
  Rect outer;
  Insets padding{};
  float border = 0;
  bool flipped = false;
  bool allowX = false, allowY = true;
  float contentWidth = 0;
  Rect inner() const {
    return {outer.x + padding.left + border,
            outer.y + padding.top + border,
            std::max(0.f, outer.w - padding.left - padding.right - 2 * border),
            std::max(0.f, outer.h - padding.top - padding.bottom - 2 * border)};
  }
  void reset(size_t count, float height) {
    rows = ListViewport{};
    rows.uniform(count, height, inner().h);
  }
  void reveal(size_t index, float delta = 0) {
    auto& offsets = rows.list.rows.offsets;
    if (offsets.empty() || index >= offsets.size() - 1)
      throw std::out_of_range("row");
    rows.pending.reset();
    rows.revealChild.reset();
    rows.pause_following();
    rows.scroll_to(offsets[index] + delta, inner().h);
  }
  void end() {
    if (flipped)
      rows.scroll_to(0, inner().h);
    else
      rows.follow_end(inner().h);
  }
  Point scroll(Point delta) {
    auto old = rows.list.scroll;
    if (allowY)
      rows.scroll_by(flipped ? -delta.y : delta.y, inner().h);
    auto previous = rows.horizontal;
    if (allowX)
      rows.horizontal = std::clamp(previous + delta.x, 0.f, std::max(0.f, contentWidth - inner().w));
    return {delta.x - (rows.horizontal - previous), delta.y - (rows.list.scroll - old) * (flipped ? -1.f : 1.f)};
  }
  auto paint() {
    auto box = inner();
    auto items = rows.arrange(box);
    if (flipped) {
      for (auto& item : items)
        item.bounds.y = box.y + box.h - (item.bounds.y - box.y) - item.bounds.h;
      std::reverse(items.begin(), items.end());
    }
    return items;
  }
};
}  // namespace gpui