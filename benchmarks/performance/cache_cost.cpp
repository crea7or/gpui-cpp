// Run in a fresh process per adapter. Count live CRT allocation sizes, including
// allocations made by the static library but excluding the Windows SDK DLLs.
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <gpui/application.h>
#include <gpui/layout_cache.h>
#include <gpui/interaction.h>
#include <gpui/d3d11_renderer.h>
#include <gpui/host_services.h>
#include <gpui/frame_policy.h>
#include <gpui/text_frames.h>
#include <gpui/windows_graphics.h>
#include "../../src/cache_probe.h"
#include "q01/behaviors.h"
#include <atomic>
#include <cstdio>
#include <malloc.h>
#include <new>

namespace {
std::atomic<long long> live{};
void* allocateBlock(size_t n, size_t align = 0) {
  auto p = align ? _aligned_malloc(n ? n : 1, align) : std::malloc(n ? n : 1);
  if (!p)
    throw std::bad_alloc();
  live += static_cast<long long>(align ? _aligned_msize(p, align, 0) : _msize(p));
  return p;
}
void releaseBlock(void* p, size_t align = 0) noexcept {
  if (!p)
    return;
  live -= static_cast<long long>(align ? _aligned_msize(p, align, 0) : _msize(p));
  if (align)
    _aligned_free(p);
  else
    std::free(p);
}
}  // namespace
void* operator new(size_t n) {
  return allocateBlock(n);
}
void* operator new(size_t n, std::align_val_t a) {
  return allocateBlock(n, size_t(a));
}
void operator delete(void* p) noexcept {
  releaseBlock(p);
}
void operator delete(void* p, std::align_val_t a) noexcept {
  releaseBlock(p, size_t(a));
}
void operator delete(void* p, size_t) noexcept {
  releaseBlock(p);
}
void operator delete(void* p, size_t, std::align_val_t a) noexcept {
  releaseBlock(p, size_t(a));
}
void* operator new[](size_t n) {
  return allocateBlock(n);
}
void* operator new[](size_t n, std::align_val_t a) {
  return allocateBlock(n, size_t(a));
}
void operator delete[](void* p) noexcept {
  releaseBlock(p);
}
void operator delete[](void* p, std::align_val_t a) noexcept {
  releaseBlock(p, size_t(a));
}
void operator delete[](void* p, size_t) noexcept {
  releaseBlock(p);
}
void operator delete[](void* p, size_t, std::align_val_t a) noexcept {
  releaseBlock(p, size_t(a));
}
namespace {
using namespace gpui;
using Counter = diagnostics::CacheProbe::Counter;
diagnostics::CacheProbe probe;
diagnostics::Timings stats;
void check(bool ok, const char* error) {
  if (!ok)
    throw std::runtime_error(error);
}
struct Sample {
  long long base = live.load();
  void row(const char* name, const char* phase, Counter& c) const {
    auto bytes = live.load() - base;
    PROCESS_MEMORY_COUNTERS_EX memory{};
    check(GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof memory),
          "memory");
    std::printf("%s,%s,%zu,%zu,%zu,%zu,%lld,%zu\n",
                name,
                phase,
                c.hits,
                c.misses,
                c.entries,
                c.bytes,
                bytes,
                memory.PrivateUsage);
    c.hits = c.misses = 0;
  }
};
Bitmap square(unsigned side) {
  return std::make_shared<Image>(side, side, std::vector<unsigned char>(size_t(side) * side * 4, 255));
}
void cpu() {
  {
    ImageAssets assets;
    Counter c;
    assets.reader = [](std::string_view, std::stop_token) {
      return std::vector<unsigned char>{'P', '6', '\n', '1', ' ', '1', '\n', '2', '5', '5', '\n', 255, 0, 0};
    };
    assets.logger = [&](auto, bool hit) {
      c.lookup(hit);
    };
    Sample s;
    for (auto phase : {"cold", "warm", "empty", "regrow"}) {
      if (std::string_view(phase) == "empty")
        assets.cache.clear();
      else
        for (int i = 0; i < 128; ++i)
          check(assets.load(std::to_string(i))->bgra.at(2) == 255, "asset pixel");
      c.retained(assets.cache.len(), assets.cache.texture_bytes());
      s.row("assets", phase, c);
    }
  }
  {
    std::vector<Bitmap> owners(512);
    auto image = square(8);
    Sample s;
    FrameImages frames;
    Counter c;
    for (auto phase : {"cold", "warm", "drop", "expire", "regrow"}) {
      auto op = std::string_view(phase);
      if (op == "drop")
        for (Id i = 0; i < owners.size(); ++i)
          frames.request_drop(i);
      if (op == "expire") {
        image.reset();
        std::fill(owners.begin(), owners.end(), Bitmap{});
      }
      if (op == "regrow")
        image = square(8);
      frames.begin();
      const auto n = op == "drop" ? 8u : op == "expire" ? 0u : 512u;
      for (Id i = 0; i < n; ++i) {
        bool made = false;
        owners[i] = frames.paint(i, {0, 0, 8, 8}, {0, 0, 80, 80}, [&] {
          made = true;
          return image;
        });
        c.lookup(!made);
        check(owners[i] == image, "frame image identity");
      }
      frames.end();
      size_t count = 0;
      for (Id i = 0; i < owners.size(); ++i)
        count += size_t(frames.contains(i));
      check(count == n, "inactive frame entries");
      c.retained(count);
      s.row("frame-images", phase, c);
    }
  }
  {
    Sample s;
    Counter c;
    FontCatalog catalog;
    for (auto phase : {"cold", "warm", "reset", "regrow"}) {
      if (std::string_view(phase) == "reset") {
        catalog = FontCatalog{};
        c.retained(0);
      } else
        for (int i = 0; i < 128; ++i) {
          auto id = catalog.family_id({"Arial", "Fallback" + std::to_string(i)});
          check(id == size_t(i), "family ID");
          c.lookup(id < c.entries);
          if (id == c.entries)
            ++c.entries;
        }
      s.row("family", phase, c);
    }
  }

  {
    Keymap keys;
    auto add = [&] {
      for (unsigned i = 0; i < 512; ++i)
        keys.bind("editor", {{'A' + i % 16}}, i + 1);
    };
    add();
    Sample s;
    for (auto phase : {"cold", "warm", "small", "regrow"}) {
      auto op = std::string_view(phase);
      if (op == "small") {
        keys.clear();
        keys.bind("editor", {{'A'}}, 1);
      }
      if (op == "regrow") {
        keys.clear();
        add();
      }
      for (unsigned i = 0; i < (op == "small" ? 1u : 16u); ++i)
        check(keys.press("editor", {'A' + i}, {}) == (op == "small" ? 1u : 497u + i), "shortcut");
      s.row("contexts", phase, probe.contexts);
      s.row("strokes", phase, probe.strokes);
    }
  }
  {
    Sample s;
    Counter c;
    SceneCache cache;
    auto frame = [&](const char* phase, unsigned count) {
      for (unsigned i = 1; i <= count; ++i) {
        bool built = false;
        auto result = cache.draw(i, {1}, [&](Scene& scene, auto&) {
          built = true;
          scene.add({i, {0, 0, 100, 25}, "Current workspace row", Role::label});
        });
        check(result.nodes.at(0).id == i, "scene identity");
        c.lookup(!built);
      }
      cache.commit();
      c.retained(cache.size());
      s.row("scene", phase, c);
    };
    frame("cold", 512);
    frame("warm", 512);
    cache.invalidate(1);
    frame("small", 4);
    frame("empty", 0);
    frame("regrow", 512);
  }
  {
    Sample s;
    Counter c;
    ListViewport list;
    list.uniform(4096, 20, 400);
    for (auto phase : {"cold", "warm", "invalidate", "regrow"}) {
      if (std::string_view(phase) == "invalidate") {
        list.invalidate();
        c.retained(0);
      } else {
        for (int i = 0; i < 4096; i += 16) {
          list.scroll_to(float(i * 20), 400);
          size_t misses = 0;
          auto items = list.arrange({0, 0, 640, 400}, [&](Id, float) {
            ++misses;
            return Rect{0, 0, 640, 20};
          });
          check(items.size() >= misses, "row counts");
          c.misses += misses;
          c.hits += items.size() - misses;
        }
        c.retained(c.entries + c.misses);
      }
      s.row("list", phase, c);
    }
  }
  {
    Sample s;
    Counter c;
    ImageCache cache;
    auto pass = [&](const char* phase, int n) {
      for (int i = 0; i < n; ++i) {
        bool made = false;
        auto b = cache.get_or_insert(std::to_string(i), [&] {
          made = true;
          return square(512);
        });
        check(b->width == 512, "decoded size");
        c.lookup(!made);
      }
      c.retained(cache.len(), cache.texture_bytes());
      check(c.bytes <= Image::maxBytes, "image budget");
      if (std::string_view(phase) == "steady")
        check(c.entries == 4, "image shrink");
      s.row("image", phase, c);
    };
    pass("cold", 8);
    pass("warm", 8);
    pass("pressure", 96);
    pass("scan", 96);
    pass("small", 4);
    for (int i = 0; i < 256; ++i)
      cache.get_or_insert(std::to_string(i % 4), [] {
        return square(512);
      });
    pass("steady", 4);
    cache.clear();
    pass("clear", 0);
    pass("regrow", 8);
    cache.clear();
    for (int i = 0; i < 12000; ++i)
      cache.get_or_insert(std::to_string(i), [] {
        return square(1);
      });
    c.retained(cache.len(), cache.texture_bytes());
    c.misses = 12000;
    s.row("image", "tiny", c);
  }
  {
    Sample s;
    Counter c;
    SpriteAtlas atlas;
    for (auto phase : {"cold", "warm", "clear", "regrow"}) {
      if (std::string_view(phase) == "clear")
        atlas.clear();
      else
        for (int i = 0; i < 48; ++i) {
          bool made = false;
          auto t = atlas.insert(std::to_string(i), TextureKind::color, [&] {
            made = true;
            return square(256);
          });
          check(atlas.valid(t), "tile");
          c.lookup(!made);
        }
      c.retained(std::string_view(phase) == "clear" ? 0 : 48, atlas.texture_bytes());
      s.row("atlas", phase, c);
    }
  }
  {
    EncodedImage image(ImageFormat::pnm, {'P', '6', '\n', '1', ' ', '1', '\n', '2', '5', '5', '\n', 255, 0, 0});
    Sample s;
    Counter c;
    check(image.use_render_image() && !image.is_asset_cached(), "unclaimed");
    image.claim_asset();
    for (auto phase : {"cold", "warm", "remove", "regrow"}) {
      if (std::string_view(phase) == "remove")
        image.remove_asset();
      else {
        auto prior = image.get_render_image();
        auto b = image.use_render_image();
        check(b->bgra.at(2) == 255, "pnm");
        c.lookup(prior == b);
      }
      c.retained(size_t(image.is_asset_cached()), image.is_asset_cached() ? 4 : 0);
      s.row("encoded", phase, c);
    }
  }
  {
    BackgroundExecutor workers(1);
    Sample s;
    ResourceCache<int> resources;
    Counter c;
    std::atomic<int> calls{};
    for (auto phase : {"cold", "warm", "invalidate", "regrow"}) {
      if (std::string_view(phase) == "invalidate") {
        resources.invalidate("source");
        c.retained(0);
      } else
        for (int i = 0; i < 512; ++i) {
          auto before = calls.load();
          auto value = resources.request(workers,
                                         std::to_string(i),
                                         [&, i](std::stop_token) {
                                           ++calls;
                                           return i;
                                         },
                                         {"source"});
          check(value.result.get() == i, "resource result");
          c.lookup(calls.load() == before);
        }
      c.entries += c.misses;
      s.row("resource", phase, c);
    }
  }
}
void typography() {
  {
    std::array<std::string, 3> families{"Segoe UI", "Consolas", "Arial"};
    Sample s;
    for (auto phase : {"cold", "warm", "small"}) {
      prewarm_fonts(std::span(families).first(std::string_view(phase) == "small" ? 1 : families.size()), 14);
      s.row("prewarm", phase, probe.prewarm);
    }
  }
  {
    auto engine = windows_text();
    Sample s;
    auto run = [&](const char* phase, int n, int length) {
      for (int i = 0; i < n; ++i) {
        auto str = std::to_string(i);
        str.resize(size_t(length), 'A');
        check(engine->shape(str, 800, false)->original_text() == str, "text");
      }
      s.row("direct", phase, probe.direct);
      s.row("predictor", phase, probe.predictor);
    };
    run("cold", 128, 32);
    run("warm", 128, 32);
    run("pressure", 4096, 32);
    run("rotate", 4097, 32);
    run("small", 8, 32);
    run("long", 180, 8192);
    run("bypass", 4, 17000);
    run("regrow", 128, 32);
  }
  {
    auto engine = windows_text();
    LayoutCache cache(*engine);
    std::vector<LayoutCache::Value> held;
    held.reserve(1024);
    Sample s;
    Counter c;
    auto run = [&](const char* phase, int n, bool pin) {
      for (int i = 0; i < n; ++i) {
        auto before = probe.direct.hits + probe.direct.misses;
        auto result = cache.shape(std::to_string(i), 200);
        c.lookup(before == probe.direct.hits + probe.direct.misses);
        if (pin)
          held.push_back(result);
      }
      c.retained(cache.size());
      s.row("layout", phase, c);
    };
    run("cold", 1024, true);
    run("warm", 1024, false);
    held.clear();
    run("small", 1, false);
    for (int i = 0; i < 1024; ++i)
      cache.shape("0", 200);
    run("steady", 1, false);
    cache.clear();
    run("clear", 0, false);
    run("regrow", 64, false);
  }
  {
    NoopTextSystem engine;
    TextFrames frames(engine);
    Sample s;
    Counter c, plans;
    auto run = [&](const char* phase, int n) {
      for (int i = 0; i < n; ++i) {
        auto old = frames.measurements;
        auto e = frames.get("Line " + std::to_string(i), 120);
        c.lookup(old == frames.measurements);
        auto count = frames.plans_ready();
        check(frames.plan(e)->back() == e.text->size(), "plan stops");
        plans.lookup(count == frames.plans_ready());
      }
      frames.finish();
      c.retained(size_t(n));
      plans.retained(frames.plans_ready());
      s.row("frames", phase, c);
      s.row("plans", phase, plans);
    };
    run("cold", 512);
    run("warm", 512);
    run("small", 8);
    run("empty", 0);
    run("regrow", 512);
  }
  {
    Sample s;
    Counter c;
    WrapCache<int> cache;
    for (auto phase : {"cold", "warm", "clear", "regrow"}) {
      if (std::string_view(phase) == "clear") {
        cache.clear();
        c.retained(0);
      } else
        for (int i = 0; i < 4096; ++i) {
          bool made = false;
          auto v = cache.get({"Changing wrap width", float(i), 3}, [&](auto&) {
            made = true;
            return i;
          });
          check(v == i, "wrap");
          c.lookup(!made);
        }
      c.entries += c.misses;
      s.row("wrap", phase, c);
    }
  }
  {
    Sample s;
    Counter c;
    RasterCache<int, Rect> raster;
    for (auto phase : {"cold", "warm", "descending", "repeat", "clear", "regrow"}) {
      auto op = std::string_view(phase);
      if (op == "clear")
        raster.fonts_changed();
      else
        for (int i = 0; i < ((op == "descending" || op == "repeat") ? 64 : 128); ++i) {
          bool made = false;
          auto key = (op == "descending" || op == "repeat") ? (-1000 - i) : i;
          auto r = raster.get(key, [&] {
            made = true;
            return Rect{0, 0, float(i), 1};
          });
          check(r.w == float(i), "raster");
          c.lookup(!made);
        }
      c.retained(raster.size());
      s.row("raster", phase, c);
    }
  }
  {
    Sample s;
    Counter c;
    WrapperPool pool;
    for (auto phase : {"cold", "warm", "pressure", "clear", "regrow"}) {
      auto op = std::string_view(phase);
      if (op == "clear")
        pool.fonts_changed();
      else
        for (Id i = 1; i <= (op == "pressure" ? 64u : 8u); ++i) {
          auto w = pool.take(i, 14);
          c.lookup(!w.widths.empty());
          for (char32_t k = 32; k < 128; ++k)
            w.widths[k] = 8;
          pool.put(std::move(w));
        }
      c.retained(pool.idle.size());
      s.row("wrappers", phase, c);
    }
  }
  {
    Sample s;
    Counter c, faces;
    FontMeasurements f;
    for (auto phase : {"cold", "warm", "pressure", "clear", "regrow"}) {
      auto op = std::string_view(phase);
      if (op == "clear")
        f.fonts_changed();
      else
        for (auto name : {"Arial", "Segoe UI", "Consolas"}) {
          auto prior = f.reverse.size();
          auto id = f.resolve(name);
          faces.lookup(prior == f.reverse.size());
          for (int i = 0; i < (op == "pressure" ? 512 : 8); ++i) {
            auto size = 10.f + float(i) / 16;
            c.lookup(f.metrics.contains({id.index, size}));
            check(f.measure(id, size).ascent > 0, "metrics");
          }
        }
      faces.retained(f.reverse.size());
      c.retained(f.metrics.size());
      s.row("faces", phase, faces);
      s.row("metrics", phase, c);
    }
  }
  {
    Sample s;
    Counter c;
    FontReports reports;
    for (int i = 0; i < 512; ++i) {
      FontReports::Missing m{std::to_string(i / 2), false};
      c.lookup(std::find(reports.reports.begin(), reports.reports.end(), m) != reports.reports.end());
      reports.report(m);
    }
    c.retained(reports.reports.size());
    s.row("reports", "pairs", c);
  }
  {
    Sample s;
    Counter c;
    LeafMeasurements leaf;
    for (int i = 0; i < 256; ++i) {
      bool made = false;
      leaf.get({1, float(i / 4), 16, 0}, [&](auto) {
        made = true;
        return Metrics{8, 4};
      });
      c.lookup(!made);
    }
    c.retained(1, sizeof(leaf));
    s.row("leaf", "repeated", c);
  }
  {
    Sample s;
    Counter c;
    RowMeasurements rows(4096, 20);
    for (auto phase : {"cold", "warm"}) {
      rows.overscan(0, [&](size_t) {
        ++c.misses;
        return std::optional<float>(20.f);
      });
      c.hits = 4096 - c.misses;
      c.retained(4096);
      s.row("rows", phase, c);
    }
  }
}
void icons() {
  Sample s;
  auto run = [&](const char* phase, int n, unsigned side) {
    for (int i = 0; i < n; ++i) {
      auto xml =
          "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16'><rect width='16' height='16' fill='#ff00" +
          std::to_string(10 + i % (std::string_view(phase) == "settled" ? 8 : 90)) + "'/></svg>";
      check(rasterize_svg(xml, side, side)->bgra.at(2) == 255, "svg");
    }
    if (std::string_view(phase) == "repeat")
      check(probe.icons.hits == size_t(n), "svg working set lost");
    if (std::string_view(phase) == "steady")
      check(probe.icons.entries == 8 && probe.icons.hits == 8, "svg shrink");
    s.row("svg", phase, probe.icons);
    s.row("raster-device", phase, probe.devices);
    s.row("raster-surface", phase, probe.surfaces);
  };
  run("cold", 8, 128);
  run("warm", 8, 128);
  run("scan", 9, 128);
  run("repeat", 9, 128);
  run("over", 48, 128);
  run("small", 8, 16);
  run("activity", 80, 16);
  run("settled", 256, 16);
  run("steady", 8, 16);
  run("bypass", 2, 300);
  run("regrow", 8, 128);
}
void gpu(Mode mode) {
  auto renderer = D3D11Session(mode).create_renderer(640, 500);
  std::vector<unsigned char> out;
  out.reserve(640 * 500 * 4);
  std::vector<Bitmap> images;
  for (int i = 0; i < 300; ++i)
    images.push_back(square(32));
  Scene dense;
  for (unsigned i = 0; i < 300; ++i) {
    auto x = float(i % 10) * 64, y = float(i / 10) * 16;
    Element e{i + 1, {x, y, 16, 16}, "", Role::label};
    e.image = images[i];
    dense.add(std::move(e));
    dense.add({i + 301, {x + 16, y, 48, 16}, std::to_string(i), Role::label});
  }
  Scene wide;
  wide.add({1, {0, 0, 1800, 42}, std::string(250, 'W'), Role::label});
  auto original = renderer->render_to_image(dense);
  renderer->trim();
  Sample s;
  auto report = [&](const char* phase) {
    probe.atlas.hits = stats.labelHits;
    probe.atlas.misses = stats.labelLookups - stats.labelHits;
    probe.images.hits = stats.spriteHits;
    probe.images.misses = stats.spriteUploads;
    probe.prepared.hits = stats.preparedHits;
    s.row("labels", phase, probe.atlas);
    s.row("wide", phase, probe.wide);
    s.row("sprites", phase, probe.images);
    s.row("upload", phase, probe.upload);
    s.row("staging", phase, probe.staging);
    s.row("recolor", phase, probe.layouts);
    s.row("prepared", phase, probe.prepared);
    stats = {};
    probe = {};
  };
  probe = {};
  stats = {};
  auto draw = [&](const char* phase, const Scene& scene) {
    renderer->render_into(scene, out);
    check(out.size() == 640 * 500 * 4, "capture");
    report(phase);
  };
  draw("cold", dense);
  check(original == out, "cold pixels");
  draw("warm", dense);
  check(original == out, "warm pixels");
  draw("idle", {});
  draw("return", dense);
  check(original == out, "return pixels");
  renderer->trim();
  draw("trimmed", {});
  draw("regrow", dense);
  check(original == out, "regrown pixels");
  draw("wide-cold", wide);
  draw("wide-warm", wide);
  Scene tint;
  tint.add({1, {0, 0, 120, 24}, "recolor", Role::label});
  renderer->trim();
  draw("tint-cold", tint);
  tint.nodes[0].foreground = 0x33ff44;
  draw("tint-change", tint);
  for (bool text : {true, false}) {
    renderer->trim();
    comparisons::Panels view(text);
    for (unsigned i = 0; i < 120; ++i) {
      view.frame = i;
      renderer->render_into(view.render(640, 500, 0), out);
    }
    report(text ? "dashboard" : "split");
  }
  renderer->trim();
  ListViewport list;
  list.uniform(4096, 20, 500);
  for (int i = 0; i < 120; ++i) {
    list.scroll_to(float(i * 20), 500);
    Scene scene;
    for (auto& row : list.arrange({0, 0, 640, 500}, [](Id id, float w) {
           return Rect{0, 0, w, float(16 + id % 9)};
         }))
      scene.add({row.key, row.bounds, "Result row " + std::to_string(row.key), Role::label});
    renderer->render_into(scene, out);
  }
  report("scroll");
}
}  // namespace
int main(int argc, char** argv) try {
  check(argc == 2, "choose cpu, hardware or warp");
  std::string_view mode = argv[1];
  check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), "COM");
  diagnostics::cacheProbe = &probe;
  diagnostics::recording() = &stats;
  std::puts("cache,phase,hits,misses,entries,payload_bytes,group_live_delta,process_private");
  if (mode == "cpu") {
    cpu();
    typography();
    icons();
  } else if (mode == "hardware" || mode == "warp")
    gpu(mode == "warp" ? Mode::warp : Mode::hardware);
  else
    throw std::invalid_argument("unknown mode");
  diagnostics::cacheProbe = nullptr;
  diagnostics::recording() = nullptr;
  CoUninitialize();
  return 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
