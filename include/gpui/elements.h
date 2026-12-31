#pragma once
#include <gpui/motion.h>
#include <gpui/shaped_line.h>
#include <gpui/styled.h>

#include <variant>

namespace gpui {
inline Id named_usize(std::string_view name, size_t index) {
  uint64_t value = 14695981039346656037ULL;
  for (unsigned char b : name)
    value = (value ^ b) * 1099511628211ULL;
  value = (value ^ index) * 1099511628211ULL;
  return value ? value : 1;
}
template <class T>
class AtlasTextureList {
  std::vector<std::optional<T>> slots;

 public:
  size_t insert(T item) {
    for (size_t i = 0; i < slots.size(); ++i)
      if (!slots[i]) {
        slots[i] = std::move(item);
        return i;
      }
    slots.emplace_back(std::move(item));
    return slots.size() - 1;
  }
  std::optional<T> remove(size_t key) { return std::exchange(slots.at(key), {}); }
  auto drain() { return std::exchange(slots, {}); }
  std::span<std::optional<T>> iter_mut() & { return slots; }
};
struct HighlightStyle {
  std::optional<Hsla> foreground, background;
  std::optional<bool> bold, italic, underline, strike;
  static HighlightStyle color(Hsla value) {
    HighlightStyle result;
    result.foreground = value;
    return result;
  }
  HighlightStyle highlight(const HighlightStyle& other) const {
    auto result = *this;
    if (other.foreground)
      result.foreground = other.foreground;
    if (other.background)
      result.background = other.background;
    if (other.bold)
      result.bold = other.bold;
    if (other.italic)
      result.italic = other.italic;
    if (other.underline)
      result.underline = other.underline;
    if (other.strike)
      result.strike = other.strike;
    return result;
  }
};
struct PaintedPath {
  Element primitive;
  PathTiles tiles;
  PaintedPath(Id id, Rect bounds, Bitmap image, float scale = 1)
      : primitive{id, bounds, "", Role::label},
        tiles(PathTiles::bin(bounds.x, bounds.y, bounds.right(), bounds.bottom(), scale)) {
    primitive.fillOpacity = 0;
    primitive.image = std::move(image);
    primitive.radius = 0;
  }
  size_t tile_count() const { return size_t(tiles.rows) * tiles.cols; }
  void append_to(Scene& scene) const {
    if (tile_count())
      scene.add(primitive);
  }
};
struct InspectorRegistry {
  std::map<Id, std::string> names;
  using Renderer = std::function<Scene(const Window&, Id, std::string_view)>;
  Renderer render;
  explicit InspectorRegistry(App&) {}
  void register_inspector_element(Id id, std::string name) { names.insert_or_assign(id, std::move(name)); }
  void set_inspector_renderer(Renderer renderer) { render = std::move(renderer); }
  Scene render_inspector_states(const Window& window, Id id) const {
    if (!render || !names.contains(id))
      return {};
    auto callback = render;
    auto name = names.at(id);
    return callback(window, id, name);
  }
};
struct TextStyleRefinement {
  std::optional<bool> underline, strike, bold, italic;
  std::optional<float> size;
  std::optional<std::string> family;
  bool is_some() const { return underline || strike || bold || italic || size || family; }
  TextRun refine(TextRun run) const {
    run.underline = underline.value_or(run.underline);
    run.strike = strike.value_or(run.strike);
    run.bold = bold.value_or(run.bold);
    run.italic = italic.value_or(run.italic);
    run.size = size.value_or(run.size);
    if (family) {
      run.family = *family;
      run.face.reset();
    }
    return run;
  }
};
struct PaddedBool32 {
  uint32_t value = 0;
  bool as_bool() const { return value != 0; }
};
struct SpringTarget {
  float target;
  bool relative = false;
  float resolve(float initial) const { return relative ? initial + target : target; }
};
class ActivityGuard {
  std::shared_ptr<Job> cleanup;

 public:
  ActivityGuard() = default;
  template <class F>
    requires std::is_nothrow_invocable_v<F&>
  explicit ActivityGuard(F fn)
      : cleanup(new Job(std::move(fn)), [](Job* job) {
          (*job)();
          delete job;
        }) {}
  static ActivityGuard noop() { return {}; }
};
struct LengthSize {
  Length width, height;
  static LengthSize automatic() { return {}; }
  static LengthSize full() { return {relative(1), relative(1)}; }
  Size to_pixels(Size parent, float rem, float dpi = 1) const {
    return {width.resolve(parent.width, rem, dpi), height.resolve(parent.height, rem, dpi)};
  }
};
struct LengthEdges {
  Length top, right, bottom, left;
  static LengthEdges automatic() { return {}; }
  Edges to_pixels(Size parent, float rem, float dpi = 1) const {
    return {top.resolve(parent.height, rem, dpi),
            right.resolve(parent.width, rem, dpi),
            bottom.resolve(parent.height, rem, dpi),
            left.resolve(parent.width, rem, dpi)};
  }
};
struct LengthCorners {
  Length topLeft, topRight, bottomRight, bottomLeft;
  Corners to_pixels(Size parent, float rem, float dpi = 1) const {
    auto r = [&](Length value) {
      return value.resolve(std::min(parent.width, parent.height), rem, dpi);
    };
    return {r(topLeft), r(topRight), r(bottomRight), r(bottomLeft)};
  }
};
struct LineFragment {
  std::variant<std::string, Element> value;
  static LineFragment text(std::string str) { return {std::move(str)}; }
  static LineFragment element(Element node) { return {std::move(node)}; }
};
struct FileDragPaths {
  std::vector<std::string> entries;
  std::span<const std::string> paths() const& { return entries; }
};
class DragState {
  std::any data;
  std::optional<Cursor> cursor;

 public:
  explicit DragState(App&) {}
  template <class T>
  void start(T value) {
    data = std::move(value);
    cursor.reset();
  }
  bool has_active_drag() const { return data.has_value(); }
  void stop_active_drag() {
    data.reset();
    cursor.reset();
  }
  void set_active_drag_cursor_style(Cursor value) {
    if (!has_active_drag())
      throw std::logic_error("inactive drag");
    cursor = value;
  }
  std::optional<Cursor> active_drag_cursor_style() const { return cursor; }
  const std::any& drag() const& { return data; }
  template <class T>
  const T* dragged_item() const& {
    return std::any_cast<T>(&data);
  }
};
struct Colors {
  uint32_t text = 0x252525, selectedText = 0xffffff, background = 0xffffff, disabled = 0xb0b0b0, selected = 0x2a63d9,
           border = 0xd9d9d9, separator = 0xe6e6e6, container = 0xf4f5f5;
  static Colors light() { return {}; }
  static Colors dark() { return {0xffffff, 0xffffff, 0x222222, 0x565656, 0x2457ca, 0, 0xd9d9d9, 0x262626}; }
  static Colors for_appearance(bool darkMode) { return darkMode ? dark() : light(); }
  static const Colors& get_global(const App& app) { return app.global<Colors>(); }
};
inline Colors default_colors(bool dark = false) {
  return Colors::for_appearance(dark);
}
inline void init_colors(App& app, bool dark) {
  app.set_global(Colors::for_appearance(dark));
}
class SharedString {
  std::shared_ptr<const std::string> data;

 public:
  explicit SharedString(std::string text) : data(std::make_shared<const std::string>(std::move(text))) {}
  template <size_t N>
  static SharedString new_static(const char (&literal)[N]) {
    return SharedString(std::string(literal, N - 1));
  }
  const std::string& as_str() const& { return *data; }
  bool operator==(const SharedString& other) const { return *data == *other.data; }
};
class PlatformFrameSignal {
  mutable std::mutex lock;
  std::optional<Tick> signal;

 public:
  void record(Tick at) {
    std::lock_guard guard(lock);
    signal = at;
  }
  void capture() { record(monotonic_now()); }
  std::optional<Tick> take() {
    std::lock_guard guard(lock);
    return std::exchange(signal, {});
  }
};
struct WindowBounds {
  Rect bounds;
  bool maximized = false;
  bool fullscreen = false;
  static WindowBounds centered(Rect area, Size size) { return {area.centered(size)}; }
  Rect get_bounds() const { return bounds; }
};
struct Tiling {
  bool top = false, right = false, bottom = false, left = false;
  bool is_tiled() const { return top || right || bottom || left; }
  static Tiling tiled() { return {true, true, true, true}; }
  Edges effective(Edges value) const {
    return {top ? 0 : value.top, right ? 0 : value.right, bottom ? 0 : value.bottom, left ? 0 : value.left};
  }
};
struct Background {
  Rgba first;
  std::optional<Rgba> second = {};
  ColorSpace space = ColorSpace::srgb;
  std::optional<Rgba> as_solid() const { return second ? std::nullopt : std::optional{first}; }
  ColorSpace color_space() const { return space; }
  bool is_transparent() const { return first.is_transparent() && (!second || second->is_transparent()); }
  Background opacity(float factor) const {
    auto next = *this;
    next.first = first.opacity(factor);
    if (second)
      next.second = second->opacity(factor);
    return next;
  }
};
struct Fill {
  std::variant<Background, Bitmap> value;
  std::optional<Background> color() const {
    if (auto c = std::get_if<Background>(&value))
      return *c;
    return {};
  }
};
inline Background solid_background(Rgba color) {
  return {color};
}
inline ColorStop linear_color_stop(float at, Rgba color) {
  return {at, color};
}
inline constexpr Length phi() {
  return relative(1.61803398875f);
}
inline constexpr Length auto_length() {
  return {};
}
struct ContentMask {
  Rect bounds;
  ContentMask intersect(ContentMask other) const { return {bounds.intersect(other.bounds)}; }
  ContentMask scale(float by) const { return {bounds.scale(by)}; }
};
inline TextRun font(std::string family, float size = uiDefaults::fontSize) {
  TextRun run{0, 0, size};
  run.family = std::move(family);
  return run;
}
inline Layout canvas(Element item, std::function<Metrics(float)> measure) {
  Layout result;
  result.element = std::move(item);
  result.measure = std::move(measure);
  return result;
}
inline Element quad(Id id, Rect bounds, Rgba color) {
  Element item{id, bounds, "", Role::label};
  item.color = color.rgb();
  item.fillOpacity = color.a;
  item.radius = 0;
  return item;
}
inline Element fill(Id id, Rect bounds, Rgba color) {
  return quad(id, bounds, color);
}
inline Element outline(Id id, Rect bounds, Rgba color, float width = 1) {
  auto item = quad(id, bounds, transparent_black);
  item.borderColor = color.rgb();
  item.opacity = color.a;
  item.borderWidth = width;
  return item;
}
inline Element img(Id id, Rect bounds, Bitmap bitmap) {
  auto item = quad(id, bounds, transparent_black);
  item.image = std::move(bitmap);
  return item;
}
class Text {
  Id key;
  std::string content;
  bool accessible = true;

 public:
  explicit Text(std::string value, Id id = 0) : key(id), content(std::move(value)) {}
  static Text new_inaccessible(std::string value, Id id = 0) {
    Text result(std::move(value), id);
    result.accessible = false;
    return result;
  }
  Id id() const { return key; }
  const std::string& text() const& { return content; }
  Text& with_id(Id id) {
    key = id;
    return *this;
  }
  Element into_element(Rect bounds) const {
    Element item{key, bounds, content, Role::label};
    item.fillOpacity = 0;
    if (accessible)
      item.accessibleName = content;
    return item;
  }
};
class InteractiveText {
  Element item;

 public:
  InteractiveText(Id key, Rect bounds, const StyledText& content) : item(content.element(key, bounds)) {
    item.role = Role::button;
    item.fillOpacity = 0;
  }
  InteractiveText& on_click(std::function<void(const Event&)> fn) {
    item.on_click(std::move(fn));
    return *this;
  }
  InteractiveText& on_hover(std::function<void(bool)> fn) {
    item.on_hover(std::move(fn));
    return *this;
  }
  InteractiveText& tooltip(std::string title) {
    item.tooltip(std::move(title));
    return *this;
  }
  Element into_element() const { return item; }
};
class Div {
  Layout layout;
  std::shared_ptr<ImageCache> images;

 public:
  explicit Div(Id id) {
    layout.display = Display::column;
    layout.element = quad(id, {}, transparent_black);
  }
  Div& with_dynamic_prepaint_order(std::function<std::vector<size_t>(size_t)> fn) {
    layout.prepaintOrder = std::move(fn);
    return *this;
  }
  Div& on_children_prepainted(std::function<void(std::span<const Rect>)> fn) {
    layout.childrenPrepainted = std::move(fn);
    return *this;
  }
  Div& image_cache(std::shared_ptr<ImageCache> cache) {
    images = std::move(cache);
    return *this;
  }
  template <class F>
  auto with_image_cache(Window& w, F fn) {
    return w.with_image_cache(images, std::move(fn));
  }
  Layout& request_layout() { return layout; }
  Element& interactivity() { return layout.element.value(); }
  Styled styled(Size parent, float rem = 16, float scale = 1) { return Styled(layout, parent, rem, scale); }
  Div& child(Layout value) {
    layout.children.push_back(std::move(value));
    return *this;
  }
  Div& child(Element value) {
    Layout leaf;
    leaf.style.width = value.bounds.w;
    leaf.style.height = value.bounds.h;
    leaf.element = std::move(value);
    return child(std::move(leaf));
  }
  Div& children(std::vector<Layout> items) {
    layout.children.insert(
        layout.children.end(), std::make_move_iterator(items.begin()), std::make_move_iterator(items.end()));
    return *this;
  }
  template <class R>
  Div& extend(R&& range) {
    for (auto&& value : range)
      child(value);
    return *this;
  }
  template <class F>
  decltype(auto) map(F fn) {
    return std::invoke(fn, *this);
  }
  template <class F>
  Div& when(bool ok, F fn) {
    if (ok)
      std::invoke(fn, *this);
    return *this;
  }
  template <class F, class G>
  Div& when_else(bool ok, F yes, G no) {
    if (ok)
      std::invoke(yes, *this);
    else
      std::invoke(no, *this);
    return *this;
  }
  template <class T, class F>
  Div& when_some(const std::optional<T>& value, F fn) {
    if (value)
      std::invoke(fn, *this, *value);
    return *this;
  }
  template <class T, class F>
  Div& when_none(const std::optional<T>& value, F fn) {
    return when(!value, std::move(fn));
  }
  Div& restrict_scroll_to_axis(Axis axis) {
    layout.clipX = axis == Axis::horizontal;
    layout.clipY = axis == Axis::vertical;
    return *this;
  }
  Div& overflow_x_scroll() {
    layout.clipX = true;
    return *this;
  }
  Div& overflow_y_scroll() {
    layout.clipY = true;
    return *this;
  }
  Div& overflow_scroll() { return overflow_x_scroll().overflow_y_scroll(); }
  Div& anchor_scroll(float top) { return track_scroll(top); }
  Div& track_scroll(float top) {
    layout.scrollTop = top;
    return *this;
  }
  Layout into_element() && { return std::move(layout); }
  Scene prepaint_as_root(Size size) { return layout.compose(size.width, size.height); }
};
inline Div div(Id id) {
  return Div(id);
}
inline Layout container_query(Layout layout, std::function<Arrangement(float)> query) {
  layout.query = std::move(query);
  return layout;
}
class Deferred {
  Element item;

 public:
  explicit Deferred(Element element) : item(std::move(element)) { item.deferredPaint = true; }
  Deferred& with_priority(int value) {
    item.zIndex = value;
    return *this;
  }
  int priority() const { return item.zIndex; }
  Element into_element() const { return item; }
};
inline Deferred deferred(Element item) {
  return Deferred(std::move(item));
}
class AnyElement {
  std::any source;
  std::function<Layout(std::any&)> build;
  std::optional<Layout> tree;
  std::optional<Scene> output;

 public:
  template <class T, class F>
  AnyElement(T item, F fn)
      : source(std::move(item)), build([fn = std::move(fn)](std::any& model) mutable {
          return std::invoke(fn, std::any_cast<T&>(model));
        }) {}
  void defer_draw(
      Window& window, Scene& target, Point absolute, Size size, int priority, std::optional<Rect> mask = {}) {
    prepaint_as_root(size);
    Scene deferred;
    window.with_absolute_element_offset(absolute, [&](Window& w) {
      if (mask)
        w.with_content_mask(*mask, [&](Window& clipped) {
          paint(clipped, deferred);
        });
      else
        paint(w, deferred);
    });
    for (auto& node : deferred.nodes)
      target.defer(std::move(node), priority);
  }
  explicit AnyElement(Layout layout)
      : AnyElement(std::move(layout), [](Layout& node) {
          return node;
        }) {}
  explicit AnyElement(Element item)
      : AnyElement(std::move(item), [](Element& node) {
          Layout leaf;
          leaf.element = node;
          leaf.style.width = node.bounds.w;
          leaf.style.height = node.bounds.h;
          return leaf;
        }) {}
  template <class T>
  T* downcast_mut() {
    auto ptr = std::any_cast<T>(&source);
    if (ptr) {
      tree.reset();
      output.reset();
    }
    return ptr;
  }
  Layout& request_layout() {
    output.reset();
    tree = build(source);
    return *tree;
  }
  Rect layout_as_root(float width) {
    auto& root = request_layout();
    root.compute(width);
    return root.bounds;
  }
  void prepaint_at(Point origin, Size size) {
    if (!tree)
      request_layout();
    auto next = tree->compose(size.width, size.height);
    for (auto& n : next.nodes) {
      n.bounds.x += origin.x;
      n.bounds.y += origin.y;
      if (n.clip) {
        n.clip->x += origin.x;
        n.clip->y += origin.y;
      }
    }
    output = std::move(next);
  }
  void prepaint_as_root(Size size) { prepaint_at({}, size); }
  void prepaint(Size size) { prepaint_as_root(size); }
  void paint(Window& window, Scene& target) {
    if (!output)
      throw std::logic_error("paint without prepaint");
    for (auto& n : output->nodes)
      window.paint_quad(target, n);
    output.reset();
    tree.reset();
  }
};
inline AnyElement into_any_element(Element value) {
  return AnyElement(std::move(value));
}
inline AnyElement into_any_element(Div value) {
  return AnyElement(std::move(value).into_element());
}
template <class F>
AnyElement render_once(F&& render) {
  return into_any_element(std::invoke(std::forward<F>(render)));
}
struct FontFallbacks {
  std::vector<std::string> families;
  static FontFallbacks from_fonts(std::vector<std::string> names) { return {std::move(names)}; }
  const auto& fallback_list() const& { return families; }
};
struct FontWithFallbacks {
  TextRun primary;
  std::shared_ptr<const FontFallbacks> fallbacks;
};
inline FontWithFallbacks font_name_with_fallbacks_shared(std::string name,
                                                         std::shared_ptr<const FontFallbacks> fallbacks) {
  return {font(std::move(name)), std::move(fallbacks)};
}
inline FontWithFallbacks font_name_with_fallbacks(std::string name, std::vector<std::string> others) {
  return font_name_with_fallbacks_shared(std::move(name),
                                         std::make_shared<FontFallbacks>(FontFallbacks::from_fonts(std::move(others))));
}
struct TextStyle {
  TextRun font{0, 0};
  Length lineHeight = relative(1.2f);
  float line_height_in_pixels(float rem) const { return lineHeight.resolve(font.size, rem, 1, font.size); }
  TextRun to_run(size_t length) const {
    auto run = font;
    run.first = 0;
    run.last = length;
    return run;
  }
  TextStyle highlight(const Highlight& h) const {
    auto next = *this;
    auto& f = next.font;
    f.bold = h.bold.value_or(f.bold);
    f.italic = h.italic.value_or(f.italic);
    f.strike = h.strike.value_or(f.strike);
    f.underline = h.underline.value_or(f.underline);
    f.size = h.size.value_or(f.size);
    return next;
  }
};
enum class ListSizingBehavior { fill, infer };
class UniformList {
  size_t total;
  float height;
  ListSizingBehavior vertical = ListSizingBehavior::fill, horizontal = ListSizingBehavior::fill;
  std::optional<size_t> reference;
  using Decorator = std::function<void(Scene&, const ListViewport::Item&)>;
  std::vector<Decorator> decorators;
  std::shared_ptr<UniformRows> scroll;
  bool flip = false;

 public:
  UniformList(size_t count, float rowHeight) : total(count), height(rowHeight) {
    if (!(rowHeight > 0 && std::isfinite(rowHeight)))
      throw std::invalid_argument("invalid row height");
  }
  UniformList& with_sizing_behavior(ListSizingBehavior mode) {
    vertical = mode;
    return *this;
  }
  UniformList& with_horizontal_sizing_behavior(ListSizingBehavior mode) {
    horizontal = mode;
    return *this;
  }
  UniformList& with_decoration(Decorator fn) {
    decorators.push_back(std::move(fn));
    return *this;
  }
  UniformList& with_width_from_item(size_t index) {
    if (index >= total)
      throw std::out_of_range("reference row");
    reference = index;
    return *this;
  }
  UniformList& track_scroll(std::shared_ptr<UniformRows> value) {
    scroll = std::move(value);
    return *this;
  }
  UniformList& y_flipped(bool value = true) {
    flip = value;
    return *this;
  }
  template <class F>
  Scene render(Rect viewport, F build) {
    if (vertical == ListSizingBehavior::infer)
      viewport.h = std::min(viewport.h, height * static_cast<float>(total));
    if (horizontal == ListSizingBehavior::infer && total) {
      auto ref = std::invoke(build, reference.value_or(0));
      viewport.w = std::min(viewport.w, ref.bounds.w);
    }
    if (!scroll)
      scroll = std::make_shared<UniformRows>(total, height, viewport.h);
    scroll->resize(total, height, viewport.h);
    scroll->y_flipped(flip);
    scroll->apply_pending_scroll();
    Scene result;
    for (auto [index, y] : scroll->visible()) {
      auto row = std::invoke(build, index);
      row.bounds = {viewport.x, viewport.y + y, viewport.w, height};
      row.clip = row.clip ? viewport.intersect(*row.clip) : viewport;
      ListViewport::Item item{row.id, index, row.bounds};
      result.add(std::move(row));
      for (auto& fn : decorators)
        fn(result, item);
    }
    return result;
  }
};
inline UniformList uniform_list(size_t rows, float height) {
  return UniformList(rows, height);
}
struct VariableList {
  ListViewport rows;
  ListSizingBehavior sizing = ListSizingBehavior::fill;
  VariableList& with_sizing_behavior(ListSizingBehavior behavior) {
    sizing = behavior;
    return *this;
  }
  ListViewport::Prepaint prepaint(Rect viewport) {
    if (sizing == ListSizingBehavior::infer && !rows.list.rows.offsets.empty())
      viewport.h = std::min(viewport.h, rows.list.rows.offsets.back());
    return rows.prepaint(viewport);
  }
};
inline ListViewport list(std::vector<Id> keys, float estimate, float viewport) {
  ListViewport result;
  result.reset(std::move(keys), estimate, viewport);
  return result;
}
class ScrollAnchor {
  std::weak_ptr<UniformRows> rows;

 public:
  static ScrollAnchor for_handle(const std::shared_ptr<UniformRows>& handle) {
    ScrollAnchor result;
    result.rows = handle;
    return result;
  }
  bool scroll_to(size_t index, VirtualList::Align align = VirtualList::Align::nearest) const {
    if (auto target = rows.lock()) {
      target->seek(index, align);
      return true;
    }
    return false;
  }
};
class PromptButton {
  std::string title;
  bool dismiss;

 public:
  explicit PromptButton(std::string value, bool cancel = false) : title(std::move(value)), dismiss(cancel) {}
  static PromptButton ok() { return PromptButton("OK"); }
  static PromptButton cancel() { return PromptButton("Cancel", true); }
  bool is_cancel() const { return dismiss; }
  std::string_view label() const& { return title; }
};
class Menu {
  std::vector<MenuItem> commands;

 public:
  explicit Menu(std::vector<MenuItem> items) : commands(std::move(items)) {}
  Menu& disabled() {
    for (auto& item : commands)
      item.enabled = false;
    return *this;
  }
  std::span<const MenuItem> items() const& { return commands; }
  std::vector<MenuItem> owned() const { return commands; }
};
}  // namespace gpui
