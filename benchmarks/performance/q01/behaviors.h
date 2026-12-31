#pragma once
#include <gpui/layout.h>

#include <array>
#include <chrono>
#include <iostream>
#include <span>

#include "../../../src/timing.h"

namespace gpui {
std::function<std::vector<unsigned char>()> comparison_window(View&);
}

namespace comparisons {
using namespace gpui;
using namespace std::chrono;
constexpr unsigned width = 640, height = 500;
static_assert(diagnostics::comparisonWidth == width && diagnostics::comparisonHeight == height);

struct Panels : View {
  bool dashboard;
  unsigned frame = 0;
  explicit Panels(bool withText) : dashboard(withText) {}
  void event(const Event&, Id) override {}

  Scene render(float w, float h, Id) override {
    Layout root;
    root.display = Display::block;
    const auto count = dashboard ? 12u : 20u;
    root.children.reserve(count);
    for (unsigned r = 0; r < count; ++r) {
      auto& row = root.children.emplace_back();
      row.display = Display::row;
      row.children.reserve(dashboard ? 2 : 5);
      if (dashboard) {
        for (unsigned col = 0; col < 2; ++col) {
          auto i = 2 * r + col;
          auto step = (frame + 1 - col) / 2;
          auto& cell = row.children.emplace_back();
          cell.style.grow = 1;
          cell.style.height = 40;
          cell.element =
              Element{i + 1,
                      {},
                      "Sensor " + std::to_string(10 + i) + "    " + std::to_string(10000 + 137 * i + 13 * step),
                      Role::label,
                      0x203042,
                      0};
        }
      } else {
        const auto phase = frame % 96;
        for (unsigned col = 0; col < 5; ++col) {
          auto& cell = row.children.emplace_back();
          if (col == 0) {
            cell.style.width = float(96 + 4 * std::min(phase, 96 - phase));
            cell.style.shrink = 0;
          } else {
            cell.style.grow = 1;
          }
          cell.style.height = 25;
          auto fill = (r + col) % 2 ? 0xe0e0e0u : 0x202020u;
          cell.element = Element{5 * r + col + 1, {}, "", Role::label, fill, 0};
        }
      }
    }
    return std::move(root).compose(w, h);
  }
};

struct Check {
  std::array<uint64_t, 24> prior{};
  uint64_t signature = 0;
  void inspect(const Panels& panels, std::span<const unsigned char> pixels) {
    if (pixels.size() != width * height * 4)
      throw std::runtime_error("frame dimensions");
    auto channel = [&](unsigned x, unsigned y) {
      return pixels[(y * width + x) * 4];
    };
    if (panels.dashboard) {
      for (unsigned i = 0; i < prior.size(); ++i) {
        const auto x0 = (i % 2) * 320, y0 = (i / 2) * 40;
        uint64_t hash = 0;
        unsigned ink = 0;
        for (unsigned y = y0; y < y0 + 40; ++y)
          for (unsigned x = x0; x < x0 + 320; ++x) {
            const auto value = channel(x, y);
            hash = hash * 31 + value;
            ink += value > 160;
          }
        if (ink < 50 || ink > 2500)
          throw std::runtime_error("missing or invalid label");
        const bool changed = std::exchange(prior[i], hash) != hash;
        if (panels.frame) {
          if (changed != ((panels.frame + i) % 2 == 1))
            throw std::runtime_error("wrong dashboard update");
          signature = signature * 31 + changed;
        }
      }
    } else {
      const auto edge = 288 - 4 * unsigned(std::abs(int(panels.frame % 96) - 48));
      for (unsigned r = 0; r < 20; ++r)
        for (unsigned x = 0; x < width; ++x) {
          auto col = x < edge ? 0 : 1 + (x - edge) * 4 / (width - edge);
          const auto value = channel(x, 25 * r + 12);
          if (value != ((r + col) % 2 ? 224 : 32))
            throw std::runtime_error("wrong split boundary");
          if (panels.frame)
            signature = signature * 31 + (value == 224);
        }
    }
  }
};

inline int run(bool dashboard) {
  Panels active(dashboard), idle(dashboard);
  auto draw = comparison_window(active), other = comparison_window(idle);
  Check check;
  check.inspect(active, draw());
  Check{}.inspect(idle, other());
  std::vector<double> samples;
  samples.reserve(900);
  for (unsigned i = 1; i <= 930; ++i) {
    auto start = steady_clock::now();
    active.frame = i;
    auto pixels = draw();
    auto elapsed = duration<double, std::milli>(steady_clock::now() - start).count();
    if (i > 30)
      samples.push_back(elapsed);
    check.inspect(active, pixels);
  }
  std::sort(samples.begin(), samples.end());
  std::cout << "signature=" << check.signature << " p50=" << samples[449] << " p95=" << samples[854]
            << " p99=" << samples[890] << " max=" << samples[899] << '\n';
  return 0;
}
}  // namespace comparisons
