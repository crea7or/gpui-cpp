#include "../../src/core/caught.h"
#include <gpui/image_frames.h>
#include <gpui/text_frames.h>

#include <array>

#include "suite.h"
namespace g4 {
std::vector<unsigned char> tiff(unsigned orientation) {
  std::vector<unsigned char> data;
  auto word = [&](unsigned v) {
    data.push_back(static_cast<unsigned char>(v));
    data.push_back(static_cast<unsigned char>(v >> 8));
  };
  auto number = [&](unsigned v) {
    word(v);
    word(v >> 16);
  };
  auto tag = [&](unsigned key, unsigned value) {
    word(key);
    word(3);
    number(1);
    number(value);
  };
  word(0x4949);
  word(42);
  number(8);
  word(10);
  tag(256, 2);
  tag(257, 1);
  tag(258, 8);
  tag(259, 1);
  tag(262, 1);
  tag(273, 134);
  tag(274, orientation);
  tag(277, 1);
  tag(278, 1);
  tag(279, 2);
  number(0);
  word(0xff00);
  return data;
}
PORT(77) {
  auto img = decode_image(tiff(6));
  REQUIRE(img->width == 1 && img->height == 2 && img->bgra[0] == 0 && img->bgra[4] == 255);
  auto flip = decode_image(tiff(2));
  REQUIRE(flip->width == 2 && flip->bgra[0] == 255 && flip->bgra[4] == 0);
}
std::vector<unsigned char> gif() {
  return {'G', 'I', 'F', '8', '9', 'a', 2, 0, 2, 0, 128, 0, 0, 255, 0, 0, 0, 0,
          0,   44,  1,   0,   1,   0,   1, 0, 1, 0, 0,   2, 2, 68,  1, 0, 59};
}
void over_limit(std::vector<unsigned char> payload, std::string_view reason) {
  try {
    decode_image(payload, {}, {4096, 3, 16});
  } catch (const std::length_error&) {
    const auto& e = gpui::detail::caught<std::length_error>();
    REQUIRE(std::string_view(e.what()) == reason);
    return;
  }
  REQUIRE(false);
}
std::vector<unsigned char> webp(bool animated) {
  std::vector<unsigned char> data{'R', 'I', 'F', 'F', 22, 0, 0, 0, 'W', 'E', 'B', 'P', 'V', 'P', '8',
                                  'X', 10,  0,   0,   0,  0, 0, 0, 0,   1,   0,   0,   1,   0,   0};
  data[20] = animated ? 2 : 0;
  return data;
}
PORT(81) {
  over_limit(webp(false), "WebP canvas");
}
PORT(82) {
  over_limit(webp(true), "WebP canvas");
}
PORT(83) {
  over_limit(gif(), "GIF canvas");
  auto image = decode_image(gif(), {}, {4096, 4, 16});
  REQUIRE(image && image->width == 2 && image->height == 2);
}
PORT(84) {
  auto data = gif();
  REQUIRE(decode_image(data)->width == 2);
  data[24] = 8;
  reject<std::invalid_argument>([&] {
    decode_image(data);
  });
}
PORT(938) {
  auto bytes = gif();
  bytes[6] = bytes[7] = 255;
  try {
    clipboard_png(bytes);
    REQUIRE(false);
  } catch (const std::length_error&) {
    const auto& e = gpui::detail::caught<std::length_error>();
    REQUIRE(std::string(e.what()).find("canvas exceeds") != std::string::npos);
  }

  auto data = gif();
  data[6] = 255;
  data[7] = 255;
  reject([&] {
    decode_image(data);
  });
}
PORT(940) {
  auto png = clipboard_png(gif());
  auto roundtrip = decode_png(png);
  REQUIRE(roundtrip->width == 2 && roundtrip->height == 2 && roundtrip->bgra[3] == 0 && roundtrip->bgra[14] == 255 &&
          roundtrip->bgra[15] == 255);

  auto image = decode_image(gif());
  REQUIRE(image->width == 2 && image->height == 2 && image->bgra[3] == 0 && image->bgra[15] == 255 &&
          image->bgra[14] == 255);
}
struct Batch {
  SpriteAtlas atlas{16};
  SpriteBatch batch;
  AtlasTile tile;
  Batch() {
    tile = atlas.insert("m", TextureKind::mask, [] {
      return std::make_shared<Image>(2, 2, std::vector<unsigned char>(16, 255));
    });
    batch.items.push_back({tile, {2, 4, 6, 8}, 0xffffff, 0, 1});
  }
  Rect at(int t) {
    Scene s;
    batch.paint_at(s, atlas, Tick(t));
    return s.nodes.at(0).bounds;
  }
};
PORT(283) {
  Batch b;
  b.batch.animations[1] = {Tick{}, Tween{0, 1, Tick(100), Ease::linear}, {}, Matrix::rotate(1.5707963f)};
  auto before = b.at(0), after = b.at(100);
  REQUIRE(before.w == 6 && near(after.w, 8, .1) && b.atlas.valid(b.tile));
}
PORT(284) {
  Tween alpha{.4f, 0, Tick(1000), Ease::linear};
  Tween scale{1, 1.5f, Tick(1000), Ease::quint};
  REQUIRE(near(alpha.sample(Tick(500)), .2) && near(scale.sample(Tick(500)), 1.484375));

  Tween x{0, 10, Tick(100), Ease::linear}, y{0, 10, Tick(100), Ease::smooth};
  REQUIRE(!near(x.sample(Tick(25)), y.sample(Tick(25))));

  Batch b;
  b.batch.animations[1] = {Tick{}, Tween{0, 1, Tick(100), Ease::linear}, {}, {2, 0, 0, 3, 4, 8}};
  auto r = b.at(50);
  REQUIRE(r == Rect{5, 12, 9, 16});
}
PORT(888) {
  SpriteAtlas scaled(32);
  auto load = []() {
    return std::make_shared<Image>(1, 1, std::vector<unsigned char>{0, 0, 0, 255});
  };
  scaled.insert("glyph:1", TextureKind::mask, load);
  scaled.insert("svg:1", TextureKind::color, load);
  scaled.insert("image:1", TextureKind::color, load);
  auto removed = scaled.remove_where([](auto k) {
    return k.starts_with("glyph:") || k.starts_with("svg:");
  });
  REQUIRE(removed == 2 && scaled.contains("image:1"));

  Batch view;
  view.atlas.clear();
  REQUIRE(!view.atlas.valid(view.tile));

  Batch b;
  auto tile = b.tile;
  b.atlas.clear();
  REQUIRE(!b.atlas.valid(tile) && b.atlas.take_glyphs_invalidated());
}
PORT(897) {
  TextureFrames cache(128);
  cache.paint(1, decode_image(gif()), 256);
  cache.begin();
  cache.end();
  REQUIRE(cache.items.empty());

  SpriteAtlas a(4);
  auto tile = a.insert("f", TextureKind::color, [] {
    return std::make_shared<Image>(8, 8, std::vector<unsigned char>(256));
  });
  REQUIRE(a.valid(tile) && a.texture_bytes() == 64 + 256);
  a.remove("f");
  REQUIRE(a.texture_bytes() == 64);
}
PORT(214) {
  for (float pad : {.1f, .25f, .5f, .75f})
    REQUIRE(ScrollInfo{0, 100 + pad, 100 + pad}.limit() == 0);

  ScrollInfo s{0, 100.25f, 100.25f};
  REQUIRE(!s.limit());
}
PORT(182) {
  VirtualList v;
  v.replace({1, 2, 3}, [](Id id) {
    return id == 2 ? 0.f : 20.f;
  });
  v.scroll = 20;
  REQUIRE(v.visible(20).first == 2);
}
PORT(280) {
  int reads = 0;
  ImageAssets store;
  store.reader = [&](auto, auto) {
    ++reads;
    return gif();
  };
  auto first = store.load("file://virtual/tile.gif");
  REQUIRE(store.load("file://virtual/tile.gif") == first && reads == 1);
  store.cache.remove("file://virtual/tile.gif");
  store.load("file://virtual/tile.gif");
  REQUIRE(reads == 2);

  ImageAssets a;
  a.reader = [](auto, auto) {
    return gif();
  };
  auto p = a.load("file://image.gif");
  REQUIRE(p->width == 2 && p->height == 2);
}
PORT(781) {
  Window w;
  w.scene.add(button());
  w.state<int>(1) = 5;
  reject([&] {
    w.state<std::string>(1);
  });
  REQUIRE(w.state<int>(1) == 5);
}
}  // namespace g4

#include <gpui/assets.h>
#include <gpui/extended_images.h>
namespace g4 {
static std::vector<unsigned char> reference_bytes(const char* path, std::string_view token) {
  auto bytes = read_asset(std::filesystem::path(G4_PIN) / path, 4 * 1024 * 1024);
  std::string file(bytes.begin(), bytes.end());
  auto at = file.find(token);
  REQUIRE(at != file.npos);
  at += token.size();
  auto end = file.find(']', at);
  REQUIRE(end != file.npos);
  auto list = file.substr(at, end - at);
  std::replace(list.begin(), list.end(), ',', ' ');
  std::istringstream in(list);
  std::vector<unsigned char> result;
  unsigned v{};
  while (in >> std::setbase(0) >> v) {
    REQUIRE(v < 256);
    result.push_back(static_cast<unsigned char>(v));
  }
  REQUIRE(!result.empty());
  return result;
}
PORT(86) {
  auto frames = web_frames(reference_bytes("src/assets/image.rs", "const ANIMATED_WEBP: &[u8] = &["));
  REQUIRE(frames.size() == 2);
  ImageDecoder decoder;
  for (size_t i = 0; i < 2; ++i) {
    auto& f = frames[i];
    REQUIRE(f.width == 1 && f.height == 1 && f.duration == Tick(100));
    REQUIRE(decoder.supports_webp());
    {
      auto p = decoder.decode(f.riff);
      REQUIRE(p && p->width == 1 && p->height == 1 && (i == 0 ? p->bgra[2] > p->bgra[0] : p->bgra[0] > p->bgra[2]));
    }
  }
}
PORT(87) {
  std::vector<unsigned char> dds(136);
  std::memcpy(dds.data(), "DDS ", 4);
  dds[4] = 124;
  dds[12] = dds[16] = 4;
  dds[76] = 32;
  std::memcpy(std::span(dds).subspan(84, 4).data(), "DXT1", 4);
  dds[129] = 248;
  ImageDecoder d;
  for (auto mime : {"", "image/vnd-ms.dds"}) {
    auto p = d.decode(dds, mime);
    REQUIRE(p->bgra.size() == 64);
    for (int i = 0; i < 64; i += 4)
      REQUIRE(!p->bgra[i] && !p->bgra[i + 1] && p->bgra[i + 2] == 255 && p->bgra[i + 3] == 255);
  }
  dds.pop_back();
  reject([&] {
    d.decode(dds);
  });
}
PORT(88) {
  ImageDecoder decoder;
  auto fixture = read_asset(G4_PIN "/src/assets/red.avif", 1000000);
  bool called = false;
  decoder.extensions["image/avif"] = [&](auto, auto, auto) {
    called = true;
    return decode_image(gif());
  };
  REQUIRE(decoder.decode(fixture, "image/avif") && called);

  auto bytes = read_asset(G4_PIN "/src/assets/red.avif", 1000000);
  ImageDecoder d;
  REQUIRE(!d.extensions.contains("image/avif"));
  for (auto mime : {"", "image/avif"})
    reject([&] {
      d.decode(bytes, mime);
    });
}
PORT(90) {
  auto has = [](std::string_view s) {
    return std::find(std::begin(detectable_images), std::end(detectable_images), s) != std::end(detectable_images);
  };
  REQUIRE(has("png") && has("dds") && !has("tga"));
}
PORT(651) {
  auto full = rasterize_svg(
      R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 800 533"><filter id="m" width="30%"><feDisplacementMap scale="2"/></filter><rect width="800" height="533" filter="url(#m)" fill="red"/></svg>)svg",
      1600,
      1066);
  REQUIRE(full->width == 1600 && full->height == 1066 && full->bgra[4 * (880 * 1600 + 1122) + 3] == 255);

  auto p = rasterize_svg(
      R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 80 50"><filter id="map" width="50%"><feDisplacementMap scale="2"/></filter><rect width="80" height="50" filter="url(#map)" fill="red"/></svg>)svg",
      160,
      100);
  REQUIRE(p && p->width == 160 && p->height == 100 && p->bgra[4 * (50 * 160 + 80) + 3] == 255);
}
PORT(652) {
  auto data = reference_bytes("src/svg_renderer.rs", "let svgz = [");
  std::string icon(data.begin(), data.end());
  auto p = rasterize_svg(icon, 6, 4);
  REQUIRE(p->width == 6 && p->height == 4);
  icon[icon.size() - 8] ^= 1;
  reject([&] {
    rasterize_svg(icon, 6, 4);
  });
}
PORT(657) {
  auto fixture = std::make_shared<WindowsFont>(read_asset(G4_PIN "/test_fonts/GpuiTestFormat13.ttf", 1048576));
  ParsedSvg parsed(
      R"(<svg xmlns="http://www.w3.org/2000/svg" width="64" height="32"><text x="2" y="20">Å</text><text x="32" y="20" font-family="Fallback">&#xE000;</text></svg>)",
      [&](const ParsedSvg::FontRequest& req) -> std::shared_ptr<const WindowsFont> {
        return req.family == L"Fallback" ? fixture : nullptr;
      });
  REQUIRE(parsed.labels.size() == 2 && parsed.labels[0].face->glyph(U'Å', 16, false).index &&
          parsed.labels[1].face == fixture && parsed.labels[1].value == L"\ue000");
  auto result = parsed.render(64, 32);
  REQUIRE(result);

  auto data = read_asset(G4_PIN "/test_fonts/GpuiTestFormat13.ttf", 1048576);
  WindowsFont fallback(data);
  REQUIRE(fallback.glyph(0xe000, 16, false).index != 0);
}
PORT(703) {
  for (int step = -40; step <= 40; ++step) {
    float top = 100 + static_cast<float>(step) * 1.75f;
    std::array<Rect, 2> rows{{{0, top, 24, 20}, {0, top + 20, 24, 20}}};
    auto visible = visible_rows(rows, {0, 100, 100, 40});
    for (size_t i = 0; i < 2; ++i) {
      bool painted = std::find(visible.begin(), visible.end(), i) != visible.end();
      REQUIRE(painted == (rows.at(i).y < 140 && rows.at(i).y + 20 > 100));
    }
  }

  auto a = windows_text()->shape("clipped text", 200, false, 18);
  auto glyphs = a->runs();
  REQUIRE(!glyphs.empty() && !glyphs.front().glyphs.empty());
  auto clip = a->selection(0, 2);
  REQUIRE(!clip.empty() && a->runs().front().glyphs.size() == glyphs.front().glyphs.size());
}
}  // namespace g4
