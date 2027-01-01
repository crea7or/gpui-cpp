#pragma once
#include <gpui/layout.h>

#include <map>
namespace gpui {
inline float measurement_limit(unsigned pixels, float scale) {
  constexpr unsigned largestExactPixel = (1u << std::numeric_limits<float>::digits) - 1;
  if (!(std::isfinite(scale) && scale > 0 && pixels <= largestExactPixel))
    throw std::invalid_argument("measurement scale");
  if (!pixels)
    return 0;
  const auto limit = static_cast<float>(pixels);
  float upper = limit / scale;
  if (!std::isfinite(upper))
    throw std::overflow_error("measurement");
  while (upper * scale > limit)
    upper = std::nextafter(upper, 0.f);
  while (std::nextafter(upper, INFINITY) * scale <= limit)
    upper = std::nextafter(upper, INFINITY);
  return upper;
}
inline float stroke_width(float width, float scale) {
  if (!(scale > 0 && width >= 0))
    throw std::invalid_argument("stroke");
  return width == 0 ? 0 : std::max(1.f, std::round(width * scale)) / scale;
}
struct PaddedViewport {
  float containingWidth, height, percent;
  float top() const { return containingWidth * percent; }
  float overflow(float content) const { return std::max(0.f, content - (height - top())); }
};
class RowMeasurements {
  struct Row {
    float height;
    bool ready;
  };
  std::vector<Row> rows;
  size_t anchor = 0;
  float fraction = 0;

 public:
  RowMeasurements(size_t count, float estimate) : rows(count, {estimate, false}) {
    if (!(estimate > 0))
      throw std::invalid_argument("row height");
  }
  void scroll_to(size_t i, float offset) {
    auto h = rows.at(i).height;
    anchor = i;
    fraction = std::clamp(offset / h, 0.f, 1.f);
  }
  void measure(size_t i, float h, bool ready = true) {
    if (!(h > 0 && std::isfinite(h)))
      throw std::invalid_argument("height");
    rows.at(i) = {h, ready};
  }
  float offset() const { return rows.at(anchor).height * fraction; }
  float scroll() const {
    float y = offset();
    for (size_t i = 0; i < anchor; ++i)
      y += rows[i].height;
    return y;
  }
  template <class F>
  void overscan(size_t start, F f) {
    for (size_t i = start; i < rows.size(); ++i) {
      if (rows[i].ready)
        continue;
      auto h = f(i);
      if (!h)
        break;
      measure(i, *h);
    }
  }
};
struct LeafMeasurements {
  struct Key {
    Id id;
    float width, rem;
    unsigned revision;
    bool operator==(const Key&) const = default;
  };
  std::optional<Key> key;
  Metrics value{};
  template <class F>
  Metrics get(Key k, F fn) {
    if (key != k) {
      auto result = fn(k);
      value = result;
      key = k;
    }
    return value;
  }
};
class ElementPath {
  std::vector<Id> parts;
  size_t cached;

 public:
  static size_t hash_parts(const std::vector<Id>& ids) {
    size_t result = ids.size();
    constexpr size_t hashMultiplier = 31;
    for (auto id : ids)
      result = result * hashMultiplier + std::hash<Id>{}(id);
    return result;
  }
  explicit ElementPath(std::vector<Id> ids) : parts(std::move(ids)), cached(hash_parts(parts)) {}
  bool operator==(const ElementPath&) const = default;
  struct Hash {
    size_t operator()(const ElementPath& path) const { return path.cached; }
  };
};
struct WrapKey {
  std::string text;
  float width;
  size_t maxLines;
  bool operator<(const WrapKey& b) const {
    return std::tie(text, width, maxLines) < std::tie(b.text, b.width, b.maxLines);
  }
};
template <class T>
class WrapCache {
  std::map<WrapKey, T> values;
  detail::CacheLoads loads;

 public:
  template <class F>
  const T& get(WrapKey key, F fn) {
    if (!std::isfinite(key.width))
      throw std::invalid_argument("wrap width");
    auto it = values.find(key);
    if (it != values.end())
      return it->second;
    auto v = loads.load(
        [&] {
          return fn(key);
        },
        [&] {
          return values.contains(key);
        });
    return values.emplace(std::move(key), std::move(v)).first->second;
  }
  void clear() { values.clear(); }
};
}  // namespace gpui
