#pragma once
#include <gpui/interaction.h>

#include <cmath>
#include <functional>
#include <unordered_set>
namespace gpui {
// Values are stable keys. Expansion survives sorting or moving a subtree.
// The expanded rows are listed once per change, so drawing costs only the rows
// in view. Use the table on one thread.
class TreeTable {
 public:
  struct Node {
    Id key;
    std::vector<std::string> cells;
    std::vector<Node> children = {};
  };
  struct Row {
    Id key;
    size_t depth;
    std::vector<std::string> cells;
  };
  std::vector<float> widths;
  const std::vector<Node>& roots() const { return tree; }
  void set_roots(std::vector<Node> value) {
    expanded.reset();
    tree = std::move(value);
  }
  // Edit the nodes in place.
  template <class F>
  void update_roots(F edit) {
    expanded.reset();
    detail::ScopeExit changed{[this] {
      expanded.reset();
    }};
    std::invoke(edit, tree);
  }
  const std::unordered_set<Id>& collapsed() const { return closed; }
  void set_collapsed(std::unordered_set<Id> keys) {
    expanded.reset();
    closed = std::move(keys);
  }
  void resize(size_t column, float width) {
    if (!std::isfinite(width) || width < 1)
      throw std::invalid_argument("column width");
    widths.at(column) = width;
  }
  void toggle(Id key) {
    expanded.reset();
    if (!closed.erase(key))
      closed.insert(key);
  }
  size_t visible_count() const { return rows().size(); }
  std::vector<Row> visible() const {
    std::vector<Row> result;
    result.reserve(rows().size());
    for (auto [node, depth] : rows())
      result.push_back({node->key, depth, node->cells});
    return result;
  }
  // The offset is limited to the rows, as in UniformList.
  Scene render(Rect viewport, float rowHeight, float offset = 0) const {
    UniformRows lines(rows().size(), rowHeight, std::max(0.f, viewport.h));
    lines.set(offset);
    Scene result;
    for (auto [index, y] : lines.visible()) {
      auto [node, depth] = rows()[index];
      float x = viewport.x;
      for (size_t i = 0; i < widths.size(); ++i) {
        constexpr float depthIndent = 16;
        float indent = i ? 0 : std::min(widths[i], float(depth) * depthIndent);
        Element cell{i ? 0 : node->key,
                     {x + indent, viewport.y + y, widths[i] - indent, rowHeight},
                     node->cells[i],
                     i ? Role::label : Role::treeItem};
        cell.clip = viewport;
        cell.ellipsis = true;
        result.add(std::move(cell));
        x += widths[i];
      }
    }
    result.vertical = ScrollInfo{float(lines.position()), viewport.h, rowHeight * float(rows().size())};
    return result;
  }

 private:
  struct Line {
    const Node* node;
    size_t depth;
  };
  // Lines point into the tree, so a copied or moved table lists its own.
  struct Lines {
    std::vector<Line> items;
    size_t columns = 0;
    bool valid = false;
    Lines() = default;
    Lines(const Lines&) {}
    Lines(Lines&& other) noexcept { other.reset(); }
    Lines& operator=(const Lines&) {
      reset();
      return *this;
    }
    Lines& operator=(Lines&& other) noexcept {
      reset();
      other.reset();
      return *this;
    }
    ~Lines() = default;
    void reset() {
      items.clear();
      valid = false;
    }
  };
  std::vector<Node> tree;
  std::unordered_set<Id> closed;
  mutable Lines expanded;
  const std::vector<Line>& rows() const {
    if (expanded.valid && expanded.columns == widths.size())
      return expanded.items;
    expanded.reset();
    std::unordered_set<Id> seen;
    std::vector<Line> work;
    auto push = [&](const auto& nodes, size_t depth) {
      for (auto it = nodes.rbegin(); it != nodes.rend(); ++it)
        work.push_back({&*it, depth});
    };
    push(tree, 0);
    while (!work.empty()) {
      auto line = work.back();
      work.pop_back();
      const auto& node = *line.node;
      if (!node.key || !seen.insert(node.key).second || node.cells.size() != widths.size())
        throw std::invalid_argument("table row");
      expanded.items.push_back(line);
      if (!closed.contains(node.key))
        push(node.children, line.depth + 1);
    }
    expanded.columns = widths.size();
    expanded.valid = true;
    return expanded.items;
  }
};
enum class AnimationPhase { waiting, running, finished };
template <class T>
struct Animation {
  T value;
  Tween tween;
  std::function<void(T&, float)> transform;
  Tick delay{};
  AnimationPhase phase(Tick elapsed) const {
    if (elapsed < delay)
      return AnimationPhase::waiting;
    return !tween.alternate && elapsed - delay >= tween.duration ? AnimationPhase::finished : AnimationPhase::running;
  }
  T sample(Tick elapsed, bool reduce = false) const {
    if (reduce) {
      T result = value;
      transform(result, tween.to);
      return result;
    }
    T result = value;
    transform(result, tween.sample(elapsed < delay ? Tick{} : elapsed - delay));
    return result;
  }
};
}  // namespace gpui
