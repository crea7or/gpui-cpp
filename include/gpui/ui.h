#pragma once
#ifdef NDEBUG
// Keep source locations captured by inline SDK calls relative to the include root.
#line 6 "gpui/ui.h"
#endif
#include <gpui/compact.h>
#include <gpui/runtime.h>

#include <algorithm>
#include <any>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <set>
#include <source_location>
#include <span>
#include <string>
#include <unordered_map>
namespace gpui {
namespace uiDefaults {
inline constexpr unsigned defaultWidth = 640, defaultHeight = 720;
inline constexpr double rangePage = 10;
inline constexpr uint32_t elementFill = 0x254663;
inline constexpr float cornerRadius = 6;
inline constexpr unsigned byteBits = 8;
inline constexpr unsigned channelMax = 255;
inline constexpr unsigned normalFontWeight = 400;
inline constexpr size_t layoutCacheCapacity = 128;
inline constexpr auto fontSize = 16;
inline constexpr auto enterKey = 13;
inline constexpr auto spaceKey = 32;
inline constexpr auto gestureGapMs = 28;
inline constexpr auto tooltipDelayMs = 500;
}  // namespace uiDefaults
struct Point {
  float x = 0, y = 0;
  template <class F>
  Point map(F f) const {
    return {f(x), f(y)};
  }
  float magnitude() const { return std::hypot(x, y); }
  Point relative_to(Point origin) const { return {x - origin.x, y - origin.y}; }
  Point min(Point b) const { return {std::min(x, b.x), std::min(y, b.y)}; }
  Point max(Point b) const { return {std::max(x, b.x), std::max(y, b.y)}; }
  Point clamp(Point low, Point high) const { return max(low).min(high); }
  Point scale(float n) const { return {x * n, y * n}; }
  Point to_device_pixels(float dpi) const { return scale(dpi); }
  bool operator==(const Point&) const = default;
};
struct Size {
  float width = 0, height = 0;
  Point center() const { return {width / 2, height / 2}; }
  template <class F>
  Size map(F f) const {
    return {f(width), f(height)};
  }
  Size scale(float n) const { return {width * n, height * n}; }
  Size to_pixels(float dpi) const {
    if (!(dpi > 0 && std::isfinite(dpi)))
      throw std::invalid_argument("scale");
    return scale(1 / dpi);
  }
  Size to_device_pixels(float dpi) const { return scale(dpi); }
  Size min(Size b) const { return {std::min(width, b.width), std::min(height, b.height)}; }
  Size max(Size b) const { return {std::max(width, b.width), std::max(height, b.height)}; }
  bool operator==(const Size&) const = default;
};
struct Edges {
  static Edges all(float n) { return {n, n, n, n}; }
  static Edges zero() { return {}; }
  bool operator==(const Edges&) const = default;
  template <class F>
  bool any(F f) const {
    return f(top) || f(right) || f(bottom) || f(left);
  }
  template <class F>
  Edges map(F f) const {
    return {f(top), f(right), f(bottom), f(left)};
  }
  Edges scale(float n) const {
    return map([n](float a) {
      return n * a;
    });
  }
  Edges max(Edges b) const {
    return {std::max(top, b.top), std::max(right, b.right), std::max(bottom, b.bottom), std::max(left, b.left)};
  }
  float top = 0, right = 0, bottom = 0, left = 0;
};
struct ScrollDelta {
  enum class Unit { pixels, lines, pages };
  Unit unit = Unit::pixels;
  Point delta;
  bool precise() const { return unit == Unit::pixels; }
  Point pixel_delta(float lineHeight, Size viewport) const {
    if (precise())
      return delta;
    if (unit == Unit::lines)
      return {delta.x * lineHeight, delta.y * lineHeight};
    return {delta.x * viewport.width, delta.y * viewport.height};
  }
  ScrollDelta coalesce(ScrollDelta newer) const {
    if (newer.unit != unit)
      return newer;
    auto combine = [](float a, float b) {
      return std::signbit(a) == std::signbit(b) ? a + b : b;
    };
    return {unit, {combine(delta.x, newer.delta.x), combine(delta.y, newer.delta.y)}};
  }
};
struct Rect {
  float x = 0, y = 0, w = 0, h = 0;
  bool operator==(const Rect&) const = default;
  float left() const { return x; }
  float top() const { return y; }
  float right() const { return x + w; }
  float bottom() const { return y + h; }
  bool is_empty() const { return w <= 0 || h <= 0; }
  Point center() const { return {x + w / 2, y + h / 2}; }
  Point top_left() const { return {x, y}; }
  Point top_right() const { return {right(), y}; }
  Point bottom_left() const { return {x, bottom()}; }
  Point bottom_right() const { return {right(), bottom()}; }
  Point top_center() const { return {center().x, y}; }
  Point bottom_center() const { return {center().x, bottom()}; }
  Point left_center() const { return {x, center().y}; }
  Point right_center() const { return {right(), center().y}; }
  float half_perimeter() const { return w + h; }
  Point localize(Point p) const { return {p.x - x, p.y - y}; }
  static Rect from_corners(Point a, Point b) { return {a.x, a.y, b.x - a.x, b.y - a.y}; }
  static Rect centered_at(Point p, Size s) { return {p.x - s.width / 2, p.y - s.height / 2, s.width, s.height}; }
  enum class Corner { topLeft, topRight, bottomLeft, bottomRight };
  Point corner(Corner c) const {
    return {c == Corner::topLeft || c == Corner::bottomLeft ? x : right(),
            c == Corner::topLeft || c == Corner::topRight ? y : bottom()};
  }
  static Rect from_anchor_and_size(Corner c, Point anchor, Size extent) {
    Rect r{0, 0, extent.width, extent.height};
    auto offset = r.corner(c);
    return {anchor.x - offset.x, anchor.y - offset.y, r.w, r.h};
  }
  Rect centered(Size s) const { return centered_at(center(), s); }
  bool contains(Point p) const { return contains(p.x, p.y); }
  template <class F>
  Rect map(F f) const {
    return {f(x), f(y), f(w), f(h)};
  }
  template <class F>
  Rect map_origin(F f) const {
    auto p = f(top_left());
    return {p.x, p.y, w, h};
  }
  template <class F>
  Rect map_size(F f) const {
    auto s = f(Size{w, h});
    return {x, y, s.width, s.height};
  }
  Rect to_pixels(float dpi) const {
    if (!(dpi > 0 && std::isfinite(dpi)))
      throw std::invalid_argument("scale");
    return scale(1 / dpi);
  }
  Rect united(Rect other) const {
    return from_corners(top_left().min(other.top_left()), bottom_right().max(other.bottom_right()));
  }
  Rect to_device_pixels(float dpi) const { return scale(dpi); }
  Edges space_within(Rect parent) const {
    return {y - parent.y, parent.right() - right(), parent.bottom() - bottom(), x - parent.x};
  }
  Rect extend(Edges e) const { return inset(e.scale(-1)); }
  Rect inset(Edges e) const { return {x + e.left, y + e.top, w - e.left - e.right, h - e.top - e.bottom}; }
  Rect dilate(float n) const { return {x - n, y - n, w + 2 * n, h + 2 * n}; }
  Rect scale(float n) const { return {x * n, y * n, w * n, h * n}; }
  bool is_contained_within(Rect b) const {
    return x >= b.x && y >= b.y && right() <= b.right() && bottom() <= b.bottom();
  }
  Rect intersect(Rect b) const {
    float l = std::max(x, b.x), t = std::max(y, b.y);
    return {l, t, std::max(0.f, std::min(right(), b.right()) - l), std::max(0.f, std::min(bottom(), b.bottom()) - t)};
  }
  bool intersects(Rect b) const { return x < b.x + b.w && b.x < x + w && y < b.y + b.h && b.y < y + h; }
  Rect join(Rect b) const {
    if (w <= 0 || h <= 0)
      return b;
    if (b.w <= 0 || b.h <= 0)
      return *this;
    return united(b);
  }
  bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};
struct Style {
  bool operator==(const Style&) const = default;
  float width = 0, height = 0, grow = 0, shrink = 1, minWidth = 0;
  bool percent = false;
  float maxWidth = std::numeric_limits<float>::infinity();
};
enum class Flow { row, wrap, block };
std::vector<Rect> layout(float width, Flow flow, const std::vector<Style>& items);
using Id = uint64_t;
enum class Role {
  label,
  button,
  row,
  edit,
  link,
  checkBox,
  radio,
  tab,
  menuItem,
  treeItem,
  list,
  tree,
  group,
  heading,
  image,
  table,
  cell,
  slider,
  spinner,
  toggleSwitch,
  application,
  progress
};
enum class HoverMode { direct, descendants };
enum class WhiteSpace { preserve, normal, nowrap, preLine };
struct Image {
  static constexpr int maxEdge = 8192;
  static constexpr int maxPixels = 16 * 1024 * 1024;
  static constexpr size_t maxBytes = size_t(maxPixels) * 4;
  const unsigned width, height;
  const std::vector<unsigned char> bgra;
  Image(unsigned w, unsigned h, std::vector<unsigned char> data) : width(w), height(h), bgra(std::move(data)) {
    if (!w || !h || w > maxEdge || h > maxEdge || size_t(w) * h > maxPixels || bgra.size() != size_t(w) * h * 4)
      throw std::invalid_argument("invalid or oversized BGRA image");
  }
};
using Bitmap = std::shared_ptr<const Image>;
// Both inputs are immutable premultiplied BGRA. Preserve premultiplication.
inline Bitmap masked_image(const Image& source, const Image& mask) {
  if (source.width != mask.width || source.height != mask.height)
    throw std::invalid_argument("mask size mismatch");
  auto pixels = source.bgra;
  for (size_t i = 0; i < pixels.size(); i += 4)
    for (size_t c = i; c < i + 4; ++c)
      pixels[c] = static_cast<unsigned char>((pixels[c] * mask.bgra[i + 3] + uiDefaults::channelMax / 2) /
                                             uiDefaults::channelMax);
  return std::make_shared<Image>(source.width, source.height, std::move(pixels));
}
// Clipboard and screenshot buffers carry straight-alpha BGRA. Image stores
// premultiplied channels for the renderer, so conversion is explicit.
class BgraImage {
  unsigned width, height;
  std::vector<unsigned char> data;
  BgraImage(unsigned w, unsigned h, std::vector<unsigned char> bytes) : width(w), height(h), data(std::move(bytes)) {
    if (!w || !h || data.size() % 4 || uint64_t(w) * h != data.size() / 4)
      throw std::invalid_argument("BGRA dimensions");
  }

 public:
  static BgraImage from_bgra(unsigned w, unsigned h, std::vector<unsigned char> bytes) {
    return BgraImage(w, h, std::move(bytes));
  }
  static BgraImage from_rgba(unsigned w, unsigned h, std::vector<unsigned char> bytes) {
    auto result = from_bgra(w, h, std::move(bytes));
    for (size_t i = 0; i < result.data.size(); i += 4)
      std::swap(result.data[i], result.data[i + 2]);
    return result;
  }
  static BgraImage from_premultiplied_bgra(unsigned w, unsigned h, std::vector<unsigned char> bytes) {
    auto result = from_bgra(w, h, std::move(bytes));
    for (size_t i = 0; i < result.data.size(); i += 4) {
      unsigned alpha = result.data[i + 3];
      for (size_t c = i; c < i + 3; ++c)
        result.data[c] =
            static_cast<unsigned char>(alpha ? std::min(255u, (result.data[c] * 255u + alpha / 2) / alpha) : 0u);
    }
    return result;
  }
  std::pair<unsigned, unsigned> size() const { return {width, height}; }
  std::span<const unsigned char> as_bytes() const& { return data; }
  std::span<const unsigned char> as_bytes() const&& = delete;
  std::span<unsigned char> pixels() & { return data; }
  std::span<const unsigned char> pixels() const& { return data; }
  std::vector<unsigned char> into_bytes() && { return std::move(data); }
  Bitmap bitmap() const {
    auto converted = data;
    for (size_t i = 0; i < converted.size(); i += 4)
      for (size_t c = i; c < i + 3; ++c)
        converted[c] = static_cast<unsigned char>((converted[c] * converted[i + 3] + 127) / 255);
    return std::make_shared<Image>(width, height, std::move(converted));
  }
};
struct PathPoint {
  float x, y;
};
struct PathCommand {
  enum class Op { move, line, quadratic, cubic, close };
  Op op = Op::move;
  PathPoint end{}, control1{}, control2{};
};
// Coordinates and stroke width are in bitmap pixels. Zero stroke fills closed
// contours.
Bitmap rasterize_path(
    std::span<const PathCommand>, unsigned width, unsigned height, uint32_t rgb, float strokeWidth = 0);
Bitmap decode_png(std::span<const unsigned char>);
struct ImageFrame {
  Bitmap image;
  Tick duration{};
  static ImageFrame from_bgra(unsigned w, unsigned h, std::vector<unsigned char> pixels, Tick delay = {}) {
    return {BgraImage::from_bgra(w, h, std::move(pixels)).bitmap(), delay};
  }
  static ImageFrame from_rgba(unsigned w, unsigned h, std::vector<unsigned char> pixels, Tick delay = {}) {
    return {BgraImage::from_rgba(w, h, std::move(pixels)).bitmap(), delay};
  }
  std::pair<unsigned, unsigned> size() const {
    if (!image)
      return {};
    return {image->width, image->height};
  }
  std::span<const unsigned char> as_bytes() const& {
    if (!image)
      return {};
    return image->bgra;
  }
  std::span<const unsigned char> as_bytes() const&& = delete;
};
std::vector<ImageFrame> decode_gif(std::span<const unsigned char>);
// Returns an empty bitmap on cancellation. Progress runs on the decoding
// thread.
Bitmap decode_png(std::span<const unsigned char>,
                  std::stop_token,
                  std::function<void(unsigned rows, unsigned total)> progress = {});
Bitmap rasterize_svg(std::string_view source, unsigned width, unsigned height);
enum class TextAlign { leading, center, trailing, justify };
enum class Cursor { arrow, hand, text, cross, wait, resizeX, resizeY, move, hidden, forbidden, resizeNESW, resizeNWSE };
class FontFeatureTag {
  std::array<char, 4> bytes;
  constexpr explicit FontFeatureTag(std::array<char, 4> value) : bytes(value) {}

 public:
  static constexpr std::optional<FontFeatureTag> parse(std::string_view tag) {
    if (tag.size() != 4)
      return {};
    for (char b : tag)
      if (!((b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') || (b >= '0' && b <= '9')))
        return {};
    return FontFeatureTag({tag[0], tag[1], tag[2], tag[3]});
  }
  static consteval FontFeatureTag expect_valid(std::string_view tag) { return parse(tag).value(); }
  constexpr auto to_bytes() const { return bytes; }
  constexpr bool operator==(const FontFeatureTag&) const = default;
};
struct FontFeature {
  std::string tag;
  unsigned value = 1;
  uint32_t code() const {
    if (!FontFeatureTag::parse(tag))
      throw std::invalid_argument("OpenType feature tag");
    return uint32_t(tag[0]) | (uint32_t(tag[1]) << uiDefaults::byteBits) |
           (uint32_t(tag[2]) << (2 * uiDefaults::byteBits)) | (uint32_t(tag[3]) << (3 * uiDefaults::byteBits));
  }
  bool operator==(const FontFeature&) const = default;
};
#ifdef GPUI_HAS_WINDOWS
class WindowsFont;
using FontFace = WindowsFont;
#else
class FontFace;
#endif
struct InlineMetrics {
  float width, height, baseline;
  bool operator==(const InlineMetrics&) const = default;
};
struct TextRun {
  size_t first, last;                 // UTF-8 bytes, half-open
  float size = uiDefaults::fontSize;  // Zero keeps the size of the surrounding text.
  bool bold = false, italic = false, strike = false, underline = false;
  std::string family = {};
  std::vector<FontFeature> features = {};
  unsigned weight = 0;
  std::shared_ptr<const FontFace> face = {};
  std::optional<InlineMetrics> object = {};
  std::optional<uint32_t> color = {};
  bool operator==(const TextRun&) const = default;
};
enum class BorderStyle { solid, dashed, dotted };
struct Corners {
  float topLeft = 0, topRight = 0, bottomRight = 0, bottomLeft = 0;
  static Corners all(float value) { return {value, value, value, value}; }
  float max() const { return std::max({topLeft, topRight, bottomRight, bottomLeft}); }
  bool operator==(const Corners&) const = default;
  template <class F>
  Corners map(F f) const {
    return {f(topLeft), f(topRight), f(bottomRight), f(bottomLeft)};
  }
  Corners scale(float n) const {
    return map([n](float v) {
      return v * n;
    });
  }
  float corner(Rect::Corner c) const {
    switch (c) {
      case Rect::Corner::topLeft:
        return topLeft;
      case Rect::Corner::topRight:
        return topRight;
      case Rect::Corner::bottomLeft:
        return bottomLeft;
      case Rect::Corner::bottomRight:
        return bottomRight;
    }
    throw std::invalid_argument("corner");
  }
  Corners clamp_radii_for_quad_size(Size size) const {
    float limit = std::max(0.f, std::min(size.width, size.height) / 2);
    return map([limit](float v) {
      return std::clamp(v, 0.f, limit);
    });
  }
};
// Keep only a bounded basename in the shipped binary. A pointer into
// source_location::file_name() would retain the full build-machine path.
struct ElementSource {
  static constexpr size_t capacity = 44;
  std::array<char, capacity> name{};
  uint32_t number = 0;
  // MSVC resolves nested source_location calls at the member declaration.
  // Use the same default arguments as its STL to preserve the caller.
#if defined(_MSC_VER) && !defined(__clang__)
  static consteval ElementSource current(uint32_t line = __builtin_LINE(), const char* path = __builtin_FILE()) {
#else
  static consteval ElementSource current(std::source_location site = std::source_location::current()) {
    const uint32_t line = site.line();
    const char* path = site.file_name();
#endif
    ElementSource result{};
    result.number = line;
    std::string_view filename(path);
    if (auto slash = filename.find_last_of("/\\"); slash != filename.npos)
      filename.remove_prefix(slash + 1);
    // The end of a long name says more than its beginning.
    if (filename.size() >= capacity) {
      filename.remove_prefix(filename.size() - capacity + 1);
      // A suffix can begin inside a UTF-8 code point.
      while (!filename.empty() && (static_cast<unsigned char>(filename.front()) & 0xc0u) == 0x80u)
        filename.remove_prefix(1);
    }
    for (size_t i = 0; i < filename.size(); ++i)
      result.name[i] = filename[i];
    return result;
  }
  const char* file_name() const& noexcept { return name.data(); }
  const char* file_name() const&& = delete;
  uint32_t line() const { return number; }
};
struct AccessibleRange {
  double value, minimum, maximum, step = 1, largeStep = uiDefaults::rangePage;
  bool readOnly = false;
};
enum class AccessibleAction { focus, invoke, setRange, select, clearSelection, replace, scroll };
enum class WindowControl { client, caption, minimize, maximize, close, system };
constexpr std::string_view window_button_id(WindowControl button) {
  switch (button) {
    case WindowControl::minimize:
      return "minimize";
    case WindowControl::maximize:
      return "maximize";
    case WindowControl::close:
      return "close";
    default:
      throw std::invalid_argument("not a caption button");
  }
}
constexpr Id placeholder_hitbox() {
  return 0;
}
constexpr Id hash_text_location(std::string_view name) {
  Id value = 0xcbf29ce484222325ULL;
  for (char c : name)
    value = (value ^ static_cast<unsigned char>(c)) * 0x100000001b3ULL;
  return value;
}
enum class TruncateFrom { start, end, middle };
struct LabelStyle {
  std::optional<float> lineHeight = {}, underlineWidth = {};
  std::optional<uint32_t> background = {}, underlineColor = {};
  bool wavy = false;
  size_t maxLines = 0;
  TruncateFrom truncateFrom = TruncateFrom::end;
  bool operator==(const LabelStyle&) const = default;
};
struct BoxShadow {
  Point offset{};
  float blur = 0, spread = 0, opacity = 1;
  uint32_t color = 0;
  bool inner = false;
  BoxShadow& inset() {
    inner = true;
    return *this;
  }
  BoxShadow& blur_radius(float value) {
    blur = value;
    return *this;
  }
  BoxShadow& spread_radius(float value) {
    spread = value;
    return *this;
  }
};
enum class Kind;
enum class Phase;
struct Event;
enum class MouseButton;
struct ElementListener {
  Kind kind;
  Phase phase;
  std::function<bool(Id, Phase, const Event&)> callback;
};
struct Element {
  Id id;
  Rect bounds;
  std::string text;
  Role role = Role::button;
  uint32_t color = uiDefaults::elementFill;
  float radius = uiDefaults::cornerRadius;
  float opacity = 1;
  std::optional<Rect> clip = {};
  Id parent = 0;
  RareString accessibleName = {};
  std::optional<uint32_t> foreground = {}, hoverColor = {}, pressedColor = {};
  float fontSize = uiDefaults::fontSize;
  bool bold = false, underline = false;
  float borderWidth = 0;
  uint32_t borderColor = 0;
  std::optional<uint32_t> gradient = {};
  float fillOpacity = 1;
  float shadowBlur = 0;
  Bitmap image = {};
  std::vector<TextRun> runs = {};
  bool wrap = false, rtl = false, tabStop = true;
  RareString help = {}, accelerator = {};
  bool visible = true, hitTest = true, ellipsis = false;
  Id group = 0;
  std::optional<uint32_t> groupHoverColor = {}, groupPressedColor = {};
  Cursor cursor = Cursor::arrow;
  TextAlign align = TextAlign::leading;
  int zIndex = 0;
  std::optional<bool> checked = {};
  BorderStyle borderStyle = BorderStyle::solid;
  std::optional<Corners> corners = {};
  Boxed<AccessibleRange> range = {};
  std::optional<bool> selected = {};
  ElementSource source = ElementSource::current();
  const ElementSource& source_location() const& noexcept { return source; }
  ElementSource source_location() const&& noexcept { return source; }
  HoverMode hoverMode = HoverMode::direct;
  WhiteSpace whiteSpace = WhiteSpace::preserve;
  bool deferredPaint = false;
  int tabIndex = 0;
  Id activeDescendant = 0;
  std::vector<int> tabGroup = {};
  std::optional<uint32_t> focusBorder = {}, keyboardFocusBorder = {};
  RareString automationId = {};
  bool ariaDisabled = false;
  int setPosition = 0, setSize = 0;
  WindowControl control = WindowControl::client;
  bool textAtOrigin = false;
  bool paintText = true;
  LabelStyle labelStyle{};
  std::vector<BoxShadow> shadows = {};
  std::optional<Edges> borderWidths = {};
  int ariaLevel = 0, ariaRowCount = 0, ariaColumnCount = 0;
  int ariaRowIndex = 0, ariaColumnIndex = 0;
  std::optional<bool> expanded = {};
  RareString ariaValue = {}, placeholder = {}, debugSelector = {};
  enum class Orientation { unspecified, horizontal, vertical };
  Orientation orientation = Orientation::unspecified;
  std::vector<std::shared_ptr<const ElementListener>> handlers = {};
  Callback<void(const Event&)> clickHandler = {};
  RareString keyContext = {};
  Callback<bool(AccessibleAction, double)> onAccessibility = {};
  Callback<void(bool)> hoverCallback = {};
  std::optional<Tick> tooltipDelay = {};
  using InputCallback = std::function<bool(const Event&)>;
  Callback<bool(const Event&)> outsideDown = {}, outsideUp = {};
  bool occludes = false;
  Element& occlude() {
    occludes = true;
    return *this;
  }
  Element& occlude_mouse() { return occlude(); }
  Element& on_mouse_down_out(InputCallback fn) {
    outsideDown = std::move(fn);
    return *this;
  }
  Element& on_mouse_up_out(InputCallback fn) {
    outsideUp = std::move(fn);
    return *this;
  }
  Element& on_mouse_exit(std::function<void()> fn) {
    return on_hover([prior = std::move(hoverCallback), fn = std::move(fn)](bool inside) {
      if (prior)
        prior(inside);
      if (!inside)
        fn();
    });
  }
  Element& on_mouse_down(MouseButton, InputCallback);
  Element& on_mouse_up(MouseButton, InputCallback);
  Element& on_mouse_move(InputCallback);
  Element& on_scroll_wheel(InputCallback fn) { return on_scroll(std::move(fn)); }
  Element& capture_key_down(InputCallback);
  Element& capture_key_up(InputCallback);
  Element& on_key_down(InputCallback);
  Element& on_key_up(InputCallback);
  Element& on_modifiers_changed(InputCallback);
  Element& on_any_mouse_down(InputCallback);
  Element& on_any_mouse_up(InputCallback);
  Element& capture_any_mouse_down(InputCallback);
  Element& capture_any_mouse_up(InputCallback);
  Element& on_aux_click(InputCallback);
  Element& on_scroll(InputCallback);
  Element& on_back_gesture(InputCallback);
  Element& on_mouse_pressure(InputCallback);
  Element& capture_mouse_pressure(InputCallback);
  Element& on_pinch(InputCallback);
  Element& capture_pinch(InputCallback);
  Callback<bool(const Event&)> dropFilter = {};
  std::optional<uint32_t> dragColor = {}, groupDragColor = {};
  Callback<std::vector<std::string>()> externalPayload = {};
  Element& external_drag_payload(std::function<std::vector<std::string>()> fn) {
    externalPayload = std::move(fn);
    return *this;
  }
  Element& can_drop(InputCallback fn) {
    dropFilter = std::move(fn);
    return *this;
  }
  Element& drag_over(uint32_t rgb) {
    dragColor = rgb;
    return *this;
  }
  Element& group_drag_over(uint32_t rgb) {
    groupDragColor = rgb;
    return *this;
  }
  Element& on_drag_move(InputCallback);
  Element& on_drag(InputCallback);
  Element& on_drop(InputCallback);
  Element& on_file_drop_exit(InputCallback);
  Element& route_input(std::initializer_list<Kind>, bool, InputCallback);
  Element& hoverable_tooltip(std::string value) {
    help = std::move(value);
    return *this;
  }
  bool has_opaque_background() const { return visible && opacity >= 1 && fillOpacity >= 1; }
  std::optional<Rect> overflow_mask() const { return clip; }
  const LabelStyle& text_style() const { return labelStyle; }
  bool focusable = true;
  std::vector<Element> syntheticChildren = {};
  Element& a11y_synthetic_children(std::vector<Element> children) {
    for (auto& child : children) {
      if (!id || !child.id || child.id == id || child.role == Role::label)
        throw std::invalid_argument("invalid synthetic child");
      child.parent = id;
      child.hitTest = false;
      child.tabStop = false;
      child.focusable = false;
      child.opacity = 0;
    }
    syntheticChildren = std::move(children);
    return *this;
  }
  template <class F>
  Element& write_a11y_info(F configure) {
    std::invoke(configure, *this);
    return *this;
  }
  Element& on_a11y_action(std::function<bool(AccessibleAction, double)> fn) {
    onAccessibility = std::move(fn);
    return *this;
  }
  Element& on_hover(std::function<void(bool)> fn) {
    hoverCallback = std::move(fn);
    return *this;
  }
  Element& tooltip(std::string label) {
    help = std::move(label);
    return *this;
  }
  Element& tooltip_show_delay(Tick value) {
    if (value.count() < 0 || value.count() >= UINT32_MAX)
      throw std::invalid_argument("tooltip delay");
    tooltipDelay = value;
    return *this;
  }
  Element& track_focus(Id key) {
    if (!key)
      throw std::invalid_argument("focus id");
    id = key;
    focusable = true;
    return *this;
  }
  Element& in_focus(uint32_t rgb) {
    focusBorder = rgb;
    return *this;
  }
  Element& set_focusable(bool enabled) {
    focusable = enabled;
    return *this;
  }
  Element& set_role(Role value) {
    role = value;
    return *this;
  }
  Element& set_group(Id value) {
    group = value;
    return *this;
  }
  Element& background(uint32_t rgb) {
    color = rgb;
    return *this;
  }
  Element& border_color(uint32_t rgb) {
    borderColor = rgb;
    return *this;
  }
  Element& border_widths(Edges widths) {
    borderWidths = widths;
    return *this;
  }
  Element& corner_radii(Corners value) {
    corners = value;
    return *this;
  }
  bool blockMouseExceptScroll = false;
  struct ActionRoute {
    Id action;
    bool capture;
    std::function<bool()> enabled;
    std::function<bool()> invoke;
  };
  std::vector<ActionRoute> actions = {};
  Element& on_action_when(Id action, std::function<bool()> condition, std::function<bool()> fn, bool capture = false) {
    if (!action || !fn)
      throw std::invalid_argument("invalid action");
    actions.push_back({action, capture, std::move(condition), std::move(fn)});
    return *this;
  }
  Element& on_action(Id idValue, std::function<bool()> fn) { return on_action_when(idValue, {}, std::move(fn)); }
  Element& capture_action(Id idValue, std::function<bool()> fn) {
    return on_action_when(idValue, {}, std::move(fn), true);
  }
  Element& on_boxed_action(Id key, std::function<bool()> fn) { return on_action(key, std::move(fn)); }
  Element& aria_row_index(int n) {
    ariaRowIndex = n;
    return *this;
  }
  Element& aria_row_count(int n) {
    ariaRowCount = n;
    return *this;
  }
  Element& aria_column_index(int n) {
    ariaColumnIndex = n;
    return *this;
  }
  Element& aria_column_count(int n) {
    ariaColumnCount = n;
    return *this;
  }
  Element& aria_level(int n) {
    ariaLevel = n;
    return *this;
  }
  Element& aria_orientation(Orientation o) {
    orientation = o;
    return *this;
  }
  Element& aria_expanded(bool value) {
    expanded = value;
    return *this;
  }
  Element& aria_value(std::string value) {
    ariaValue = std::move(value);
    return *this;
  }
  Element& aria_placeholder(std::string value) {
    placeholder = std::move(value);
    return *this;
  }
  Element& debug_selector(std::string value) {
    debugSelector = std::move(value);
    return *this;
  }
  Role a11y_role() const { return role; }
  Element& aria_active_descendant(Id child) {
    activeDescendant = child;
    return *this;
  }
  Element& aria_description(std::string value) {
    help = std::move(value);
    return *this;
  }
  Element& aria_label(std::string value) {
    accessibleName = std::move(value);
    return *this;
  }
  Element& aria_keyshortcuts(std::string value) {
    accelerator = std::move(value);
    return *this;
  }
  Element& aria_selected(bool value) {
    selected = value;
    return *this;
  }
  Element& aria_toggled(bool value) {
    checked = value;
    return *this;
  }
  Element& aria_position_in_set(int index) {
    setPosition = index;
    return *this;
  }
  Element& aria_size_of_set(int count) {
    setSize = count;
    return *this;
  }
  AccessibleRange& numeric_range() {
    if (!range)
      range = AccessibleRange{0, 0, 100};
    return *range;
  }
  Element& aria_numeric_value(double value) {
    numeric_range().value = value;
    return *this;
  }
  Element& aria_min_numeric_value(double value) {
    numeric_range().minimum = value;
    return *this;
  }
  Element& aria_max_numeric_value(double value) {
    numeric_range().maximum = value;
    return *this;
  }
  Element& aria_numeric_value_step(double value) {
    numeric_range().step = value;
    return *this;
  }
  Element& tab_stop(bool enabled = true) {
    tabStop = enabled;
    return *this;
  }
  Element& tab_index(int n) {
    tabIndex = n;
    return *this;
  }
  Element& tab_group(std::vector<int> path) {
    tabGroup = std::move(path);
    return *this;
  }
  Element& window_control_area(WindowControl c) {
    control = c;
    return *this;
  }
  Element& key_context(std::string context) {
    keyContext = std::move(context);
    return *this;
  }
  Element& hover(uint32_t colorValue) {
    hoverColor = colorValue;
    return *this;
  }
  Element& active(uint32_t colorValue) {
    pressedColor = colorValue;
    return *this;
  }
  Element& focus(uint32_t colorValue) {
    focusBorder = colorValue;
    return *this;
  }
  Element& focus_visible(uint32_t colorValue) {
    keyboardFocusBorder = colorValue;
    return *this;
  }
  Element& group_hover(uint32_t colorValue) {
    groupHoverColor = colorValue;
    return *this;
  }
  Element& group_active(uint32_t colorValue) {
    groupPressedColor = colorValue;
    return *this;
  }
  Element& hover_listener_mode(HoverMode mode) {
    hoverMode = mode;
    return *this;
  }
  Element& block_mouse_except_scroll() {
    blockMouseExceptScroll = true;
    return *this;
  }
  Element& on_click(std::function<void(const Event&)> fn) {
    clickHandler = std::move(fn);
    return *this;
  }
  Element& on(Kind kind, Phase phase, std::function<bool(Id, Phase, const Event&)> fn) {
    if (!fn)
      throw std::invalid_argument("invalid element listener");
    handlers.push_back(std::make_shared<ElementListener>(ElementListener{kind, phase, std::move(fn)}));
    return *this;
  }
  Element& accessibility_id(std::string value) {
    automationId = std::move(value);
    return *this;
  }
  Element& aria_disabled(bool value = true) {
    ariaDisabled = value;
    return *this;
  }
  Element& position_in_set(int position, int total) {
    if (position < 1 || position > total)
      throw std::invalid_argument("set position");
    setPosition = position;
    setSize = total;
    return *this;
  }
};
class AccessibleSubtree {
  Id root;
  std::vector<Element> nodes;
  Id focused = 0;

 public:
  explicit AccessibleSubtree(Element parent) : root(parent.id) {
    if (!root || parent.role == Role::label)
      throw std::invalid_argument("accessibility root");
    nodes.push_back(std::move(parent));
  }
  const Element& parent_node() const& { return nodes.front(); }
  Id synthetic_node_id() const {
    Id id = root;
    do {
      if (++id == 0)
        ++id;
    } while (std::any_of(nodes.begin(), nodes.end(), [&](auto& n) {
      return n.id == id;
    }));
    return id;
  }
  void push_child(Element item) { add(std::move(item)); }
  void add(Element item, Id parent = 0) {
    item.parent = parent ? parent : root;
    if (!item.id || item.role == Role::label ||
        std::any_of(nodes.begin(),
                    nodes.end(),
                    [&](auto& n) {
                      return item.id == n.id;
                    }) ||
        std::none_of(nodes.begin(), nodes.end(), [&](auto& n) {
          return item.parent == n.id;
        }))
      throw std::invalid_argument("accessibility child");
    nodes.push_back(std::move(item));
  }
  void focus(Id id) {
    if (focused || !id || std::none_of(nodes.begin(), nodes.end(), [&](auto& e) {
          return e.id == id;
        }))
      throw std::invalid_argument("accessibility focus");
    focused = id;
  }
  Id focus() const { return focused; }
  void activate(Id parent, Id child) {
    auto p = std::find_if(nodes.begin(), nodes.end(), [&](auto& e) {
      return e.id == parent;
    });
    if (p == nodes.end() || p->activeDescendant || !child)
      throw std::invalid_argument("active descendant");
    Id id = child;
    while (id && id != root) {
      auto q = std::find_if(nodes.begin(), nodes.end(), [&](auto& e) {
        return e.id == id;
      });
      if (q == nodes.end())
        break;
      if (q->parent == parent) {
        p->activeDescendant = child;
        return;
      }
      id = q->parent;
    }
    throw std::invalid_argument("unrelated descendant");
  }
  template <class F>
  bool transaction(F fn) {
    auto before = *this;
    try {
      if (fn(*this))
        return true;
    } catch (...) {
      *this = std::move(before);
      throw;
    }
    *this = std::move(before);
    return false;
  }
  void append_to(std::vector<Element>& target) && {
    target.insert(target.end(), std::make_move_iterator(nodes.begin()), std::make_move_iterator(nodes.end()));
  }
};
struct ScrollInfo {
  float position = 0, viewport = 0, extent = 0;
  float limit() const { return std::max(0.f, extent - viewport); }
};
struct PrimitiveCounts {
  size_t quads = 0, shadows = 0, underlines = 0, images = 0, text = 0;
  size_t total() const { return quads + shadows + underlines + images + text; }
};
namespace detail {
// A user loader can call the same cache before the original miss is published.
// Only probe the key again if another load actually completed in between.
class CacheLoads {
  size_t completed = 0;

 public:
  template <class Load, class Contains>
  auto load(Load&& make, Contains&& contains) {
    const auto before = completed;
    auto value = make();
    if (completed != before && contains())
      throw std::logic_error("recursive cache insertion");
    ++completed;
    return value;
  }
};
// Decorative labels may share a control's ID and never own its input path.
inline bool is_control(const Element& e) {
  return e.id && e.role != Role::label;
}
inline bool can_focus(const Element& e) {
  return is_control(e) && e.visible && e.focusable && !e.ariaDisabled;
}
inline auto find_control(auto& nodes, Id id) {
  if (!id)
    return nodes.end();
  return std::find_if(nodes.begin(), nodes.end(), [id](const Element& e) {
    return e.id == id && is_control(e);
  });
}
inline bool hit_bounds(const Element& e, float x, float y) {
  return e.visible && e.hitTest && e.bounds.contains(x, y) && (!e.clip || e.clip->contains(x, y));
}
// Finds elements by id without scanning the scene for each one. Ids are often
// already in order, which makes this cheap to build for every frame.
class IdIndex {
  std::vector<std::pair<Id, size_t>> entries;

 public:
  void reserve(size_t count) { entries.reserve(count); }
  void add(Id id, size_t position) { entries.emplace_back(id, position); }
  // Call once, after the last addition and before any lookup.
  void sort() {
    if (!std::is_sorted(entries.begin(), entries.end()))
      std::sort(entries.begin(), entries.end());
  }
  bool unique() const {
    return std::adjacent_find(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
             return a.first == b.first;
           }) == entries.end();
  }
  // The lowest position added for this id.
  std::optional<size_t> find(Id id) const {
    auto it = std::lower_bound(entries.begin(), entries.end(), std::pair{id, size_t(0)});
    if (it == entries.end() || it->first != id)
      return {};
    return it->second;
  }
};
}  // namespace detail
struct Window;
struct FocusHandle {
  Id id;
  std::optional<int> tab_index(const Window&) const;
  bool tab_stop(const Window&) const;
  bool is_rendered(const Window&) const;
  bool is_focused(const Window&) const;
  bool contains_focused(const Window&) const;
  bool within_focused(const Window&) const;
  bool contains(const FocusHandle&, const Window&) const;
  bool focus(Window&) const;
  bool dispatch_action(Id action, Window&) const;
  FocusHandle downgrade() const { return *this; }
  std::optional<FocusHandle> upgrade() const { return valid() ? std::optional<FocusHandle>(*this) : std::nullopt; }
  std::weak_ptr<int> lifetime;
  bool valid() const { return !lifetime.expired(); }
};
struct Scene {
  std::vector<Element> nodes;
  std::optional<ScrollInfo> vertical = {};

  std::vector<size_t> layerStarts = {};
  // An ID names a node in this pending scene. A handle requires the same
  // window and surviving identity. An empty optional leaves focus alone.
  std::optional<FocusHandle> focusIntent = {};
  void focus_on_commit(FocusHandle handle) { focusIntent = std::move(handle); }
  void focus_on_commit(Id id) { focusIntent = FocusHandle{id, {}}; }
  void clear_focus_on_commit() { focus_on_commit(Id{}); }
  struct PrimitiveBatch {
    std::string_view label;
    size_t first, count;
  };
  std::vector<PrimitiveBatch> batches() const {
    std::vector<PrimitiveBatch> result;
    auto append = [&](std::string_view label, size_t i) {
      if (!result.empty() && result.back().label == label && result.back().first + result.back().count == i)
        ++result.back().count;
      else
        result.push_back({label, i, 1});
    };
    for (size_t i = 0; i < nodes.size(); ++i) {
      auto& n = nodes[i];
      if (!n.visible || n.opacity <= 0 || n.bounds.is_empty())
        continue;
      if (!n.shadows.empty() || n.shadowBlur > 0)
        append("shadow", i);
      if (n.fillOpacity > 0 || n.borderWidth > 0 || n.borderWidths)
        append("quad", i);
      if (n.image)
        append("image", i);
      if (!n.text.empty())
        append("text", i);
      if (!n.text.empty() && n.underline)
        append("underline", i);
    }
    return result;
  }
  void clear() {
    nodes.clear();
    vertical.reset();
    layerStarts.clear();
  }
  size_t len() const { return nodes.size(); }
  void push_layer() { layerStarts.push_back(nodes.size()); }
  void pop_layer() {
    if (layerStarts.empty())
      throw std::logic_error("unmatched scene layer");
    layerStarts.pop_back();
  }
  void finish() {
    if (!layerStarts.empty())
      throw std::logic_error("unclosed scene layer");
    prepare();
  }
  void add(Element n) { nodes.push_back(std::move(n)); }
  void insert_primitive(Element n) { add(std::move(n)); }
  PrimitiveCounts primitive_counts() const {
    PrimitiveCounts result;
    for (auto& item : nodes) {
      if (!item.visible || item.opacity <= 0 || item.bounds.is_empty())
        continue;
      if (item.fillOpacity > 0 || item.borderWidth > 0 || item.borderWidths)
        ++result.quads;
      result.shadows += item.shadows.size() + (item.shadowBlur > 0);
      if (item.image)
        ++result.images;
      if (!item.text.empty()) {
        ++result.text;
        if (item.underline)
          ++result.underlines;
      }
    }
    return result;
  }
  std::string report_scene_stats(std::string_view name) const {
    auto n = primitive_counts();
    return std::string(name) + " quads=" + std::to_string(n.quads) + " shadows=" + std::to_string(n.shadows) +
           " images=" + std::to_string(n.images) + " text=" + std::to_string(n.text) +
           " underlines=" + std::to_string(n.underlines);
  }
  void defer(Element item, int priority = 0) {
    item.deferredPaint = true;
    item.zIndex = priority;
    add(std::move(item));
  }
  const Element* hit_element(float x, float y) const&;
  const Element* hit_element(float, float) const&& = delete;
  Id hit(float x, float y) const;
  WindowControl hit_control(float x, float y) const {
    if (auto node = detail::find_control(nodes, hit(x, y)); node != nodes.end())
      return node->control;
    return WindowControl::client;
  }
  void prepare();
  Id accessible_focus(Id focus) const;
  bool ancestor(Id parent, Id child) const;
};
enum class Kind {
  move,
  leave,
  previous,
  down,
  up,
  cancel,
  next,
  activate,
  wheel,
  scroll_to,
  input,
  replace_text,
  previous_row,
  next_row,
  first_row,
  last_row,
  backspace,
  refresh,
  notification_clicked,
  notification_closed,
  horizontal_wheel,
  key_down,
  key_up,
  modifiers_changed,
  mouse_press,
  mouse_release,
  mouse_double,
  back,
  forward,
  menu_action,
  notification_shown,
  pressure,
  pinch,
  drag_move,
  drop,
  file_drop_exit
};
enum class Phase { capture, target, bubble };
constexpr bool capture(Phase p) {
  return p == Phase::capture;
}
constexpr bool bubble(Phase p) {
  return p == Phase::bubble;
}
enum class Pointer { mouse, touch, pen };
enum class MouseButton { left = 1, right = 2, middle = 4, back = 5, forward = 6 };
inline constexpr std::array mouse_buttons{
    MouseButton::left, MouseButton::right, MouseButton::middle, MouseButton::back, MouseButton::forward};
enum class InputPreference { bindings, characters };
enum class KeyboardButton { enter, space };
struct KeyboardClick {
  KeyboardButton button;
  Rect bounds;
};
enum class ScrollSource { unknown, wheel, touchpad, touch, pen };
enum class GesturePhase { begin, update, end, cancelled, momentum };
struct Event {
  Kind kind;
  float x = 0, y = 0;
  std::string text = {};
  Pointer pointer = Pointer::mouse;
  unsigned pointerId = 0;
  float force = 0;
  unsigned code = 0;
  bool control = false, shift = false, alt = false;
  InputPreference preference = InputPreference::bindings;
  ScrollSource scrollSource = ScrollSource::unknown;
  GesturePhase phase = GesturePhase::update;
  bool repeat = false;
  std::optional<KeyboardClick> click = {};
  struct Scroll {
    float originX, originY, dx, dy;
    bool precise;
    // dx/dy retain raw native wheel notches for existing consumers.
    std::optional<ScrollDelta> units = {};
    Point pixel_delta(float lineHeight, Size viewport) const {
      return units ? units->pixel_delta(lineHeight, viewport) : Point{dx, dy};
    }
    static Scroll resolve(Point origin, ScrollDelta units, float lineHeight, Size viewport) {
      auto d = units.pixel_delta(lineHeight, viewport);
      return {origin.x, origin.y, d.x, d.y, units.precise(), units};
    }
  };
  std::optional<Scroll> scroll = {};
  std::vector<std::string> files = {};
  bool win = false;
  bool is_focusing() const {
    return (kind == Kind::down || kind == Kind::up) && (!code || code == static_cast<unsigned>(MouseButton::left));
  }
  bool dragging() const { return kind == Kind::move && code == static_cast<unsigned>(MouseButton::left); }
  std::optional<Event> touch_event() const {
    if (pointer == Pointer::touch)
      return *this;
    return {};
  }
  const Event& to_platform_input() const& { return *this; }
  std::string_view kind_name() const {
    switch (kind) {
      case Kind::move:
        return "move";
      case Kind::leave:
        return "leave";
      case Kind::previous:
        return "previous";
      case Kind::down:
        return "down";
      case Kind::up:
        return "up";
      case Kind::cancel:
        return "cancel";
      case Kind::next:
        return "next";
      case Kind::activate:
        return "activate";
      case Kind::wheel:
        return "wheel";
      case Kind::scroll_to:
        return "scroll_to";
      case Kind::input:
        return "input";
      case Kind::replace_text:
        return "replace_text";
      case Kind::previous_row:
        return "previous_row";
      case Kind::next_row:
        return "next_row";
      case Kind::first_row:
        return "first_row";
      case Kind::last_row:
        return "last_row";
      case Kind::backspace:
        return "backspace";
      case Kind::refresh:
        return "refresh";
      case Kind::notification_clicked:
        return "notification_clicked";
      case Kind::notification_closed:
        return "notification_closed";
      case Kind::horizontal_wheel:
        return "horizontal_wheel";
      case Kind::key_down:
        return "key_down";
      case Kind::key_up:
        return "key_up";
      case Kind::modifiers_changed:
        return "modifiers_changed";
      case Kind::mouse_press:
        return "mouse_press";
      case Kind::mouse_release:
        return "mouse_release";
      case Kind::mouse_double:
        return "mouse_double";
      case Kind::back:
        return "back";
      case Kind::forward:
        return "forward";
      case Kind::menu_action:
        return "menu_action";
      case Kind::notification_shown:
        return "notification_shown";
      case Kind::pressure:
        return "pressure";
      case Kind::pinch:
        return "pinch";
      case Kind::drag_move:
        return "drag_move";
      case Kind::drop:
        return "drop";
      case Kind::file_drop_exit:
        return "file_drop_exit";
    }
    return "unknown";
  }
  bool keyboard_click() const {
    return !win && !control && !alt && !shift && kind == Kind::key_down &&
           (code == uiDefaults::enterKey || code == uiDefaults::spaceKey);
  }
};
inline Element& Element::route_input(std::initializer_list<Kind> kinds, bool capturing, InputCallback fn) {
  if (!fn)
    throw std::invalid_argument("empty input callback");
  auto shared = std::make_shared<InputCallback>(std::move(fn));
  for (auto kind : kinds) {
    auto callback = [shared](Id, Phase, const Event& e) {
      return (*shared)(e);
    };
    on(kind, capturing ? Phase::capture : Phase::bubble, callback);
    if (!capturing)
      on(kind, Phase::target, callback);
  }
  return *this;
}
inline Element& Element::on_mouse_down(MouseButton button, InputCallback fn) {
  if (!fn)
    throw std::invalid_argument("empty mouse callback");
  return on_any_mouse_down([button, fn = std::move(fn)](const Event& e) {
    auto code = e.kind == Kind::down ? unsigned(MouseButton::left) : e.code;
    return code == unsigned(button) && fn(e);
  });
}
inline Element& Element::on_mouse_up(MouseButton button, InputCallback fn) {
  if (!fn)
    throw std::invalid_argument("empty mouse callback");
  return on_any_mouse_up([button, fn = std::move(fn)](const Event& e) {
    auto code = e.kind == Kind::up ? unsigned(MouseButton::left) : e.code;
    return code == unsigned(button) && fn(e);
  });
}
inline Element& Element::on_mouse_move(InputCallback fn) {
  return route_input({Kind::move}, false, std::move(fn));
}
inline Element& Element::on_key_down(InputCallback fn) {
  return route_input({Kind::key_down}, false, std::move(fn));
}
inline Element& Element::on_key_up(InputCallback fn) {
  return route_input({Kind::key_up}, false, std::move(fn));
}
inline Element& Element::capture_key_down(InputCallback fn) {
  return route_input({Kind::key_down}, true, std::move(fn));
}
inline Element& Element::capture_key_up(InputCallback fn) {
  return route_input({Kind::key_up}, true, std::move(fn));
}
inline Element& Element::on_modifiers_changed(InputCallback fn) {
  return route_input({Kind::modifiers_changed}, false, std::move(fn));
}
inline Element& Element::on_any_mouse_down(InputCallback fn) {
  return route_input({Kind::down, Kind::mouse_press}, false, std::move(fn));
}
inline Element& Element::on_any_mouse_up(InputCallback fn) {
  return route_input({Kind::up, Kind::mouse_release}, false, std::move(fn));
}
inline Element& Element::capture_any_mouse_down(InputCallback fn) {
  return route_input({Kind::down, Kind::mouse_press}, true, std::move(fn));
}
inline Element& Element::capture_any_mouse_up(InputCallback fn) {
  return route_input({Kind::up, Kind::mouse_release}, true, std::move(fn));
}
inline Element& Element::on_aux_click(InputCallback fn) {
  return route_input({Kind::mouse_release}, false, std::move(fn));
}
inline Element& Element::on_scroll(InputCallback fn) {
  return route_input({Kind::wheel, Kind::horizontal_wheel}, false, std::move(fn));
}
inline Element& Element::on_back_gesture(InputCallback fn) {
  return route_input({Kind::back}, false, std::move(fn));
}
inline Element& Element::on_mouse_pressure(InputCallback fn) {
  return route_input({Kind::pressure}, false, std::move(fn));
}
inline Element& Element::capture_mouse_pressure(InputCallback fn) {
  return route_input({Kind::pressure}, true, std::move(fn));
}
inline Element& Element::on_pinch(InputCallback fn) {
  return route_input({Kind::pinch}, false, std::move(fn));
}
inline Element& Element::capture_pinch(InputCallback fn) {
  return route_input({Kind::pinch}, true, std::move(fn));
}
inline Element& Element::on_drag_move(InputCallback fn) {
  return route_input({Kind::drag_move}, false, std::move(fn));
}
inline Element& Element::on_drag(InputCallback fn) {
  return route_input({Kind::move}, false, [fn = std::move(fn)](const Event& e) {
    return e.dragging() && fn(e);
  });
}
inline Element& Element::on_drop(InputCallback fn) {
  return route_input({Kind::drop}, false, std::move(fn));
}
inline Element& Element::on_file_drop_exit(InputCallback fn) {
  return route_input({Kind::file_drop_exit}, false, std::move(fn));
}
class KeyboardActivation {
  Id armed = 0;

 public:
  void focus_changed() { armed = 0; }
  bool feed(const Event& e, Id focused) {
    if (e.kind == Kind::key_down) {
      if (!e.keyboard_click())
        armed = 0;
      else if (!e.repeat)
        armed = focused;
    }
    if (e.kind == Kind::cancel || armed != focused)
      armed = 0;
    if (e.kind != Kind::key_up)
      return false;
    bool fire = armed && (e.code == uiDefaults::enterKey || e.code == uiDefaults::spaceKey) && !e.win && !e.control &&
                !e.alt && !e.shift;
    armed = 0;
    return fire;
  }
};
class ScrollAxis {
  int axis = 0;
  Tick last{};

 public:
  std::pair<float, float> filter(float x, float y, Tick now, GesturePhase phase = GesturePhase::update) {
    if (phase == GesturePhase::end || phase == GesturePhase::cancelled) {
      axis = 0;
      return {x, y};
    }
    if ((x == 0) && (y == 0))
      return {};
    int next = std::abs(x) >= std::abs(y) ? 1 : 2;
    if (!axis || phase == GesturePhase::begin || now - last >= Tick(uiDefaults::gestureGapMs))
      axis = next;
    else if (next != axis && std::max(std::abs(x), std::abs(y)) > 2 * std::min(std::abs(x), std::abs(y)))
      axis = 0;
    last = now;
    return {axis == 2 ? 0 : x, axis == 1 ? 0 : y};
  }
};
class TooltipState {
  Id target = 0;
  Tick due{};
  bool held = false;

 public:
  Tick delay{uiDefaults::tooltipDelayMs};
  void cancel() {
    target = 0;
    held = false;
  }
  bool is_hovered(Id id, Rect bounds, Point pointer) const {
    return id && id == target && bounds.contains(pointer.x, pointer.y);
  }
  void touch(Id id) {
    target = id;
    held = true;
  }
  void pointer(const Scene& scene, const Event& event, Tick now) {
    if (event.kind == Kind::move) {
      auto id = scene.hit(event.x, event.y);
      if (target != id || held) {
        target = id;
        held = false;
        due = now + delay;
      }
    } else if (event.kind == Kind::wheel || event.kind == Kind::leave || event.kind == Kind::cancel ||
               event.kind == Kind::up || event.kind == Kind::down)
      cancel();
  }
  Id visible(const Scene& scene, float x, float y, Tick now) {
    if (target && scene.hit(x, y) != target)
      cancel();
    return held || now >= due ? target : 0;
  }
};
class TouchScroll {
  bool caught = false, horizontal = false;
  unsigned pointer = 0;
  float x = 0, y = 0, startX = 0, startY = 0, vx = 0, vy = 0;
  Tick last{};
  bool tracking = false, panning = false, coasting = false;
  Event delta(float, float, GesturePhase) const;

 public:
  std::optional<Event> feed(const Event&, Tick);
  std::optional<Event> advance(Tick);
  bool moving() const { return coasting; }
  bool dragging() const { return panning; }
  void reset() {
    caught = tracking = panning = coasting = false;
    vx = vy = 0;
  }
};
class ImageCache;
// The returned token owns the callback. Taking a snapshot allows callbacks to
// unsubscribe or register another callback while delivery is in progress.
namespace detail {
template <class Signature>
class CallbackList {
  using Handler = std::function<Signature>;
  std::vector<std::weak_ptr<Handler>> entries;

 public:
  auto subscribe(Handler fn) {
    if (!fn)
      throw std::invalid_argument("empty callback");
    auto token = std::make_shared<Handler>(std::move(fn));
    std::erase_if(entries, [](auto& entry) {
      return entry.expired();
    });
    entries.push_back(token);
    return token;
  }
  template <class Visit>
  bool until(Visit visit) {
    std::erase_if(entries, [](auto& entry) {
      return entry.expired();
    });
    auto snapshot = entries;
    for (auto& entry : snapshot)
      if (auto fn = entry.lock(); fn && visit(*fn))
        return true;
    return false;
  }
  template <class... Args>
  void emit(const Args&... args) {
    until([&](auto& fn) {
      fn(args...);
      return false;
    });
  }
};
}  // namespace detail
template <class T>
class Context;
struct Window {
  template <class T, class F>
  auto handler_for(const Entity<T>& entity, F fn) const {
    return [weak = entity.weak(), fn = std::move(fn)](Window& w, App& app) mutable {
      auto live = weak.lock();
      if (!live)
        return false;
      live.update(app, [&](T& value) {
        Context<T> context(app, live);
        std::invoke(fn, value, w, context);
      });
      return true;
    };
  }
  template <class T, class F>
  auto listener_for(const Entity<T>& entity, F fn) const {
    return [weak = entity.weak(), fn = std::move(fn)](const auto& event, Window& w, App& app) mutable {
      auto live = weak.lock();
      if (!live)
        return false;
      live.update(app, [&](T& value) {
        Context<T> context(app, live);
        std::invoke(fn, value, event, w, context);
      });
      return true;
    };
  }
  std::optional<Cursor> windowCursor;
  void set_window_cursor_style(std::optional<Cursor> style) { windowCursor = style; }
  void set_cursor_style(Cursor style, Id hitbox) {
    if (auto node = detail::find_control(scene.nodes, hitbox); node != scene.nodes.end()) {
      node->cursor = style;
      return;
    }
    throw std::out_of_range("unknown cursor hitbox");
  }
  std::optional<Cursor> cursor_style_at(Point p) const {
    if (auto node = detail::find_control(scene.nodes, scene.hit(p.x, p.y)); node != scene.nodes.end())
      return node->cursor;
    return windowCursor;
  }
  std::shared_ptr<ImageCache> images;
  template <class F>
  auto with_image_cache(std::shared_ptr<ImageCache> cache, F fn) {
    auto old = std::exchange(images, std::move(cache));
    detail::ScopeExit restore{[&] {
      images = std::move(old);
    }};
    return std::invoke(fn, *this);
  }
  template <class F>
  auto transact(F fn) {
    auto before = *this;
    try {
      return std::invoke(fn, *this);
    } catch (...) {
      *this = std::move(before);
      throw;
    }
  }
  std::vector<int> currentTabGroup = {};
  template <class F>
  auto with_tab_group(int order, F fn) {
    currentTabGroup.push_back(order);
    detail::ScopeExit restore{[this] {
      currentTabGroup.pop_back();
    }};
    return std::invoke(fn, *this);
  }
  std::unordered_map<Id, std::shared_ptr<int>> focusTokens;
  FocusHandle handle(Id);
  bool focus_eligible(Id) const;
  bool request_focus(const FocusHandle&);
  std::function<void(Id)> focusOut = {};
  Scene scene;
  Id focus = 0, pressed = 0;
  bool focusVisible = false;
  Id dragTarget = 0;
  std::optional<FocusHandle> restoreFocus;
  std::optional<FocusHandle> focus_lost_restore_target() const {
    return restoreFocus ? restoreFocus->upgrade() : std::nullopt;
  }
  void save_focus_for_restore() {
    if (focus)
      restoreFocus = handle(focus);
  }
  Id hover = 0;
  std::optional<std::pair<float, float>> cursor;
  bool suppressHoverStyle = false;
  std::unordered_map<Id, std::any> retained;
  template <class T>
  T& state(Id id) {
    if (detail::find_control(scene.nodes, id) == scene.nodes.end())
      throw std::out_of_range("unknown interactive key");
    return std::any_cast<T&>(retained.try_emplace(id, std::in_place_type<T>).first->second);
  }
  std::optional<Rect> debug_bounds(std::string_view selector) const {
    if (selector.empty())
      return {};
    for (const auto& node : scene.nodes)
      if (node.debugSelector == selector || (node.debugSelector.empty() && node.automationId == selector))
        return node.bounds;
    return {};
  }
  void refine(Scene&) const;

 private:
  friend class Frame;
  void refine_indexed(Scene&, const detail::IdIndex*) const;
  void commit_indexed(Scene, const detail::IdIndex*);

 public:
  unsigned captured = 0;
  Pointer device = Pointer::mouse;
  using Listener = std::function<bool(Id, Phase, const Event&)>;
  struct ListenerEntry {
    Id id;
    Phase phase;
    Kind kind;
    Listener callback;
  };
  using Subscription = std::shared_ptr<ListenerEntry>;
  Subscription listen(Id id, Kind kind, Phase phase, Listener callback) {
    if (!id || !callback)
      throw std::invalid_argument("invalid listener");
    auto token = std::make_shared<ListenerEntry>(ListenerEntry{id, phase, kind, std::move(callback)});
    listeners.emplace_back(token);
    return token;
  }
  std::vector<std::weak_ptr<Job>> buttonObservers;
  auto observe_button_layout_changed(Job fn) {
    auto token = std::make_shared<Job>(std::move(fn));
    buttonObservers.push_back(token);
    return token;
  }
  void notify_button_layout_changed() {
    std::erase_if(buttonObservers, [](auto& token) {
      return token.expired();
    });
    auto snapshot = buttonObservers;
    for (auto& item : snapshot)
      if (auto live = item.lock())
        (*live)();
  }
  using FocusObserver = std::function<void(Id, Id)>;
  auto observe_focus(FocusObserver fn) {
    auto token = std::make_shared<FocusObserver>(std::move(fn));
    focusObservers.emplace_back(token);
    return token;
  }
  auto on_focus_in(Id id, Job fn) {
    return observe_focus([id, job = std::make_shared<Job>(std::move(fn))](Id, Id current) {
      if (current == id)
        (*job)();
    });
  }
  auto on_focus_out(Id id, Job fn) {
    return observe_focus([id, job = std::make_shared<Job>(std::move(fn))](Id previous, Id) {
      if (previous == id)
        (*job)();
    });
  }
  void disable_focus(bool value = true) {
    focusDisabled = value;
    if (value)
      blur();
  }
  void blur() {
    auto previous = std::exchange(focus, 0);
    announce_focus(previous);
  }
  bool is_focused(const FocusHandle& h) const {
    auto it = focusTokens.find(h.id);
    return it != focusTokens.end() && it->second == h.lifetime.lock() && focus == h.id;
  }
  bool contains_focused(const FocusHandle& h) const {
    auto it = focusTokens.find(h.id);
    return it != focusTokens.end() && it->second == h.lifetime.lock() && focus &&
           (focus == h.id || scene.ancestor(h.id, focus));
  }
  std::vector<std::string> context_stack() const { return context_stack_for(focus); }
  std::vector<std::string> context_stack_for(Id target) const {
    std::vector<std::string> result;
    size_t depth = 0;
    for (Id id = target; id;) {
      if (++depth > scene.nodes.size())
        throw std::logic_error("cyclic focus path");
      auto node = detail::find_control(scene.nodes, id);
      if (node == scene.nodes.end())
        break;
      if (!node->keyContext.empty())
        result.push_back(node->keyContext);
      id = node->parent;
      if (id == target)
        throw std::logic_error("cyclic focus path");
    }
    std::reverse(result.begin(), result.end());
    return result;
  }
  Point element_offset() const { return offset; }
  template <class F>
  auto with_absolute_element_offset(Point value, F&& fn) {
    auto old = std::exchange(offset, value);
    detail::ScopeExit restore{[&] {
      offset = old;
    }};
    return std::invoke(std::forward<F>(fn), *this);
  }
  template <class F>
  auto with_element_offset(Point delta, F&& fn) {
    return with_absolute_element_offset({offset.x + delta.x, offset.y + delta.y}, std::forward<F>(fn));
  }
  const LabelStyle& text_style() const { return label; }
  float line_height() const { return label.lineHeight.value_or(remSize); }
  template <class F>
  auto with_text_style(LabelStyle style, F&& fn) {
    auto old = std::exchange(label, std::move(style));
    detail::ScopeExit restore{[&] {
      label = old;
    }};
    return std::invoke(std::forward<F>(fn), *this);
  }
  template <class F>
  auto with_content_mask(Rect mask, F&& fn) {
    auto old = clip;
    clip = old ? old->intersect(mask) : mask;
    detail::ScopeExit restore{[&] {
      clip = old;
    }};
    return std::invoke(std::forward<F>(fn), *this);
  }
  std::optional<Rect> content_mask() const { return clip; }
  template <class F>
  void paint_layer(Scene& target, Rect mask, F fn) {
    auto old = target;
    try {
      target.push_layer();
      with_content_mask(mask, [&](Window& w) {
        std::invoke(fn, w, target);
      });
      target.pop_layer();
    } catch (...) {
      target = std::move(old);
      throw;
    }
  }
  void paint_emoji(Scene& target, Id key, Rect rect, Bitmap bitmap) const {
    paint_image(target, key, rect, std::move(bitmap));
  }
  void paint_svg(Scene& target, Id key, Rect rect, Bitmap bitmap) const {
    paint_image(target, key, rect, std::move(bitmap));
  }
  void paint_path(Scene& target, Id key, Rect rect, Bitmap bitmap) const {
    paint_image(target, key, rect, std::move(bitmap));
  }
  size_t painted_quads() const { return scene.primitive_counts().quads; }
  size_t painted_underlines() const { return scene.primitive_counts().underlines; }
  void paint_image(Scene& target, Id key, Rect rect, Bitmap bitmap) const {
    if (!bitmap)
      throw std::invalid_argument("missing image");
    Element image{key, rect, "", Role::label};
    image.radius = image.fillOpacity = 0;
    image.image = std::move(bitmap);
    paint_quad(target, std::move(image));
  }
  void paint_glyph(Scene& target, Id key, Rect rect, std::string glyph, TextRun font, uint32_t color) const {
    Element labelItem{key, rect, std::move(glyph), Role::label};
    labelItem.fillOpacity = 0;
    labelItem.foreground = color;
    font.first = 0;
    font.last = labelItem.text.size();
    labelItem.runs.push_back(std::move(font));
    paint_quad(target, std::move(labelItem));
  }
  void paint_inset_shadows(Scene& target, Id key, Rect box, float radius, std::vector<BoxShadow> shadows) const {
    for (auto& layer : shadows)
      layer.inset();
    paint_drop_shadows(target, key, box, radius, std::move(shadows));
  }
  void paint_drop_shadows(Scene& target, Id key, Rect rect, float radius, std::vector<BoxShadow> shadows) const {
    Element item{key, rect, "", Role::label};
    item.radius = radius;
    item.fillOpacity = 0;
    item.shadows = std::move(shadows);
    paint_quad(target, std::move(item));
  }
  Rect underline_bounds(Point origin, float length, float thickness) const {
    return {origin.x, pixel_snap(origin.y), length, std::max(thickness, 1.f / dpiScale)};
  }
  void paint_underline(Scene& target, Id key, Rect line, uint32_t rgb) const {
    if (line.is_empty())
      return;
    Element item{key, line, "", Role::label};
    item.radius = 0;
    item.color = rgb;
    paint_quad(target, std::move(item));
  }
  void paint_strikethrough(Scene& target, Id key, Rect line, uint32_t rgb) const {
    paint_underline(target, key, line, rgb);
  }
  void paint_underline_with_exclusions(
      Scene& target, Rect line, uint32_t color, std::span<const Rect> gaps, std::function<Id()> allocate) const {
    std::vector<Rect> cuts;
    for (auto gap : gaps)
      if (gap.intersects(line))
        cuts.push_back(gap.intersect(line));
    std::sort(cuts.begin(), cuts.end(), [](auto a, auto b) {
      return a.x < b.x;
    });
    float start = line.x;
    auto emit = [&](float end) {
      if (start < end)
        paint_underline(target, allocate(), {start, line.y, end - start, line.h}, color);
    };
    for (auto cut : cuts) {
      emit(cut.x);
      start = std::max(start, cut.right());
    }
    emit(line.right());
  }
  void paint_quad(Scene& output, Element item) const {
    if (!currentTabGroup.empty())
      item.tabGroup.insert(item.tabGroup.begin(), currentTabGroup.begin(), currentTabGroup.end());
    item.bounds.x += offset.x;
    item.bounds.y += offset.y;
    if (clip)
      item.clip = item.clip ? item.clip->intersect(*clip) : *clip;
    if (item.labelStyle == LabelStyle{})
      item.labelStyle = label;
    output.add(std::move(item));
  }
  void set_scale_factor(float value) {
    if (!(value > 0 && std::isfinite(value)))
      throw std::invalid_argument("scale factor");
    dpiScale = value;
  }
  float scale_factor() const { return dpiScale; }
  double pixel_snap_f64(double n) const {
    double integer = 0;
    double fraction = std::modf(n * dpiScale, &integer);
    if (std::abs(fraction) > .5)
      integer += std::copysign(1., fraction);
    return integer / dpiScale;
  }
  float pixel_snap(float n) const {
    float integer = 0;
    float fraction = std::modf(n * dpiScale, &integer);
    if (std::abs(fraction) > .5f)
      integer += std::copysign(1.f, fraction);
    return integer / dpiScale;
  }
  Point pixel_snap_point(Point p) const {
    return p.map([&](float v) {
      return pixel_snap(v);
    });
  }
  Rect pixel_snap_bounds(Rect box) const {
    return box.map([&](float v) {
      return pixel_snap(v);
    });
  }
  bool is_a11y_active() const { return accessibilityActive; }
  bool is_a11y_enabled() const { return accessibilityEnabled; }
  void enable_accessibility(bool enabled) {
    accessibilityEnabled = enabled;
    if (!enabled)
      accessibilityActive = false;
  }
  void set_a11y_active(bool active) { accessibilityActive = active && accessibilityEnabled; }
  bool on_a11y_action(Id target, AccessibleAction action, double value) {
    if (!accessibilityEnabled)
      return false;
    auto node = detail::find_control(scene.nodes, target);
    if (node != scene.nodes.end() && !node->ariaDisabled && node->visible) {
      auto fn = node->onAccessibility;
      return fn && fn(action, value);
    }
    return false;
  }
  std::string debug_a11y_tree_json() const;
  void toggle_inspector() {
    inspector = !inspector;
    picking = inspector;
    inspected = 0;
  }
  bool is_inspector_picking() const { return picking; }
  Id active_element_id() const { return inspected; }
  void start_picking() { inspector = picking = true; }
  template <class F>
  auto with_inspector_state(F&& fn) const {
    return std::invoke(std::forward<F>(fn), inspector, picking, inspected);
  }
  bool is_hovered(Id id) const { return id && hover == id; }
  bool is_hovered_at(Id id, Point p) const { return id && scene.hit(p.x, p.y) == id; }
  bool should_handle_scroll(Id id, Point cursorPosition) const {
    auto hit = scene.hit(cursorPosition.x, cursorPosition.y);
    return id && (hit == id || scene.ancestor(id, hit));
  }
  void set_touch_prediction_enabled(bool enabled) { predictTouch = enabled; }
  bool touch_prediction_enabled() const { return predictTouch; }
  void set_view_id(Id value) { viewId = value; }
  Id current_view() const { return viewId; }
  const auto& global_id() const { return elementPath; }
  template <class F>
  auto with_id(Id value, F&& fn) {
    elementPath.push_back(value);
    detail::ScopeExit restore{[&] {
      elementPath.pop_back();
    }};
    return std::invoke(std::forward<F>(fn), *this);
  }
  template <class F>
  auto with_global_id(std::vector<Id> value, F&& fn) {
    auto old = std::exchange(elementPath, std::move(value));
    detail::ScopeExit restore{[&] {
      elementPath = std::move(old);
    }};
    return std::invoke(std::forward<F>(fn), *this);
  }
  template <class F>
  auto with_element_namespace(Id part, F&& fn) {
    return with_id(part, std::forward<F>(fn));
  }
  template <class T, class F>
  T& use_keyed_state(Id key, F init) {
    auto parts = elementPath;
    parts.insert(parts.begin(), viewId);
    parts.push_back(key);
    usedState.insert(parts);
    auto it = scoped.find(parts);
    if (it == scoped.end())
      it = scoped.emplace(std::move(parts), std::any(std::invoke(init))).first;
    return std::any_cast<T&>(it->second);
  }
  template <class T, class F>
  Entity<T> use_keyed_state(Id key, App& app, F init) {
    return use_keyed_state<Entity<T>>(key, [&] {
      return Entity<T>(app, std::invoke(init));
    });
  }
  template <class T, class F>
  T& use_state(F init, std::source_location source = std::source_location::current()) {
    auto key = std::hash<std::string_view>{}(source.file_name()) ^ (Id(source.line()) << 32) ^ source.column();
    return use_keyed_state<T>(key, std::move(init));
  }
  void set_viewport(Rect value) { viewport = value; }
  bool bounds_changed(Rect next) {
    auto changed = viewport != next;
    if (changed)
      set_viewport(next);
    return changed;
  }
  Rect fully_visible_bounds() const { return clip ? viewport.intersect(*clip) : viewport; }
  bool set_focus_handle(const FocusHandle& h) { return request_focus(h); }
  std::optional<std::string> last_a11y_tree_update() const {
    if (!is_a11y_active())
      return {};
    return debug_a11y_tree_json();
  }
  enum class InputChange { text, selection, coordinates };
  using InputObserver = std::function<void(InputChange)>;
  std::vector<std::weak_ptr<InputObserver>> inputObservers;
  auto observe_text_input(InputObserver callback) {
    auto token = std::make_shared<InputObserver>(std::move(callback));
    inputObservers.push_back(token);
    return token;
  }
  void notify_input(InputChange change) {
    std::erase_if(inputObservers, [](auto& token) {
      return token.expired();
    });
    auto listenersCopy = inputObservers;
    for (auto& weak : listenersCopy)
      if (auto observer = weak.lock())
        (*observer)(change);
  }
  void invalidate_character_coordinates() { notify_input(InputChange::coordinates); }
  void notify_text_input_changed() { notify_input(InputChange::text); }
  void notify_text_selection_changed() { notify_input(InputChange::selection); }
  void set_modifiers(bool ctrl, bool shift, bool alt) {
    Event e{Kind::modifiers_changed};
    e.control = ctrl;
    e.shift = shift;
    e.alt = alt;
    dispatch(e);
  }
  template <class F>
  void defer(App& app, F fn) {
    app.defer(std::move(fn));
  }
  template <class F>
  auto listener_for(Id key, Kind kind, Phase phase, F fn) {
    return listen(key, kind, phase, std::move(fn));
  }
  using EventListener = std::function<bool(const Event&, Phase)>;
  auto on_key_event(EventListener fn) { return keyEvents.subscribe(std::move(fn)); }
  auto on_mouse_event(EventListener fn) { return mouseEvents.subscribe(std::move(fn)); }
  auto on_modifiers_changed(EventListener fn) { return modifierEvents.subscribe(std::move(fn)); }
  bool handle_input(const Event& input) { return dispatch(input) != 0 || propagation_stopped(); }
  void insert_hitbox(Scene& output, Id id, Rect box, Id parent = 0) const {
    Element item{id, box, "", Role::button};
    item.parent = parent;
    item.fillOpacity = 0;
    item.tabStop = false;
    item.focusable = false;
    paint_quad(output, std::move(item));
  }
  void insert_window_control_hitbox(Scene& output, Id key, Rect box, WindowControl area) const {
    insert_hitbox(output, key, box);
    output.nodes.back().control = area;
  }
  void insert_inspector_hitbox(Scene& output, Id key, Rect box, std::string name) const {
    insert_hitbox(output, key, box);
    output.nodes.back().debugSelector = std::move(name);
  }
  void set_tooltip(Id key, std::string labelText) {
    if (auto node = detail::find_control(scene.nodes, key); node != scene.nodes.end()) {
      node->help = std::move(labelText);
      return;
    }
    throw std::out_of_range("unknown tooltip owner");
  }
  void set_key_context(Id key, std::string context) {
    if (auto node = detail::find_control(scene.nodes, key); node != scene.nodes.end()) {
      node->keyContext = std::move(context);
      return;
    }
    throw std::out_of_range("unknown context owner");
  }
  Size viewport_size() const { return {viewport.w, viewport.h}; }
  Rect visual_viewport_bounds() const { return viewport; }
  std::optional<FocusHandle> focused() {
    if (!focus)
      return {};
    return handle(focus);
  }
  void request_autoscroll(Rect bounds) { autoscroll = bounds; }
  std::optional<Rect> take_autoscroll() { return std::exchange(autoscroll, {}); }
  void capture_pointer(Id id, unsigned pointer, Pointer type = Pointer::mouse) {
    if (!handle(id).valid())
      throw std::invalid_argument("invalid capture");
    captured = pointer;
    pressed = id;
    device = type;
  }
  void release_pointer() {
    pressed = 0;
    captured = 0;
  }
  Id captured_hitbox() const { return pressed; }
  void capture_long_press(Id id) { longPress = handle(id); }
  bool has_long_press_capture() const { return longPress && longPress->valid(); }
  void release_long_press() { longPress.reset(); }
  bool last_input_was_touch() const { return lastTouch; }
  bool last_input_was_keyboard() const { return lastKeyboard; }
  const Scene& rendered_scene() const { return scene; }
  float rem_size() const { return remSize; }
  void set_rem_size(float value) {
    if (!(std::isfinite(value) && value > 0))
      throw std::invalid_argument("rem size");
    remSize = value;
  }
  template <class F>
  auto with_rem_size(float value, F&& fn) {
    float previous = remSize;
    set_rem_size(value);
    detail::ScopeExit restore{[&] {
      remSize = previous;
    }};
    return std::invoke(std::forward<F>(fn), *this);
  }
  template <class T, class F>
  auto with_element_state(Id id, F&& fn) {
    return std::invoke(std::forward<F>(fn), std::as_const(state<T>(id)));
  }
  template <class T, class F>
  auto with_element_state_mut(Id id, F&& fn) {
    return std::invoke(std::forward<F>(fn), state<T>(id));
  }
  template <class T, class F>
  auto with_optional_element_state(Id id, F&& fn) const {
    auto i = retained.find(id);
    return std::invoke(std::forward<F>(fn), i == retained.end() ? nullptr : std::any_cast<T>(&i->second));
  }
  Id focus_next() {
    dispatch({Kind::next});
    return focus;
  }
  Id focus_prev() {
    dispatch({Kind::previous});
    return focus;
  }
  Id dispatch_mouse_move(Point p) { return dispatch({Kind::move, p.x, p.y}); }
  void prevent_default() { prevented = true; }
  void stop_propagation() { stopped = true; }
  void propagate() { stopped = false; }
  bool propagation_stopped() const { return stopped; }
  std::vector<Id> available_actions(Id target = 0) const;
  bool is_action_available(Id action, Id target = 0) const {
    auto ids = available_actions(target);
    return std::find(ids.begin(), ids.end(), action) != ids.end();
  }
  bool dispatch_action(Id action, Id target = 0);
  bool default_prevented() const { return prevented; }
  Id route(const Event&, const Listener&);
  void commit(Scene s);
  Id dispatch(const Event&);

 private:
  std::vector<std::weak_ptr<FocusObserver>> focusObservers;
  bool focusDisabled = false;
  void announce_focus(Id previous);
  bool accessibilityActive = false, accessibilityEnabled = true, predictTouch = false;
  bool inspector = false, picking = false;
  Id inspected = 0, viewId = 0;
  std::vector<Id> elementPath;
  std::map<std::vector<Id>, std::any> scoped;
  std::set<std::vector<Id>> usedState;
  float dpiScale = 1;
  Rect viewport{};
  std::optional<Rect> autoscroll;
  std::optional<FocusHandle> longPress;
  LabelStyle label{};
  Point offset{};
  std::optional<Rect> clip;
  bool sceneEvents = false;
  uint64_t sceneVersion = 0;
  bool lastTouch = false, lastKeyboard = false;
  float remSize = uiDefaults::fontSize;
  unsigned dispatchDepth = 0;
  bool prevented = false, stopped = false;
  std::vector<Element::ActionRoute> action_path(Id target) const;
  detail::CallbackList<bool(const Event&, Phase)> keyEvents, mouseEvents, modifierEvents;
  std::vector<std::weak_ptr<ListenerEntry>> listeners;
  Id route_event(const Event&, const Listener&);
};
inline bool FocusHandle::dispatch_action(Id action, Window& w) const {
  return is_rendered(w) && w.dispatch_action(action, id);
}
inline std::optional<int> FocusHandle::tab_index(const Window& w) const {
  if (is_rendered(w))
    if (auto node = detail::find_control(w.scene.nodes, id); node != w.scene.nodes.end())
      return node->tabIndex;
  return {};
}
inline bool FocusHandle::tab_stop(const Window& w) const {
  if (is_rendered(w))
    if (auto node = detail::find_control(w.scene.nodes, id); node != w.scene.nodes.end())
      return node->tabStop;
  return false;
}
inline bool FocusHandle::is_rendered(const Window& w) const {
  auto it = w.focusTokens.find(id);
  return valid() && it != w.focusTokens.end() && it->second == lifetime.lock();
}
inline bool FocusHandle::is_focused(const Window& w) const {
  return w.is_focused(*this);
}
inline bool FocusHandle::focus(Window& w) const {
  return w.request_focus(*this);
}
inline bool FocusHandle::contains_focused(const Window& w) const {
  return w.contains_focused(*this);
}
inline bool FocusHandle::contains(const FocusHandle& other, const Window& w) const {
  return is_rendered(w) && other.is_rendered(w) && (id == other.id || w.scene.ancestor(id, other.id));
}
inline bool FocusHandle::within_focused(const Window& w) const {
  return is_rendered(w) && w.focus && (w.focus == id || w.scene.ancestor(w.focus, id));
}
struct Renderer {
  Renderer() = default;

 protected:
  Renderer(const Renderer&) = default;
  Renderer& operator=(const Renderer&) = default;
  Renderer(Renderer&&) = default;
  Renderer& operator=(Renderer&&) = default;

 public:
  virtual ~Renderer() = default;
  // Release reconstructible resources without touching the published scene.
  virtual void trim() {}
  virtual void draw(const Scene&, float scale) = 0;
};
struct Recorder : Renderer {
  Scene last;
  float scale = 1;
  void draw(const Scene& scene, float dpi) override {
    last = scene;
    scale = dpi;
  }
};
enum class WindowKind { normal, floating, panel };

struct WindowOptions {
  std::optional<std::pair<int, int>> origin = {};
  bool decorated = true, resizable = true;
  int minimumWidth = 0, minimumHeight = 0, dragHeight = 0;
  WindowKind kind = WindowKind::normal;
};
struct Desktop {
  Rect bounds, work;
  std::string name;
  bool primary = false;
  uintptr_t id = 0;
  std::string deviceId = {};
  unsigned refreshHz = 0;
  std::string uuid = {};
};
inline Rect maximized_bounds(std::span<const Desktop> displays, std::optional<uintptr_t> id = {}) {
  const Desktop* primary = nullptr;
  for (const auto& d : displays) {
    if (id && d.id == *id)
      return d.bounds;
    if (d.primary)
      primary = &d;
  }
  return primary ? primary->bounds : Rect{0, 0, 1024, 768};
}
#ifdef GPUI_HAS_WINDOWS
std::vector<Desktop> windows_displays();
std::vector<std::string> windows_fonts();
std::string windows_app_path();
#endif
class DesktopWindow;
enum class WindowChange {
  activated,
  deactivated,
  shown,
  hidden,
  moved,
  resized,
  display,
  appearance,
  power,
  keyboard,
  low_memory,
  suspend,
  resume,
  hover,
  leave,
  textScale,
  scale,
  imeCandidates
};
struct MenuItem {
  unsigned id;
  std::string title;
  bool enabled = true, checked = false;
  std::vector<MenuItem> children = {};
  static MenuItem os_action(std::string label, unsigned command) { return action(std::move(label), command); }
  static MenuItem os_submenu(std::string label, std::vector<MenuItem> items) {
    return submenu(std::move(label), std::move(items));
  }
  static MenuItem separator() { return {0, {}}; }
  static MenuItem action(std::string label, unsigned command) {
    if (label.empty() || !command)
      throw std::invalid_argument("invalid menu action");
    return {command, std::move(label)};
  }
  static MenuItem submenu(std::string label, std::vector<MenuItem> items) {
    if (label.empty() || items.empty())
      throw std::invalid_argument("empty submenu");
    return {0, std::move(label), true, false, std::move(items)};
  }
  MenuItem& set_checked(bool value) {
    checked = value;
    return *this;
  }
  MenuItem& disabled(bool value = true) {
    enabled = !value;
    return *this;
  }
  bool is_checked() const { return checked; }
  bool is_disabled() const { return !enabled; }
  MenuItem owned() const { return *this; }
};
enum class FrameSource { paint, application, animation, resize, worker };
struct FrameRequest {
  FrameSource source = FrameSource::paint;
  bool force = false;
};
struct DrawOutcome {
  FrameRequest request;
  unsigned attempts = 0;
  bool software = false;
};
struct View {
  View() = default;

 protected:
  View(const View&) = default;
  View& operator=(const View&) = default;
  View(View&&) = default;
  View& operator=(View&&) = default;

 public:
  virtual void accessibility_bounds(Rect) {}
  virtual void accessibility_active(bool) {}
  virtual bool accessibility_action(Id, AccessibleAction, double) { return false; }
  virtual void back_gesture(GesturePhase, bool /*forward*/) {}
  virtual void prepare_frame(FrameRequest) {}
  virtual void drawn(DrawOutcome) {}
  virtual void open_urls(std::vector<std::string>) {}
  virtual void reopened() {}
  virtual void opened(DesktopWindow&) {}
  using ControlHitTest = std::function<std::optional<WindowControl>(Point)>;
  void on_hit_test_window_control(ControlHitTest callback) { controlHitTest = std::move(callback); }
  virtual WindowControl hit_control(float x, float y) const {
    auto callback = controlHitTest;
    return callback ? callback({x, y}).value_or(WindowControl::client) : WindowControl::client;
  }

 private:
  ControlHitTest controlHitTest;

 public:
  virtual void frame_requested(Tick) {}
  virtual void display_changed(uintptr_t) {}
  virtual void changed(WindowChange) {}
  virtual std::vector<MenuItem> menu() const { return {}; }
  virtual void menu_opening() {}
  virtual bool menu_enabled(unsigned) const { return true; }
  virtual void menu_selected(unsigned id) { event({Kind::menu_action, 0, 0, {}, Pointer::mouse, 0, 0, id}, 0); }
  // Set a new value to replace the window's shell notification. Clear to
  // dismiss.
  virtual std::string notification() const { return {}; }
  virtual WindowOptions options() const { return {}; }
  virtual bool animating() const { return false; }
  virtual void tick(Tick) {}
  virtual bool intercept_key(const Event&) { return false; }
  virtual bool key(unsigned, bool, bool, bool, Tick) { return false; }
  virtual bool accepts_files() const { return false; }
  virtual void files_received(std::vector<std::string>) {}
  virtual std::string title() const { return "GPUI"; }
  virtual std::pair<int, int> initial_size() const { return {uiDefaults::defaultWidth, uiDefaults::defaultHeight}; }
  virtual ~View() = default;
  virtual Scene render(float w, float h, Id focus) = 0;
  virtual void event(const Event&, Id) = 0;
  virtual bool on_route(Id, Phase, const Event&) { return false; }
  virtual void closed() {}
  virtual bool should_close() { return true; }
};
struct ManagedView : View {
  std::function<void()> onDismiss = {};
  bool dismissed() const { return done; }
  void dismiss() {
    if (std::exchange(done, true))
      return;
    auto callback = std::move(onDismiss);
    if (callback)
      callback();
  }
  void closed() override { dismiss(); }

 private:
  bool done = false;
};
struct EmptyView : View {
  Scene render(float, float, Id) override { return {}; }
  void event(const Event&, Id) override {}
};
struct Component : View {
  using Render = std::function<Scene(float, float, Id)>;
  using EventHandler = std::function<void(const Event&, Id)>;
  Render build;
  EventHandler handle;
  explicit Component(Render fn, EventHandler listener = {}) : build(std::move(fn)), handle(std::move(listener)) {}
  Scene render(float w, float h, Id focus) override { return build(w, h, focus); }
  void event(const Event& e, Id key) override {
    if (handle)
      handle(e, key);
  }
};
struct ElementTree {
  Element root;
  std::vector<ElementTree> children = {};
  void paint(Scene& target, Id parent = 0) const {
    // Keep one Element copy on the stack even for deeply nested components.
    const auto* node = this;
    std::vector<std::pair<const ElementTree*, Id>> pending;
    for (;;) {
      auto copy = node->root;
      copy.parent = parent;
      target.add(std::move(copy));
      if (!node->children.empty()) {
        if (node->root.role != Role::label)
          parent = node->root.id;
        for (size_t i = node->children.size(); i > 1; --i)
          pending.emplace_back(&node->children[i - 1], parent);
        node = &node->children.front();
      } else {
        if (pending.empty())
          break;
        node = pending.back().first;
        parent = pending.back().second;
        pending.pop_back();
      }
    }
  }
};
class RenderOnce {
  std::function<ElementTree()> build;

 public:
  explicit RenderOnce(std::function<ElementTree()> fn) : build(std::move(fn)) {}
  RenderOnce(const RenderOnce&) = delete;
  RenderOnce(RenderOnce&&) = default;
  RenderOnce& operator=(RenderOnce&&) = delete;
  RenderOnce& operator=(const RenderOnce&) = delete;
  ~RenderOnce() = default;
  ElementTree render() {
    if (!build)
      throw std::logic_error("component already consumed");
    return std::exchange(build, {})();
  }
};
// Row edges from zero to the full height. Resizing a row moves every later edge.
// That move is kept as one shared shift, applied only when the resized position
// changes, so measuring neighbouring rows does not walk the whole list.
class RowOffsets {
  std::vector<double> edges{0};
  size_t split = 1;
  double shift = 0;
  // Allocate block corrections only after a distant resize.
  static constexpr size_t blockSize = 256;
  std::vector<double> corrections;
  double edge_at(size_t i) const { return corrections.empty() ? edges[i] : edges[i] + corrections[i / blockSize]; }

 public:
  float operator[](size_t i) const { return float(edge_at(i) + (i < split ? 0 : shift)); }
  float back() const { return (*this)[edges.size() - 1]; }
  size_t size() const { return edges.size(); }
  bool empty() const { return edges.empty(); }
  void reserve(size_t count) { edges.reserve(count); }
  void append(float height) {
    if (!corrections.empty() && edges.size() / blockSize == corrections.size()) {
      const double last = corrections.back();
      corrections.push_back(last);
    }
    edges.push_back(edges.back() + height);
  }
  void resize_row(size_t row, float height);
  // The number of edges at or before y, and strictly before y.
  size_t through(float y) const;
  size_t before(float y) const;
};
struct Rows {
  RowOffsets offsets;
  void append(float height);
  size_t first(float y) const;
};
struct VirtualList {
  enum class Align { nearest, start, center, end };
  Rows rows;
  std::vector<Id> keys;
  float scroll = 0;
  void replace(std::vector<Id> ids, const std::function<float(Id)>& height);
  void constrain(float viewport);
  void remeasure(size_t index, float height, float viewport, bool followEnd = false);
  std::pair<size_t, size_t> overscan(float viewport, size_t extra) const;
  void reveal(size_t index, float viewport);
  void seek(size_t index, float viewport, Align);
  std::optional<std::pair<Id, float>> anchor() const;
  bool restore(Id key, float within, float viewport);
  std::pair<size_t, size_t> visible(float viewport) const;
};
// Uniform rows need neither a per-row allocation nor a large float origin.
class UniformRows {
  size_t count;
  double stride, extent, offset = 0;
  bool inverted = false;

 public:
  UniformRows() : UniformRows(0, 1, 0) {}
  UniformRows(size_t n, double height, double viewport) : count(n), stride(height), extent(viewport) {
    if (!(height > 0 && viewport >= 0 && std::isfinite(height) && std::isfinite(viewport) &&
          std::isfinite(height * double(n))))
      throw std::invalid_argument("row metrics");
  }
  void resize(size_t n, double height, double viewport) {
    UniformRows next(n, height, viewport);
    next.set(position());
    next.inverted = inverted;
    next.pending = pending;
    *this = next;
  }
  UniformRows& y_flipped(bool value = true) {
    inverted = value;
    return *this;
  }
  bool is_flipped() const { return inverted; }
  double maximum() const { return std::max(0., double(count) * stride - extent); }
  double position() const { return offset; }
  bool at_end() const { return offset == maximum(); }
  bool is_scrollable() const { return maximum() > 0; }
  std::optional<bool> is_scrolled_to_end() const {
    if (!is_scrollable())
      return {};
    return at_end();
  }
  size_t logical_scroll_top_index() const {
    if (pending)
      return pending->index;
    if (!count)
      return 0;
    return offset / stride >= double(count) ? count - 1 : static_cast<size_t>(offset / stride);
  }
  void scroll_to_bottom() { scroll_to_item(SIZE_MAX, VirtualList::Align::end); }
  void scroll_to_item(size_t index, VirtualList::Align align = VirtualList::Align::nearest) {
    scroll_to_item_with_offset(index, align, 0);
  }
  void scroll_to_item_strict(size_t index, VirtualList::Align align) {
    scroll_to_item_strict_with_offset(index, align, 0);
  }
  void scroll_to_item_with_offset(size_t index, VirtualList::Align align, size_t rows) {
    pending = Request{index, align, rows, false};
  }
  void scroll_to_item_strict_with_offset(size_t index, VirtualList::Align align, size_t rows) {
    pending = Request{index, align, rows, true};
  }
  void apply_pending_scroll();
  void set(double px) {
    if (!std::isfinite(px))
      throw std::invalid_argument("offset");
    offset = std::clamp(px, 0., maximum());
  }
  void scroll_by(double px) { set(offset + px); }
  void seek(size_t i, VirtualList::Align align = VirtualList::Align::nearest, size_t reserve = 0);
  std::vector<std::pair<size_t, float>> visible() const;

 private:
  struct Request {
    size_t index;
    VirtualList::Align align;
    size_t rows;
    bool strict;
  };
  std::optional<Request> pending;
};
struct ListViewport {
  struct Item {
    Id key = 0;
    size_t index = 0;
    Rect bounds;
  };
  struct Change {
    size_t first, last;
    float horizontal, vertical;
    bool atTail;
  };
  struct Prepaint {
    Rect viewport;
    std::vector<Item> items;
    float offsetX, offsetY;
    void decorate(Scene& scene, const std::function<void(Scene&, const Item&)>& draw) const {
      for (auto& item : items)
        if (item.bounds.y < viewport.y + viewport.h && item.bounds.y + item.bounds.h > viewport.y)
          draw(scene, item);
    }
  };
  Prepaint prepaint(Rect viewport, const std::function<Rect(Id, float)>& measure = {}, size_t overscan = 0);
  VirtualList list;
  float horizontal = 0;
  bool followTail = false, bottom = false, overflowX = false, inferHeight = false;
  std::optional<std::pair<Id, VirtualList::Align>> pending = {};
  struct Reveal {
    Id key = 0;
    float top, bottom;
  };
  std::optional<Reveal> revealChild;
  void reveal_child(Id key, float top, float end) {
    if (!(top >= 0 && end >= top && std::isfinite(end)))
      throw std::invalid_argument("child bounds");
    pending = {{key, VirtualList::Align::nearest}};
    pendingOffset = 0;
    pendingStrict = false;
    revealChild = Reveal{key, top, end};
  }
  std::function<void(Change)> onScroll = {};
  void reset(std::vector<Id>, float estimate, float viewport);
  void uniform(size_t count, float height, float viewport);
  void scroll_to(float offset, float viewport);
  void scroll_by(float delta, float viewport) { scroll_to(list.scroll + delta, viewport); }
  void follow_end(float viewport) {
    followTail = true;
    scroll_to(list.rows.offsets.back(), viewport);
  }
  bool following() const { return followTail && !paused && !draggingScrollbar; }
  void pause_following() { paused = true; }
  size_t item_count() const { return list.keys.size(); }
  float max_offset_for_scrollbar() const { return std::max(0.f, list.rows.offsets.back() - std::max(0.f, lastHeight)); }
  bool is_scrolled_to_end() const { return list.scroll >= max_offset_for_scrollbar(); }
  float scroll_px_offset_for_scrollbar() const { return list.scroll; }
  void set_offset_from_scrollbar(float value) {
    if (lastHeight < 0)
      throw std::logic_error("list has no viewport");
    scroll_to(value, lastHeight);
  }
  void scrollbar_drag_started() {
    draggingScrollbar = true;
    paused = true;
  }
  void scrollbar_drag_ended() {
    draggingScrollbar = false;
    paused = followTail && !is_scrolled_to_end();
  }
  bool is_scrollbar_dragging() const { return draggingScrollbar; }
  void set_follow_mode(bool on) {
    followTail = on;
    paused = draggingScrollbar;
  }
  void set_scroll_handler(std::function<void(Change)> handler) { onScroll = std::move(handler); }
  Rect viewport_bounds() const { return lastViewport; }
  std::optional<Rect> bounds_for_item(size_t index) const {
    if (index >= item_count() || lastHeight < 0)
      return {};
    auto& offsets = list.rows.offsets;
    float leading = bottom ? std::max(0.f, lastHeight - offsets.back()) : 0.f;
    auto it = widths.find(list.keys[index]);
    return Rect{lastViewport.x - horizontal,
                lastViewport.y + leading + offsets[index] - list.scroll,
                it == widths.end() ? lastViewport.w : std::max(lastViewport.w, it->second),
                offsets[index + 1] - offsets[index]};
  }
  using Anchor = std::pair<Id, float>;
  std::optional<Anchor> logical_scroll_top() const { return list.anchor(); }
  bool restore_anchor(Anchor anchor) {
    if (lastHeight < 0)
      throw std::logic_error("list has no viewport");
    return list.restore(anchor.first, anchor.second, lastHeight);
  }
  std::optional<size_t> top_item() const {
    if (lastHeight <= 0)
      return {};
    auto [first, last] = list.visible(lastHeight);
    if (first >= last)
      return {};
    return first;
  }
  std::optional<size_t> bottom_item() const {
    if (lastHeight <= 0)
      return {};
    auto [first, last] = list.visible(lastHeight);
    if (first >= last)
      return {};
    return last - 1;
  }
  std::optional<Anchor> logical_scroll_bottom() const {
    auto i = bottom_item();
    if (!i)
      return {};
    return Anchor{list.keys[*i], list.rows.offsets[*i + 1] - list.scroll - lastHeight};
  }
  Point offset() const { return {horizontal, list.scroll}; }
  Point max_offset() const {
    float x = overflowX ? std::max(0.f, measured_width() - lastViewport.w) : 0.f;
    return {x, max_offset_for_scrollbar()};
  }
  void set_offset(Point value) {
    if (lastHeight < 0 || !std::isfinite(value.x) || !std::isfinite(value.y))
      throw std::invalid_argument("list offset");
    horizontal = std::clamp(value.x, 0.f, max_offset().x);
    scroll_to(value.y, lastHeight);
  }
  bool is_scrollable() const { return max_offset_for_scrollbar() > 0; }
  void scroll_to_bottom() {
    if (lastHeight < 0)
      throw std::logic_error("list has no viewport");
    scroll_to(max_offset_for_scrollbar(), lastHeight);
  }
  void scroll_to_item(size_t index,
                      VirtualList::Align alignment = VirtualList::Align::nearest,
                      float displacement = 0,
                      bool strict = false) {
    if (index >= item_count() || !std::isfinite(displacement))
      throw std::out_of_range("list item");
    pending = {{list.keys[index], alignment}};
    pendingOffset = displacement;
    pendingStrict = strict;
    revealChild.reset();
  }
  size_t children_count() const { return item_count(); }
  bool is_following_tail() const { return following(); }
  void pause_following_tail() { pause_following(); }
  void scroll_to_end() { scroll_to_bottom(); }
  void scroll_to_reveal_item(size_t index) { scroll_to_item(index); }
  void reset_with_uniform_height(size_t count, float height, float viewport) { uniform(count, height, viewport); }
  std::optional<bool> item_is_above_viewport(size_t index) const {
    if (auto b = bounds_for_item(index))
      return b->bottom() <= lastViewport.top();
    return {};
  }
  std::optional<bool> item_is_below_viewport(size_t index) const {
    if (auto b = bounds_for_item(index))
      return b->top() >= lastViewport.bottom();
    return {};
  }
  void scroll_to_top_of_item(size_t index) { scroll_to_item(index, VirtualList::Align::start); }
  void scroll_to_item_strict(size_t index, VirtualList::Align align) { scroll_to_item(index, align, 0, true); }
  void scroll_to_item_with_offset(size_t index, VirtualList::Align align, float pixels) {
    scroll_to_item(index, align, pixels);
  }
  void scroll_to_item_strict_with_offset(size_t index, VirtualList::Align align, float pixels) {
    scroll_to_item(index, align, pixels, true);
  }
  // Keep measured bounds and the visible anchor when estimates change.
  std::optional<float> itemHeightHint;
  ListViewport& with_uniform_item_height(float height) {
    if (!(height > 0 && std::isfinite(height)))
      throw std::invalid_argument("row height hint");
    Rows next;
    auto anchor = list.anchor();
    for (size_t i = 0; i < item_count(); ++i) {
      float measured = list.rows.offsets[i + 1] - list.rows.offsets[i];
      next.append(widths.contains(list.keys[i]) ? measured : height);
    }
    list.rows = std::move(next);
    itemHeightHint = height;
    if (anchor && lastHeight >= 0)
      list.restore(anchor->first, anchor->second, lastHeight);
    return *this;
  }
  void remeasure() { invalidate(); }
  void remeasure_items(size_t first, size_t count) {
    if (first > item_count() || count > item_count() - first)
      throw std::out_of_range("row range");
    for (size_t i = first; i < first + count; ++i)
      forget_width(list.keys[i]);
  }
  void set_item_measurement_readiness(std::function<bool(Id)> ready) {
    measurementReady = std::move(ready);
    invalidate();
  }
  void measure_all(Rect viewport, const std::function<Rect(Id, float)>& measure) { arrange(viewport, measure, true); }
  std::unordered_map<Id, FocusHandle> itemFocus = {};
  std::optional<FocusHandle> item_focus(Id key) const {
    auto i = itemFocus.find(key);
    if (i == itemFocus.end() || std::find(list.keys.begin(), list.keys.end(), key) == list.keys.end())
      return {};
    return i->second.upgrade();
  }
  void splice_focusable(size_t first,
                        size_t count,
                        std::span<const std::pair<Id, FocusHandle>> replacements,
                        float estimate) {
    std::vector<Id> keys;
    auto next = itemFocus;
    for (auto& [key, handle] : replacements) {
      keys.push_back(key);
      next.insert_or_assign(key, handle);
    }
    splice(first, count, keys, estimate);
    std::erase_if(next, [&](auto& item) {
      return std::find(list.keys.begin(), list.keys.end(), item.first) == list.keys.end();
    });
    itemFocus = std::move(next);
  }
  void splice(size_t first, size_t count, std::span<const Id> replacement, float estimate) {
    if (first > item_count() || count > item_count() - first)
      throw std::out_of_range("row range");
    if (!(estimate >= 0 && std::isfinite(estimate)))
      throw std::invalid_argument("row estimate");
    auto next = list.keys;
    next.erase(next.begin() + first, next.begin() + first + count);
    next.insert(next.begin() + first, replacement.begin(), replacement.end());
    std::unordered_map<Id, float> heights;
    for (size_t i = 0; i < item_count(); ++i)
      heights.emplace(list.keys[i], list.rows.offsets[i + 1] - list.rows.offsets[i]);
    bool tail = following() && is_scrolled_to_end();
    list.replace(std::move(next), [&](Id id) {
      auto it = heights.find(id);
      return it == heights.end() ? itemHeightHint.value_or(estimate) : it->second;
    });
    for (auto key : list.keys)
      heights.erase(key);
    for (auto [key, height] : heights)
      forget_width(key);
    if (tail)
      list.scroll = list.rows.offsets.back();
    list.constrain(std::max(0.f, lastHeight));
    if (pending && heights.contains(pending->first)) {
      pending.reset();
      revealChild.reset();
      pendingOffset = 0;
      pendingStrict = false;
    }
  }
  void scroll_by(ScrollDelta d, float lineHeight) {
    if (lastHeight < 0)
      throw std::logic_error("list has no viewport");
    auto p = d.pixel_delta(lineHeight, {lastViewport.w, lastViewport.h});
    if (!std::isfinite(p.x) || !std::isfinite(p.y))
      throw std::invalid_argument("scroll delta");
    if (overflowX)
      horizontal = std::max(0.f, horizontal + p.x);
    scroll_by(p.y, lastHeight);
  }
  std::optional<bool> above(size_t index) const;
  std::optional<bool> below(size_t index) const;
  void invalidate();
  std::vector<Item> arrange(Rect viewport,
                            const std::function<Rect(Id, float)>& measure = {},
                            bool all = false,
                            size_t overscan = 0);
  float height(float available) const {
    return inferHeight ? std::min(available, list.rows.offsets.back()) : available;
  }

 private:
  std::function<bool(Id)> measurementReady;
  float pendingOffset = 0;
  bool pendingStrict = false;
  std::unordered_map<Id, float> widths;
  bool paused = false, draggingScrollbar = false;
  Rect lastViewport{};
  float lastHeight = -1;
  // Widths grow incrementally. Only removing a widest item requires a
  // new scan, deferred until horizontal overflow is queried.
  float widest = 0, previousX = -1, previousY = -1;
  void forget_width(Id key) {
    auto it = widths.find(key);
    if (it == widths.end())
      return;
    if (it->second == widest)
      widest = -1;
    widths.erase(it);
  }
  float measured_width() const {
    if (widths.empty())
      return 0;
    if (widest >= 0)
      return widest;
    float result = 0;
    for (const auto& entry : widths)
      result = std::max(result, entry.second);
    return result;
  }
};
enum class Mode { automatic, hardware, warp };
enum class QuitMode { lastWindow, explicitRequest };
inline constexpr Tick shutdown_timeout{200};
enum class WindowingMode { visible, hidden, headless };
enum class Lifecycle { running, activated, deactivated, suspended, resumed, stopping };
struct Host {
  Host() = default;

 protected:
  Host(const Host&) = default;
  Host& operator=(const Host&) = default;
  Host(Host&&) = default;
  Host& operator=(Host&&) = default;

 public:
  std::function<void(Lifecycle)> lifecycle = {};
  std::vector<std::function<std::shared_future<void>()>> quitHandlers;
  bool shutdownExpired = false;
  virtual void initial_windowing(WindowingMode) { throw std::logic_error("unsupported window mode"); }
  virtual void request_windowing(WindowingMode) { throw std::logic_error("unsupported window mode"); }
  virtual bool quits_after_last_window_by_default() const { return true; }
  QuitMode quitMode = QuitMode::lastWindow;
  virtual void quit() { throw std::logic_error("host not running"); }
  virtual ~Host() = default;
  // Queue a new window on this host's running UI thread.
  virtual void open(std::shared_ptr<View>) { throw std::logic_error("host not running"); }
  virtual int run(App&, std::vector<std::shared_ptr<View>>, Mode) = 0;
};
#ifdef GPUI_HAS_WINDOWS
class Frame;
// Supply a frame to route input through the most recent committed scene.
std::function<void(View&, std::vector<unsigned char>&)> capture_frames(unsigned width,
                                                                       unsigned height,
                                                                       Mode,
                                                                       std::shared_ptr<Frame> = {});
std::vector<unsigned char> render_bgra(const Scene&, unsigned width, unsigned height, float scale, Mode);
std::unique_ptr<Host> windows(bool smoke = false, bool hidden = false);
void render_check(Mode, const char* reference = nullptr);
#endif
}  // namespace gpui
