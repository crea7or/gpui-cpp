#pragma once
#ifdef NDEBUG
// Keep source locations captured by inline SDK calls relative to the include root.
#line 6 "gpui/text.h"
#endif
#include <gpui/ui.h>

#include <functional>
#include <iterator>
#include <list>
#include <memory>
#include <string_view>
#include <unordered_set>

namespace gpui {
inline bool is_utf8_continuation(char c) {
  constexpr unsigned mask = 0xc0, continuation = 0x80;
  return (static_cast<unsigned char>(c) & mask) == continuation;
}

// All offsets are UTF-8 byte positions. Native shaping determines valid stops.
struct VisualRow {
  size_t first, last, next;
  float top, height, baseline;
};
struct ShapedGlyph {
  uint16_t index;
  size_t cluster;
  float x, y, advance;
};
class ShapedGlyphs {
  std::vector<ShapedGlyph> values;

 public:
  ShapedGlyphs() = default;
  explicit ShapedGlyphs(std::vector<ShapedGlyph> input) : values(std::move(input)) {}
  static ShapedGlyphs with_capacity(size_t n) {
    ShapedGlyphs result;
    result.values.reserve(n);
    return result;
  }
  void push(ShapedGlyph glyph) { values.push_back(glyph); }
  void append(ShapedGlyphs other) { values.insert(values.end(), other.values.begin(), other.values.end()); }
  std::span<const ShapedGlyph> glyphs() const& { return values; }
  std::span<const ShapedGlyph> glyphs() const&& = delete;
  std::vector<ShapedGlyph> into_vec() && { return std::move(values); }
  void translate(Point p) {
    for (auto& glyph : values) {
      glyph.x += p.x;
      glyph.y += p.y;
    }
  }
};
struct FontFeatures {
  std::vector<FontFeature> values;
  void set(FontFeature feature) {
    feature.code();
    for (auto& existing : values)
      if (existing.tag == feature.tag) {
        existing = std::move(feature);
        return;
      }
    values.push_back(std::move(feature));
  }
  FontFeatures& disable_ligatures() {
    set({"calt", 0});
    return *this;
  }
  std::optional<bool> is_calt_enabled() const {
    for (auto& feature : values)
      if (feature.tag == "calt")
        return feature.value == 1;
    return {};
  }
  const auto& tag_value_list() const { return values; }
};
struct ShapedRun {
  float size;
  bool rtl;
  std::vector<ShapedGlyph> glyphs;
  std::string family = {};
};
struct TextLayout {
  TextLayout() = default;

 protected:
  TextLayout(const TextLayout&) = default;
  TextLayout& operator=(const TextLayout&) = default;
  TextLayout(TextLayout&&) = default;
  TextLayout& operator=(TextLayout&&) = default;

 public:
  virtual std::vector<VisualRow> lines() const { return {}; }
  virtual std::vector<ShapedRun> runs() const { return {}; }
  virtual ~TextLayout() = default;
  virtual Rect bounds() const = 0;
  virtual float height() const { return bounds().h; }
  virtual float baseline() const = 0;
  virtual std::string_view original_text() const { return {}; }
  std::vector<VisualRow> rows() const { return lines(); }
  float ascent(size_t index = 0) const { return lines().at(index).baseline; }
  float descent(size_t index = 0) const {
    auto line = lines().at(index);
    return line.height - line.baseline;
  }
  float font_size() const {
    auto shaped = runs();
    return shaped.empty() ? 0 : shaped.front().size;
  }
  float start_x(size_t index) const {
    auto row = lines().at(index);
    auto rects = selection(row.first, row.last);
    if (rects.empty())
      return caret(row.first).x;
    float left = rects.front().x;
    for (auto r : rects)
      left = std::min(left, r.x);
    return left;
  }
  float row_width(size_t index) const {
    auto row = lines().at(index);
    auto left = start_x(index), right = left;
    for (auto r : selection(row.first, row.last))
      right = std::max(right, r.right());
    return right - left;
  }
  float content_width() const {
    float result = 0;
    for (auto& row : lines())
      for (auto r : selection(row.first, row.last))
        result = std::max(result, r.right());
    return result;
  }
  std::vector<ShapedRun> row_runs(size_t index) const {
    auto row = lines().at(index);
    auto result = runs();
    for (auto& run : result)
      std::erase_if(run.glyphs, [&](auto& glyph) {
        return glyph.cluster < row.first || glyph.cluster >= row.next;
      });
    std::erase_if(result, [](auto& run) {
      return run.glyphs.empty();
    });
    return result;
  }
  Element paint_foreground(Id id, Rect box, uint32_t color) const {
    Element item{id, box, std::string(original_text()), Role::label};
    item.fillOpacity = 0;
    item.foreground = color;
    item.wrap = lines().size() > 1;
    for (auto& run : runs()) {
      if (run.glyphs.empty())
        continue;
      auto first = std::min_element(run.glyphs.begin(), run.glyphs.end(), [](auto& a, auto& b) {
                     return a.cluster < b.cluster;
                   })->cluster;
      if (first < item.text.size()) {
        TextRun face{first, item.text.size(), run.size};
        face.family = run.family;
        item.runs.push_back(std::move(face));
      }
    }
    std::stable_sort(item.runs.begin(), item.runs.end(), [](auto& a, auto& b) {
      return a.first < b.first;
    });
    for (size_t i = 1; i < item.runs.size(); ++i)
      item.runs[i - 1].last = item.runs[i].first;
    return item;
  }
  void paint_background(
      Scene& target, Point origin, size_t first, size_t last, uint32_t color, std::function<Id()> allocate) const {
    for (auto r : selection(first, last)) {
      r.x += origin.x;
      r.y += origin.y;
      Element item{allocate(), r, "", Role::label};
      item.radius = 0;
      item.color = color;
      target.add(std::move(item));
    }
  }
  std::vector<VisualRow> line_layouts() const { return lines(); }
  std::optional<VisualRow> line_layout_for_index(size_t offset) const {
    auto rows = lines();
    for (size_t i = 0; i < rows.size(); ++i) {
      auto& row = rows[i];
      if (offset >= row.first && (offset < row.next || (i + 1 == rows.size() && offset == row.last)))
        return row;
    }
    return {};
  }
  std::string wrapped_text() const {
    auto text = original_text();
    std::string result;
    auto rows = lines();
    for (size_t i = 0; i < rows.size(); ++i) {
      if (i)
        result += '\n';
      if (rows[i].last > text.size())
        throw std::logic_error("missing layout source");
      result.append(text.substr(rows[i].first, rows[i].last - rows[i].first));
    }
    return result;
  }
  float line_height(size_t row = 0) const { return lines().at(row).height; }
  size_t closest_index_for_x(float x) const { return hit(x, 0); }
  std::optional<size_t> index_for_x(float x) const {
    if (x < 0 || x > width())
      return {};
    return closest_index_for_x(x);
  }
  std::optional<std::string> font_family_for_index(size_t offset) const {
    std::optional<std::string> family;
    size_t best = 0;
    if (offset >= len())
      return {};
    for (auto& run : runs())
      for (auto& glyph : run.glyphs) {
        if (glyph.cluster <= offset && (!family || glyph.cluster > best)) {
          family = run.family;
          best = glyph.cluster;
        }
      }
    return family;
  }
  size_t row_count() const { return lines().size(); }
  Size size() const {
    auto b = bounds();
    return {b.w, b.h};
  }
  float width() const { return bounds().w; }
  size_t len() const { return stops().empty() ? 0 : stops().back(); }
  Point position_for_index(size_t offset) const {
    if (offset > len())
      throw std::out_of_range("text index");
    return caret(offset).top_left();
  }
  float x_for_index(size_t offset) const { return position_for_index(offset).x; }
  size_t closest_index_for_position(Point p) const { return hit(p.x, p.y); }
  std::optional<size_t> index_for_position(Point p) const {
    if (!bounds().contains(p.x, p.y))
      return {};
    return hit(p.x, p.y);
  }
  std::vector<size_t> wrap_boundaries() const {
    std::vector<size_t> result;
    auto rows = lines();
    for (size_t i = 1; i < rows.size(); ++i)
      if (rows[i - 1].last == rows[i].first)
        result.push_back(rows[i].first);
    return result;
  }
  virtual const std::vector<size_t>& stops() const = 0;
  virtual Rect caret(size_t offset) const = 0;
  // Paragraph layouts can answer this without flattening the document.
  virtual size_t ceiling_stop(size_t offset, size_t length) const {
    const auto& s = stops();
    if (s.empty() || s.front() != 0 || s.back() != length)
      throw std::logic_error("invalid shaping stops");
    auto it = std::lower_bound(s.begin(), s.end(), offset);
    if (it == s.end())
      throw std::out_of_range("caret");
    return *it;
  }
  // Return the neighboring caret stop, or the offset itself at either end.
  virtual size_t adjacent_stop(size_t offset, bool forward) const {
    const auto& s = stops();
    if (forward) {
      auto it = std::upper_bound(s.begin(), s.end(), offset);
      return it == s.end() ? offset : *it;
    }
    auto it = std::lower_bound(s.begin(), s.end(), offset);
    return it == s.begin() ? offset : *std::prev(it);
  }
  virtual size_t hit(float x, float y) const = 0;
  virtual std::vector<Rect> selection(size_t first, size_t last) const = 0;
};
enum class WrapAffinity { preceding, following };
Rect caret_at(const TextLayout&, size_t, WrapAffinity, float indent = 0);
struct InlineActions {
  std::vector<std::pair<std::pair<size_t, size_t>, Id>> spans;
  Id hit(const TextLayout&, float x, float y) const;
  Id pressed = 0, hovered = 0;
  Id dispatch(const TextLayout& layout, const Event& e) {
    if (e.kind == Kind::cancel || e.kind == Kind::leave) {
      hovered = pressed = 0;
      return 0;
    }
    auto link = hit(layout, e.x, e.y);
    if (e.kind == Kind::move)
      hovered = link;
    if (e.kind == Kind::down)
      pressed = link;
    if (e.kind == Kind::up && std::exchange(pressed, 0) == link)
      return link;
    return 0;
  }
};
// Views are borrowed only for the duration of shaping. Ranges must be
// sorted, disjoint, nonempty, half-open UTF-8 byte intervals.
struct ShapingRequest {
  const std::string& text;
  float width;
  bool wrap = true;
  float size = uiDefaults::fontSize;
  bool rtl = false;
  std::span<const TextRun> runs = {};
  void validate() const;
};
// Preparation may fail or decline. Publishing cannot allocate or throw.
// Only TextClient may publish against its exclusively owned active layout.
struct PreparedInsertion {
  size_t caret = 0;
  virtual ~PreparedInsertion() = default;
  virtual void publish() noexcept = 0;
};
namespace detail {
inline std::unique_ptr<TextLayout> require_layout(std::unique_ptr<TextLayout> layout) {
  if (!layout)
    throw std::logic_error("missing layout");
  return layout;
}
}  // namespace detail
struct TextSystem {
  TextSystem() = default;

 protected:
  TextSystem(const TextSystem&) = default;
  TextSystem& operator=(const TextSystem&) = default;
  TextSystem(TextSystem&&) = default;
  TextSystem& operator=(TextSystem&&) = default;

 public:
  virtual ~TextSystem() = default;
  // Consumers that need a usable layout must check before caching or changing state.
  std::unique_ptr<TextLayout> checked_shape(
      const std::string& text, float width, bool wrap, float size = uiDefaults::fontSize, bool rtl = false) {
    return detail::require_layout(shape(text, width, wrap, size, rtl));
  }
  std::unique_ptr<TextLayout> checked_shape_styled(const ShapingRequest& request) {
    return detail::require_layout(shape_styled(request));
  }
  // Printable ASCII without wrapping uses one font and a fixed line height.
  virtual bool uniform_ascii_rows() const noexcept { return false; }
  virtual std::unique_ptr<TextLayout> shape_styled(const ShapingRequest& request) {
    request.validate();
    if (!request.runs.empty())
      throw std::logic_error("styled text measurement unavailable");
    return shape(request.text, request.width, request.wrap, request.size, request.rtl);
  }
  virtual std::unique_ptr<PreparedInsertion> prepare_insert(TextLayout&, size_t, const std::string&) { return {}; }
  virtual uint64_t font_revision() const noexcept { return 0; }
  std::unique_ptr<TextLayout> shape_line(const std::string& text, float size = uiDefaults::fontSize, bool rtl = false) {
    return checked_shape(text, 1000000.f, false, size, rtl);
  }
  float layout_width(const std::string& text, float size = uiDefaults::fontSize) {
    return shape_line(text, size)->width();
  }
  float em_layout_width(float size = uiDefaults::fontSize) { return layout_width("m", size); }
  Rect bounding_box(const std::string& text, float size = uiDefaults::fontSize) {
    return shape_line(text, size)->bounds();
  }
  virtual std::unique_ptr<TextLayout> shape(
      const std::string& utf8, float width, bool wrap, float fontSize = uiDefaults::fontSize, bool rtl = false) = 0;
};
class NoopTextSystem final : public TextSystem {
  struct Empty final : TextLayout {
    std::string text;
    std::vector<size_t> indices;
    explicit Empty(std::string str) : text(std::move(str)) {
      for (size_t i = 0; i < text.size(); ++i)
        if (!is_utf8_continuation(text[i]))
          indices.push_back(i);
      indices.push_back(text.size());
    }
    std::string_view original_text() const override { return text; }
    Rect bounds() const override { return {}; }
    float baseline() const override { return 0; }
    const std::vector<size_t>& stops() const override { return indices; }
    Rect caret(size_t pos) const override {
      if (!std::binary_search(indices.begin(), indices.end(), pos))
        throw std::out_of_range("caret");
      return {};
    }
    size_t hit(float, float) const override { return 0; }
    std::vector<Rect> selection(size_t first, size_t last) const override {
      if (first > last)
        throw std::invalid_argument("selection");
      caret(first);
      caret(last);
      return {};
    }
  };

 public:
  std::unique_ptr<TextLayout> shape(
      const std::string& input, float, bool, float = uiDefaults::fontSize, bool = false) override {
    return std::make_unique<Empty>(input);
  }
};
namespace detail {
// Read a bounded part of the text, so that a hit in a huge text stays cheap.
inline size_t layout_hash(const ShapingRequest& key) noexcept {
  constexpr size_t edge = 128;
  const std::string_view text = key.text;
  size_t seed = text.size();
  const auto mix = [&seed]<class T>(const T& value) {
    constexpr size_t golden = 0x9e3779b9;
    constexpr int left = 6, right = 2;
    seed ^= std::hash<T>{}(value) + golden + (seed << left) + (seed >> right);
  };
  if (text.size() <= 2 * edge) {
    mix(text);
  } else {
    mix(text.substr(0, edge));
    mix(text.substr(text.size() - edge));
  }
  mix(key.width);
  mix(key.size);
  mix(key.wrap);
  mix(key.rtl);
  mix(key.runs.size());
  // Identical text and run counts are common across differently styled rows.
  for (const auto& run : key.runs) {
    mix(run.first);
    mix(run.last);
    mix(run.size);
    mix(run.weight);
    const unsigned flags = unsigned(run.bold) | (unsigned(run.italic) << 1) | (unsigned(run.strike) << 2) |
                           (unsigned(run.underline) << 3) | (unsigned(run.color.has_value()) << 4) |
                           (unsigned(run.object.has_value()) << 5);
    mix(flags);
    if (run.color)
      mix(*run.color);
    if (!run.family.empty())
      mix(run.family);
    if (run.face)
      mix(run.face.get());
    for (const auto& feature : run.features) {
      mix(feature.tag);
      mix(feature.value);
    }
    if (run.object) {
      mix(run.object->width);
      mix(run.object->height);
      mix(run.object->baseline);
    }
  }
  return seed;
}
}  // namespace detail

// Per-window cache. The caller owns the text system and clears after font
// changes. The default cache favors externally held layouts up to a hard
// entry ceiling. Eviction never invalidates an existing shared handle.
// An explicit capacity is a strict limit, and zero disables the cache.
class LayoutCache {
 public:
  using Value = std::shared_ptr<const TextLayout>;

 private:
  struct Key {
    std::string text;
    float width, size;
    bool wrap, rtl;
    std::vector<TextRun> runs;
    bool operator==(const Key&) const = default;
  };
  struct Item {
    Key key;
    Value value;
    size_t hash;
  };
  using Items = std::list<Item>;
  using Entry = Items::iterator;
  struct Probe {
    std::reference_wrapper<const Key> key;
    size_t hash;
  };
  struct Hash {
    using is_transparent = void;
    size_t operator()(const Probe& probe) const noexcept { return probe.hash; }
    size_t operator()(Entry entry) const noexcept { return entry->hash; }
  };
  struct Equal {
    using is_transparent = void;
    // Entries are distinct even when a key does not equal itself, like NaN.
    bool operator()(Entry a, Entry b) const noexcept { return a == b; }
    bool operator()(const Probe& a, Entry b) const { return a.hash == b->hash && a.key.get() == b->key; }
    bool operator()(Entry a, const Probe& b) const { return (*this)(b, a); }
  };
  TextSystem& system;
  size_t limit;
  bool strict;
  uint64_t revision = 0;
  detail::CacheLoads loads;
  Items items;  // The most recent layout comes first.
  std::unordered_set<Entry, Hash, Equal> index;

  LayoutCache(TextSystem& engine, size_t capacity, bool fixed) : system(engine), limit(capacity), strict(fixed) {}
  // Look at two entries at most, so that every call stays cheap. One call adds
  // one entry, so the cache still shrinks when layouts are no longer in use.
  void trim() {
    for (int i = 0; i < 2 && items.size() > limit; ++i) {
      const auto last = std::prev(items.end());
      // External handles keep their layout alive even after eviction.
      constexpr size_t maxPinned = 4096;
      if (!strict && items.size() <= maxPinned && last->value.use_count() > 1) {
        items.splice(items.begin(), items, last);
      } else {
        index.erase(last);
        items.erase(last);
      }
    }
  }

 public:
  explicit LayoutCache(TextSystem& engine) : LayoutCache(engine, uiDefaults::layoutCacheCapacity, false) {}
  explicit LayoutCache(TextSystem& engine, size_t capacity) : LayoutCache(engine, capacity, true) {}
  // The index refers to the items of this object.
  LayoutCache(const LayoutCache&) = delete;
  LayoutCache& operator=(const LayoutCache&) = delete;
  LayoutCache(LayoutCache&&) = delete;
  LayoutCache& operator=(LayoutCache&&) = delete;
  ~LayoutCache() = default;

  Value layout_line(std::string text, float size = uiDefaults::fontSize, bool rtl = false) {
    constexpr auto unbounded = 1000000.f;
    return shape(std::move(text), unbounded, false, size, rtl);
  }
  Value shape_text(std::string text, float width, float size = uiDefaults::fontSize, bool rtl = false) {
    return shape(std::move(text), width, true, size, rtl);
  }
  size_t size() const { return items.size(); }
  void clear() {
    index.clear();
    items.clear();
    if (index.bucket_count() / 4 > limit)
      decltype(index){}.swap(index);
  }
  Value shape(std::string text, float width, bool wrap = true, float size = uiDefaults::fontSize, bool rtl = false) {
    return styled(std::move(text), width, wrap, size, rtl, {});
  }
  Value styled(std::string text, float width, bool wrap, float size, bool rtl, std::vector<TextRun> runs) {
    if (system.font_revision() != revision) {
      clear();
      revision = system.font_revision();
    }
    if (!limit)
      return system.checked_shape_styled({text, width, wrap, size, rtl, runs});
    Key key{std::move(text), width, size, wrap, rtl, std::move(runs)};
    const auto code = detail::layout_hash({key.text, key.width, key.wrap, key.size, key.rtl, key.runs});
    if (const auto found = index.find(Probe{key, code}); found != index.end()) {
      const auto entry = *found;
      items.splice(items.begin(), items, entry);
      auto value = entry->value;
      trim();
      return value;
    }
    Value value = loads.load(
        [&] {
          return system.checked_shape_styled({key.text, width, wrap, size, rtl, key.runs});
        },
        [&] {
          return index.contains(Probe{key, code});
        });
    if (limit) {
      items.push_front({std::move(key), value, code});
      try {
        index.insert(items.begin());
      } catch (...) {
        items.pop_front();
        throw;
      }
      trim();
    }
    return value;
  }
};
enum class IndentAdjustment { none, same, extra };
struct WrappedLine {
  size_t first, last;
  float indent, top, height;
  size_t len() const { return last - first; }
  Element paint(Id id, std::string_view input, Point at, float width) const {
    if (last < first || last > input.size())
      throw std::out_of_range("wrapped line range");
    Element item{id,
                 {at.x + indent, at.y + top, std::max(0.f, width - indent), height},
                 std::string(input.substr(first, len())),
                 Role::label};
    item.fillOpacity = 0;
    return item;
  }
  Element paint_background(Id id, Point at, float width, uint32_t color) const {
    Element item{id, {at.x + indent, at.y + top, std::max(0.f, width - indent), height}, "", Role::label};
    item.radius = 0;
    item.color = color;
    return item;
  }
};
std::vector<WrappedLine> wrap_paragraph(TextSystem&,
                                        std::string_view,
                                        float width,
                                        IndentAdjustment mode = IndentAdjustment::same,
                                        unsigned extra = 0,
                                        float size = uiDefaults::fontSize);
struct TextRange {
  size_t first = 0, last = 0;
  bool operator==(const TextRange&) const = default;
};
std::string clamp_text(TextSystem&, const std::string&, float width, size_t rows, float size = uiDefaults::fontSize);
std::string truncate_text(TextSystem&,
                          const std::string&,
                          float width,
                          TruncateFrom from = TruncateFrom::end,
                          float size = uiDefaults::fontSize);
struct Highlight {
  TextRange range;
  std::optional<bool> bold, italic, strike, underline;
  std::optional<float> size;
};
std::vector<TextRun> combine_highlights(std::string_view, std::span<const Highlight>);
struct Clipboard {
  Clipboard() = default;

 protected:
  Clipboard(const Clipboard&) = default;
  Clipboard& operator=(const Clipboard&) = default;
  Clipboard(Clipboard&&) = default;
  Clipboard& operator=(Clipboard&&) = default;

 public:
  virtual ~Clipboard() = default;
  virtual void write(std::string) = 0;
  virtual std::optional<std::string> read() = 0;
};
// UTF-8, half-open byte ranges. A marked composition is one undo operation.
class TextClient {
  struct State {
    std::string text;
    TextRange selected;
    bool reversed = false;
    size_t active() const { return reversed ? selected.first : selected.last; }
  };
  State current;
  std::optional<std::pair<size_t, size_t>> protectedEnds;
  std::optional<State> original;
  std::optional<TextRange> marked;
  // One undo or redo step. It replaces length bytes at first of the text it
  // applies to, then restores the selection.
  struct Edit {
    size_t first = 0, length = 0;
    std::string text;
    TextRange selected;
    bool reversed = false;
  };
  std::vector<Edit> undoStack, redoStack;
  // How a further edit extends the latest undo step. The text is set only if
  // the step has to restore more of it.
  struct Extension {
    size_t first = 0, length = 0;
    std::optional<std::string> text;
  };
  Extension extend_step(TextRange range, size_t inserted) const;
  Edit composition_step() const;
  void record(Edit step) noexcept;
  bool replay(std::vector<Edit>& from, std::vector<Edit>& to);
  bool grouping = false, grouped = false;
  TextSystem& system;
  float width;
  std::unique_ptr<TextLayout> layout;
  void apply(State);
  void replace(std::string text,
               bool composing,
               std::optional<TextRange> selection = {},
               std::optional<TextRange> target = {});

 public:
  bool acceptsText = true, preferIme = true;
  void editable(std::optional<TextRange> range);
  TextRange editable_range() const {
    if (!protectedEnds)
      return {0, text().size()};
    return {protectedEnds->first, text().size() - protectedEnds->second};
  }
  TextClient(TextSystem&, float width, std::string text = {});
  const std::string& text() const { return current.text; }
  TextRange selection() const { return current.selected; }
  bool selection_reversed() const { return current.reversed; }
  size_t selection_anchor() const { return current.reversed ? current.selected.last : current.selected.first; }
  size_t selection_head() const { return current.active(); }
  // Preserve the active end while keeping selection() in ascending byte order.
  void select_with_anchor(size_t anchor, size_t head) {
    select({std::min(anchor, head), std::max(anchor, head)});
    current.reversed = head < anchor;
  }
  auto composition() const { return marked; }
  void select(TextRange);
  void begin_edit_group() noexcept {
    grouping = true;
    grouped = false;
  }
  void end_edit_group() noexcept { grouping = grouped = false; }
  bool can_undo() const noexcept { return acceptsText && (original || !undoStack.empty()); }
  bool can_redo() const noexcept { return acceptsText && !original && !redoStack.empty(); }
  void reset(std::string text = {});
  void mark(std::string text) { replace(std::move(text), true); }
  void commit(std::string text) { replace(std::move(text), false); }
  void cancel();
  void unmark();
  void replace_and_mark(std::optional<TextRange> units, std::string input, TextRange relativeUnits);
  void delete_forward();
  void move_caret(bool right, bool extend = false);
  size_t length_utf16() const;
  TextRange to_utf16(TextRange bytes) const;
  TextRange from_utf16(TextRange units) const;
  TextRange selected_utf16() const { return to_utf16(selection()); }
  std::optional<TextRange> marked_utf16() const { return marked ? std::optional(to_utf16(*marked)) : std::nullopt; }
  void select_utf16(TextRange range) { select(from_utf16(range)); }
  std::string text_utf16(TextRange range) const;
  void replace_utf16(TextRange range, std::string text, bool composing = false);
  Rect range_bounds(TextRange range) const;
  const TextLayout& shaped() const { return *layout; }
  void backspace();
  void copy(Clipboard& clipboard) const {
    if (current.selected.first != current.selected.last)
      clipboard.write(selected_text());
  }
  void paste(Clipboard& clipboard) {
    if (auto text = clipboard.read())
      commit(std::move(*text));
  }
  bool undo();
  bool redo();
  std::string selected_text() const {
    return current.text.substr(current.selected.first, current.selected.last - current.selected.first);
  }
  Rect caret() const { return layout->caret(selection_head()); }
  size_t hit(float x, float y) const { return layout->hit(x, y); }
  Rect bounds() const { return layout->bounds(); }
  std::vector<Rect> selection_bounds(TextRange range) const { return layout->selection(range.first, range.last); }
  void resize(float next) {
    auto replacement = system.checked_shape(current.text, next, true);
    width = next;
    layout = std::move(replacement);
  }
};
template <class BoundsForRange>
std::optional<Rect> compute_ime_candidate_bounds(std::optional<TextRange> marked,
                                                 TextRange selection,
                                                 bool reversed,
                                                 BoundsForRange bounds) {
  size_t offset = reversed ? selection.first : selection.last;
  if (marked) {
    offset = marked->first;
    auto end = selection.last;
    if (auto caret = bounds(TextRange{end, end})) {
      size_t next = end;
      while (end > marked->first) {
        --end;
        auto point = bounds(TextRange{end, end});
        if (!point)
          continue;
        if (std::abs(point->y - caret->y) > .1f) {
          offset = next;
          break;
        }
        next = end;
      }
    }
  }
  return bounds(TextRange{offset, offset});
}
struct TextInputConfiguration {
  bool acceptsText = true, preferIme = true;
};
// Views keep only a weak reference to the editor's entity. Native offsets are
// UTF-16.
template <class Model>
class EntityInputHandler {
  std::optional<FocusHandle> focused;
  WeakEntity<Model> owner;
  std::function<TextClient&(Model&)> client;
  template <class F>
  auto query(App& app, F&& read) const {
    using T = std::invoke_result_t<F, const TextClient&>;
    std::optional<T> result;
    app.check();
    auto entity = owner.lock();
    if (!entity)
      return result;
    entity.check(app);
    auto pin = entity.state;
    ++pin->readers;
    detail::ScopeExit restore{[&] {
      --pin->readers;
    }};
    result.emplace(std::invoke(std::forward<F>(read), std::as_const(client(pin->value))));
    return result;
  }
  template <class F>
  bool modify(App& app, F&& edit) const {
    if (!accepts_text_input(app))
      return false;
    auto entity = owner.lock();
    if (!entity)
      return false;
    entity.update(app, [&](Model& value) {
      std::invoke(edit, client(value));
    });
    return true;
  }

 public:
  auto text_input_configuration(App& app) const {
    return query(app, [](const TextClient& c) {
      return TextInputConfiguration{c.acceptsText, c.preferIme};
    });
  }
  std::optional<Rect> ime_candidate_bounds(App& app, bool reversed = false) const {
    auto selection = query(app, [](const TextClient& c) {
      return std::pair{c.selected_utf16(), c.selection_reversed()};
    });
    if (!selection)
      return {};
    return compute_ime_candidate_bounds(marked_text_range(app),
                                        selection->first,
                                        reversed || selection->second,
                                        [&](TextRange range) -> std::optional<Rect> {
                                          try {
                                            return bounds_for_range(app, range);
                                          } catch (const std::out_of_range&) {
                                            return {};
                                          } catch (const std::invalid_argument&) {
                                            return {};
                                          }
                                        });
  }
  bool accepts_text_input(App& app) const {
    return query(app,
                 [](const TextClient& c) {
                   return c.acceptsText;
                 })
        .value_or(false);
  }
  bool prefers_ime_for_printable_keys(App& app) const {
    return query(app,
                 [](const TextClient& c) {
                   return c.preferIme;
                 })
        .value_or(false);
  }
  bool dispatch_input(App& app, std::string text) const { return replace_text_in_range(app, {}, std::move(text)); }
  bool query_accepts_focused_text_input(App& app, const Window& window, const FocusHandle& focus) const {
    return focus.is_focused(window) && query_accepts_focused_text_input(app, window);
  }
  bool query_accepts_focused_text_input(App& app, const Window& window) const {
    return focused && focused->is_focused(window) && accepts_text_input(app);
  }
  template <class Keys>
  bool query_prefers_ime_for_printable_keys(App& app, const Keys& keys) const {
    return !keys.has_pending_keystrokes() && prefers_ime_for_printable_keys(app);
  }
  template <class Keys>
  bool query_prefers_ime_for_keystroke(App& app, const Keys& keys, const Event& key) const {
    return query_prefers_ime_for_printable_keys(app, keys) && (!focused || keys.is_focused(*focused)) &&
           !keys.has_complete_binding(key);
  }
  bool query_prefers_ime_for_keystroke(App& app, const Event& key) const {
    return key.kind == Kind::key_down && !key.text.empty() && accepts_text_input(app) &&
           (key.preference == InputPreference::characters || prefers_ime_for_printable_keys(app));
  }
  std::optional<size_t> text_length_utf16(App& app) const {
    return query(app, [](const TextClient& c) {
      return c.length_utf16();
    });
  }
  std::optional<TextRange> selected_text_range(App& app) const {
    return query(app, [](const TextClient& c) {
      return c.selected_utf16();
    });
  }
  std::optional<TextRange> marked_text_range(App& app) const {
    return query(app,
                 [](const TextClient& c) {
                   return c.marked_utf16();
                 })
        .value_or(std::optional<TextRange>{});
  }
  std::optional<TextRange> text_input_editable_range(App& app) const {
    return query(app, [](const TextClient& c) {
      return c.to_utf16(c.editable_range());
    });
  }
  std::optional<std::string> text_for_range(App& app, TextRange units) const {
    return query(app, [&](const TextClient& c) {
      return c.text_utf16(units);
    });
  }
  std::optional<Rect> bounds_for_range(App& app, TextRange units) const {
    return query(app, [&](const TextClient& c) {
      return c.range_bounds(c.from_utf16(units));
    });
  }
  std::optional<std::vector<Rect>> selection_bounds_for_range(App& app, TextRange units) const {
    return query(app, [&](const TextClient& c) {
      return c.selection_bounds(c.from_utf16(units));
    });
  }
  std::optional<Rect> element_bounds(App& app) const {
    return query(app, [](const TextClient& c) {
      return c.bounds();
    });
  }
  std::optional<Rect> selected_bounds(App& app) const {
    return query(app, [](const TextClient& c) {
      return c.range_bounds(c.selection());
    });
  }
  std::optional<size_t> character_index_for_point(App& app, Point p) const {
    return query(app, [&](const TextClient& c) {
      auto offset = c.hit(p.x, p.y);
      return c.to_utf16({offset, offset}).first;
    });
  }
  bool set_selected_text_range(App& app, TextRange units) const {
    return modify(app, [&](TextClient& c) {
      c.select_utf16(units);
    });
  }
  bool replace_text_in_range(App& app, std::optional<TextRange> units, std::string text) const {
    return modify(app, [&](TextClient& c) {
      if (units)
        c.replace_utf16(*units, std::move(text));
      else
        c.commit(std::move(text));
    });
  }
  bool replace_and_mark_text_in_range(App& app,
                                      std::optional<TextRange> units,
                                      std::string text,
                                      TextRange relative) const {
    return modify(app, [&](TextClient& c) {
      c.replace_and_mark(units, std::move(text), relative);
    });
  }
  EntityInputHandler& track_focus(FocusHandle handle) {
    focused = handle;
    return *this;
  }
  std::optional<Id> focus_id() const {
    if (focused && focused->valid())
      return focused->id;
    return {};
  }
  bool commit_text_on_pointer_press(App& app, std::string text) const {
    return replace_text_in_range(app, {}, std::move(text));
  }
  bool unmark_text(App& app) const {
    return modify(app, [](TextClient& c) {
      c.unmark();
    });
  }
  bool paste(App& app, Clipboard& source) const {
    if (!accepts_text_input(app))
      return false;
    auto text = source.read();
    return text && replace_text_in_range(app, {}, std::move(*text));
  }

  EntityInputHandler(const Entity<Model>& entity, std::function<TextClient&(Model&)> get)
      : owner(entity), client(std::move(get)) {}
  bool replace(App& app, TextRange units, std::string input, bool composing = false) const {
    auto model = owner.lock();
    if (!model)
      return false;
    bool handled = false;
    model.update(app, [&](Model& value) {
      auto& text = client(value);
      if (!text.acceptsText)
        return;
      text.replace_utf16(units, std::move(input), composing);
      handled = true;
    });
    return handled;
  }
};
#ifdef GPUI_HAS_WINDOWS
std::unique_ptr<TextSystem> windows_text();
std::unique_ptr<TextSystem> windows_text(const WindowsFont&);
#endif
}  // namespace gpui
