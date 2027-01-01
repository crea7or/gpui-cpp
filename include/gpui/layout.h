#pragma once
#include <gpui/ui.h>

namespace gpui {
namespace trackLimits {
inline constexpr auto maxRepeat = 4096;
}  // namespace trackLimits
enum class Display { leaf, block, row, grid, column };
struct Metrics {
  float height;
  float baseline;
};
// A zero weight fixes a track at its minimum. Positive weights share surplus.
struct Track {
  bool operator==(const Track&) const = default;
  float minimum = 0, weight = 1;
  float maximum = std::numeric_limits<float>::infinity();
  float percent = 0;
};
struct Arrangement {
  Display display;
  std::vector<Track> tracks = {};
};
// A row child uses Style::width as its flex basis unless Layout::flexBasis is
// set. Bounds are parent-relative.
enum class Align { start, center, end, stretch, spaceBetween, spaceAround, spaceEvenly };
enum class GridMinimum { zero, minContent, maxContent };
struct GridTemplate {
  uint16_t repeat = 1;
  GridMinimum minimum = GridMinimum::zero;
  std::vector<Track> expand() const {
    if (!repeat || repeat > trackLimits::maxRepeat)
      throw std::invalid_argument("grid repeat");
    return std::vector<Track>(repeat);
  }
};
struct GridRefinement {
  std::optional<uint16_t> repeat;
  std::optional<GridMinimum> minimum;
  bool is_some() const { return repeat || minimum; }
  GridTemplate resolve(GridTemplate base) const {
    return {repeat.value_or(base.repeat), minimum.value_or(base.minimum)};
  }
};
struct AvailableSpace {
  enum class Kind { definite, minContent, maxContent } kind = Kind::definite;
  float pixels = 0;
  float min_size() const { return kind == Kind::definite ? pixels : 0; }
};
struct Layout {
  Display display = Display::leaf;
  Style style{};
  float padding = 0, gap = 0;
  unsigned columns = 1;
  bool baseline = false;
  Callback<Metrics(float)> measure;
  std::vector<Layout> children;
  Rect bounds{};
  float ascent = 0;
  std::optional<Element> element;
  std::optional<uint32_t> foreground;
  bool clipChildren = false;
  std::vector<Track> tracks = {};
  unsigned span = 1, rowSpan = 1;
  bool stretch = false;
  Callback<Arrangement(float)> query = {};
  bool wrap = false, reverse = false;
  Align justify = Align::start, align = Align::start;
  std::optional<Align> selfAlign = {};
  // Explicit grid lines are zero based. A missing coordinate is auto-placed.
  std::optional<unsigned> gridRow = {}, gridColumn = {};
  bool dense = false;
  Align justifyItems = Align::stretch, alignContent = Align::start;
  std::optional<Align> justifySelf = {};
  float minimumHeight = 0;
  std::optional<Rect> absolute = {};
  Callback<float()> minContent = {};
  std::vector<Track> rowTracks = {};
  bool reverseWrap = false;
  std::optional<float> viewportHeight = {};
  float scrollTop = 0, contentHeight = 0;
  Callback<float()> maxContent = {};
  std::optional<GridTemplate> columnTemplate = {}, rowTemplate = {};
  std::optional<Edges> paddingEdges = {};
  Edges margin{};
  std::optional<float> horizontalGap = {}, verticalGap = {};
  float maximumHeight = std::numeric_limits<float>::infinity();
  bool clipX = false, clipY = false;
  bool hidden = false;
  bool debugBorder = false, debugDescendants = false, selfBaseline = false;
  float scrollbarWidth = 0;
  std::optional<unsigned> columnEnd = {}, rowEnd = {};
  bool fullRowSpan = false, fullColumnSpan = false;
  bool positioned = false, explicitWidth = false;
  Callback<std::vector<size_t>(size_t)> prepaintOrder = {};
  Callback<void(std::span<const Rect>)> childrenPrepainted = {};
  struct Offsets {
    std::optional<float> top, right, bottom, left;
  } offsets{};
  std::optional<float> fixedHeight = {}, aspectRatio = {};
  struct AutoMargins {
    bool top = false, right = false, bottom = false, left = false;
    unsigned horizontal() const { return unsigned(left) + unsigned(right); }
    unsigned vertical() const { return unsigned(top) + unsigned(bottom); }
    float x(float room) const { return left ? std::max(0.f, room) / (right ? 2.f : 1.f) : 0.f; }
    float y(float room) const { return top ? std::max(0.f, room) / (bottom ? 2.f : 1.f) : 0.f; }
  } autoMargins{};
  // Initial main size: the width in a row, the height in a column. Grid and
  // block parents ignore it.
  std::optional<Size> flexBasis = {};
  Edges insets() const { return paddingEdges.value_or(Edges{padding, padding, padding, padding}); }
  float intrinsic(AvailableSpace::Kind) const;
  void compute(float width);
  // Parent-relative logical bounds, ascent and contentHeight are already resolved.
  // No intrinsic sizing, measurement or pixel rounding occurs here.
  Scene compose_bounds(float width, float height) const&;
  Scene compose_bounds(float width, float height) &&;
  // A temporary or moved layout gives its elements to the scene.
  Scene compose(float width, float height) &;
  Scene compose(float width, float height) &&;

 private:
  struct Step;
  Edges prepare(float width) const;
  float measure_leaf(float inner, float top);
  float resolved_height(float width, float natural) const;
  Step arrange(float width, Edges pad);
};
// IDs belong to one registry and never alias an erased node.
struct LayoutId {
  uint64_t value;
  std::weak_ptr<int> owner;
};
class LayoutRegistry {
  std::shared_ptr<int> token = std::make_shared<int>();
  std::map<uint64_t, Layout> roots;
  uint64_t next = 0;

 public:
  LayoutRegistry() = default;
  ~LayoutRegistry() = default;
  LayoutRegistry(const LayoutRegistry&) = delete;
  LayoutRegistry(LayoutRegistry&&) = delete;
  LayoutRegistry& operator=(LayoutRegistry&&) = delete;
  LayoutRegistry& operator=(const LayoutRegistry&) = delete;
  LayoutId request_layout(Layout layout) { return insert(std::move(layout)); }
  LayoutId request_measured_layout(Style style, std::function<Metrics(float)> fn) {
    Layout layout;
    layout.style = style;
    layout.measure = std::move(fn);
    return insert(std::move(layout));
  }
  LayoutId request_keyed_measured_layout(Id key, Style style, std::function<Metrics(float)> fn) {
    if (!key)
      throw std::invalid_argument("missing layout key");
    Layout layout;
    layout.style = style;
    layout.element.emplace(Element{key, {}, "", Role::label});
    layout.measure = std::move(fn);
    return insert(std::move(layout));
  }
  Rect layout_bounds(LayoutId id) { return get(id).bounds; }
  LayoutId insert(Layout layout) {
    roots.emplace(++next, std::move(layout));
    return {next, token};
  }
  Layout& get(LayoutId id) {
    if (id.owner.lock() != token)
      throw std::out_of_range("foreign layout");
    return roots.at(id.value);
  }
  void erase(LayoutId id) {
    get(id);
    roots.erase(id.value);
  }
  Rect compute(LayoutId id, AvailableSpace space) {
    auto& node = get(id);
    node.compute(space.kind == AvailableSpace::Kind::definite ? space.pixels : node.intrinsic(space.kind));
    return node.bounds;
  }
};
}  // namespace gpui
