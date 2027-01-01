#include "../../src/core/caught.h"
#include <gpui/assets.h>
#include <gpui/image_frames.h>
#include <gpui/scene_cache.h>

#include "suite.h"
namespace g4 {
constexpr std::string_view svg =
    R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1 1"><rect id="box" width="1" height="1" fill="red"/></svg>)";
Bitmap pixel() {
  return std::make_shared<Image>(1, 1, std::vector<unsigned char>{3, 2, 1, 128});
}
std::vector<unsigned char> bmp() {
  std::vector<unsigned char> b(58);
  b[0] = 'B';
  b[1] = 'M';
  b[2] = 58;
  b[10] = 54;
  b[14] = 40;
  b[18] = b[22] = b[26] = 1;
  b[28] = 24;
  b[34] = 4;
  b[54] = 33;
  b[55] = 55;
  b[56] = 77;
  return b;
}
PORT(2) {
  ImageAssets a;
  a.reader = [](auto, auto) {
    return bmp();
  };
  auto x = a.load("asset://a");
  REQUIRE(x == a.load("asset://a") && x != a.load("asset://b"));
}
PORT(74) {
  ReadbackBuffer readback;
  readback.copy(*pixel());
  auto before = readback.pixels.data();
  readback.copy(*pixel());
  REQUIRE(readback.pixels.data() == before && readback.pixels == std::vector<unsigned char>{3, 2, 1, 128});

  SpriteAtlas a(4);
  auto t = a.insert("a", TextureKind::color, pixel);
  REQUIRE(a.extract(t)->bgra == pixel()->bgra);
}
PORT(75) {
  for (unsigned n : {3u, 5u})
    reject([=] {
      Image i(1, 1, std::vector<unsigned char>(n));
    });
  REQUIRE(pixel()->bgra.size() == 4);
}
PORT(76) {
  ImageSequence empty;
  REQUIRE(!empty.image() && frame_duration(empty) == Tick(100));

  reject([] {
    Image i(0, 0, {});
  });
}
PORT(78) {
  auto p = rasterize_svg(svg, 4, 4);
  REQUIRE(p->bgra[0] == 0 && p->bgra[2] == 255 && p->bgra[3] == 255);
}
PORT(79) {
  reject<std::length_error>([] {
    decode_image(bmp(), {}, {100, 0, 16});
  });
}
PORT(80) {
  ImageDecoder d;
  d.extensions["image/demo"] = [](auto, auto, auto) {
    return pixel();
  };
  REQUIRE(d.decode(bmp(), "image/demo", {}, {100, 1, 16})->bgra == pixel()->bgra);
  reject<std::length_error>([&] {
    d.decode(bmp(), "image/demo", {}, {100, 0, 16});
  });
}
PORT(85) {
  auto bytes = bmp();
  bytes[18] = 255;
  bytes[19] = 255;
  bytes.resize(54);
  reject([&] {
    decode_image(bytes, {}, DecodeLimits{1024, 10, 10});
  });

  auto b = bmp();
  b[21] = 1;
  reject([&] {
    decode_image(b);
  });
}
PORT(89) {
  ImageDecoder d;
  d.extensions["image/x-test"] = [](auto, auto, auto) {
    return pixel();
  };
  REQUIRE(d.decode(bmp(), "image/x-test")->bgra == pixel()->bgra);
}
PORT(91) {
  ImageDecoder d;
  d.extensions["image/x"] = [](auto, auto, auto) -> Bitmap {
    throw std::domain_error("codec");
  };
  try {
    d.decode(bmp(), "image/x");
  } catch (const std::domain_error&) {
    const auto& e = gpui::detail::caught<std::domain_error>();
    REQUIRE(std::string(e.what()) == "codec");
    return;
  }
  REQUIRE(false);
}
PORT(92) {
  REQUIRE(decode_image(bmp())->bgra == std::vector<unsigned char>{33, 55, 77, 255});
}
PORT(93) {
  std::vector<unsigned char> rgba{1, 2, 3, 255};
  auto ptr = rgba.data();
  swap_channels(rgba);
  REQUIRE(ptr == rgba.data() && rgba == std::vector<unsigned char>{3, 2, 1, 255});

  auto p = rasterize_svg(svg, 2, 2);
  REQUIRE(p->bgra[2] > p->bgra[0]);
}
PORT(94) {
  ImageDecoder d;
  REQUIRE(d.decode(bmp())->bgra == d.decode(bmp(), "image/bmp")->bgra);
}
PORT(95) {
  ImageDecoder d;
  d.extensions["image/x"] = [](auto, auto, auto) -> Bitmap {
    throw std::domain_error("unsupported");
  };
  std::vector<unsigned char> b(svg.begin(), svg.end());
  reject<std::domain_error>([&] {
    d.decode(b, "image/x");
  });
}
PORT(98) {
  std::istringstream stream(std::string(16384, 'x'));
  REQUIRE(read_limited(stream, 16384).size() == 16384);
  REQUIRE(decode_image(bmp(), {}, {58, 1, 1})->width == 1);
}
PORT(158) {
  SpriteAtlas a(32);
  auto t = a.svg(svg, 8000, 4000);
  REQUIRE(t.width == 32 && t.height == 16);
}
PORT(159) {
  SpriteAtlas a(32);
  auto t = a.svg(svg, 1, 8000);
  REQUIRE(t.width == 1 && t.height == 32 && a.valid(t));
}
PORT(160) {
  SpriteAtlas window(128);
  std::vector<Id> ids;
  for (unsigned size = 1; size <= 9; ++size)
    ids.push_back(window.svg(svg, size, size).id);
  for (unsigned size = 1; size <= 9; ++size)
    REQUIRE(window.svg(svg, size, size).id == ids[size - 1]);

  SpriteAtlas a(128);
  for (unsigned i = 1; i <= 9; i++) {
    auto t = a.svg(svg, i, i);
    REQUIRE(a.svg(svg, i, i).id == t.id);
  }
}
PORT(163) {
  Image i(3, 1, {0, 0, 255, 255, 0, 255, 0, 255, 255, 0, 0, 255});
  auto out = fitted_image(i, 1, 1, ObjectFit::cover);
  REQUIRE(out->bgra[1] == 255 && out->bgra[0] == 0);
}
PORT(164) {
  auto tiny = crop_pixels({0, 0, 100, 100}, {0, 0, 1, 100}, 4, 4);
  REQUIRE(tiny.w == 1 && tiny.h == 4);

  auto out = fitted_image(*pixel(), 1, 12, ObjectFit::cover);
  REQUIRE(out->bgra.front() == 3 && out->bgra.back() == 128);
}
PORT(281) {
  ImageAssets assets;
  assets.reader = [](auto, auto) {
    return std::vector<unsigned char>(svg.begin(), svg.end());
  };
  assets.mime = "image/svg+xml";
  assets.decoder.extensions[assets.mime] = [](auto bytes, auto, auto) {
    return rasterize_svg(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), 20, 15);
  };
  auto tile = assets.load("file://tile.svg");
  REQUIRE(tile->width == 20 && tile->height == 15);

  auto p = rasterize_svg(svg, 20, 15);
  REQUIRE(p->width == 20 && p->height == 15);
}
PORT(282) {
  SpriteAtlas atlas(128);
  auto initial = atlas.svg(svg, 8, 8);
  for (unsigned scale : {1u, 2u, 4u}) {
    auto mask = svg_mask(svg, 8, 8, scale);
    REQUIRE(atlas.svg(svg, mask->width, mask->height).id == initial.id);
  }

  auto a = svg_mask(svg, 8, 8, 1), b = svg_mask(svg, 8, 8, 2);
  REQUIRE(a->width == b->width && a->bgra == b->bgra);
}
PORT(285) {
  Tween t{0, 1, Tick(100), Ease::heartbeat};
  REQUIRE(t.sample({}) == 0 && t.sample(Tick(100)) == 0);
}
PORT(369) {
  REQUIRE(image_mime(" IMAGE/X-foo ; version=1") == "image/x-foo" && !image_mime("text/plain") &&
          !image_mime("image/"));
}
PORT(449) {
  SpriteAtlas a(4);
  reject([&] {
    a.insert("x", TextureKind::color, []() -> Bitmap {
      throw std::runtime_error("codec");
    });
  });
  REQUIRE(!a.contains("x"));
  auto t = a.insert("x", TextureKind::color, pixel);
  REQUIRE(a.insert("x", TextureKind::color, {}).id == t.id);
}
PORT(450) {
  SpriteAtlas a(4);
  auto t = a.insert("x", TextureKind::color, pixel);
  REQUIRE(a.remove("x") && !a.valid(t));
  auto u = a.insert("x", TextureKind::color, pixel);
  a.clear();
  REQUIRE(!a.valid(u) && !a.contains("x"));
}
PORT(451) {
  SpriteAtlas a(4);
  for (auto s : {"aa", "ab", "b"})
    a.insert(s, TextureKind::color, pixel);
  REQUIRE(a.remove_where([](auto s) {
    return s.starts_with("a");
  }) == 2 &&
          a.contains("b") && !a.contains("aa") && !a.contains("ab"));
}
PORT(452) {
  SpriteAtlas a(4);
  a.insert("pic", TextureKind::color, pixel);
  a.remove("pic");
  REQUIRE(!a.take_glyphs_invalidated());
  a.insert("g", TextureKind::subpixel, pixel);
  a.remove("g");
  REQUIRE(a.take_glyphs_invalidated() && !a.take_glyphs_invalidated());
  a.clear();
  REQUIRE(a.take_glyphs_invalidated());
}
PORT(644) {
  ParsedSvg v(svg);
  for (unsigned i : {8, 16, 24}) {
    auto r = v.render(i, i);
    REQUIRE(r->width == i && r->height == i && r->bgra[2] == 255);
  }
}
PORT(645) {
  auto original = rasterize_svg(
      R"(<svg xmlns="http://www.w3.org/2000/svg" width="2" height="2"><rect width="1" height="1" fill="#ff0000"/><rect x="1" width="1" height="1" fill="#0000ff"/></svg>)",
      2,
      2);
  auto resolved = resolve_coverage(*original);
  REQUIRE(near(resolved[0], 128, 1) && resolved[1] == 0 && near(resolved[2], 128, 1) && resolved[3] == 128);

  auto half = svg_mask(
      R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1 1"><rect width=".5" height="1" fill="blue"/></svg>)",
      1,
      1,
      4);
  REQUIRE(near(half->bgra[3], 128, 2));

  auto m = svg_mask(
      R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1 1"><rect width="0.5" height="1" fill="red"/></svg>)",
      1,
      1,
      4);
  REQUIRE(near(m->bgra[3], 128, 2));
}
PORT(646) {
  auto wide = svg_mask(
      R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 4096 1"><rect width="4096" height=".5" fill="red"/></svg>)",
      4096,
      1,
      2);
  REQUIRE(wide->width == 4096 && near(wide->bgra[3], 128, 2));

  auto m = svg_mask(svg, 512, 2);
  REQUIRE(m->width == 512 && m->height == 2);
}
PORT(647) {
  auto p = rasterize_svg(svg, 512, 512);
  REQUIRE(p->bgra.size() == 512 * 512 * 4);
}
PORT(648) {
  SpriteAtlas a(8);
  auto t = a.svg(svg, 99999, 1);
  REQUIRE(t.width == 8 && t.height == 1);
}
PORT(649) {
  SpriteAtlas a(8);
  auto t = a.svg(svg, 10000, 10000);
  REQUIRE(a.extract(t)->bgra.back() == 255);
}
PORT(650) {
  SpriteAtlas a(16);
  auto t = a.svg(svg, 64, 16);
  REQUIRE(t.width == 16 && t.height == 4);
}
PORT(798) {
  SpriteAtlas a(4);
  auto x = a.insert("glyph", TextureKind::mask, pixel);
  REQUIRE(a.insert("glyph", TextureKind::mask, pixel).id == x.id);
  a.clear();
  REQUIRE(!a.valid(x));
}
PORT(881) {
  TextureFrames cache(128);
  for (int i = 0; i < 3; ++i) {
    cache.begin();
    cache.paint(i, pixel(), 256);
    cache.end();
  }
  REQUIRE(cache.items.size() == 1 && cache.items.contains(2));

  ImageCache c(4);
  c.get_or_insert("f1", pixel);
  c.get_or_insert("f2", pixel);
  REQUIRE(!c.contains("f1") && c.contains("f2"));
}
PORT(882) {
  TextureFrames cache(128);
  for (int i = 0; i < 3; ++i) {
    cache.begin();
    cache.paint(i, pixel(), 32);
    cache.end();
  }
  REQUIRE(cache.items.size() == 3);

  ImageCache c(8);
  c.get_or_insert("f1", pixel);
  c.get_or_insert("f2", pixel);
  REQUIRE(c.contains("f1") && c.contains("f2"));
}
PORT(883) {
  ImageCache c(8);
  for (auto k : {"a", "b", "a", "c"})
    c.get_or_insert(k, pixel);
  REQUIRE(c.contains("a") && !c.contains("b") && c.contains("c"));
}
PORT(891) {
  SpriteAtlas a(8);
  REQUIRE(a.svg(svg, 10, 10).id == a.svg(svg, 20, 20).id);
}
PORT(892) {
  SpriteAtlas window(32);
  auto tile = window.svg(svg, 512, 256);
  REQUIRE(tile.width == 32 && tile.height == 16);

  SpriteAtlas a(16);
  auto t = a.svg(svg, 64, 64);
  REQUIRE(t.width <= a.max_dimension() && t.height <= a.max_dimension());
}
PORT(893) {
  SpriteAtlas a(8);
  auto t = a.svg(svg, 24, 24);
  REQUIRE(t.kind == TextureKind::mask && t.width == 8 && t.height == 8);
}
PORT(896) {
  TextureFrames cache(64);
  cache.paint(1, pixel(), 64);
  cache.paint(2, pixel(), 64);
  cache.begin();
  cache.end();
  REQUIRE(!cache.items.contains(1) && cache.items.contains(2));

  SpriteAtlas a(8);
  a.insert("small", TextureKind::color, pixel);
  REQUIRE(a.texture_bytes() == 256);
}
}  // namespace g4
