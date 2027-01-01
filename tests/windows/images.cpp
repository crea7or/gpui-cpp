#include <gpui/graphics.h>
#include <gpui/ui.h>

#include <array>
#include <clocale>
#include <fstream>
#include <iostream>
#include <locale>
#include <semaphore>
#include <span>
using namespace gpui;
constexpr std::chrono::seconds transferTimeout{5};
#define CHECK(x) ((x) ? void() : throw std::runtime_error(#x))
int main(int argc, char** argv) {
  const std::span args(argv, static_cast<size_t>(argc));
  try {
    // Two RGBA pixels, opaque red and half-alpha green.
    constexpr auto png = std::to_array<unsigned char>(
        {137, 80,  78,  71,  13, 10, 26,  10,  0, 0,   0,  13,  73,  72,  68,  82, 0,   0,  0,   2,
         0,   0,   0,   1,   8,  6,  0,   0,   0, 244, 34, 127, 138, 0,   0,   0,  20,  73, 68,  65,
         84,  120, 1,   1,   9,  0,  246, 255, 0, 255, 0,  0,   255, 0,   255, 0,  128, 16, 121, 3,
         126, 54,  160, 104, 96, 0,  0,   0,   0, 73,  69, 78,  68,  174, 66,  96, 130});
    auto bitmap = decode_png(png);
    CHECK(decode_image(png)->bgra == bitmap->bgra);
    std::vector<unsigned char> bmp(58);
    bmp[0] = 'B';
    bmp[1] = 'M';
    bmp[2] = 58;
    bmp[10] = 54;
    bmp[14] = 40;
    bmp[18] = 1;
    bmp[22] = 1;
    bmp[26] = 1;
    bmp[28] = 24;
    bmp[34] = 4;
    bmp[54] = 33;
    bmp[55] = 55;
    bmp[56] = 77;
    CHECK(decode_image(bmp)->bgra == std::vector<unsigned char>({33, 55, 77, 255}));
    try {
      decode_image(png, {}, DecodeLimits{1024, 1, 16});
      return 1;
    } catch (const std::length_error&) {}
    int reads = 0, hits = 0;
    ImageAssets assets;
    assets.reader = [&](auto uri, auto) {
      CHECK(uri == "asset://blue");
      ++reads;
      return bmp;
    };
    assets.logger = [&](auto, bool hit) {
      hits += int(hit);
    };
    auto firstAsset = assets.load("asset://blue");
    CHECK(assets.load("asset://blue") == firstAsset && reads == 1 && hits == 1);
    std::stop_source cancelled;
    cancelled.request_stop();
    CHECK(!assets.load("asset://blue", cancelled.get_token()));
    SpriteAtlas sprites(4);
    auto tile = sprites.insert("pixel", TextureKind::color, [&] {
      return bitmap;
    });
    CHECK(sprites.valid(tile) && sprites.texture_bytes() == 64 && sprites.extract(tile)->bgra == bitmap->bgra);
    auto mask = sprites.svg(
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 4 4"><rect width="4" height="4" fill="red"/></svg>)",
        4,
        4);
    CHECK(sprites.valid(tile) && sprites.extract(tile)->bgra == bitmap->bgra && sprites.valid(mask) &&
          sprites.extract(mask)->bgra[0] == 255);
    auto retained = sprites.snapshot();
    sprites.clear();
    CHECK(retained->bgra[2] == 255 && !sprites.valid(mask) && !sprites.valid(tile) &&
          sprites.take_glyphs_invalidated() && !sprites.take_glyphs_invalidated());
    CHECK(bitmap->width == 2 && bitmap->height == 1 && bitmap->bgra[2] == 255 && bitmap->bgra[5] == 128 &&
          bitmap->bgra[7] == 128);
    try {
      decode_png(std::span(png).first(8));
      return 1;
    } catch (const std::exception&) {}
    try {
      rasterize_svg("not svg", 32, 32);
      return 1;
    } catch (const std::invalid_argument&) {}
    auto icon = rasterize_svg(
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32"><path fill="#0000ff" d="M0 0 H32 V32 H0 Z"/></svg>)",
        32,
        32);
    CHECK(icon->bgra[0] == 255 && icon->bgra[3] == 255);
    auto local = rasterize_svg(
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 4 4"><defs><rect id="box" width="2" height="2" fill="red"/></defs><use href="#box" x="2"/></svg>)",
        4,
        4);
    CHECK(!local->bgra[3] && local->bgra[10] == 255 && local->bgra[11] == 255);
    {
      // An application locale with a decimal comma must not change SVG numbers.
      struct Comma : std::numpunct<wchar_t> {
        wchar_t do_decimal_point() const override { return L','; }
      };
      struct Restore {
        std::locale global = std::locale();
        Restore() = default;
        Restore(const Restore&) = delete;
        Restore& operator=(const Restore&) = delete;
        Restore(Restore&&) = delete;
        Restore& operator=(Restore&&) = delete;
        ~Restore() {
          std::locale::global(global);
          std::setlocale(LC_ALL, "C");
        }
      } restore;
      auto draw = [] {
        return rasterize_svg(
            R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0.5 0.5 39.5 39.5" width="39.5" height="39.5"><rect x="1.5" y="1.5" width="4.5" height="4.5"/><text x="1.5" y="30" font-size="12.5px">Hi</text></svg>)",
            40,
            40);
      };
      const auto expected = draw()->bgra;
      CHECK(std::setlocale(LC_ALL, "de-DE"));
      std::locale::global(std::locale(std::locale::classic(), new Comma));
      CHECK(std::string_view(std::localeconv()->decimal_point) == ",");
      CHECK(draw()->bgra == expected);
    }
    for (auto invalid : {R"(<svg><use href="file.svg#box"/></svg>)", R"(<svg><use id="box" href="#box"/></svg>)"}) {
      try {
        rasterize_svg(invalid, 4, 4);
        return 1;
      } catch (const std::invalid_argument&) {}
    }
    using Op = PathCommand::Op;
    constexpr size_t curveCommands = 5;
    std::array<PathCommand, curveCommands> curve{{{Op::move, {4, 4}},
                                                  {Op::line, {28, 4}},
                                                  {Op::quadratic, {28, 28}, {31, 16}},
                                                  {Op::cubic, {4, 28}, {24, 30}, {8, 30}},
                                                  {Op::close}}};
    auto filled = rasterize_path(curve, 32, 32, 0x00ff00);
    auto stroke = rasterize_path(std::span(curve).first(4), 32, 32, 0xff0000, 2);
    CHECK(filled->bgra[(16 * 32 + 16) * 4 + 1] == 255 && !filled->bgra[3]);
    CHECK(stroke->bgra[(4 * 32 + 16) * 4 + 2] == 255 && !stroke->bgra[(16 * 32 + 16) * 4 + 3]);
    try {
      rasterize_path(std::span(curve).first(4), 32, 32, 0);
      return 1;
    } catch (const std::invalid_argument&) {}
    App app;
    Entity<Bitmap> asset(app, {});
    Task load;
    // 1 x 65 grayscale, black through row 64 and white on the last row.
    constexpr auto tall = std::to_array<unsigned char>(
        {137, 80, 78,  71, 13,  10, 26,  10,  0,   0,   0,  13,  73, 72, 68, 82, 0,   0,  0,  1,   0,  0,   0,   65, 8,
         0,   0,  0,   0,  53,  38, 145, 57,  0,   0,   0,  141, 73, 68, 65, 84, 120, 1,  1,  130, 0,  125, 255, 0,  0,
         0,   0,  0,   0,  0,   0,  0,   0,   0,   0,   0,  0,   0,  0,  0,  0,  0,   0,  0,  0,   0,  0,   0,   0,  0,
         0,   0,  0,   0,  0,   0,  0,   0,   0,   0,   0,  0,   0,  0,  0,  0,  0,   0,  0,  0,   0,  0,   0,   0,  0,
         0,   0,  0,   0,  0,   0,  0,   0,   0,   0,   0,  0,   0,  0,  0,  0,  0,   0,  0,  0,   0,  0,   0,   0,  0,
         0,   0,  0,   0,  0,   0,  0,   0,   0,   0,   0,  0,   0,  0,  0,  0,  0,   0,  0,  0,   0,  0,   0,   0,  0,
         0,   0,  0,   0,  0,   0,  0,   0,   0,   0,   0,  0,   0,  0,  0,  0,  0,   0,  0,  0,   0,  0,   0,   0,  0,
         0,   0,  255, 1,  129, 1,  0,   107, 234, 193, 89, 0,   0,  0,  0,  73, 69,  78, 68, 174, 66, 96,  130});
    auto full = decode_png(tall);
    CHECK(full && full->bgra[63 * 4] == 0 && full->bgra[64 * 4] == 255);
    unsigned completed = 0;
    bool partial = false;
    std::binary_semaphore started(0), resume(0);
    load.start_for(
        app,
        asset,
        [&](std::stop_token stop) {
          auto result = decode_png(tall, stop, [&](unsigned rows, unsigned) {
            completed = rows;
            if (rows == 64) {
              started.release();
              if (!resume.try_acquire_for(transferTimeout))
                throw std::runtime_error("decode cancellation timeout");
            }
          });
          partial = bool(result);
          return result;
        },
        [](Bitmap& current, Bitmap ready) {
          current = std::move(ready);
        });
    CHECK(started.try_acquire_for(transferTimeout));
    load.cancel();
    resume.release();
    load.wait();
    CHECK(completed == 64 && !partial);
    app.pump();
    asset.read(app, [](auto& value) {
      CHECK(!value);
    });
    for (int i = 0; i < 2; ++i) {
      load.start_for(
          app,
          asset,
          [&](std::stop_token) {
            return decode_png(png);
          },
          [](Bitmap& current, Bitmap ready) {
            current = std::move(ready);
          });
      load.wait();
      if (!i)
        load.cancel();
      app.pump();
      asset.read(app, [&](auto& result) {
        CHECK(bool(result) == bool(i));
      });
    }
    Scene s;
    s.add({1, {0, 0, 64, 32}, "", Role::label, 0, 0});
    s.nodes.back().image = bitmap;
    s.add({2, {64, 0, 32, 32}, "", Role::label, 0, 8});
    s.nodes.back().image = icon;
    s.add({3, {96, 0, 32, 32}, "", Role::label, 0xffffff, 0});
    auto& style = s.nodes.back();
    style.borderWidth = 2;
    style.borderColor = 0xff0000;
    style.gradient = 0;
    for (Id i = 0; i < 132; ++i) {
      s.add({4 + i, {0, 32, 1, 1}, "", Role::label, 0, 0});
      s.nodes.back().image = std::make_shared<Image>(1, 1, std::vector<unsigned char>{0, 0, 255, 255});
    }
    auto after = s.nodes.front();
    after.bounds.y = 34;
    s.add(after);
    auto masked = after;
    masked.id = 200;
    masked.bounds.x = 64;
    masked.image = masked_image(*bitmap, Image(2, 1, {0, 0, 0, 0, 0, 0, 0, 128}));
    CHECK(masked.image->bgra[5] == 64 && masked.image->bgra[7] == 64);
    s.add(masked);
    s.add({201, {0, 68, 128, 52}, "", Role::label, 0xffffff, 0});
    s.add({202, {12, 76, 104, 32}, "GPUI", Role::label, 0x203040, 6});
    s.nodes.back().shadowBlur = 6;
    s.nodes.back().underline = true;
    for (float scale : {1.f, 1.25f, 1.5f, 2.f}) {
      std::vector<unsigned char> reference;
      for (auto mode : {Mode::hardware, Mode::warp}) {
        unsigned width = unsigned(128 * scale);
        auto data = render_bgra(s, width, unsigned(120 * scale), scale, mode);
        auto pixel = [&](int x, int y) {
          auto p = std::span(data).subspan(
              4 * (width * unsigned(static_cast<float>(y) * scale) + unsigned(static_cast<float>(x) * scale)), 4);
          return (p[2] << 16) | (p[1] << 8) | p[0];
        };
        CHECK(pixel(8, 16) == 0xff0000 && pixel(48, 16) == 0x008000 && pixel(80, 16) == 255);
        CHECK(pixel(64, 0) == 0x101923 && pixel(96, 12) == 0xff0000 && pixel(110, 5) > pixel(110, 26));
        CHECK(pixel(8, 50) == 0xff0000);
        CHECK(pixel(72, 50) == 0 && pixel(112, 50) == 0x004000);
        CHECK(pixel(64, 118) == 0xffffff && pixel(64, 109) < 0xffffff && pixel(64, 109) > 0x808080 &&
              pixel(105, 92) == 0x203040);
        unsigned ink = 0;
        for (int y = 78; y < 106; ++y)
          for (int x = 16; x < 72; ++x)
            if (pixel(x, y) > 0x909090)
              ++ink;
        CHECK(ink > 20);
        if (argc == 3 && std::string_view(args[1]) == "--capture") {
          auto suffix = mode == Mode::hardware ? "-intel.bgra" : "-warp.bgra";
          std::ofstream file(std::string(args[2]) + std::to_string(int(scale * 100)) + suffix, std::ios::binary);
          if (!file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size())))
            throw std::runtime_error("scene capture failed");
        }
        if (reference.empty())
          reference = data;
        else {
          CHECK(reference.size() == data.size());
          int peak = 0;
          size_t at = 0, failures = 0;
          for (size_t i = 0; i < data.size(); ++i) {
            int difference = std::abs(int(reference[i]) - int(data[i]));
            if (difference > 1)
              ++failures;
            if (difference > peak) {
              peak = difference;
              at = i;
            }
          }
          std::cout << "scale " << scale << " outliers " << failures << " max " << peak << " at " << (at / 4) % width
                    << "," << (at / 4) / width << " values " << int(reference[at]) << "/" << int(data[at]) << "\n";
          CHECK(peak <= 1);
        }
      }
    }
    std::cout << "PNG, SVG path, async cancellation, rounded image, gradient, "
                 "border and cache eviction passed\n";
  } catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
  }
}
