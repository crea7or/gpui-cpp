#pragma once
#include <gpui/text.h>
namespace gpui {
// Layout and hit testing use the same alignment offset for each row.
class RowGeometry {
  static constexpr float centerFactor = .5f;
  const TextLayout& text;
  std::vector<VisualRow> lines;
  float width;
  TextAlign align;

 public:
  RowGeometry(const TextLayout& layout, float w, TextAlign a = TextAlign::leading)
      : text(layout), lines(layout.lines()), width(w), align(a) {}
  float origin(const VisualRow& line) const {
    if (align == TextAlign::leading || align == TextAlign::justify)
      return 0;
    auto boxes = text.selection(line.first, line.last);
    float extent = 0;
    for (auto r : boxes)
      extent = std::max(extent, r.x + r.w);
    return std::max(0.f, width - extent) * (align == TextAlign::center ? centerFactor : 1.f);
  }
  std::optional<size_t> index_for_position(Point p) const { return hit(p.x, p.y); }
  size_t closest_index_for_position(Point p) const {
    if (lines.empty())
      return 0;
    if (p.y < lines.front().top)
      return 0;
    for (auto& line : lines)
      if (p.y < line.top + line.height)
        return std::clamp(text.hit(p.x - origin(line), p.y), line.first, line.last);
    return text.len();
  }
  Point position_for_index(size_t index) const {
    auto pos = text.position_for_index(index);
    if (auto line = text.line_layout_for_index(index))
      pos.x += origin(*line);
    return pos;
  }
  std::optional<size_t> hit(float x, float y) const {
    for (auto& line : lines)
      if (y >= line.top && y < line.top + line.height) {
        auto local = x - origin(line);
        for (auto r : text.selection(line.first, line.last))
          if (r.contains(local, y))
            return text.hit(local, y);
        break;
      }
    return {};
  }
  std::vector<Rect> underline(TextRange range, float thickness = 1) const {
    std::vector<Rect> result;
    for (auto& row : lines) {
      auto first = std::max(range.first, row.first), last = std::min(range.last, row.last);
      if (first >= last)
        continue;
      auto dx = origin(row);
      for (auto r : text.selection(first, last))
        result.push_back({r.x + dx, row.top + row.baseline + thickness, r.w, thickness});
    }
    return result;
  }
};
inline void force_width(ShapedRun& run, float width) {
  if (!(width > 0 && std::isfinite(width)))
    throw std::invalid_argument("cell width");
  float cursor = 0;
  for (auto& g : run.glyphs) {
    if (g.advance == 0)
      continue;
    g.x = cursor;
    g.advance = width;
    cursor += width;
  }
}
inline std::vector<TextRange> merge_ranges(std::vector<TextRange> ranges) {
  std::sort(ranges.begin(), ranges.end(), [](auto a, auto b) {
    return a.first < b.first;
  });
  std::vector<TextRange> out;
  for (auto r : ranges) {
    if (r.last < r.first)
      throw std::invalid_argument("range");
    if (r.last == r.first)
      continue;
    if (out.empty() || r.first > out.back().last)
      out.push_back(r);
    else
      out.back().last = std::max(out.back().last, r.last);
  }
  return out;
}
inline std::vector<FontFeature> valid_features(std::span<const FontFeature> features) {
  std::vector<FontFeature> out;
  for (auto& item : features) {
    try {
      item.code();
    } catch (const std::invalid_argument&) {
      continue;
    }
    out.push_back(item);
  }
  return out;
}
inline std::vector<Rect> placed(const TextLayout& layout, float lineHeight, TextAlign align, float width) {
  if (!(lineHeight > 0 && width >= 0))
    throw std::invalid_argument("placed line bounds");
  auto lines = layout.lines();
  RowGeometry geometry(layout, width, align);
  std::vector<Rect> result;
  for (size_t i = 0; i < lines.size(); ++i)
    result.push_back({geometry.origin(lines[i]), float(i) * lineHeight, layout.row_width(i), lineHeight});
  return result;
}
inline std::optional<TextRange> truncation_range(const TextLayout& layout,
                                                 float width,
                                                 float affix,
                                                 TruncateFrom side = TruncateFrom::end) {
  if (!(width >= 0 && affix >= 0))
    throw std::invalid_argument("negative available width");
  auto& stops = layout.stops();
  if (stops.empty() || layout.width() <= width)
    return {};
  float room = std::max(0.f, width - affix);
  size_t left = 0, right = stops.size() - 1;
  while (left < right) {
    bool takeLeft = side == TruncateFrom::end || (side == TruncateFrom::middle && left <= stops.size() - 1 - right);
    auto i = takeLeft ? left : right - 1;
    float extent = 0;
    for (auto box : layout.selection(stops[i], stops[i + 1]))
      extent += box.w;
    if (extent > room)
      break;
    room -= extent;
    if (takeLeft)
      ++left;
    else
      --right;
  }
  return TextRange{stops[left], stops[right]};
}
struct FontReports {
  struct Missing {
    std::string grapheme;
    bool monospace;
    bool operator==(const Missing&) const = default;
  };
  size_t capacity = uiDefaults::layoutCacheCapacity;
  std::list<Missing> reports;
  static std::vector<Missing> for_text_indices(std::string_view text,
                                               std::span<const size_t> boundaries,
                                               std::vector<size_t> indices,
                                               std::function<bool(size_t)> monospace) {
    if (boundaries.empty() || boundaries.front() != 0 || boundaries.back() != text.size() ||
        !std::is_sorted(boundaries.begin(), boundaries.end()))
      throw std::invalid_argument("grapheme stops");
    std::sort(indices.begin(), indices.end());
    std::vector<Missing> result;
    std::optional<size_t> last;
    for (auto index : indices) {
      if (index >= text.size())
        continue;
      auto upper = std::upper_bound(boundaries.begin(), boundaries.end(), index);
      auto start = *(upper - 1);
      if (last == start)
        continue;
      result.push_back({std::string(text.substr(start, *upper - start)), monospace(start)});
      last = start;
    }
    return result;
  }
  void report(Missing m) {
    if (!capacity || std::find(reports.begin(), reports.end(), m) != reports.end())
      return;
    while (reports.size() >= capacity)
      reports.pop_front();
    reports.push_back(std::move(m));
  }
};
}  // namespace gpui
