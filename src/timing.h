#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
namespace gpui::diagnostics {
inline constexpr int focusLostExit = 78;
inline constexpr unsigned comparisonWidth = 640;
inline constexpr unsigned comparisonHeight = 500;
// CPU time spans on the calling thread, enabled only by the sample benchmark.
struct Timings {
  using Clock = std::chrono::steady_clock;
  using Duration = Clock::duration;
  Duration assets{}, draw{}, present{};
  unsigned successful = 0;
  unsigned textLayouts = 0, textureAllocations = 0;
  unsigned labelLookups = 0, labelHits = 0, preparedHits = 0;
  unsigned spriteHits = 0, spriteUploads = 0, drawCalls = 0;
};
// Replaces the values that the graphics adapter reports for this process.
struct VideoMemory {
  uint64_t budget = 0, used = 0;
};
inline std::optional<VideoMemory>& video_memory() {
  static thread_local std::optional<VideoMemory> value{};
  return value;
}
struct Startup {
  Timings::Clock::time_point first{};
  bool warp = false;
  std::function<std::optional<std::size_t>()> localMemoryKiB;
};
inline Startup*& startup() {
  static thread_local Startup* value{};
  return value;
}
inline Timings*& recording() {
  static thread_local Timings* value{};
  return value;
}
struct Stress {
  bool rejectSecondRecovery = false, initialWarp = false, finalWarp = false;
  bool removeAfterUpload = false;
  unsigned injected = 0, recovered = 0, frames = 0, uploads = 0;
  std::size_t labels = 0, spriteBytes = 0, uploadBytes = 0;
};
inline Stress*& stress() {
  static thread_local Stress* value{};
  return value;
}
// Only synchronous replay on the calling thread sets this. The window consumes
// the snapshot before dispatch, so nested input still sees native modifiers.
inline std::optional<bool>& tabShift() {
  static thread_local std::optional<bool> value{};
  return value;
}
class ReplayTab {
  std::optional<bool> prior = tabShift();

 public:
  explicit ReplayTab(bool reverse) { tabShift() = reverse; }
  ReplayTab(const ReplayTab&) = delete;
  ReplayTab(ReplayTab&&) = delete;
  ReplayTab& operator=(ReplayTab&&) = delete;
  ReplayTab& operator=(const ReplayTab&) = delete;
  ~ReplayTab() { tabShift() = prior; }
};
}  // namespace gpui::diagnostics
