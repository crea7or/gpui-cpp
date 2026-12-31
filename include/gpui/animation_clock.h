#pragma once
#include <gpui/session.h>
namespace gpui {
struct AnimationClock {
  struct Step {
    Tick duration{}, interval{};
    bool repeat = false;
  };
  std::vector<Step> steps;
  size_t current = 0;
  Tick start{}, due{};
  std::optional<float> poll(Tick now) {
    if (current >= steps.size() || now < due)
      return {};
    const auto& step = steps[current];
    auto elapsed = now - start;
    if (step.duration <= Tick{} || elapsed >= step.duration) {
      if (step.repeat && step.duration > Tick{}) {
        start = now - Tick(elapsed.count() % step.duration.count());
        elapsed = now - start;
      } else {
        ++current;
        start = due = now;
        return 1.f;
      }
    }
    due = std::min(start + step.duration, now + step.interval);
    return float(elapsed.count()) / float(step.duration.count());
  }
  static Tick period(std::initializer_list<Tick> values) {
    return values.size() ? *std::min_element(values.begin(), values.end()) : Tick{};
  }
};
struct FramePacer {
  FrameSchedule schedule;
  bool retry = false;
  void request(Tick now) { schedule.request(now); }
  bool wake(Tick now, Tick interval) { return schedule.begin(now, interval); }
  void end(Tick now, bool shown, bool drew) {
    schedule.finish(now, shown);
    if (shown && !drew && !retry) {
      retry = true;
      request(now);
    } else
      retry = false;
  }
};
}  // namespace gpui