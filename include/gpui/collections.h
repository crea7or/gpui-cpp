#pragma once
#include <gpui/interaction.h>

#include <cmath>
#include <unordered_set>
namespace gpui {
// Values are stable keys. Expansion survives sorting or moving a subtree.
struct TreeTable {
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
  std::vector<Node> roots;
  std::vector<float> widths;
  std::unordered_set<Id> collapsed;
  void resize(size_t column, float width) {
    if (!std::isfinite(width) || width < 1)
      throw std::invalid_argument("column width");
    widths.at(column) = width;
  }
  void toggle(Id key) {
    if (!collapsed.erase(key))
      collapsed.insert(key);
  }
  std::vector<Row> visible() const {
    std::vector<Row> rows;
    std::unordered_set<Id> seen;
    std::vector<std::pair<const Node*, size_t>> work;
    auto push = [&](const auto& nodes, size_t depth) {
      for (auto it = nodes.rbegin(); it != nodes.rend(); ++it)
        work.emplace_back(&*it, depth);
    };
    push(roots, 0);
    while (!work.empty()) {
      auto [node, depth] = work.back();
      work.pop_back();
      if (!node->key || !seen.insert(node->key).second || node->cells.size() != widths.size())
        throw std::invalid_argument("table row");
      rows.push_back({node->key, depth, node->cells});
      if (!collapsed.contains(node->key))
        push(node->children, depth + 1);
    }
    return rows;
  }
  Scene render(Rect viewport, float rowHeight, float offset = 0) const {
    if (!(rowHeight > 0))
      throw std::invalid_argument("row height");
    Scene result;
    auto rows = visible();
    float y = viewport.y - offset;
    for (auto& row : rows) {
      if (y >= viewport.y + viewport.h)
        break;
      if (y + rowHeight > viewport.y) {
        float x = viewport.x;
        for (size_t i = 0; i < widths.size(); ++i) {
          constexpr float depthIndent = 16;
          float indent = i ? 0 : std::min(widths[i], float(row.depth) * depthIndent);
          Element cell{i ? 0 : row.key,
                       {x + indent, y, widths[i] - indent, rowHeight},
                       row.cells[i],
                       i ? Role::label : Role::treeItem};
          cell.clip = viewport;
          cell.ellipsis = true;
          result.add(std::move(cell));
          x += widths[i];
        }
      }
      y += rowHeight;
    }
    result.vertical = ScrollInfo{offset, viewport.h, rowHeight * float(rows.size())};
    return result;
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
