#pragma once
#include <gpui/desktop.h>
#include <gpui/shaped_line.h>
#include <gpui/text_geometry.h>
namespace gpui {
// Offsets are glyph indices, with one ASCII byte per advance.
inline std::vector<size_t> word_breaks(std::string_view text,
                                       std::span<const float> advances,
                                       float width,
                                       size_t lines) {
  if (text.size() != advances.size() || !lines || width < 0)
    throw std::invalid_argument("wrap parameters");
  std::vector<size_t> breaks;
  for (size_t start = 0; start < text.size() && breaks.size() + 1 < lines;) {
    size_t i = start, last = start;
    float x = 0;
    while (i < text.size() && (i == start || x + advances[i] <= width)) {
      x += advances[i];
      if (text[i++] == ' ')
        last = i;
    }
    if (i == text.size())
      break;
    start = last > start ? last : i;
    breaks.push_back(start);
  }
  return breaks;
}
class TextFrames {
  using Key = std::tuple<std::string, float, float>;

 public:
  struct Entry {
    std::shared_ptr<const std::string> text;
    std::shared_ptr<TextLayout> layout;
  };

 private:
  std::map<Key, Entry> previous, live;
  std::map<std::string, std::shared_ptr<std::vector<size_t>>> plans;
  TextSystem& system;
  detail::CacheLoads loads;

 public:
  unsigned measurements = 0;
  explicit TextFrames(TextSystem& owner) : system(owner) {}
  Entry get(std::shared_ptr<const std::string> text, float width, float size = uiDefaults::fontSize) {
    if (!text || !std::isfinite(width) || !(size > 0 && std::isfinite(size)))
      throw std::invalid_argument("layout");
    Key key{*text, width, size};
    if (auto it = live.find(key); it != live.end())
      return it->second;
    if (auto it = previous.find(key); it != previous.end())
      return live.emplace(key, it->second).first->second;
    auto layout = loads.load(
        [&] {
          return system.checked_shape(*text, width, true, size);
        },
        [&] {
          return live.contains(key);
        });
    ++measurements;
    return live.emplace(key, Entry{text, std::move(layout)}).first->second;
  }
  auto get(std::string text, float width) { return get(std::make_shared<const std::string>(std::move(text)), width); }
  auto plan(const Entry& e) {
    auto& slot = plans[*e.text];
    if (!slot)
      slot = std::make_shared<std::vector<size_t>>(e.layout->stops());
    return slot;
  }
  size_t plans_ready() const { return plans.size(); }
  void finish() {
    previous = std::move(live);
    live.clear();
    std::erase_if(plans, [&](auto& item) {
      return std::none_of(previous.begin(), previous.end(), [&](auto& p) {
        return *p.second.text == item.first;
      });
    });
  }
  void fonts_changed() {
    previous.clear();
    live.clear();
    plans.clear();
  }
};
struct WrapperPool {
  struct Wrapper {
    Id font;
    float size;
    unsigned generation;
    std::map<char32_t, float> widths;
  };
  static constexpr size_t defaultLimit = 16, defaultWidthLimit = 4096;
  size_t limit = defaultLimit, widthLimit = defaultWidthLimit;
  unsigned generation = 0;
  std::list<Wrapper> idle;
  Wrapper take(Id id, float size) {
    for (auto i = idle.begin(); i != idle.end(); ++i)
      if (i->font == id && i->size == size) {
        auto result = std::move(*i);
        idle.erase(i);
        return result;
      }
    return {id, size, generation, {}};
  }
  void put(Wrapper w) {
    if (w.generation != generation || w.widths.size() > widthLimit || !limit)
      return;
    idle.push_back(std::move(w));
    while (idle.size() > limit)
      idle.pop_front();
  }
  void fonts_changed() {
    ++generation;
    idle.clear();
  }
};
inline std::vector<Rect> draw_underlines(
    const TextLayout& layout, float width, TextRange range, float offset, std::function<void(Rect)> handler = {}) {
  auto boxes = RowGeometry(layout, width).underline(range, offset);
  if (range.last > range.first && layout.caret(range.first).x == layout.caret(range.last).x &&
      layout.caret(range.first).y == layout.caret(range.last).y) {
    auto caret = layout.caret(range.first);
    boxes = {{caret.x, caret.y + layout.baseline() + offset, 0, offset}};
  }
  if (handler)
    for (auto box : boxes)
      handler(box);
  return boxes;
}
struct SharedInput {
  std::string value;
  size_t cursor = 0;
  void replace(std::string next) {
    value = std::move(next);
    cursor = std::min(cursor, value.size());
    while (cursor && cursor < value.size() && is_utf8_continuation(value[cursor]))
      --cursor;
  }
  void type(std::string_view text) {
    value.insert(cursor, text);
    cursor += text.size();
  }
};
inline std::vector<float> fixed_cells(std::string_view text, const TextLayout& layout, float advance) {
  std::vector<float> positions;
  auto& stops = layout.stops();
  if (stops.empty())
    return positions;
  for (size_t i = 0; i < text.size(); ++i)
    if (!is_utf8_continuation(text[i]))
      positions.push_back(float(std::upper_bound(stops.begin(), stops.end(), i) - stops.begin() - 1) * advance);
  return positions;
}
}  // namespace gpui
#ifdef GPUI_HAS_WINDOWS
#include <gpui/desktop.h>
namespace gpui {
struct FontMeasurements {
  FontCatalog catalog;
  std::map<std::pair<size_t, float>, FontMetrics> metrics;
  std::map<size_t, std::string> reverse;
  auto resolve(std::string family, unsigned weight = uiDefaults::normalFontWeight, bool italic = false) {
    FontId id{};
    try {
      id = catalog.resolve(family, weight, italic);
    } catch (const std::invalid_argument&) {
      family = generic_font(GenericFont::sans);
      id = catalog.resolve(family, weight, italic);
    }
    reverse.try_emplace(id.index, family);
    return id;
  }
  FontMetrics measure(FontId id, float size) {
    auto key = std::pair{id.index, size};
    auto it = metrics.find(key);
    if (it == metrics.end()) {
      auto value = catalog.get(id).metrics(size);
      // Zoom and animation can produce an unlimited sequence of float keys.
      // Retire a full generation without invalidating stable font IDs.
      if (metrics.size() >= uiDefaults::layoutCacheCapacity * std::max<size_t>(1, catalog.size()))
        metrics.clear();
      it = metrics.emplace(key, value).first;
    }
    return it->second;
  }
  void fonts_changed() {
    metrics.clear();
    reverse.clear();
    catalog = FontCatalog{};
  }
};
}  // namespace gpui
#endif
namespace gpui {
struct FlatRows {
  static constexpr float cellWidth = 8.f;
  static constexpr float lineHeight = 17.f;
  static constexpr float viewportWidth = 100.f;
  std::vector<size_t> order;
  size_t columns, end;
  float inset;
  std::optional<std::pair<float, float>> position(size_t index) const {
    if (!columns)
      return {};
    auto it = std::find(order.begin(), order.end(), index);
    if (it == order.end())
      return {};
    auto n = size_t(it - order.begin());
    auto count = std::min(columns, order.size() - (n / columns) * columns);
    return std::pair{
        (viewportWidth - cellWidth * static_cast<float>(count)) * inset + cellWidth * static_cast<float>(n % columns),
        lineHeight * static_cast<float>(n / columns)};
  }
  size_t closest(float x, float y) const {
    if (!columns || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(inset) || y < 0 || order.empty())
      return end;
    const auto row = y / lineHeight;
    if (row >= static_cast<float>(order.size()))
      return end;
    const auto index = static_cast<size_t>(row);
    if (index > (order.size() - 1) / columns)
      return end;
    const auto start = index * columns;
    if (start >= order.size())
      return end;
    auto count = std::min(columns, order.size() - start);
    float local = x - (viewportWidth - cellWidth * static_cast<float>(count)) * inset;
    size_t at = start + size_t(std::clamp(std::ceil((local - cellWidth / 2) / cellWidth), 0.f, float(count)));
    return at < order.size() ? order[at] : end;
  }
};
struct EmptyLine {
  ShapedLine line;
  float x(size_t byte) const {
    line.boundary(byte);
    return 0;
  }
  size_t closest(float position) const { return position <= 0 ? 0 : line.text.size(); }
};
inline std::vector<size_t> visible_rows(std::span<const Rect> boxes, Rect mask) {
  std::vector<size_t> result;
  for (size_t i = 0; i < boxes.size(); ++i)
    if (mask.intersects(boxes[i]))
      result.push_back(i);
  return result;
}
}  // namespace gpui
