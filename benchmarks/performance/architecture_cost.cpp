// Independent workloads. Each invocation runs one case in a fresh process.
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <gpui/application.h>
#include <gpui/d3d11_renderer.h>
#include "../../src/timing.h"
#include "allocations.h"
#include <cstdio>

namespace {
using namespace gpui;
using Clock = std::chrono::steady_clock;
template <class F>
void measure(std::string_view name, F work) {
  std::array<double, 100> times{};
  Counts allocations{};
  diagnostics::Timings stats;
  uint64_t checksum = 0;
  for (int i = -12; i < 100; ++i) {
    diagnostics::recording() = i >= 0 ? &stats : nullptr;
    counter = i >= 0 ? &allocations : nullptr;
    const auto start = Clock::now();
    const auto value = work(unsigned(i + 12));
    const auto elapsed = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
    counter = nullptr;
    diagnostics::recording() = nullptr;
    if (i >= 0)
      times[i] = elapsed;
    checksum = checksum * 31 + value;
  }
  std::sort(times.begin(), times.end());
  PROCESS_MEMORY_COUNTERS mem{};
  if (!GetProcessMemoryInfo(GetCurrentProcess(), &mem, sizeof mem) || !checksum)
    throw std::runtime_error("invalid probe");
  std::printf("%s %.3f %.3f %.3f %zu %zu %u %u %zu %llu %u %u %u %u %u %u\n",
              std::string(name).c_str(),
              times[49],
              times[94],
              times[98],
              allocations.calls,
              allocations.bytes,
              stats.textLayouts,
              stats.textureAllocations,
              mem.PeakWorkingSetSize,
              static_cast<unsigned long long>(checksum),
              stats.labelLookups,
              stats.labelHits,
              stats.preparedHits,
              stats.spriteHits,
              stats.spriteUploads,
              stats.drawCalls);
}
struct Tree final : View {
  Scene scene;
  Tree() {
    for (Id i = 1; i <= 1000; ++i) {
      Element e{i, {0, 0, 100, 100}, "", Role::button, 0x101010, 0};
      e.hoverMode = HoverMode::descendants;
      e.hoverColor = 0x203040;
      e.parent = i > 800 ? i - 1 : 0;
      scene.add(std::move(e));
    }
  }
  Scene render(float, float, Id) override { return scene; }
  void event(const Event&, Id) override {}
};
struct Sink : Renderer {
  void draw(const Scene&, float) override {}
};
int run(std::string_view name) {
  if (name == "static-workspace" || name == "workspace-reuse") {
    SceneCache cache;
    Scene reused;
    measure(name, [&](unsigned i) {
      Scene local;
      Scene& scene = name == "workspace-reuse" ? reused : local;
      auto paint = [](Scene& result, auto&) {
        for (Id k = 1; k <= 2000; ++k)
          result.add({k, {0, float(k), 100, 16}, "Repository workspace row " + std::to_string(k), Role::label});
      };
      if (name == "workspace-reuse")
        cache.draw_into(scene, 1, {1}, paint);
      else
        scene = cache.draw(1, {1}, paint);
      cache.commit();
      scene.nodes.back().text = std::to_string(i);
      return scene.nodes.size() + scene.nodes.front().text.size() + scene.nodes.back().text.size();
    });
  } else if (name == "interactive-tree") {
    Tree tree;
    Frame frame;
    Sink sink;
    frame.window.cursor = {{5.0f, 5.0f}};
    measure(name, [&](unsigned i) {
      frame.window.focus = 900 + i % 100;
      frame.present(tree, sink, {100, 100, 1, {}, {}});
      return frame.window.scene.nodes[800].color + frame.window.focus + frame.window.hover;
    });
  } else if (name == "random-list" || name == "sequential-list") {
    RowOffsets rows;
    for (int j = 0; j < 100000; ++j)
      rows.append(20);
    unsigned seed = 42;
    measure(name, [&](unsigned i) {
      uint64_t sum = 0;
      for (unsigned j = 0; j < 64; ++j) {
        seed = 1664525u * seed + 1013904223u;
        auto row = name == "random-list" ? seed % 100000 : i * 64 + j;
        rows.resize_row(row, float(12 + seed % 17));
        sum += uint64_t(rows[row + 1]) + rows.through(rows[row]);
      }
      return sum;
    });
  } else {
    std::vector<unsigned char> reusable;
    const bool capture = name == "capture-4k" || name == "capture-reuse";
    const bool image = name == "image-scroll";
    const bool resize = name == "surface-resize";
    if (!image && !capture && !resize && name != "text-pressure")
      return 2;
    auto renderer = D3D11Session(Mode::hardware).create_renderer(capture ? 3840 : 800, capture ? 2160 : 600);
    Scene scene;
    std::vector<Bitmap> icons;
    if (image)
      for (unsigned k = 0; k < 256; ++k)
        icons.push_back(std::make_shared<const Image>(32, 32, std::vector<unsigned char>(4096, 255)));
    for (unsigned k = 0; k < (capture ? 1u : image ? 64u : 160u); ++k) {
      Element e{k + 1,
                {float(k % 8) * 100, float(k / 8) * 30, 100, 30},
                image || capture ? "" : "Item " + std::to_string(k),
                Role::label,
                0x2080ff,
                0};
      if (image)
        e.image = icons[k];
      if (capture)
        e.bounds = {0, 0, 3840, 2160};
      scene.add(std::move(e));
    }
    measure(name, [&](unsigned i) {
      if (resize)
        renderer->resize(800 + i % 2, 600);
      if (image)
        for (unsigned j = 16; j < 64; ++j)
          scene.nodes[j].image = icons[16 + (j - 16 + i * 8) % 240];
      if (name == "text-pressure")
        for (unsigned j = 0; j < 160; j += 4) {
          auto& e = scene.nodes[j];
          e.text = "Value " + std::to_string(i * 160 + j);
          e.bold = i % 2 != 0;
        }
      std::vector<unsigned char> local;
      auto& pixels = name == "capture-reuse" ? reusable : local;
      if (name == "capture-reuse")
        renderer->render_into(scene, pixels);
      else
        pixels = renderer->render_to_image(scene);
      uint64_t hash = pixels.size();
      for (size_t k = 0; k < pixels.size(); k += 4092)
        hash = hash * 31 + pixels[k];
      return hash;
    });
  }
  return 0;
}
}  // namespace
int main(int argc, char** argv) {
  try {
    return argc == 2 ? run(argv[1]) : 2;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
  }
}
