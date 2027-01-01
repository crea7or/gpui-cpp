#pragma once
#include <cstddef>
namespace gpui::diagnostics {
// Per-thread counters for the opt-in Windows cache benchmark. Bytes are logical
// payload sizes, excluding allocator overhead, COM objects and driver padding.
struct CacheProbe {
  struct Counter {
    size_t hits{}, misses{}, entries{}, bytes{};
    void lookup(bool hit) {
      if (hit)
        ++hits;
      else
        ++misses;
    }
    void retained(size_t count, size_t payload = 0) {
      entries = count;
      bytes = payload;
    }
  };
  Counter prewarm, contexts, strokes, direct, predictor, icons, devices, surfaces, atlas, wide, images, upload, staging,
      layouts, prepared;
};
#ifdef GPUI_Q01
inline thread_local CacheProbe* cacheProbe{};
#else
inline constexpr CacheProbe* cacheProbe = nullptr;
#endif
}  // namespace gpui::diagnostics
