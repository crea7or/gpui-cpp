#pragma once
#include <gpui/text_geometry.h>
namespace gpui {
class LineCursor;
struct ShapedLine {
  size_t len() const { return text.size(); }
  // The C++ shaper identifies faces by family, with clusters stored as UTF-8 offsets.
  std::optional<std::string> font_id_for_index(size_t index) const {
    if (index >= text.size())
      return {};
    const ShapedRun* best = nullptr;
    size_t start = 0;
    for (auto& run : runs)
      for (auto& glyph : run.glyphs)
        if (glyph.cluster <= index && (!best || glyph.cluster > start)) {
          best = &run;
          start = glyph.cluster;
        }
    if (!best || best->family.empty())
      return {};
    return best->family;
  }
  ShapedLine with_len(size_t bytes) const { return slice(0, bytes); }
  LineCursor cursor() const&;
  LineCursor cursor() const&& = delete;
  Element paint_background(Id id, Rect box, uint32_t color) const {
    Element item{id, box, "", Role::label};
    item.color = color;
    item.radius = 0;
    return item;
  }
  template <class F>
  Element paint_with_underline_handler(Id key, Rect box, F handle) const {
    auto item = paint(key, box);
    std::optional<std::pair<size_t, size_t>> pending;
    auto flush = [&] {
      if (!pending)
        return;
      auto [first, last] = *pending;
      auto x = slice(0, first).width();
      auto length = slice(first, last).width();
      if (length > 0)
        std::invoke(handle, Rect{box.x + x, box.bottom() - 1, length, 1});
      pending.reset();
    };
    for (auto& run : item.runs) {
      if (!run.underline) {
        flush();
        continue;
      }
      if (pending && pending->second == run.first)
        pending->second = run.last;
      else {
        flush();
        pending = std::pair{run.first, run.last};
      }
      run.underline = false;
    }
    flush();
    return item;
  }
  Element paint(Id id, Rect bounds) const {
    Element e{id, bounds, text, Role::label};
    e.runs = styles;
    return e;
  }
  std::string text;
  std::vector<ShapedRun> runs;
  std::vector<TextRun> styles;
  float width() const {
    float sum = 0;
    for (auto& run : runs)
      for (auto& g : run.glyphs)
        sum += g.advance;
    return sum;
  }
  void boundary(size_t p) const {
    if (p > text.size() || (p < text.size() && is_utf8_continuation(text[p])))
      throw std::invalid_argument("UTF-8 boundary");
  }
  ShapedLine slice(size_t first, size_t last) const {
    boundary(first);
    boundary(last);
    if (last < first)
      throw std::invalid_argument("line range");
    ShapedLine piece;
    piece.text = text.substr(first, last - first);
    float removed = 0;
    for (auto& run : runs) {
      ShapedRun selected{run.size, run.rtl, {}, run.family};
      for (auto g : run.glyphs) {
        if (g.cluster < first || g.cluster >= last) {
          removed += g.advance;
          continue;
        }
        g.x -= removed;
        g.cluster -= first;
        selected.glyphs.push_back(g);
      }
      if (!selected.glyphs.empty())
        piece.runs.push_back(std::move(selected));
    }
    for (auto r : styles) {
      auto a = std::max(r.first, first), b = std::min(r.last, last);
      if (a < b) {
        r.first = a - first;
        r.last = b - first;
        piece.styles.push_back(std::move(r));
      }
    }
    return piece;
  }
  std::pair<ShapedLine, ShapedLine> split_at(size_t p) const { return {slice(0, p), slice(p, text.size())}; }
};
class LineCursor {
  const ShapedLine& line;
  size_t pos = 0;
  float advance = 0;

 public:
  explicit LineCursor(const ShapedLine& src) : line(src) {}
  LineCursor(ShapedLine&&) = delete;
  float x_offset() const { return advance; }
  ShapedLine take_until(size_t end) {
    auto result = line.slice(pos, end);
    advance += result.width();
    pos = end;
    return result;
  }
};
inline LineCursor ShapedLine::cursor() const& {
  return LineCursor(*this);
}
struct StyledText {
  StyledText& with_runs(std::vector<TextRun> styles) {
    size_t last = 0;
    for (auto& run : styles) {
      if (run.first < last || run.first > run.last || run.last > text.size() ||
          (run.first < text.size() && is_utf8_continuation(text[run.first])) ||
          (run.last < text.size() && is_utf8_continuation(text[run.last])))
        throw std::invalid_argument("text run boundary");
      last = run.last;
    }
    runs = std::move(styles);
    return *this;
  }
  StyledText& with_default_highlights(TextRun defaults, std::span<const Highlight> ranges) {
    Highlight base{
        {0, text.size()}, defaults.bold, defaults.italic, defaults.strike, defaults.underline, defaults.size};
    std::vector<Highlight> all{base};
    all.insert(all.end(), ranges.begin(), ranges.end());
    auto next = combine_highlights(text, all);
    for (auto& run : next) {
      run.family = defaults.family;
      run.face = defaults.face;
      run.features = defaults.features;
      run.weight = defaults.weight;
    }
    return with_runs(std::move(next));
  }
  using FontOverride = std::pair<TextRange, std::string>;
  StyledText& with_font_family_overrides(std::span<const FontOverride> changes) {
    std::vector<size_t> cuts{0, text.size()};
    for (auto& run : runs) {
      cuts.push_back(run.first);
      cuts.push_back(run.last);
    }
    for (auto& [range, family] : changes) {
      if (range.first > range.last || range.last > text.size() || family.empty())
        throw std::invalid_argument("font override");
      cuts.push_back(range.first);
      cuts.push_back(range.last);
    }
    std::sort(cuts.begin(), cuts.end());
    std::vector<TextRun> output;
    for (size_t i = 1; i < cuts.size(); ++i) {
      auto start = cuts[i - 1], end = cuts[i];
      if (start == end)
        continue;
      TextRun run{start, end, 0};
      for (auto& old : runs)
        if (old.first <= start && end <= old.last)
          run = old;
      run.first = start;
      run.last = end;
      for (auto& [range, family] : changes)
        if (range.first <= start && end <= range.last) {
          run.family = family;
          run.face.reset();
        }
      output.push_back(std::move(run));
    }
    return with_runs(std::move(output));
  }
  StyledText& with_highlights(std::span<const Highlight> ranges) { return with_runs(combine_highlights(text, ranges)); }
  std::unique_ptr<TextLayout> layout(TextSystem& system, float width, float size = uiDefaults::fontSize) const {
    return system.checked_shape(text, width, true, size);
  }
  Element element(Id id, Rect bounds) const {
    Element e{id, bounds, text, Role::label};
    e.runs = runs;
    return e;
  }
  std::string text;
  std::vector<TextRun> runs;
  // Stops are UTF-8 byte offsets and advances are measured per grapheme.
  StyledText truncate(std::span<const size_t> stops,
                      std::span<const float> advances,
                      float width,
                      std::string_view marker,
                      float markerWidth,
                      TruncateFrom direction) const {
    if (stops.size() != advances.size() + 1 || stops.front() != 0 || stops.back() != text.size() ||
        !(width >= 0 && markerWidth >= 0) || direction == TruncateFrom::middle)
      throw std::invalid_argument("truncation");
    float total = 0;
    for (size_t i = 0; i < advances.size(); ++i) {
      if (stops[i] >= stops[i + 1] || !(advances[i] >= 0))
        throw std::invalid_argument("grapheme");
      total += advances[i];
    }
    if (total <= width)
      return *this;
    if (markerWidth > width)
      return {};
    float remaining = width - markerWidth;
    if (direction == TruncateFrom::end) {
      size_t i = 0;
      while (i < advances.size() && advances[i] <= remaining)
        remaining -= advances[i++];
      return replace({stops[i], text.size()}, marker, direction);
    }
    size_t i = advances.size();
    while (i && advances[i - 1] <= remaining)
      remaining -= advances[--i];
    return replace({0, stops[i]}, marker, direction);
  }
  StyledText replace(TextRange removed, std::string_view affix, TruncateFrom direction) const {
    ShapedLine line{text, {}, runs};
    if (removed.first > removed.last)
      throw std::invalid_argument("style range");
    auto prefix = line.slice(0, removed.first);
    auto suffix = line.slice(removed.last, text.size());
    auto insertion = prefix.text.size();
    StyledText result{prefix.text + std::string(affix) + suffix.text, std::move(prefix.styles)};
    auto append = [&](TextRun style) {
      if (!result.runs.empty()) {
        auto& prev = result.runs.back();
        auto other = style;
        other.first = prev.first;
        other.last = prev.last;
        if (prev.last == style.first && prev == other) {
          prev.last = style.last;
          return;
        }
      }
      result.runs.push_back(std::move(style));
    };
    if (!affix.empty() && removed.first < removed.last) {
      auto pos = direction == TruncateFrom::start ? removed.last - 1 : removed.first;
      for (auto r : runs)
        if (r.first <= pos && pos < r.last) {
          r.first = insertion;
          r.last = insertion + affix.size();
          append(r);
          break;
        }
    }
    for (auto r : suffix.styles) {
      r.first += insertion + affix.size();
      r.last += insertion + affix.size();
      append(r);
    }
    return result;
  }
};
class LineWrapper {
  std::shared_ptr<TextSystem> fonts;
  float size;

 public:
  explicit LineWrapper(std::shared_ptr<TextSystem> system, float fontSize = uiDefaults::fontSize)
      : fonts(std::move(system)), size(fontSize) {
    if (!fonts || !(size > 0 && std::isfinite(size)))
      throw std::invalid_argument("invalid line wrapper");
  }
  std::vector<WrappedLine> wrap_line(std::string_view text,
                                     float width,
                                     IndentAdjustment indent = IndentAdjustment::same,
                                     unsigned extra = 0) const {
    return wrap_paragraph(*fonts, text, width, indent, extra, size);
  }
  StyledText truncate_line(const StyledText& source,
                           float width,
                           std::string_view marker,
                           TruncateFrom side = TruncateFrom::end) const {
    if (!std::isfinite(width) || width < 0)
      throw std::invalid_argument("invalid width");
    auto line = fonts->shape_line(source.text, size);
    float affix = fonts->layout_width(std::string(marker), size);
    auto removed = truncation_range(*line, width, affix, side);
    return removed ? source.replace(*removed, marker, side) : source;
  }
  StyledText truncate_wrapped_line(const StyledText& source,
                                   float width,
                                   size_t limit,
                                   std::string_view marker,
                                   TruncateFrom side = TruncateFrom::end) const {
    if (!limit)
      return {};
    if (side != TruncateFrom::end)
      return truncate_line(
          source, side == TruncateFrom::start ? width * static_cast<float>(limit) : width, marker, side);
    auto rows = wrap_line(source.text, width);
    if (rows.size() <= limit)
      return source;
    auto& last = rows[limit - 1];
    auto line = fonts->shape_line(source.text.substr(last.first, last.len()), size);
    const float room = std::max(0.f, width - last.indent - fonts->layout_width(std::string(marker), size));
    auto cut = truncation_range(*line, room, 0);
    size_t from = cut ? last.first + cut->first : last.last;
    return source.replace({from, source.text.size()}, marker, TruncateFrom::end);
  }
};
inline LineWrapper line_wrapper(std::shared_ptr<TextSystem> fonts, float size = uiDefaults::fontSize) {
  return LineWrapper(std::move(fonts), size);
}
}  // namespace gpui
