#pragma once
#include <gpui/graphics.h>

#include <filesystem>
#include <deque>
#include <unordered_set>
namespace gpui {
struct ShadowGeometry {
  static std::optional<Rect> outer(Rect box, float blur) {
    if (!(box.w > 0 && box.h > 0 && blur >= 0))
      return {};
    return Rect{box.x - blur, box.y - blur, box.w + 2 * blur, box.h + 2 * blur};
  }
  static Rect hole(Rect box, float inset, float scale) {
    if (!(scale > 0))
      throw std::invalid_argument("scale");
    if (2 * inset >= std::min(box.w, box.h))
      return {std::round((box.x + box.w / 2) * scale) / scale, std::round((box.y + box.h / 2) * scale) / scale, 0, 0};
    return {box.x + inset, box.y + inset, box.w - 2 * inset, box.h - 2 * inset};
  }
};
struct TestShell {
  std::vector<std::filesystem::path> opened;
  std::vector<std::string> schemes;
  void open(std::filesystem::path path) { opened.push_back(std::filesystem::absolute(path)); }
  void register_scheme(std::string name) { schemes.push_back(std::move(name)); }
};
struct TextNotifications {
  Id field = 0;
  std::string config;
  enum class Change { gain, loss, configuration, selection, content };
  std::vector<Change> log;
  void focus(Id value, std::string settings = {}) {
    if (field != value) {
      if (field)
        log.push_back(Change::loss);
      if (value)
        log.push_back(Change::gain);
    }
    if (value && (field != value || config != settings))
      log.push_back(Change::configuration);
    field = value;
    config = std::move(settings);
  }
  void changed(Id id, Change change) {
    if (id && id == field)
      log.push_back(change);
  }
};
struct ClipboardFormats {
  using Data = std::vector<unsigned char>;
  std::vector<std::string> preferences;
  std::vector<std::pair<std::string, Data>> native;
  size_t rank(std::string_view kind) const {
    return std::find(preferences.begin(), preferences.end(), kind) - preferences.begin();
  }
  void add(std::string name, Data data) {
    if (data.empty())
      return;
    if (std::none_of(native.begin(), native.end(), [&](auto& item) {
          return item.first == name;
        }))
      native.emplace_back(std::move(name), std::move(data));
  }
  template <class F>
  void provide_png(F convert) {
    if (std::any_of(native.begin(), native.end(), [](auto& item) {
          return item.first == "image/png";
        }))
      return;
    for (auto& item : native) {
      auto bytes = convert(item);
      if (!bytes.empty()) {
        add("image/png", std::move(bytes));
        return;
      }
    }
  }
  std::string preferred() const {
    if (native.empty())
      return {};
    return std::min_element(native.begin(),
                            native.end(),
                            [&](auto& a, auto& b) {
                              return rank(a.first) < rank(b.first);
                            })
        ->first;
  }
};
class InputLayers {
 public:
  struct Listener {
    Id id;
    Rect bounds;
    std::function<bool()> action;
    bool scroll = false;
  };

 private:
  std::vector<Listener> listeners;

 public:
  std::function<void(Id)> capture;
  bool prompting = false;
  Id hovered = 0;
  size_t size() const { return listeners.size(); }
  void add(Listener l) {
    if (l.action)
      listeners.push_back(std::move(l));
  }
  void clear() {
    listeners.clear();
    hovered = 0;
  }
  void key() { hovered = 0; }
  bool dispatch(float x, float y, bool scroll = false, bool outside = false) {
    if (outside && prompting)
      return false;
    auto snapshot = listeners;
    if (capture)
      for (auto& item : snapshot)
        if (item.scroll == scroll && item.bounds.contains(x, y) != outside)
          capture(item.id);
    for (auto i = snapshot.rbegin(); i != snapshot.rend(); ++i) {
      if (i->scroll != scroll || i->bounds.contains(x, y) == outside)
        continue;
      if (!outside && !scroll)
        hovered = i->id;
      if (i->action())
        return true;
    }
    return false;
  }
};
struct FileDrag {
  std::vector<std::filesystem::path> paths;
  Id source = 0;
  bool promoted = false;
  void start(Id window, std::vector<std::filesystem::path> files) {
    std::erase_if(files, [](auto& path) {
      return path.empty();
    });
    for (auto& p : files)
      p = std::filesystem::absolute(p).lexically_normal();
    source = window;
    paths = std::move(files);
    promoted = false;
  }
  bool promote() {
    if (!source || paths.empty() || promoted)
      return false;
    promoted = true;
    return true;
  }
  Id finish() {
    promoted = false;
    paths.clear();
    return std::exchange(source, 0);
  }
};
struct PresentQueue {
  size_t rendered = 0, submitted = 0;
  bool pending = false;
  template <class Render, class Submit>
  bool tick(Render draw, Submit present) {
    if (!pending) {
      draw();
      ++rendered;
      pending = true;
    }
    if (!present())
      return false;
    ++submitted;
    pending = false;
    return true;
  }
};
struct FontSamples {
  std::map<std::pair<Id, float>, float> tabs;
  template <class F>
  float interval(Id font, float size, F compute) {
    auto key = std::pair{font, size};
    auto it = tabs.find(key);
    if (it != tabs.end())
      return it->second;
    return tabs.emplace(key, compute()).first->second;
  }
  static std::string name(std::span<const std::pair<std::string, std::string>> names, std::string_view locale) {
    for (auto& n : names)
      if (n.first == locale)
        return n.second;
    return names.empty() ? std::string{} : names.front().second;
  }
};
template <class K, class V>
class RasterCache {
  detail::CacheLoads loads;
  size_t limit;
  std::map<K, V> values;
  std::deque<K> order;

 public:
  explicit RasterCache(size_t n = uiDefaults::layoutCacheCapacity) : limit(n) {}
  void fonts_changed() {
    values.clear();
    order.clear();
  }
  size_t size() const { return values.size(); }
  template <class F>
  V get(K key, F make) {
    if (auto it = values.find(key); it != values.end())
      return it->second;
    auto result = loads.load(make, [&] {
      return values.contains(key);
    });
    if (limit) {
      // Key order says nothing about age. Preserve the most recent
      // insertions even when glyph IDs arrive in descending order.
      order.push_back(key);
      try {
        values.emplace(key, result);
      } catch (...) {
        order.pop_back();
        throw;
      }
      if (size() > limit) {
        values.erase(order.front());
        order.pop_front();
      }
    }
    return result;
  }
};
}  // namespace gpui

namespace gpui {
struct NativeInput {
  Id focus = 0;
  bool composing = false;
  std::unordered_set<Id> reserved;
  void activate(Id child) {
    if (child != focus)
      composing = false;
    focus = child;
  }
  bool before(Id child, Id action, bool pending) const {
    return child && child == focus && (pending || reserved.contains(action));
  }
};
struct AnimationChain {
  std::vector<Tween> links;
  size_t index = 0;
  Tick started{};
  float step(Tick time) {
    if (links.empty())
      throw std::logic_error("empty animation");
    index = std::min(index, links.size() - 1);
    while (index + 1 < links.size() && time - started >= links[index].duration) {
      started += links[index++].duration;
    }
    return links[index].sample(time - started);
  }
};
inline Rect cascade(Rect active, Rect screen) {
  constexpr float cascadeOffset = 25;
  Rect next{active.x + cascadeOffset, active.y + cascadeOffset, active.w, active.h};
  if (next.x + next.w > screen.x + screen.w)
    next.x = screen.x;
  if (next.y + next.h > screen.y + screen.h)
    next.y = screen.y;
  return next;
}
template <class T>
void reset_layout_buffer(std::vector<T>& buffer, size_t demand) {
  buffer.clear();
  if (demand < buffer.capacity() / 4) {
    std::vector<T> fresh;
    fresh.reserve(demand);
    fresh.swap(buffer);
  }
}
inline float wave_amplitude(float logicalThickness, float scale) {
  if (!(scale > 0 && logicalThickness >= 0))
    throw std::invalid_argument("wave");
  constexpr float thicknessFactor = .8f;
  return thicknessFactor * logicalThickness * scale;
}
struct GlyphLayers {
  struct GlyphData {
    bool drawn = false;
    std::optional<unsigned> bitmapAlias;
    std::optional<unsigned> palette;
  };
  std::map<unsigned, GlyphData> glyphs;
  std::vector<unsigned> colors;
  bool color(unsigned id, bool bitmaps = true) const {
    for (size_t i = 0; i < glyphs.size(); ++i) {
      auto it = glyphs.find(id);
      if (it == glyphs.end())
        return false;
      auto& g = it->second;
      if (g.palette)
        return g.drawn && *g.palette < colors.size() && (colors[*g.palette] & uiDefaults::channelMax) != 0;
      if (!bitmaps)
        return false;
      if (!g.bitmapAlias)
        return g.drawn;
      id = *g.bitmapAlias;
    }
    return false;
  }
};
}  // namespace gpui
