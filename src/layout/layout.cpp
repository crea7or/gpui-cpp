#include <gpui/layout.h>

#include <cmath>
#include <coroutine>
#include <exception>

#include "flow.h"
namespace gpui {
namespace gridLimits {
inline constexpr auto maxRowSpan = 4096;
inline constexpr auto maxRows = 1048576;
inline constexpr auto maxCells = 16777216;
}  // namespace gridLimits
namespace {
// The returned span is scratch space, valid until the next resize. Each
// recursive layout call owns its buffers, including during child measurement.
template <class T>
struct RowBuffer {
  std::array<T, 8> local;
  std::vector<T> overflow;
  std::span<T> resize(size_t count) {
    if (count <= local.size())
      return std::span(local).first(count);
    overflow.resize(count);
    return overflow;
  }
};

// Freeze saturated tracks and redistribute their share of the free space.
void distribute(std::span<Track> tracks, float extra) {
  for (auto t : tracks)
    if (!std::isfinite(t.minimum) || t.minimum < 0 || !(t.maximum >= t.minimum) || !std::isfinite(t.weight) ||
        t.weight < 0)
      throw std::invalid_argument("track range");
  while (extra > 0) {
    float sum = 0;
    for (auto t : tracks)
      if (t.minimum < t.maximum)
        sum += t.weight;
    if (!(sum > 0))
      return;
    bool capped = false;
    float unit = extra / sum;
    for (auto& t : tracks) {
      if (t.minimum >= t.maximum || (t.weight == 0))
        continue;
      float delta = unit * t.weight;
      if (delta >= t.maximum - t.minimum) {
        delta = t.maximum - t.minimum;
        t.minimum = t.maximum;
        capped = true;
      } else
        t.minimum += delta;
      extra -= delta;
    }
    if (!capped)
      return;
  }
}
// The children that take part in flow, without copying or moving any of them.
template <class T>
class FlowItems {
  std::span<T> all;
  std::vector<T*> picked;
  bool filtered = false;

 public:
  static bool skips(const Layout& c) { return c.absolute.has_value() || c.positioned || c.hidden; }
  explicit FlowItems(std::span<T> children) : all(children) {
    if (std::none_of(all.begin(), all.end(), skips))
      return;
    filtered = true;
    for (auto& c : all)
      if (!skips(c))
        picked.push_back(&c);
  }
  size_t size() const { return filtered ? picked.size() : all.size(); }
  bool empty() const { return !size(); }
  bool complete() const { return !filtered; }
  T& operator[](size_t i) const { return filtered ? *picked[i] : all[i]; }
  struct Iterator {
    const FlowItems* items;
    size_t index;
    T& operator*() const { return (*items)[index]; }
    Iterator& operator++() {
      ++index;
      return *this;
    }
    bool operator!=(const Iterator& other) const { return index != other.index; }
  };
  Iterator begin() const { return {this, 0}; }
  Iterator end() const { return {this, size()}; }
};
using InFlow = FlowItems<Layout>;
// Grow column children from their flex bases to fill the room. Their outer
// heights already hold the content size, which is also the automatic minimum.
void distribute_column(const InFlow& flow, float room) {
  struct Item {
    float base, minimum;
    bool frozen;
  };
  std::vector<Item> items;
  items.reserve(flow.size());
  for (auto& c : flow) {
    float base = c.bounds.h, minimum = base;
    if (c.flexBasis) {
      const float margins = c.margin.top + c.margin.bottom;
      base = c.flexBasis->height + margins;
      // Clipped content and an overridden height set no automatic minimum.
      if (c.fixedHeight || c.clipChildren || c.clipY)
        minimum = c.minimumHeight + margins;
    }
    items.push_back({base, minimum, c.style.grow == 0});
  }
  float unit = 0;
  for (bool retry = true; retry;) {
    float rest = room, grow = 0;
    for (size_t i = 0; i < items.size(); ++i) {
      rest -= items[i].frozen ? std::max(items[i].base, items[i].minimum) : items[i].base;
      if (!items[i].frozen)
        grow += flow[i].style.grow;
    }
    unit = grow > 0 ? std::max(0.f, rest) / grow : 0;
    retry = false;
    for (size_t i = 0; i < items.size(); ++i)
      if (!items[i].frozen && items[i].base + unit * flow[i].style.grow < items[i].minimum)
        items[i].frozen = retry = true;
  }
  for (size_t i = 0; i < items.size(); ++i)
    flow[i].bounds.h = std::max(items[i].minimum, items[i].base + (items[i].frozen ? 0 : unit * flow[i].style.grow));
}
struct Placement {
  size_t row, rows, col, cols;
};
template <class T>
std::pair<std::vector<Placement>, size_t> place_grid(const Layout& grid,
                                                     const FlowItems<T>& flow,
                                                     Display mode,
                                                     std::vector<Track>& sizing,
                                                     std::span<const float> widths) {
  const auto& rowTemplate = grid.rowTemplate;
  const auto& rowTracks = grid.rowTracks;
  const auto& columnTemplate = grid.columnTemplate;
  const bool dense = grid.dense;
  const auto gap = grid.horizontalGap.value_or(grid.gap);
  std::vector<Placement> slots(flow.size());
  std::vector<std::vector<bool>> used;
  size_t row = 0, col = 0;
  // Reserve explicitly positioned cells before flowing automatic items.
  for (int phase = 0; phase < 3; ++phase) {
    for (size_t k = 0; k < flow.size(); k++) {
      auto& c = flow[k];
      auto r = mode == Display::grid ? c.gridRow : std::nullopt;
      auto x = mode == Display::grid ? c.gridColumn : std::nullopt;
      auto spanX = c.span, spanY = c.rowSpan;
      if (mode == Display::grid) {
        auto resolveLine = [](auto& start, auto finish, unsigned& count) {
          if (!finish)
            return;
          if (!start)
            start = *finish >= count ? *finish - count : 0;
          if (*finish <= *start)
            throw std::invalid_argument("grid end precedes start");
          count = *finish - *start;
        };
        resolveLine(x, c.columnEnd, spanX);
        resolveLine(r, c.rowEnd, spanY);
        if (c.fullColumnSpan) {
          x = 0;
          spanX = static_cast<unsigned>(sizing.size());
        }
        if (c.fullRowSpan) {
          r = 0;
          spanY = rowTemplate ? rowTemplate->repeat : std::max(1u, static_cast<unsigned>(rowTracks.size()));
        }
      }
      if ((r ? (x ? 0 : 1) : 2) != phase)
        continue;
      if (!spanX || !spanY || spanY > gridLimits::maxRowSpan)
        throw std::invalid_argument("invalid span");
      size_t cols = std::min<size_t>(spanX, sizing.size()), lines = mode == Display::block ? 1 : spanY;
      if (x && *x > sizing.size() - cols)
        throw std::out_of_range("grid column");
      size_t y = r ? *r : (dense ? 0 : row), left = x ? *x : (r || dense ? 0 : col);
      if (!dense && !r && x && *x < col)
        ++y;
      for (;;) {
        if (left > sizing.size() - cols) {
          if (r)
            throw std::invalid_argument("grid row full");
          left = x.value_or(0);
          ++y;
        }
        if (y + lines > gridLimits::maxRows || sizing.size() > gridLimits::maxCells / (y + lines))
          throw std::length_error("grid extent");
        while (used.size() < y + lines)
          used.emplace_back(sizing.size());
        bool open = true;
        for (size_t j = y; j < y + lines && open; ++j)
          for (size_t i = left; i < left + cols; ++i)
            if (used[j][i]) {
              open = false;
              break;
            }
        if (open || (r && x))
          break;
        if (x)
          ++y;
        else
          ++left;
      }
      for (size_t j = y; j < y + lines; j++)
        std::fill_n(used[j].begin() + static_cast<std::ptrdiff_t>(left), cols, true);
      slots[k] = {y, lines, left, cols};
      if (!r) {
        row = y;
        col = left + cols;
      }
      auto policy = mode == Display::grid && columnTemplate ? columnTemplate->minimum : GridMinimum::minContent;
      if (!widths.empty() || (policy != GridMinimum::zero && (c.minContent || columnTemplate))) {
        auto intrinsic = widths.empty()
                             ? c.intrinsic(policy == GridMinimum::maxContent ? AvailableSpace::Kind::maxContent
                                                                             : AvailableSpace::Kind::minContent)
                             : widths[k];
        if (!std::isfinite(intrinsic) || intrinsic < 0)
          throw std::invalid_argument("intrinsic width");
        float deficit = intrinsic - gap * float(cols - 1), weight = 0;
        for (size_t j = left; j < left + cols; ++j) {
          deficit -= sizing[j].minimum;
          weight += sizing[j].weight;
        }
        if (deficit > 0 && weight > 0)
          distribute(std::span<Track>(sizing).subspan(left, cols), deficit);
      }
    }
  }
  return {std::move(slots), used.size()};
}
Rect intersect(Rect a, Rect b) {
  float left = std::max(a.x, b.x), top = std::max(a.y, b.y);
  return {left,
          top,
          std::max(0.f, std::min(a.x + a.w, b.x + b.w) - left),
          std::max(0.f, std::min(a.y + a.h, b.y + b.h) - top)};
}
void validate_surface(float width, float height) {
  if (!std::isfinite(width) || !std::isfinite(height) || width < 0 || height < 0)
    throw std::invalid_argument("invalid layout surface");
}
size_t count_elements(const Layout& root) {
  struct Cursor {
    const Layout* node;
    float x, y;
    size_t next;
  };
  std::vector<Cursor> stack;
  size_t count = 0;
  auto enter = [&](const Layout& node, float x, float y) {
    if (node.hidden)
      return;
    auto b = node.bounds;
    x += b.x;
    y += b.y;
    if (!(b.w >= 0 && b.h >= 0 && node.contentHeight >= 0 && node.ascent >= 0) || !std::isfinite(x + b.w) ||
        !std::isfinite(y + b.h) || !std::isfinite(node.contentHeight) || !std::isfinite(node.ascent) ||
        !std::isfinite(node.scrollTop))
      throw std::invalid_argument("invalid computed bounds");
    if (node.viewportHeight)
      y -= node.scrollTop;

    count += node.element.has_value();
    if (!node.children.empty())
      stack.push_back({&node, x, y, 0});
  };
  enter(root, 0, 0);
  while (!stack.empty()) {
    auto& cursor = stack.back();
    if (cursor.next == cursor.node->children.size()) {
      stack.pop_back();
      continue;
    }
    enter(cursor.node->children[cursor.next++], cursor.x, cursor.y);
  }
  return count;
}
// Elements are large, so each is created once, in its final place. A tree that
// is no longer needed gives its elements away instead of copying them.
template <class Node>
void paint(Node& root, Scene& scene, Rect surface) {
  struct Context {
    float x, y;
    Rect clip;
    Id parent;
    float opacity;
    std::optional<uint32_t> foreground;
    bool debug;
  };
  struct Order {
    std::vector<size_t> indices;
    std::vector<Scene> scenes;
  };
  struct Cursor {
    Node* node;
    Scene* output;
    Context context;
    size_t next;
    std::unique_ptr<Order> custom;
  };
  std::vector<Cursor> stack;
  auto enter = [&](Node& node, Scene& out, Context inherited) {
    auto [x, y, clip, parent, opacity, foreground, debug] = inherited;
    if (node.hidden || (node.element && !node.element->visible))
      return;
    if (node.foreground)
      foreground = node.foreground;
    auto box = node.bounds;
    box.x += x;
    box.y += y;
    if (node.element) {
      auto& item = [&]() -> Element& {
        if constexpr (std::is_const_v<Node>)
          return out.nodes.emplace_back(*node.element);
        else
          return out.nodes.emplace_back(std::move(*node.element));
      }();
      if (item.foreground)
        foreground = item.foreground;
      item.foreground = foreground;
      item.bounds = box;
      if (debug || node.debugBorder) {
        item.borderWidth = 1;
        item.borderWidths.reset();
        item.borderColor = 0xff0066;
      }
      item.parent = parent;
      item.clip = item.clip ? intersect(clip, *item.clip) : clip;
      item.opacity *= opacity;
      opacity = item.opacity;
      if (item.role != Role::label)
        parent = item.id;
    }
    if (node.clipChildren || node.viewportHeight)
      clip = intersect(clip, box);
    else if (node.clipX || node.clipY) {
      Rect axisClip = clip;
      if (node.clipX) {
        axisClip.x = box.x;
        axisClip.w = box.w;
      }
      if (node.clipY) {
        axisClip.y = box.y;
        axisClip.h = box.h;
      }
      clip = intersect(clip, axisClip);
    }
    if (node.viewportHeight)
      box.y -= node.scrollTop;

    if (node.children.empty() && !node.prepaintOrder && !node.childrenPrepainted)
      return;
    auto& cursor = stack.emplace_back(
        Cursor{&node, &out, {box.x, box.y, clip, parent, opacity, foreground, debug || node.debugDescendants}, 0, {}});
    if (node.prepaintOrder) {
      cursor.custom = std::make_unique<Order>();
      auto& order = *cursor.custom;
      order.indices = node.prepaintOrder(node.children.size());
      std::vector<bool> seen(node.children.size());
      if (order.indices.size() != seen.size())
        throw std::invalid_argument("prepaint order length");
      for (auto i : order.indices) {
        if (i >= seen.size() || seen[i])
          throw std::invalid_argument("invalid prepaint index");
        seen[i] = true;
      }
      order.scenes.resize(node.children.size());
    }
  };
  enter(root, scene, {0, 0, surface, 0, 1, {}, false});
  while (!stack.empty()) {
    auto& cursor = stack.back();
    auto& node = *cursor.node;
    if (cursor.next < node.children.size()) {
      auto slot = cursor.next++;
      auto i = cursor.custom ? cursor.custom->indices[slot] : slot;
      auto& dest = cursor.custom ? cursor.custom->scenes[i] : *cursor.output;
      enter(node.children[i], dest, cursor.context);
      continue;
    }
    if (cursor.custom)
      for (auto& part : cursor.custom->scenes)
        for (auto& item : part.nodes)
          cursor.output->add(std::move(item));
    const auto& box = cursor.context;
    if (node.childrenPrepainted) {
      std::vector<Rect> bounds;
      for (auto& child : node.children) {
        auto b = child.bounds;
        b.x += box.x;
        b.y += box.y;
        bounds.push_back(b);
      }
      node.childrenPrepainted(bounds);
    }
    stack.pop_back();
  }
}
template <class Node>
Scene compose_tree(Node& tree, float width, float height) {
  validate_surface(width, height);
  Scene scene;
  scene.nodes.reserve(count_elements(tree));
  paint(tree, scene, {0, 0, width, height});
  return scene;
}
}  // namespace
Scene Layout::compose_bounds(float width, float height) const& {
  return compose_tree(*this, width, height);
}
Scene Layout::compose_bounds(float width, float height) && {
  return compose_tree(*this, width, height);
}
Scene Layout::compose(float width, float height) & {
  validate_surface(width, height);
  compute(width);
  return compose_bounds(width, height);
}
Scene Layout::compose(float width, float height) && {
  validate_surface(width, height);
  compute(width);
  return std::move(*this).compose_bounds(width, height);
}
float Layout::intrinsic(AvailableSpace::Kind kind) const {
  // Reduce in postorder. Grid cells retain their measured widths until explicit
  // placement and spanning have been resolved.
  struct Cursor {
    const Layout* node;
    size_t next = 0, count = 0;
    float size = 0;
    std::vector<float> cells = {};
  };
  std::vector<Cursor> stack;
  stack.push_back({this});
  for (;;) {
    auto& cursor = stack.back();
    auto& node = *cursor.node;
    const auto& callback =
        kind == AvailableSpace::Kind::maxContent && node.maxContent ? node.maxContent : node.minContent;
    float result = 0;
    if (callback) {
      result = callback();
      if (!std::isfinite(result) || result < 0)
        throw std::invalid_argument("intrinsic content");
    } else {
      if (cursor.next < node.children.size()) {
        auto& child = node.children[cursor.next++];
        if (!InFlow::skips(child))
          stack.push_back({&child});
        continue;
      }
      if (node.display == Display::grid) {
        auto sizing = node.columnTemplate ? node.columnTemplate->expand() : node.tracks;
        if (sizing.empty())
          sizing.resize(node.columns);
        if (sizing.empty())
          throw std::invalid_argument("empty grid");
        place_grid(node, FlowItems<const Layout>(node.children), node.display, sizing, cursor.cells);
        cursor.size = node.horizontalGap.value_or(node.gap) * float(sizing.size() - 1);
        for (auto& track : sizing)
          cursor.size += track.minimum;
      }
      auto pad = node.insets();
      auto& metrics = node.style;
      result = std::max(metrics.minWidth,
                        std::min(metrics.maxWidth,
                                 std::max(metrics.percent ? 0.f : metrics.width, cursor.size + pad.left + pad.right)));
    }
    stack.pop_back();
    if (stack.empty())
      return result;
    auto& parent = stack.back();
    auto& container = *parent.node;
    auto value = result + node.margin.left + node.margin.right;
    if (container.display == Display::grid) {
      parent.cells.push_back(value);
      continue;
    }
    if (container.display == Display::row && node.flexBasis)
      value =
          std::max(value, std::min(node.style.maxWidth, node.flexBasis->width) + node.margin.left + node.margin.right);
    if (container.display == Display::row && (!container.wrap || kind == AvailableSpace::Kind::maxContent)) {
      if (parent.count++)
        parent.size += container.horizontalGap.value_or(container.gap);
      parent.size += value;
    } else
      parent.size = std::max(parent.size, value);
  }
}
// Each suspended container holds its track sizes, iterators and alignment state.
// Only the driver resumes frames. Completion and exception cleanup never recurse.
struct Layout::Step {
  struct Request {
    Layout* node;
    float width;
    bool outer;
  };
  static void finish(Request request) {
    auto& node = *request.node;
    if (node.viewportHeight && !node.hidden) {
      node.contentHeight = node.bounds.h;
      node.bounds.h = *node.viewportHeight;
      node.ascent = std::min(node.ascent, node.bounds.h);
      node.scrollTop = std::clamp(node.scrollTop, 0.f, std::max(0.f, node.contentHeight - node.bounds.h));
    }
    if (request.outer) {
      node.bounds.w = request.width;
      node.bounds.h += node.margin.top + node.margin.bottom;
      node.ascent += node.margin.top;
    }
  }
  // Rows of fixed-metric leaves can be measured in one batch. Use the
  // same flex solver for wrapping, grow, shrink and track clamping.
  static bool flat_row(Layout& node, float width) {
    constexpr size_t inlineSlots = 128;
    if (node.query || node.reverse || node.reverseWrap || node.baseline || node.align != Align::start ||
        node.alignContent != Align::start || node.justify != Align::start ||
        node.horizontalGap.value_or(node.gap) != 0 || node.verticalGap.value_or(node.gap) != 0 ||
        node.children.size() > inlineSlots)
      return false;
    for (const auto& child : node.children) {
      auto& m = child.margin;
      if (InFlow::skips(child) || child.display != Display::leaf || !child.children.empty() || child.measure ||
          child.query || child.minContent || child.flexBasis || child.aspectRatio || child.viewportHeight ||
          child.selfBaseline || child.selfAlign || child.autoMargins.horizontal() || child.autoMargins.vertical() ||
          m.top || m.bottom || m.left || m.right || child.offsets.left || child.offsets.right || child.offsets.top ||
          child.offsets.bottom || child.style.width < 0 || child.style.minWidth < 0 || child.style.maxWidth < 0)
        return false;
    }
    auto pad = node.prepare(width);
    auto inner = std::max(0.f, width - pad.left - pad.right);
    RowBuffer<Style> buffer;
    auto styles = buffer.resize(node.children.size());
    std::array<Rect, inlineSlots> boxes;
    for (size_t i = 0; i < styles.size(); ++i) {
      auto& child = node.children[i];
      auto edges = child.prepare(inner);
      styles[i] = child.style;
      auto content = child.measure_leaf(0, edges.top);
      styles[i].height = child.resolved_height(inner, content + (edges.top + edges.bottom));
    }
    detail::layout_into(inner, node.wrap ? Flow::wrap : Flow::row, styles, std::span(boxes).first(styles.size()));
    float height = 0;
    for (size_t i = 0; i < styles.size(); ++i) {
      auto& box = boxes[i];
      if (!std::isfinite(box.w) || box.w < 0)
        throw std::invalid_argument("invalid layout constraints");
      height = std::max(height, box.y + box.h);
      box.x += pad.left;
      box.y += pad.top;
      node.children[i].bounds = box;
    }
    node.bounds = {0, 0, width, node.resolved_height(width, height + (pad.top + pad.bottom))};
    node.ascent = node.children.empty() ? node.bounds.h : pad.top + node.children.front().ascent;
    return true;
  }
  static bool immediate(Request request) {
    auto& node = *request.node;
    auto w = request.outer ? std::max(0.f, request.width - node.margin.left - node.margin.right) : request.width;
    if (node.hidden) {
      node.bounds = {};
      node.ascent = 0;
      finish(request);
      return true;
    }

    if (node.display == Display::row && flat_row(node, w)) {
      finish(request);
      return true;
    }
    // Leaves never suspend. Avoid allocating a frame for each label or cell.
    if (node.children.empty() && node.display == Display::leaf && !node.query) {
      auto pad = node.prepare(w);
      node.bounds = {0, 0, w, 0};
      auto content = node.measure_leaf(std::max(0.f, w - pad.left - pad.right), pad.top);
      node.bounds.h = node.resolved_height(w, content + (pad.top + pad.bottom));
      finish(request);
      return true;
    }
    return false;
  }
  struct Child {
    Request request;
    bool await_ready() const { return immediate(request); }
    void await_suspend(std::coroutine_handle<>) const noexcept {}
    void await_resume() const noexcept {}
  };
  struct promise_type;
  using Handle = std::coroutine_handle<promise_type>;
  struct promise_type {
    Request request{};
    std::exception_ptr failure;
    Step get_return_object() { return Step(Handle::from_promise(*this)); }
    std::suspend_always initial_suspend() const noexcept { return {}; }
    std::suspend_always final_suspend() const noexcept { return {}; }
    Child yield_value(Request child) noexcept {
      request = child;
      return {child};
    }
    void return_void() const noexcept {}
    void unhandled_exception() noexcept { failure = std::current_exception(); }
  };
  Handle handle;
  explicit Step(Handle value) : handle(value) {}
  Step(Step&& other) noexcept : handle(std::exchange(other.handle, {})) {}
  Step(const Step&) = delete;
  Step& operator=(const Step&) = delete;
  Step& operator=(Step&&) = delete;
  ~Step() {
    if (handle)
      handle.destroy();
  }
};
void Layout::compute(float width) {
  struct Frame {
    Step::Request request;
    size_t begin;
    Step step;
  };
  struct Measured {
    Layout* node;
    float height;
    size_t begin;
  };
  std::vector<Frame> pending;
  std::vector<Measured> containers;
  auto run = [&](Layout* root, float w) {
    Step::Request request{root, w, false};
    if (Step::immediate(request))
      return;
    std::optional<Frame> first;
    for (;;) {
      auto& child = *request.node;
      float childWidth =
          request.outer ? std::max(0.f, request.width - child.margin.left - child.margin.right) : request.width;
      Frame next{request, containers.size(), child.arrange(childWidth, child.prepare(childWidth))};
      if (!first)
        first.emplace(std::move(next));
      else
        pending.push_back(std::move(next));
      for (;;) {
        auto& frame = pending.empty() ? *first : pending.back();
        auto handle = frame.step.handle;
        handle.resume();
        if (!handle.done()) {
          request = handle.promise().request;
          break;
        }
        if (handle.promise().failure)
          std::rethrow_exception(handle.promise().failure);
        auto& node = *frame.request.node;
        if (!pending.empty() && !node.viewportHeight && !node.children.empty())
          containers.push_back({&node, node.bounds.h, frame.begin});
        Step::finish(frame.request);
        if (pending.empty())
          return;
        pending.pop_back();
      }
    }
  };
  run(this, width);
  // Resolve final heights parent first. Drop stale descendants on reflow.
  while (!containers.empty()) {
    auto [child, height, begin] = containers.back();
    containers.pop_back();
    if (child->bounds.h == height)
      continue;
    containers.resize(begin);
    auto box = child->bounds;
    auto original = child->fixedHeight;
    child->fixedHeight = box.h;
    try {
      run(child, box.w);
    } catch (...) {
      child->fixedHeight = original;
      throw;
    }
    child->fixedHeight = original;
    child->bounds = box;
  }
}
Edges Layout::prepare(float width) const {
  auto pad = insets();
  if (!(scrollbarWidth >= 0 && std::isfinite(scrollbarWidth)))
    throw std::invalid_argument("scrollbar width");
  if (aspectRatio && (!std::isfinite(*aspectRatio) || *aspectRatio <= 0))
    throw std::invalid_argument("aspect ratio");
  if (fixedHeight && (!std::isfinite(*fixedHeight) || *fixedHeight < 0))
    throw std::invalid_argument("fixed height");
  for (auto n : {pad.left, pad.right, pad.top, pad.bottom, horizontalGap.value_or(gap), verticalGap.value_or(gap)})
    if (!std::isfinite(n) || n < 0)
      throw std::invalid_argument("layout edge");
  if (!(maximumHeight >= 0))
    throw std::invalid_argument("maximum height");
  for (const auto& c : children)
    for (auto m : {c.margin.top, c.margin.bottom, c.margin.left, c.margin.right})
      if (!std::isfinite(m))
        throw std::invalid_argument("layout margin");
  for (const auto& c : children)
    if (auto basis = c.flexBasis;
        basis && (!(basis->width >= 0 && basis->height >= 0) || !std::isfinite(basis->width + basis->height)))
      throw std::invalid_argument("flex basis");
  if (!std::isfinite(width) || width < 0 || padding < 0 || gap < 0 || !columns)
    throw std::invalid_argument("invalid layout constraints");
  if (!std::isfinite(minimumHeight) || minimumHeight < 0 || !std::isfinite(padding) || !std::isfinite(gap))
    throw std::invalid_argument("layout dimensions");
  if (viewportHeight) {
    if (!std::isfinite(*viewportHeight) || *viewportHeight < 0 || !std::isfinite(scrollTop))
      throw std::invalid_argument("scroll viewport");
    pad.right += scrollbarWidth;
    if (!std::isfinite(pad.right))
      throw std::invalid_argument("layout edge");
  }
  return pad;
}
float Layout::measure_leaf(float inner, float top) {
  auto m = measure ? measure(inner) : Metrics{style.height, style.height};
  if (!std::isfinite(m.height) || m.height < 0 || !std::isfinite(m.baseline) || m.baseline < 0 || m.baseline > m.height)
    throw std::invalid_argument("invalid leaf measurement");

  ascent = top + m.baseline;
  return m.height;
}
float Layout::resolved_height(float width, float natural) const {
  return std::max(minimumHeight,
                  std::min(maximumHeight, fixedHeight.value_or(aspectRatio ? width / *aspectRatio : natural)));
}
Layout::Step Layout::arrange(float width, Edges pad) {
  const InFlow flow(children);
  const float inner = std::max(0.f, width - pad.left - pad.right);
  const float availableHeight = resolved_height(width, 0);
  const auto arrangement = query ? query(inner) : Arrangement{display, tracks};
  const auto mode = arrangement.display;
  bounds = {0, 0, width, 0};
  float content = 0;
  if (mode == Display::leaf) {
    if (!flow.empty())
      throw std::logic_error("leaf has children");
    content = measure_leaf(inner, pad.top);
  } else if (mode == Display::column) {
    float grow = 0;
    unsigned autoEdges = 0;
    bool based = false;
    for (auto& c : flow) {
      based |= c.flexBasis.has_value();
      autoEdges += c.autoMargins.vertical();
      if (!std::isfinite(c.style.grow) || c.style.grow < 0)
        throw std::invalid_argument("column growth");
      auto a = c.selfAlign.value_or(align);
      float w = (c.style.width != 0 || c.explicitWidth) && (a != Align::stretch || c.explicitWidth)
                    ? c.style.width * (c.style.percent ? inner : 1.f)
                    : inner;
      float mx = c.margin.left + c.margin.right;
      if (!c.explicitWidth && (c.style.width == 0 || a == Align::stretch))
        w -= mx;
      co_yield Step::Request{&c, std::max(c.style.minWidth, std::min(c.style.maxWidth, w)) + mx, true};
      c.bounds.x = pad.left + (c.autoMargins.horizontal() ? c.autoMargins.x(inner - c.bounds.w)
                               : a == Align::end          ? inner - c.bounds.w
                               : a == Align::center       ? (inner - c.bounds.w) / 2
                                                          : 0);
      content += c.bounds.h;
      grow += c.style.grow;
    }
    if (!flow.empty()) {
      content += verticalGap.value_or(gap) * float(flow.size() - 1);
      if (based) {
        // A definite height is shared from the bases. Otherwise the content
        // decides how much there is to share.
        const float total = fixedHeight || aspectRatio
                                ? availableHeight
                                : std::max(availableHeight, std::min(maximumHeight, content + pad.top + pad.bottom));
        const float gaps = verticalGap.value_or(gap) * float(flow.size() - 1);
        distribute_column(flow, total - pad.top - pad.bottom - gaps);
        content = gaps;
        for (auto& c : flow)
          content += c.bounds.h;
      }
      float extra = std::max(0.f, availableHeight - (pad.top + pad.bottom) - content);
      float step = verticalGap.value_or(gap), lead = 0;
      float share = grow == 0 && autoEdges ? extra / float(autoEdges) : 0.f;
      if (grow == 0 && !autoEdges) {
        if (justify == Align::center)
          lead = extra / 2;
        if (justify == Align::end)
          lead = extra;
        if (justify == Align::spaceBetween && flow.size() > 1)
          step += extra / float(flow.size() - 1);
        if (justify == Align::spaceEvenly || justify == Align::spaceAround) {
          step += extra / float(flow.size() + (justify == Align::spaceEvenly));
          lead = (step - verticalGap.value_or(gap)) * (justify == Align::spaceAround ? .5f : 1.f);
        }
      }
      content += extra;
      for (auto& c : flow) {
        if ((grow != 0))
          c.bounds.h += extra * c.style.grow / grow;
        if (reverse ? c.autoMargins.bottom : c.autoMargins.top)
          lead += share;
        c.bounds.y = pad.top + (reverse ? content - lead - c.bounds.h : lead);
        lead += c.bounds.h + step;
        if (reverse ? c.autoMargins.top : c.autoMargins.bottom)
          lead += share;
      }
    }
  } else if (mode == Display::row) {
    std::vector<std::pair<size_t, size_t>> lines;
    RowBuffer<Style> styleBuffer;
    auto styles = styleBuffer.resize(flow.size());
    size_t index = 0;
    for (auto& child : flow) {
      auto s = child.style;
      if (s.percent) {
        s.width *= inner;
        s.percent = false;
      }
      if (child.flexBasis)
        s.width = child.flexBasis->width;
      if (child.minContent) {
        float min = child.minContent();
        if (!std::isfinite(min) || min < 0)
          throw std::invalid_argument("flex min content");
        s.minWidth = std::min(s.maxWidth, std::max(s.minWidth, min));
      }
      const float mx = child.margin.left + child.margin.right;
      s.width = std::max(0.f, s.width + mx);
      s.minWidth = std::max(0.f, s.minWidth + mx);
      s.maxWidth = std::max(0.f, s.maxWidth + mx);
      styles[index++] = s;
    }
    // Only the cross-axis alignment pass needs to remember line boundaries.
    const bool alignLines = alignContent != Align::start && availableHeight > pad.top + pad.bottom;
    RowBuffer<Rect> slotBuffer;
    for (size_t first = 0; first < styles.size();) {
      size_t end = first;
      float used = 0;
      while (end < styles.size()) {
        const auto& s = styles[end];
        float next = used + (end == first ? 0 : horizontalGap.value_or(gap)) +
                     std::max(s.minWidth, std::min(s.width, s.maxWidth));
        if (wrap && end > first && next > inner)
          break;
        used = next;
        ++end;
      }
      float gaps = horizontalGap.value_or(gap) * float(end - first - 1);
      const auto row = styles.subspan(first, end - first);
      auto slots = slotBuffer.resize(row.size());
      detail::layout_into(std::max(0.f, inner - gaps), Flow::row, row, slots);
      auto useBaseline = [&](const Layout& child) {
        return !child.autoMargins.vertical() && (child.selfBaseline || (baseline && !child.selfAlign));
      };
      float common = 0, line = 0;
      for (size_t i = first; i < end; ++i) {
        auto& c = flow[i];
        co_yield Step::Request{&c, slots[i - first].w, true};
        if (useBaseline(c))
          common = std::max(common, c.ascent);
      }
      for (size_t i = first; i < end; ++i) {
        auto& c = flow[i];
        line = std::max(line, c.bounds.h + (useBaseline(c) ? common - c.ascent : 0));
      }
      float freeSpace = std::max(0.f, inner - gaps - slots.back().x - slots.back().w);
      unsigned autoEdges = 0;
      for (size_t i = first; i < end; ++i)
        autoEdges += flow[i].autoMargins.horizontal();
      float share = autoEdges ? std::exchange(freeSpace, 0.f) / float(autoEdges) : 0.f;
      float start = justify == Align::center ? freeSpace / 2 : justify == Align::end ? freeSpace : 0;
      float step = horizontalGap.value_or(gap) +
                   (justify == Align::spaceBetween && slots.size() > 1 ? freeSpace / float(slots.size() - 1) : 0);
      if (justify == Align::spaceEvenly || justify == Align::spaceAround) {
        float spacing = freeSpace / float(slots.size() + (justify == Align::spaceEvenly));
        start = justify == Align::spaceEvenly ? spacing : spacing / 2;
        step = horizontalGap.value_or(gap) + spacing;
      }
      for (size_t i = first; i < end; ++i) {
        auto& c = flow[i];
        if (reverse ? c.autoMargins.right : c.autoMargins.left)
          start += share;
        float x = start + slots[i - first].x + float(i - first) * step;
        if (reverse ? c.autoMargins.left : c.autoMargins.right)
          start += share;
        c.bounds.x = pad.left + (reverse ? inner - x - c.bounds.w : x);
        auto a = c.selfAlign.value_or(align);
        float delta = line - c.bounds.h;
        if (c.autoMargins.vertical()) {
          c.bounds.y = pad.top + content + c.autoMargins.y(delta);
          continue;
        }
        if (!useBaseline(c) && a == Align::stretch && !c.fixedHeight)
          c.bounds.h = line;
        c.bounds.y = pad.top + content +
                     (useBaseline(c)       ? common - c.ascent
                      : a == Align::center ? delta / 2
                      : a == Align::end    ? delta
                                           : 0);
      }
      content += line + (end == styles.size() ? 0 : verticalGap.value_or(gap));
      if (alignLines)
        lines.emplace_back(first, end);
      first = end;
    }
    float room = availableHeight - (pad.top + pad.bottom) - content;
    if (room > 0 && !lines.empty()) {
      float lead = 0, between = 0, stretchBy = 0;
      switch (alignContent) {
        case Align::end:
          lead = room;
          break;
        case Align::center:
          lead = room / 2;
          break;
        case Align::spaceBetween:
          if (lines.size() > 1)
            between = room / float(lines.size() - 1);
          break;
        case Align::spaceAround:
          between = room / float(lines.size());
          lead = between / 2;
          break;
        case Align::spaceEvenly:
          lead = between = room / float(lines.size() + 1);
          break;
        case Align::stretch:
          stretchBy = between = room / float(lines.size());
          break;
        default:
          break;
      }
      for (auto [start, end] : lines) {
        for (auto i = start; i < end; ++i) {
          auto& child = flow[i];
          child.bounds.y += lead;
          auto a = child.selfAlign.value_or(align);
          if (child.autoMargins.vertical()) {
            child.bounds.y += child.autoMargins.y(stretchBy);
            continue;
          }
          if (a == Align::stretch && !child.fixedHeight)
            child.bounds.h += stretchBy;
          if (a == Align::center)
            child.bounds.y += stretchBy / 2;
          if (a == Align::end)
            child.bounds.y += stretchBy;
        }
        lead += between;
      }
    }
  } else {
    auto sizing = mode == Display::grid && columnTemplate ? columnTemplate->expand() : arrangement.tracks;
    if (mode == Display::block)
      sizing.assign(1, Track{});
    if (sizing.empty())
      sizing.resize(columns);
    for (auto& t : sizing) {
      if (!std::isfinite(t.percent) || t.percent < 0)
        throw std::invalid_argument("track percentage");
      if ((t.percent != 0))
        t.minimum = std::min(t.maximum, std::max(t.minimum, t.percent * inner));
    }
    auto [slots, rowCount] = place_grid(*this, flow, mode, sizing, {});
    float freeWidth = inner - horizontalGap.value_or(gap) * float(sizing.size() - 1);
    for (auto track : sizing) {
      if (!std::isfinite(track.minimum) || !std::isfinite(track.weight) || track.minimum < 0 || track.weight < 0)
        throw std::invalid_argument("invalid grid track");
      freeWidth -= track.minimum;
    }
    if (mode == Display::grid && columnTemplate && freeWidth > 0) {
      // Freeze tracks above their equal fraction before dividing the rest.
      float room = inner - horizontalGap.value_or(gap) * float(sizing.size() - 1);
      size_t n = sizing.size();
      std::vector<float> minima;
      for (auto& t : sizing)
        minima.push_back(t.minimum);
      std::sort(minima.rbegin(), minima.rend());
      for (auto minimum : minima) {
        if (minimum <= room / float(n))
          break;
        room -= minimum;
        --n;
      }
      if (n)
        for (auto& t : sizing)
          t.minimum = std::max(t.minimum, room / float(n));
    } else
      distribute(sizing, freeWidth);
    std::vector<float> edges{pad.left};
    for (auto track : sizing)
      edges.push_back(edges.back() + track.minimum + horizontalGap.value_or(gap));
    std::vector<float> heights(rowCount);
    auto rowMinimum = [&](const Layout& child) {
      if (!rowTemplate)
        return child.bounds.h;
      if (rowTemplate->minimum == GridMinimum::zero && minimumHeight > 0)
        return 0.f;
      if (child.measure && rowTemplate->minimum == GridMinimum::maxContent && child.maxContent) {
        auto h = child.measure(child.intrinsic(AvailableSpace::Kind::maxContent)).height;
        if (!std::isfinite(h) || h < 0)
          throw std::invalid_argument("row measurement");
        return std::max(child.minimumHeight,
                        h + child.insets().top + child.insets().bottom + child.margin.top + child.margin.bottom);
      }
      return child.bounds.h;
    };
    for (size_t k = 0; k < flow.size(); k++) {
      auto& c = flow[k];
      auto p = slots[k];
      float available = edges[p.col + p.cols] - edges[p.col] - horizontalGap.value_or(gap);
      auto a = c.justifySelf.value_or(justifyItems);
      float mx = c.margin.left + c.margin.right;
      float cell = available - mx;
      if ((mode == Display::block || a != Align::stretch || c.explicitWidth) && (c.style.width != 0 || c.explicitWidth))
        cell = c.style.width * (c.style.percent ? available : 1.f);
      cell = std::max(c.style.minWidth, std::min(cell, c.style.maxWidth));
      cell += mx;
      co_yield Step::Request{&c, cell, true};
      c.bounds.x = edges[p.col] + (c.autoMargins.horizontal() ? c.autoMargins.x(available - cell)
                                   : a == Align::center       ? (available - cell) / 2
                                   : a == Align::end          ? available - cell
                                                              : 0);
      if (p.rows == 1)
        heights[p.row] = std::max(heights[p.row], rowMinimum(c));
    }
    for (size_t i = 0; i < slots.size(); ++i) {
      auto start = slots[i].row, count = slots[i].rows;
      if (count == 1)
        continue;
      float missing = rowMinimum(flow[i]) - verticalGap.value_or(gap) * float(count - 1);
      for (size_t j = start; j < start + count; ++j)
        missing -= heights[j];
      if (missing > 0)
        for (size_t j = start; j < start + count; ++j)
          heights[j] += missing / float(count);
    }
    if (mode == Display::grid && (rowTemplate || !rowTracks.empty())) {
      auto rows = rowTemplate ? rowTemplate->expand() : rowTracks;
      rows.resize(std::max(rows.size(), heights.size()));
      heights.resize(rows.size());
      float room = availableHeight - (pad.top + pad.bottom);
      float remaining = room - verticalGap.value_or(gap) * float(rows.size() - 1);
      for (size_t i = 0; i < rows.size(); ++i) {
        auto& t = rows[i];
        if (!std::isfinite(t.percent) || t.percent < 0 || !(t.maximum >= t.minimum))
          throw std::invalid_argument("grid row");
        t.minimum = std::min(t.maximum, std::max({t.minimum, t.percent * room, heights[i]}));
        remaining -= t.minimum;
      }
      distribute(rows, remaining);
      for (size_t i = 0; i < rows.size(); ++i)
        heights[i] = rows[i].minimum;
    }
    float total = heights.empty() ? 0 : float(heights.size() - 1) * verticalGap.value_or(gap);
    for (float h : heights)
      total += h;
    float extra = std::max(0.f, availableHeight - (pad.top + pad.bottom) - total);
    if (alignContent == Align::stretch && !heights.empty())
      for (auto& h : heights)
        h += extra / float(heights.size());
    float step = verticalGap.value_or(gap) +
                 (alignContent == Align::spaceBetween && heights.size() > 1 ? extra / float(heights.size() - 1) : 0);
    std::vector<float> tops{pad.top + (alignContent == Align::center ? extra / 2
                                       : alignContent == Align::end  ? extra
                                                                     : 0)};
    if (!heights.empty() && (alignContent == Align::spaceAround || alignContent == Align::spaceEvenly)) {
      float space = extra / float(heights.size() + (alignContent == Align::spaceEvenly));
      step += space;
      tops[0] += space * (alignContent == Align::spaceEvenly ? 1.f : .5f);
    }
    for (float height : heights)
      tops.push_back(tops.back() + height + step);
    for (size_t i = 0; i < slots.size(); ++i) {
      auto start = slots[i].row, count = slots[i].rows;
      auto& c = flow[i];
      c.bounds.y = tops[start];
      float h = tops[start + count] - tops[start] - step;
      auto a = c.selfAlign.value_or(align);
      if (mode == Display::grid && c.autoMargins.vertical())
        c.bounds.y += c.autoMargins.y(h - c.bounds.h);
      else if (c.stretch || (a == Align::stretch && !c.fixedHeight))
        c.bounds.h = h;
      else if (a == Align::center || a == Align::end)
        c.bounds.y += (h - c.bounds.h) * (a == Align::center ? .5f : 1.f);
    }
    if (!heights.empty())
      content = tops.back() - pad.top - step;
  }
  bounds.h = (fixedHeight || aspectRatio)
                 ? availableHeight
                 : std::max(minimumHeight, std::min(maximumHeight, content + (pad.top + pad.bottom)));
  if (mode == Display::row && reverseWrap)
    for (auto& c : flow)
      c.bounds.y = bounds.h - c.bounds.y - c.bounds.h;
  for (auto& c : flow) {
    c.bounds.x += c.margin.left + c.offsets.left.value_or(-c.offsets.right.value_or(0));
    c.bounds.y += c.offsets.top.value_or(-c.offsets.bottom.value_or(0));
    c.bounds.y += c.margin.top;
    c.bounds.w = std::max(0.f, c.bounds.w - c.margin.left - c.margin.right);
    c.bounds.h = std::max(0.f, c.bounds.h - c.margin.top - c.margin.bottom);
    c.bounds.h = std::min(c.bounds.h, std::max(c.minimumHeight, c.maximumHeight));
    if (c.fixedHeight && !(mode == Display::column && c.flexBasis))
      c.bounds.h = std::max(c.minimumHeight, std::min(c.maximumHeight, *c.fixedHeight));
    c.ascent -= c.margin.top;
  }
  if (mode != Display::leaf)
    ascent = flow.empty() ? bounds.h : flow[0].bounds.y + flow[0].ascent;
  if (flow.complete())
    co_return;
  for (auto& c : children) {
    if (c.hidden) {
      c.bounds = {};
      c.ascent = 0;
      continue;
    }
    if (!c.absolute && !c.positioned)
      continue;
    const auto& off = c.offsets;
    Rect box{};
    if (c.absolute)
      box = *c.absolute;
    else {
      box.w = c.explicitWidth ? c.style.width * (c.style.percent ? width : 1.f)
                              : std::max(0.f, width - off.left.value_or(0) - off.right.value_or(0));
      box.x = off.left.value_or(off.right ? width - *off.right - box.w : 0.f);
      box.h = c.fixedHeight.value_or(off.top && off.bottom ? std::max(0.f, bounds.h - *off.top - *off.bottom) : 0.f);
      box.y = off.top.value_or(0);
    }
    if (!std::isfinite(box.x) || !std::isfinite(box.y) || !(box.h >= 0) || !std::isfinite(box.h))
      throw std::invalid_argument("absolute box");
    co_yield Step::Request{&c, box.w, false};
    c.bounds.x = box.x;
    c.bounds.y = box.y;
    if (box.h != 0 || (!c.absolute && off.top && off.bottom))
      c.bounds.h = box.h;
    if (!c.absolute && !off.top && off.bottom)
      c.bounds.y = bounds.h - *off.bottom - c.bounds.h;
  }
}
}  // namespace gpui
