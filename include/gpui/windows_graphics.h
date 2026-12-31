#pragma once
#include <gpui/assets.h>
#include <gpui/graphics.h>
#include <gpui/motion.h>
#include <gpui/text.h>
#ifdef GPUI_HAS_WINDOWS
struct ID3D11Device;
struct ID3D11Texture2D;
namespace gpui {
// Operations use the caller's immediate context on its owning thread.
// Shared textures must be synchronized by the producer before snapshot.
class NativeTexture {
  struct Impl;
  std::shared_ptr<Impl> impl;

 public:
  explicit NativeTexture(ID3D11Texture2D*);
  static NativeTexture upload(ID3D11Device*, const Image&);
  static NativeTexture shared(ID3D11Device*, void* dxgiHandle);
  ID3D11Texture2D* get() const;
  Bitmap snapshot() const;
};
class ParsedSvg {
  struct Impl;
  std::shared_ptr<Impl> impl;

 public:
  struct FontRequest {
    std::wstring family, weight, style;
    float size;
  };
  using FontResolver = std::function<std::shared_ptr<const WindowsFont>(const FontRequest&)>;
  explicit ParsedSvg(std::string_view source, FontResolver resolve = {});
  ~ParsedSvg() = default;
  Size intrinsic_size() const;
  ParsedSvg(const ParsedSvg&) = delete;
  ParsedSvg(ParsedSvg&&) = delete;
  ParsedSvg& operator=(ParsedSvg&&) = delete;
  ParsedSvg& operator=(const ParsedSvg&) = delete;
  struct Text {
    std::wstring value;
    std::shared_ptr<const WindowsFont> face;
    Rect bounds;
    float size;
    uint32_t color;
    bool fromMarkup = false;
  };
  std::vector<Text> labels;
  Bitmap render(unsigned width, unsigned height, float opacity = 1) const;
  void fill(std::wstring_view id, uint32_t rgb);
};
class Svg {
  std::string source;
  Transformation transform;
  std::optional<TimedTransformation> motion;

 public:
  static float measure_text_width(TextSystem& text, const std::string& value, float size) {
    return text.shape_line(value, size)->width();
  }
  Svg& data(std::string xml) {
    source = std::move(xml);
    return *this;
  }
  Svg& external_path(const std::filesystem::path& file) {
    auto bytes = read_asset(file, Image::maxBytes);
    source.assign(bytes.begin(), bytes.end());
    return *this;
  }
  Svg& path(ImageAssets& assets, std::string_view name) {
    if (!assets.reader)
      throw std::logic_error("missing SVG source");
    auto bytes = assets.reader(name, {});
    source.assign(bytes.begin(), bytes.end());
    return *this;
  }
  Svg& with_transformation(Transformation value) {
    transform = value;
    motion.reset();
    return *this;
  }
  Svg& with_timed_transformation(TimedTransformation value) {
    motion = std::move(value);
    return *this;
  }
  Size intrinsic_size() const { return ParsedSvg(source).intrinsic_size(); }
  Bitmap render(unsigned w, unsigned h, Tick elapsed = {}) const {
    auto t = motion ? motion->sample(elapsed) : transform;
    auto image = ParsedSvg(source).render(w, h, t.opacity);
    auto matrix = t.matrix({float(w) / 2, float(h) / 2});
    if (matrix.a == 1 && matrix.d == 1 && !matrix.b && !matrix.c && !matrix.x && !matrix.y)
      return image;
    auto det = matrix.a * matrix.d - matrix.b * matrix.c;
    std::vector<unsigned char> output(image->bgra.size());
    if (det != 0)
      for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < w; ++x) {
          auto dx = float(x) + .5f - matrix.x, dy = float(y) + .5f - matrix.y;
          auto sx = (dx * matrix.d - dy * matrix.c) / det, sy = (dy * matrix.a - dx * matrix.b) / det;
          if (sx >= 0 && sy >= 0 && sx < float(w) && sy < float(h))
            std::copy_n(
                image->bgra.data() + 4 * (size_t(sy) * w + size_t(sx)), 4, output.data() + 4 * (size_t(y) * w + x));
        }
    return std::make_shared<Image>(w, h, std::move(output));
  }
};
inline Svg svg() {
  return {};
}
uint64_t image_id(const Image&);
static constexpr uint32_t defaultInk = 0xffffff;
Bitmap sprite(const SpriteAtlas&, const AtlasTile&, uint32_t ink = defaultInk, uint32_t background = 0);
struct SpriteBatch {
  struct Item {
    AtlasTile tile;
    Rect bounds;
    uint32_t ink = 0, background = 0;
    Id animation = 0;
  };
  struct Motion {
    Tick start{};
    Tween progress;
    Matrix from, to;
  };
  std::map<Id, Motion> animations;
  std::vector<Item> items;
  void paint_at(Scene&, const SpriteAtlas&, Tick now) const;
  void paint(Scene&, const SpriteAtlas&) const;
};
}  // namespace gpui
#endif
