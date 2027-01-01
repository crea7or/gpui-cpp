#pragma once
#include <gpui/interaction.h>
#include <gpui/layout.h>

#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <list>
namespace gpui {
namespace animationDefaults {
inline constexpr auto stiffness = 170;
inline constexpr auto damping = 26;
inline constexpr auto springTolerance = .001f;
inline constexpr auto drag = 7;
}  // namespace animationDefaults
inline int pixel_integer(float value) {
  if (std::isnan(value))
    return 0;
  return int(std::clamp(double(value), double(INT32_MIN), double(INT32_MAX)));
}
template <class T>
T round_half_toward_zero(T value) {
  auto magnitude = std::abs(value);
  auto base = std::floor(magnitude);
  constexpr T halfway = T(.5);
  return std::copysign(base + (magnitude - base > halfway), value);
}
Rect device_bounds(Rect, float scale, bool covering = false);
// Assign paint order to intersecting primitives. A batch can share its
// predecessor's layer only up to the caller's compatible primitive kind.
class PaintOrder {
  struct Entry {
    Rect bounds;
    std::pair<unsigned, unsigned> key;
  };
  std::vector<Entry> entries;

 public:
  unsigned insert(Rect bounds, unsigned kind, unsigned sharedThrough);
  void clear() { entries.clear(); }
  size_t size() const { return entries.size(); }
};
constexpr float radians(float value) {
  return value;
}
constexpr float turns(float value) {
  return value * 6.2831853071795864769f;
}
constexpr float degrees(float value) {
  return turns(value / 360.f);
}
constexpr float gradians(float value) {
  return turns(value / 400.f);
}
constexpr Point point(float x, float y) {
  return {x, y};
}
constexpr Size size(float w, float h) {
  return {w, h};
}
constexpr Rect bounds(Point p, Size s) {
  return {p.x, p.y, s.width, s.height};
}
namespace units {
struct ScaledPixels {
  float value;
  float as_f32() const { return value; }
  ScaledPixels floor() const { return {std::floor(value)}; }
  ScaledPixels ceil() const { return {std::ceil(value)}; }
  ScaledPixels round() const { return {std::round(value)}; }
};
struct Pixels {
  float value;
  float as_f32() const { return value; }
  double to_f64() const { return value; }
  int32_t to_i32() const {
    if (std::isnan(value))
      return 0;
    return static_cast<int32_t>(std::clamp<double>(value, INT32_MIN, INT32_MAX));
  }
  Pixels abs() const { return {std::abs(value)}; }
  Pixels pow(float exponent) const { return {std::pow(value, exponent)}; }
  Pixels floor() const { return {std::floor(value)}; }
  Pixels ceil() const { return {std::ceil(value)}; }
  Pixels round() const { return {std::round(value)}; }
  float signum() const { return std::isnan(value) ? value : std::copysign(1.f, value); }
  ScaledPixels scale(float factor) const { return {value * factor}; }
};
struct Rems {
  float value;
  static Rems from_pixels(Pixels n, const Window& window) { return {n.value / window.rem_size()}; }
  Pixels to_pixels(Pixels rem) const { return {value * rem.value}; }
};
struct DevicePixels {
  int32_t value;
  uint32_t to_bytes(uint8_t bytesPerPixel) const {
    if (value < 0 || uint64_t(value) * bytesPerPixel > UINT32_MAX)
      throw std::overflow_error("pixel buffer size");
    return static_cast<uint32_t>(value) * bytesPerPixel;
  }
};
}  // namespace units
struct Length {
  enum Unit { automatic, pixels, percent, rems, device } unit = automatic;
  float value = 0;
  bool is_zero() const { return unit != automatic && value == 0; }
  float to_pixels(float available, float em, float scale = 1) const { return resolve(available, em, scale); }
  float to_rems(float em, float scale = 1) const {
    if (!(em > 0) || unit == automatic || unit == percent)
      throw std::invalid_argument("absolute length");
    return resolve(0, em, scale) / em;
  }
  static Length parse_percent(std::string_view);
  std::string percentage() const;
  float resolve(float available, float em = uiDefaults::fontSize, float scale = 1, float fallback = 0) const;
};
constexpr Length px(float n) {
  return {Length::pixels, n};
}
constexpr Length relative(float n) {
  return {Length::percent, n};
}
constexpr Length rems(float n) {
  return {Length::rems, n};
}
constexpr Length device_pixels(float n) {
  return {Length::device, n};
}
struct Matrix {
  float a = 1, b = 0, c = 0, d = 1, x = 0, y = 0;
  Point apply(Point p) const { return {a * p.x + c * p.y + x, b * p.x + d * p.y + y}; }
  Matrix then(Matrix next) const;
  Matrix inverse() const;
  static Matrix rotate(float radians);
  static Matrix translate(float dx, float dy) { return {1, 0, 0, 1, dx, dy}; }
  static Matrix scale(float sx, float sy) { return {sx, 0, 0, sy, 0, 0}; }
};
struct Rgba {
  float r = 0, g = 0, b = 0, a = 1;
  static Rgba hex(std::string_view);
  Rgba alpha(float value) const { return {r, g, b, std::clamp(value, 0.f, 1.f)}; }
  Rgba opacity(float value) const { return alpha(a * std::clamp(value, 0.f, 1.f)); }
  Rgba blend(Rgba other) const {
    if (other.a >= 1)
      return other;
    if (other.a <= 0)
      return *this;
    return {std::lerp(r, other.r, other.a), std::lerp(g, other.g, other.a), std::lerp(b, other.b, other.a), a};
  }
  bool is_opaque() const { return a >= 1; }
  bool is_transparent() const { return a <= 0; }
  uint32_t rgb() const;
  uint32_t packed() const;
  static Rgba unpack(uint32_t rgba);
  static Rgba hsla(float hue, float saturation, float lightness, float alpha = 1);
};
constexpr Rgba black{}, white{1, 1, 1}, red{1, 0, 0}, blue{0, 0, 1}, green{0, 1, 0}, yellow{1, 1, 0},
    transparent_black{0, 0, 0, 0}, transparent_white{1, 1, 1, 0};
struct ColorStop {
  ColorStop opacity(float alpha) const { return {at, color.opacity(alpha)}; }
  float at = 0;
  Rgba color;
};
enum class ColorSpace { srgb, linear };
Bitmap linear_gradient(
    unsigned w, unsigned h, std::span<const ColorStop>, float angle = 0, ColorSpace space = ColorSpace::srgb);
Bitmap pattern(unsigned width, unsigned height, unsigned period, Rgba one, Rgba two, bool slash = false);
enum class ObjectFit { fill, contain, cover, none, scale_down };
inline Rect object_fit_bounds(ObjectFit mode, Rect box, Size image) {
  auto positive = [](float n) {
    return std::isfinite(n) && n > 0;
  };
  const Rect empty{box.x, box.y, 0, 0};
  if (!positive(box.w) || !positive(box.h) || !positive(image.width) || !positive(image.height) ||
      !positive(box.w / box.h) || !positive(image.width / image.height))
    return empty;
  if (mode == ObjectFit::fill)
    return box;
  const auto sx = box.w / image.width, sy = box.h / image.height;
  float factor = mode == ObjectFit::cover ? std::max(sx, sy) : std::min(sx, sy);
  if (mode == ObjectFit::none)
    return {box.x, box.y, image.width, image.height};
  if (mode == ObjectFit::scale_down)
    factor = std::min(1.f, factor);
  auto result = image.scale(factor);
  return positive(result.width) && positive(result.height) ? box.centered(result) : empty;
}
Bitmap fitted_image(const Image&, unsigned w, unsigned h, ObjectFit);
class StyledImage {
  Bitmap source, loading, fallback;
  ObjectFit fit = ObjectFit::contain;
  bool monochrome = false;

 public:
  explicit StyledImage(Bitmap image) : source(std::move(image)) {}
  StyledImage& grayscale(bool value = true) {
    monochrome = value;
    return *this;
  }
  StyledImage& object_fit(ObjectFit value) {
    fit = value;
    return *this;
  }
  StyledImage& with_loading(Bitmap image) {
    loading = std::move(image);
    return *this;
  }
  StyledImage& with_fallback(Bitmap image) {
    fallback = std::move(image);
    return *this;
  }
  ObjectFit image_style() const { return fit; }
  Bitmap render(unsigned w, unsigned h, bool pending = false) const {
    auto frame = source ? source : (pending ? loading : fallback);
    if (!frame)
      return {};
    auto result = fitted_image(*frame, w, h, fit);
    if (!monochrome || !result)
      return result;
    auto data = result->bgra;
    for (size_t i = 0; i < data.size(); i += 4) {
      auto v = static_cast<unsigned char>((19 * data[i] + 183 * data[i + 1] + 54 * data[i + 2] + 128) / 256);
      data[i] = data[i + 1] = data[i + 2] = v;
    }
    return std::make_shared<Image>(result->width, result->height, std::move(data));
  }
};
enum class LineCap { flat, round, square };
enum class LineJoin { miter, round, bevel };
struct PathStyle {
  float stroke = 0;
  LineCap cap = LineCap::flat;
  LineJoin join = LineJoin::miter;
  bool winding = false;
  Matrix transform{};
  std::vector<float> dashes{};
};
#ifdef GPUI_HAS_WINDOWS
Bitmap rasterize_path(std::span<const PathCommand>, unsigned, unsigned, uint32_t, const PathStyle&);
std::vector<std::vector<PathPoint>> path_contours(std::span<const PathCommand>, const PathStyle&);
#endif
class PathBuilder {
  std::vector<PathCommand> path;
  PathStyle settings;

 public:
  PathBuilder& with_style(PathStyle value) {
    settings = std::move(value);
    return *this;
  }
  PathBuilder& fill(bool winding = false) {
    settings.stroke = 0;
    settings.winding = winding;
    return *this;
  }
  PathBuilder& stroke(float thickness) {
    if (!(thickness > 0 && std::isfinite(thickness)))
      throw std::invalid_argument("stroke width");
    settings.stroke = thickness;
    return *this;
  }
  PathBuilder& dash_array(std::vector<float> values) {
    for (auto v : values)
      if (!(v > 0 && std::isfinite(v)))
        throw std::invalid_argument("dash length");
    settings.dashes = std::move(values);
    return *this;
  }
  PathBuilder& rotate(float angle) { return transform(Matrix::rotate(angle)); }
  PathBuilder& scale(float x, float y) { return transform(Matrix::scale(x, y)); }
  PathBuilder& translate(float x, float y) { return transform(Matrix::translate(x, y)); }
  PathBuilder& transform(Matrix value) {
    settings.transform = settings.transform.then(value);
    return *this;
  }
  PathPoint current_point() const;
  PathBuilder& arc_to(PathPoint radii, float rotationDegrees, bool largeArc, bool sweep, PathPoint to);
  PathBuilder& relative_arc_to(PathPoint radii, float rotationDegrees, bool largeArc, bool sweep, PathPoint offset) {
    auto p = current_point();
    return arc_to(radii, rotationDegrees, largeArc, sweep, {p.x + offset.x, p.y + offset.y});
  }
  PathBuilder& add_polygon(std::span<const PathPoint> vertices, bool closed = true) {
    if (!vertices.empty()) {
      move(vertices.front().x, vertices.front().y);
      for (auto p : vertices.subspan(1))
        line(p.x, p.y);
      if (closed)
        close();
    }
    return *this;
  }
  struct BuiltPath {
    std::vector<PathCommand> commands;
    PathStyle style;
  };
  BuiltPath build() const { return {path, settings}; }

  PathBuilder& move_to(PathPoint to) { return move(to.x, to.y); }
  PathBuilder& line_to(PathPoint to) { return line(to.x, to.y); }
  PathBuilder& curve_to(PathPoint to, PathPoint control) { return quadratic(control, to); }
  PathBuilder& cubic_bezier_to(PathPoint to, PathPoint a, PathPoint b) { return cubic(a, b, to); }
  PathBuilder& move(float x, float y) {
    path.push_back({PathCommand::Op::move, {x, y}});
    return *this;
  }
  PathBuilder& line(float x, float y) {
    path.push_back({PathCommand::Op::line, {x, y}});
    return *this;
  }
  PathBuilder& quadratic(PathPoint control, PathPoint to) {
    path.push_back({PathCommand::Op::quadratic, to, control});
    return *this;
  }
  PathBuilder& cubic(PathPoint a, PathPoint b, PathPoint to) {
    path.push_back({PathCommand::Op::cubic, to, a, b});
    return *this;
  }
  PathBuilder& close() {
    path.push_back({PathCommand::Op::close});
    return *this;
  }
  std::span<const PathCommand> commands() const { return path; }
};
// Cache entries own immutable decoded pixels. Eviction never changes a
// published scene.
class ImageCache {
  struct Item {
    std::string key;
    Bitmap bitmap;
    uint64_t used = 0;
    bool reused = false;
  };
  std::list<Item> items;
  size_t limit, bytes = 0;
  size_t cost = 0;
  uint64_t access = 0;
  bool adaptive = false;
  // Account for both large spare allocations and many tiny images.
  size_t charge(const Item& item) const {
    return adaptive ? item.key.size() + item.bitmap->bgra.capacity() : item.bitmap->bgra.size();
  }
  void drop_oldest() {
    cost -= charge(items.back());
    bytes -= items.back().bitmap->bgra.size();
    items.pop_back();
  }
  detail::CacheLoads loads;

 public:
  Bitmap get_asset(std::string_view key) const {
    for (auto& item : items)
      if (item.key == key)
        return item.bitmap;
    return {};
  }
  Bitmap use_asset(std::string key, const std::function<Bitmap()>& load) { return get_or_insert(std::move(key), load); }
  bool drop_image(std::string_view key) { return remove(key); }
  static std::shared_ptr<ImageCache> retain_all() {
    return std::make_shared<ImageCache>(std::numeric_limits<size_t>::max());
  }
  // Default instances shed inactive entries as the working set contracts.
  // An explicit byte budget retains the caller's exact pixel LRU policy.
  static constexpr size_t maxEntries = 4096;
  ImageCache() : limit(Image::maxBytes), adaptive(true) {}
  explicit ImageCache(size_t byteLimit) : limit(byteLimit) {}
  bool contains(std::string_view) const;
  Bitmap get_or_insert(std::string key, const std::function<Bitmap()>&);
  size_t remove_where(const std::function<bool(std::string_view)>&);
  bool remove(std::string_view key) {
    return remove_where([&](auto k) {
             return k == key;
           }) != 0;
  }
  size_t texture_bytes() const { return bytes; }
  void clear() {
    items.clear();
    bytes = cost = 0;
  }
  bool is_empty() const { return items.empty(); }
  size_t len() const { return items.size(); }
};
enum class TextureKind { color, mask, path, subpixel };
struct AtlasTile {
  uint64_t id{}, generation{};
  TextureKind kind{};
  TextureKind texture_kind() const { return kind; }
  unsigned x{}, y{}, width{}, height{};
  std::weak_ptr<int> owner = {};
};
class AtlasInvalidationFlag {
  std::shared_ptr<std::atomic_bool> flag = std::make_shared<std::atomic_bool>(false);

 public:
  void mark() const { flag->store(true); }
  bool take() const { return flag->exchange(false); }
};
class SpriteAtlas {
  detail::CacheLoads loads;
  std::shared_ptr<int> owner = std::make_shared<int>(0);
  unsigned side, x = 0, y = 0, line = 0;
  uint64_t generation = 1, serial = 0;
  AtlasInvalidationFlag invalidated;
  std::vector<unsigned char> pixels;
  std::map<std::string, AtlasTile, std::less<>> tiles;
  std::vector<AtlasTile> holes;
  // Tiles outside the page, ordered by their last request.
  struct Overflow {
    uint64_t id;
    std::string key;
    Bitmap image;
  };
  std::list<Overflow> overflow;
  std::map<uint64_t, std::list<Overflow>::iterator> standalone;
  size_t overflowBytes = 0;
  std::optional<size_t> overflowLimit;
  bool remove_overflow(uint64_t id);
  void trim_overflow();

 public:
  static constexpr unsigned defaultExtent = 1024;
  explicit SpriteAtlas(unsigned dimension = defaultExtent);
  ~SpriteAtlas() = default;
  SpriteAtlas(const SpriteAtlas&) = delete;
  SpriteAtlas(SpriteAtlas&&) = delete;
  SpriteAtlas& operator=(SpriteAtlas&&) = delete;
  SpriteAtlas& operator=(const SpriteAtlas&) = delete;
  unsigned max_dimension() const { return side; }
  unsigned max_texture_dimension() const { return max_dimension(); }
  AtlasTile get_or_insert_with(std::string key, TextureKind kind, const std::function<Bitmap()>& make) {
    return insert(std::move(key), kind, make);
  }
  size_t texture_bytes() const { return pixels.size() + overflowBytes; }
  // Tiles that do not fit on the page own their pixels. They stay until they
  // are removed unless a byte limit is set. A limit drops the tiles that
  // insert() returned least recently, so check valid() before reusing a tile.
  // The latest one always stays, even if it exceeds the limit on its own.
  void set_overflow_limit(std::optional<size_t> bytes) {
    overflowLimit = bytes;
    trim_overflow();
  }
  std::optional<size_t> overflow_limit() const { return overflowLimit; }
  size_t overflow_bytes() const { return overflowBytes; }
  bool remove(std::string_view key);
  bool contains(std::string_view key) const { return tiles.contains(key); }
  bool has_image_atlas_entry(std::string_view key) const {
    auto it = tiles.find(key);
    return it != tiles.end() && it->second.kind == TextureKind::color;
  }
  bool has_image_frame_atlas_entry(std::string_view key, size_t index) const {
    return has_image_atlas_entry(std::string(key) + "#" + std::to_string(index));
  }
  size_t remove_where(const std::function<bool(std::string_view)>& match) {
    std::vector<std::string> keys;
    for (auto& item : tiles)
      if (match(item.first))
        keys.push_back(item.first);
    for (auto& key : keys)
      remove(key);
    return keys.size();
  }
  bool valid(const AtlasTile&) const;
  size_t texture_bytes(const AtlasTile& tile) const {
    if (!valid(tile))
      throw std::out_of_range("expired atlas entry");
    auto found = standalone.find(tile.id);
    return found == standalone.end() ? pixels.size() : found->second->image->bgra.size();
  }
  AtlasTile insert(std::string key, TextureKind, const std::function<Bitmap()>&);
  Bitmap snapshot() const;
  Bitmap extract(const AtlasTile&) const;
  void clear();
  AtlasInvalidationFlag glyphs_invalidated_flag() const { return invalidated; }
  bool take_glyphs_invalidated() { return invalidated.take(); }
#ifdef GPUI_HAS_WINDOWS
  AtlasTile svg(std::string_view source, unsigned width, unsigned height);
  AtlasTile get_or_insert_svg_with(std::string key,
                                   unsigned w,
                                   unsigned h,
                                   const std::function<Bitmap(unsigned, unsigned)>& make) {
    return svg_with(std::move(key), w, h, make);
  }
  AtlasTile svg_with(std::string key, unsigned w, unsigned h, const std::function<Bitmap(unsigned, unsigned)>& make);
  AtlasTile path(std::string key, std::span<const PathCommand>, unsigned w, unsigned h, float strokeWidth = 0);
#endif
};
std::optional<std::string> image_mime(std::string_view);
enum class ImageFormat { png, gif, jpeg, bmp, tiff, ico, webp, svg, pnm };
inline constexpr std::array image_formats{ImageFormat::png,
                                          ImageFormat::gif,
                                          ImageFormat::jpeg,
                                          ImageFormat::bmp,
                                          ImageFormat::tiff,
                                          ImageFormat::ico,
                                          ImageFormat::webp,
                                          ImageFormat::svg,
                                          ImageFormat::pnm};
inline std::string_view extension(ImageFormat format) {
  constexpr std::array<std::string_view, 9> extensions{"png", "gif", "jpg", "bmp", "tiff", "ico", "webp", "svg", "pnm"};
  return extensions.at(static_cast<size_t>(format));
}
inline std::vector<std::string_view> extensions_for(ImageFormat format) {
  switch (format) {
    case ImageFormat::jpeg:
      return {"jpg", "jpeg"};
    case ImageFormat::tiff:
      return {"tiff", "tif"};
    case ImageFormat::pnm:
      return {"pnm", "pbm", "pgm", "ppm", "pam"};
    default:
      return {extension(format)};
  }
}
inline std::vector<std::string_view> image_extensions() {
  std::vector<std::string_view> names;
  for (auto type : image_formats)
    for (auto ext : extensions_for(type))
      names.push_back(ext);
  return names;
}
inline std::string_view mime_type(ImageFormat format) {
  constexpr std::array<std::string_view, 9> names{"image/png",
                                                  "image/gif",
                                                  "image/jpeg",
                                                  "image/bmp",
                                                  "image/tiff",
                                                  "image/ico",
                                                  "image/webp",
                                                  "image/svg+xml",
                                                  "image/x-portable-anymap"};
  return names.at(static_cast<size_t>(format));
}
inline std::optional<ImageFormat> from_mime_type(std::string_view value) {
  auto name = image_mime(value);
  if (!name)
    return {};
  if (*name == "image/jpg")
    return ImageFormat::jpeg;
  if (*name == "image/vnd.microsoft.icon" || *name == "image/x-icon")
    return ImageFormat::ico;
  for (auto format : image_formats)
    if (mime_type(format) == *name)
      return format;
  return {};
}
inline constexpr Tick loading_delay{200};
struct DecodeLimits {
  size_t bytes = Image::maxBytes, pixels = Image::maxPixels;
  unsigned dimension = Image::maxEdge;
};
Bitmap decode_image(std::span<const unsigned char>, std::stop_token stop = {}, DecodeLimits limits = {});
struct ImageDecoder {
  static constexpr auto formats() { return image_formats; }
  static auto supported_extensions() { return image_extensions(); }
  bool supports_webp() const;
  using Decode = std::function<Bitmap(std::span<const unsigned char>, std::stop_token, DecodeLimits)>;
  std::map<std::string, Decode, std::less<>> extensions;
  Bitmap decode(std::span<const unsigned char>,
                std::string_view mime = {},
                std::stop_token stop = {},
                DecodeLimits limits = {}) const;
};
class ClipboardImagePreferences {
  std::vector<ImageFormat> ordered;

 public:
  explicit ClipboardImagePreferences(std::initializer_list<ImageFormat> preferred = {}) {
    auto append = [&](ImageFormat format) {
      if (std::find(ordered.begin(), ordered.end(), format) == ordered.end())
        ordered.push_back(format);
    };
    for (auto format : preferred)
      append(format);
    for (auto format : {ImageFormat::png,
                        ImageFormat::jpeg,
                        ImageFormat::webp,
                        ImageFormat::gif,
                        ImageFormat::svg,
                        ImageFormat::bmp,
                        ImageFormat::tiff,
                        ImageFormat::ico,
                        ImageFormat::pnm})
      append(format);
  }
  std::span<const ImageFormat> formats() const& { return ordered; }
  size_t rank(ImageFormat format) const {
    return static_cast<size_t>(std::find(ordered.begin(), ordered.end(), format) - ordered.begin());
  }
};
class EncodedImage {
  struct State {
    ImageFormat format;
    std::vector<unsigned char> bytes;
    Bitmap rendered;
    size_t claims = 0;
    uint64_t generation = 0;
    std::mutex guard;
    State(ImageFormat type, std::vector<unsigned char> data) : format(type), bytes(std::move(data)) {}
  };
  std::shared_ptr<State> state;

 public:
  EncodedImage(ImageFormat format, std::vector<unsigned char> bytes)
      : state(std::make_shared<State>(format, std::move(bytes))) {}
  static EncodedImage from_bytes(ImageFormat format, std::vector<unsigned char> bytes) {
    return {format, std::move(bytes)};
  }
  bool empty() const { return state->bytes.empty(); }
  ImageFormat format() const { return state->format; }
  std::span<const unsigned char> bytes() const& { return state->bytes; }
  uint64_t id() const {
    uint64_t value = 14695981039346656037ULL ^ static_cast<unsigned>(format());
    for (auto b : state->bytes)
      value = (value ^ b) * 1099511628211ULL;
    return value;
  }
  Bitmap to_image_data_with(const ImageDecoder& decoder, std::stop_token stop = {}, DecodeLimits limits = {}) const {
    return decoder.decode(bytes(), mime_type(format()), stop, limits);
  }
  Bitmap to_image_data() const { return to_image_data_with(ImageDecoder{}); }
  void claim_asset() {
    std::lock_guard lock(state->guard);
    ++state->claims;
  }
  bool release_asset() {
    std::lock_guard lock(state->guard);
    if (!state->claims)
      throw std::logic_error("unclaimed image");
    if (--state->claims)
      return false;
    ++state->generation;
    state->rendered.reset();
    return true;
  }
  bool is_asset_cached() const { return bool(get_render_image()); }
  void remove_asset() {
    std::lock_guard lock(state->guard);
    ++state->generation;
    state->rendered.reset();
  }
  Bitmap get_render_image() const {
    std::lock_guard lock(state->guard);
    return state->rendered;
  }
  Bitmap use_render_image(const ImageDecoder& decoder = ImageDecoder{}) const {
    uint64_t generation;
    {
      std::lock_guard lock(state->guard);
      if (state->rendered)
        return state->rendered;
      generation = state->generation;
    }
    auto result = to_image_data_with(decoder);
    std::lock_guard lock(state->guard);
    // An earlier decode cannot refill a slot that has since been evicted.
    if (generation != state->generation)
      return result;
    if (!state->rendered && state->claims)
      state->rendered = result;
    return state->rendered ? state->rendered : result;
  }
};
class SharedUri {
  std::shared_ptr<const std::string> value;

 public:
  explicit SharedUri(std::string text) : value(std::make_shared<const std::string>(std::move(text))) {}
  const std::string& str() const { return *value; }
  bool operator==(const SharedUri& other) const { return str() == other.str(); }
  struct Hash {
    size_t operator()(const SharedUri& uri) const { return std::hash<std::string>{}(uri.str()); }
  };
};
struct ImageAssets {
  using Reader = std::function<std::vector<unsigned char>(std::string_view, std::stop_token)>;
  Reader reader;
  using List = std::function<std::vector<std::string>(std::string_view)>;
  List enumerate = {};
  std::vector<std::string> list(std::string_view path) const {
    if (!enumerate)
      throw std::logic_error("asset enumeration unavailable");
    return enumerate(path);
  }
  std::function<void(std::string_view, bool)> logger = {};
  ImageCache cache{};
  ImageDecoder decoder{};
  std::string mime = {};
  std::string cache_key(const std::string& uri) const {
    if (uri.find('\0') != uri.npos)
      throw std::invalid_argument("asset URI");
    if (mime.empty())
      return uri;
    auto type = image_mime(mime);
    if (!type)
      throw std::invalid_argument("image media type");
    return uri + '\0' + *type;
  }
  bool is_asset_cached(const std::string& uri) const { return cache.contains(cache_key(uri)); }
  bool remove_asset(const std::string& uri) { return cache.remove(cache_key(uri)); }
  Bitmap load(std::string uri, std::stop_token stop = {});
  Bitmap load(const SharedUri& uri, std::stop_token stop = {}) { return load(uri.str(), stop); }
  Resource<Bitmap> request(BackgroundExecutor&, ResourceCache<Bitmap>&, std::string uri) const;
};
#ifdef GPUI_HAS_WINDOWS
Bitmap svg_mask(std::string_view source, unsigned width, unsigned height, unsigned supersample = 2);
#endif
struct Spring {
  float position = 0, velocity = 0, target = 0;
  float stiffness = animationDefaults::stiffness, damping = animationDefaults::damping, mass = 1;
  std::pair<float, float> canonical() const {
    if (!(mass > 0 && stiffness > 0 && damping >= 0))
      throw std::invalid_argument("spring parameters");
    return {std::sqrt(stiffness / mass), damping / (2 * std::sqrt(stiffness * mass))};
  }
  std::array<std::array<float, 2>, 2> propagator(float seconds) const {
    if (!std::isfinite(seconds) || seconds < 0)
      throw std::invalid_argument("spring duration");
    auto [omega, ratio] = canonical();
    double w = omega, decay = ratio * w;
    double disc = decay * decay - w * w;
    double c = 0, s = 0;
    if (disc > 0) {
      double z = std::sqrt(disc);
      double a = std::exp(-w * w / (decay + z) * seconds), b = std::exp((-decay - z) * seconds);
      c = (a + b) / 2;
      s = (a - b) / (2 * z);
    } else {
      double z = std::sqrt(-disc), attenuation = std::exp(-decay * seconds);
      c = attenuation * std::cos(z * seconds);
      s = attenuation * (z == 0 ? seconds : std::sin(z * seconds) / z);
    }
    return {{{float(c + decay * s), float(s)}, {float(-w * w * s), float(c - decay * s)}}};
  }
  bool settled(float epsilon) const {
    return std::isfinite(epsilon) && std::abs(position - target) <= epsilon &&
           std::abs(velocity) <= epsilon * std::sqrt(stiffness / mass);
  }
  bool advance(Tick delta, float epsilon = animationDefaults::springTolerance);
};
struct SpringState {
  float position = 0, velocity = 0;
};
struct SpringConfig {
  float stiffness = animationDefaults::stiffness, damping = animationDefaults::damping, mass = 1;
  Spring oscillator() const {
    if (!std::isfinite(stiffness) || !std::isfinite(damping) || !std::isfinite(mass))
      throw std::invalid_argument("nonfinite spring parameters");
    return Spring{0, 0, 0, stiffness, damping, mass};
  }
  auto canonical() const { return oscillator().canonical(); }
  auto propagator(float seconds) const { return oscillator().propagator(seconds); }
  Tick settle_time(SpringState state, float target, float epsilon) const {
    if (state.position == target && state.velocity == 0)
      return {};
    if (!(epsilon > 0 && std::isfinite(epsilon) && damping > 0 && stiffness > 0 && mass > 0 && std::isfinite(damping) &&
          std::isfinite(stiffness) && std::isfinite(mass)))
      return Tick::max();
    auto omega = canonical().first;
    if (!std::isfinite(omega) || omega <= 0)
      return Tick::max();
    // Mechanical energy decreases monotonically. Once this disk contains the
    // state, both position and velocity remain inside the requested bounds.
    auto inside = [&](Tick t) {
      auto matrix = propagator(std::chrono::duration<float>(t).count());
      double dx = double(state.position) - target;
      double x = matrix[0][0] * dx + matrix[0][1] * state.velocity;
      double v = matrix[1][0] * dx + matrix[1][1] * state.velocity;
      return std::hypot(x, v / omega) <= epsilon;
    };
    Tick lo{}, hi{1};
    if (inside(lo))
      return {};
    while (!inside(hi)) {
      if (hi > Tick::max() / 2)
        return Tick::max();
      hi *= 2;
    }
    while (hi - lo > Tick{1}) {
      auto mid = lo + (hi - lo) / 2;
      if (inside(mid))
        hi = mid;
      else
        lo = mid;
    }
    return hi;
  }
  SpringState step_ramp(SpringState state, float target, float speed, float seconds) const {
    auto matrix = propagator(seconds);
    // In the moving frame the equilibrium trails the target by damping * speed / stiffness.
    float lag = damping * speed / stiffness;
    float dx = state.position - target + lag, dv = state.velocity - speed;
    return {target + seconds * speed - lag + matrix[0][0] * dx + matrix[0][1] * dv,
            speed + matrix[1][0] * dx + matrix[1][1] * dv};
  }
  SpringState step(SpringState state, float target, float seconds) const {
    return step_ramp(state, target, 0, seconds);
  }
  bool is_settled(SpringState state, float target, float epsilon) const {
    auto model = oscillator();
    model.canonical();
    model.position = state.position;
    model.velocity = state.velocity;
    model.target = target;
    return model.settled(epsilon);
  }
};
class SpringAnimation {
  Spring state;
  float origin;
  bool paused = false;

 public:
  float tolerance = animationDefaults::springTolerance;
  SpringAnimation& with_epsilon(float epsilon) {
    if (!(epsilon > 0 && std::isfinite(epsilon)))
      throw std::invalid_argument("spring tolerance");
    tolerance = epsilon;
    return *this;
  }
  SpringAnimation& from(float value) {
    state.position = origin = value;
    return *this;
  }
  SpringAnimation& to(float value) {
    retarget(value);
    return *this;
  }
  explicit SpringAnimation(Spring s) : state(s), origin(s.position) {}
  const Spring& current() const { return state; }
  void pause() { paused = true; }
  void stop() {
    pause();
    state.velocity = 0;
  }
  void resume() { paused = false; }
  void retarget(float target) {
    state.target = target;
    resume();
  }
  void complete() {
    state.position = state.target;
    stop();
  }
  void cancel() {
    state.position = state.target = origin;
    stop();
  }
  bool step(Tick dt, bool reduce = false) {
    if (paused)
      return false;
    if (reduce) {
      complete();
      return false;
    }
    return state.advance(dt, tolerance);
  }
};
struct ScrollPhysics {
  float position = 0, velocity = 0, drag = animationDefaults::drag;
  bool advance(Tick delta, float maximum);
};
struct ActionBuildError : std::invalid_argument {
  using std::invalid_argument::invalid_argument;
};
struct ActionRegistry {
  struct Action {
    enum class Kind { named, none, unbind } kind;
    std::string name;
    bool operator==(const Action&) const = default;
    std::unique_ptr<Action> boxed_clone() const { return std::make_unique<Action>(*this); }
    std::string name_for_type() const { return name; }
    bool partial_eq(const Action& other) const { return *this == other; }
    bool is_no_action() const { return kind == Kind::none; }
    bool is_unbind() const { return kind == Kind::unbind; }
  };
  Action build(std::string_view) const;
  Action build_action(std::string_view name) const { return build(name); }
  auto all_action_names() const { return names(); }
  using Descriptions = std::map<std::string, std::string, std::less<>>;
  Descriptions deprecated_actions_to_preferred_actions() const {
    Descriptions result;
    for (auto& [name, info] : descriptions)
      for (auto& alias : info.deprecatedAliases)
        result.emplace(alias, name);
    return result;
  }
  Descriptions action_documentation() const {
    Descriptions result;
    for (auto& [name, info] : descriptions)
      if (!info.documentation.empty())
        result.emplace(name, info.documentation);
    return result;
  }
  Descriptions action_deprecation_messages() const {
    Descriptions result;
    for (auto& [name, info] : descriptions)
      if (!info.deprecation.empty())
        result.emplace(name, info.deprecation);
    return result;
  }
  using Schema = std::optional<std::string>;
  std::optional<Schema> action_schema_by_name(std::string_view name) const {
    if (!actions.contains(preferred_name(name)))
      return std::nullopt;
    auto info = metadata(name);
    Schema schema;
    if (info && !info->schema.empty())
      schema = info->schema;
    return std::optional<Schema>(std::in_place, std::move(schema));
  }
  std::map<std::string, Schema, std::less<>> action_schemas() const {
    std::map<std::string, Schema, std::less<>> result;
    for (auto& entry : actions)
      result.emplace(entry.first, action_schema_by_name(entry.first).value());
    return result;
  }
  struct Metadata {
    std::string documentation, schema, deprecation;
    std::vector<std::string> deprecatedAliases;
  };
  std::map<std::string, Metadata, std::less<>> descriptions;
  std::string_view preferred_name(std::string_view name) const;
  const Metadata* metadata(std::string_view name) const;
  void describe(std::string_view name, Metadata value);
  using Handler = std::function<void()>;
  std::map<std::string, Handler, std::less<>> actions;
  void bind(std::string name, Handler);
  bool invoke(std::string_view) const;
  bool unbind(std::string_view);
  std::vector<std::string> names() const;
};
inline auto generate_list_of_all_registered_actions(const ActionRegistry& registry) {
  return registry.names();
}
inline bool is_no_action(const ActionRegistry::Action& action) {
  return action.is_no_action();
}
enum class Axis { horizontal, vertical };
inline Axis invert(Axis axis) {
  return axis == Axis::horizontal ? Axis::vertical : Axis::horizontal;
}
inline Anchor other_side_along(Anchor anchor, Axis axis) {
  using enum Anchor;
  if (axis == Axis::horizontal) {
    switch (anchor) {
      case topLeft:
        return topRight;
      case topRight:
        return topLeft;
      case bottomLeft:
        return bottomRight;
      case bottomRight:
        return bottomLeft;
      case leftCenter:
        return rightCenter;
      case rightCenter:
        return leftCenter;
      default:
        return anchor;
    }
  }
  switch (anchor) {
    case topLeft:
      return bottomLeft;
    case topRight:
      return bottomRight;
    case bottomLeft:
      return topLeft;
    case bottomRight:
      return topRight;
    case topCenter:
      return bottomCenter;
    case bottomCenter:
      return topCenter;
    default:
      return anchor;
  }
}
inline Anchor opposite(Anchor a) {
  return other_side_along(other_side_along(a, Axis::vertical), Axis::horizontal);
}
template <class F>
Point apply_along(Point p, Axis axis, F fn) {
  auto& field = axis == Axis::horizontal ? p.x : p.y;
  field = fn(field);
  return p;
}
template <class F>
Size apply_along(Size s, Axis axis, F fn) {
  auto& field = axis == Axis::horizontal ? s.width : s.height;
  field = fn(field);
  return s;
}
inline float along(Point p, Axis axis) {
  return axis == Axis::horizontal ? p.x : p.y;
}
inline float along(Size size, Axis axis) {
  return axis == Axis::horizontal ? size.width : size.height;
}
inline float half(float n) {
  return n / 2;
}
inline Point half(Point p) {
  return p.scale(.5f);
}
inline Size half(Size s) {
  return s.scale(.5f);
}
struct BoxPatch {
  std::optional<float> first, second, third, fourth;
  bool is_some() const { return first || second || third || fourth; }
  Rect resolve(Rect r) const {
    return {first.value_or(r.x), second.value_or(r.y), third.value_or(r.w), fourth.value_or(r.h)};
  }
  Point resolve(Point p) const { return {first.value_or(p.x), second.value_or(p.y)}; }
  Size resolve(Size s) const { return {first.value_or(s.width), second.value_or(s.height)}; }
  Corners resolve(Corners c) const {
    return {first.value_or(c.topLeft),
            second.value_or(c.topRight),
            third.value_or(c.bottomRight),
            fourth.value_or(c.bottomLeft)};
  }
  Edges resolve(Edges e) const {
    return {first.value_or(e.top), second.value_or(e.right), third.value_or(e.bottom), fourth.value_or(e.left)};
  }
};
inline float quad_depth_scale(size_t count) {
  constexpr size_t maxDepthIndex = (1u << 24) - 1;
  return 1.f / float(std::bit_ceil(std::min(count, maxDepthIndex) + 1));
}
inline float quad_depth(uint32_t index, float scale) {
  return std::min(1.f, (float(index) + 1.f) * scale);
}
void rgba_premultiplied_to_bgra(std::span<unsigned char>);
inline void swap_rgba_pa_to_bgra(std::span<unsigned char> bytes) {
  rgba_premultiplied_to_bgra(bytes);
}
std::array<float, 4> gamma_correction(float gamma);
float eased(Ease, float fraction);
float bounce(float fraction, const std::function<float(float)>& easing);
float pulsating_between(float low, float high, float fraction);
struct SpringCurve {
  Spring initial;
  Tick duration{};
  float sample(float fraction) const;
};
SpringCurve sampled_easing(Spring config, float epsilon = animationDefaults::springTolerance);
struct StylePatch {
  struct GridLocation {
    std::optional<unsigned> row, column;
    bool operator==(const GridLocation&) const = default;
  };
  std::optional<Display> display = {};
  std::optional<Style> dimensions = {};
  std::optional<std::vector<Track>> columns = {}, rows = {};
  std::optional<float> gap = {}, padding = {};
  std::optional<WhiteSpace> whiteSpace = {};
  void apply(Layout&) const;
  std::optional<Corners> corners;
  std::optional<Cursor> cursor;
  std::optional<TextAlign> align;
  std::optional<BorderStyle> borderStyle;
  std::optional<bool> hitTest, ellipsis, tabStop;
  std::optional<std::vector<TextRun>> runs;
  std::optional<uint32_t> color, foreground, borderColor;
  std::optional<float> radius, opacity, fontSize, shadow, border;
  std::optional<bool> bold, underline, wrap, visible;
  void apply(Element&) const;
  std::optional<GridLocation> gridLocation = {};
  GridLocation& grid_location_mut() {
    if (!gridLocation)
      gridLocation.emplace();
    return *gridLocation;
  }
  template <class F>
  static void fields(F fn) {
    fn(&StylePatch::gridLocation);
    fn(&StylePatch::display);
    fn(&StylePatch::dimensions);
    fn(&StylePatch::columns);
    fn(&StylePatch::rows);
    fn(&StylePatch::gap);
    fn(&StylePatch::padding);
    fn(&StylePatch::whiteSpace);
    fn(&StylePatch::corners);
    fn(&StylePatch::cursor);
    fn(&StylePatch::align);
    fn(&StylePatch::borderStyle);
    fn(&StylePatch::hitTest);
    fn(&StylePatch::ellipsis);
    fn(&StylePatch::tabStop);
    fn(&StylePatch::runs);
    fn(&StylePatch::color);
    fn(&StylePatch::foreground);
    fn(&StylePatch::borderColor);
    fn(&StylePatch::radius);
    fn(&StylePatch::opacity);
    fn(&StylePatch::fontSize);
    fn(&StylePatch::shadow);
    fn(&StylePatch::border);
    fn(&StylePatch::bold);
    fn(&StylePatch::underline);
    fn(&StylePatch::wrap);
    fn(&StylePatch::visible);
  }
  bool is_some() const {
    bool result = false;
    fields([&](auto p) {
      result |= (this->*p).has_value();
    });
    return result;
  }
  void refine(const StylePatch& patch) {
    fields([&](auto p) {
      if (patch.*p)
        this->*p = patch.*p;
    });
  }
  StylePatch refined(const StylePatch& patch) const {
    auto out = *this;
    out.refine(patch);
    return out;
  }
  bool is_superset_of(const StylePatch& patch) const {
    bool result = true;
    fields([&](auto p) {
      if (patch.*p && patch.*p != this->*p)
        result = false;
    });
    return result;
  }
  StylePatch subtract(const StylePatch& patch) const {
    auto out = *this;
    fields([&](auto p) {
      if (out.*p == patch.*p)
        (out.*p).reset();
    });
    return out;
  }
  static StylePatch from_cascade(std::span<const StylePatch> patches) {
    StylePatch result;
    for (auto& patch : patches)
      result.refine(patch);
    return result;
  }
};
class Cascade {
  std::map<int, StylePatch> layers;

 public:
  StylePatch& base() { return layers[std::numeric_limits<int>::min()]; }
  int reserve() {
    int last = layers.empty() ? 0 : std::max(0, layers.rbegin()->first);
    if (last == std::numeric_limits<int>::max())
      throw std::overflow_error("style priority");
    layers.try_emplace(last + 1);
    return last + 1;
  }
  StylePatch merged() const {
    StylePatch result;
    for (const auto& [priority, layer] : layers) {
      result.refine(layer);
    }
    return result;
  }
  void set(int priority, StylePatch patch) { layers[priority] = std::move(patch); }
  void clear(int priority) { layers.erase(priority); }
  Layout resolve(Layout n) const {
    for (auto& layer : layers)
      layer.second.apply(n);
    return n;
  }
  Element resolve(Element n) const {
    for (auto& layer : layers)
      layer.second.apply(n);
    return n;
  }
};
}  // namespace gpui
