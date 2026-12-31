#pragma once
#include <gpui/ui.h>
namespace gpui {
// A delayed offer carries both the device ID and a generation. Platforms
// are free to recycle an ID immediately after release.
class TouchRecognizer {
 public:
  enum class Type { tap, drag, hold, pan };
  struct Ticket {
    unsigned pointer;
    uint64_t generation;
    bool operator==(const Ticket&) const = default;
  };
  struct Action {
    Type type;
    GesturePhase phase;
    float x, y, startX, startY;
    unsigned count = 0;
    Point delta{};
  };
  using Offer = std::function<bool(const Action&)>;
  static constexpr Tick defaultDelay{500};
  static constexpr float defaultSlop = 8;
  Tick holdDelay{defaultDelay}, tapDelay{defaultDelay};
  float slop = defaultSlop;

 private:
  std::optional<Ticket> current;
  uint64_t serial = 0;
  std::optional<Type> claimed;
  bool offered = false;
  Tick began{}, lastTap{};
  float x = 0, y = 0, tapX = 0, tapY = 0;
  unsigned taps = 0;
  Point lastPoint{}, speed{};
  Tick lastMove{}, released{}, sampleTime{};
  std::optional<bool> horizontal;
  bool flinging = false;
  Action pan(const Event& e, Tick now, bool first) {
    auto action = make(Type::pan, first ? GesturePhase::begin : GesturePhase::update, e);
    float dx = e.x - lastPoint.x, dy = e.y - lastPoint.y;
    if (!horizontal && (dx != 0 || dy != 0))
      horizontal = std::abs(dx) > std::abs(dy);
    float travel = horizontal.value_or(false) ? dx : dy;
    if (first)
      travel = std::copysign(std::max(0.f, std::abs(travel) - slop), travel);
    action.delta = horizontal.value_or(false) ? Point{travel, 0} : Point{0, travel};
    if (now > lastMove) {
      float dt = std::chrono::duration<float>(now - lastMove).count();
      speed = {action.delta.x / dt, action.delta.y / dt};
    }
    lastMove = now;
    lastPoint = {e.x, e.y};
    return action;
  }
  float fling_duration_ms() const { return std::log(10.f / std::max(10.f, speed.magnitude())) / std::log(.998f); }
  Action make(Type type, GesturePhase phase, const Event& e) const { return {type, phase, e.x, e.y, x, y}; }

 public:
  bool has_momentum() const { return flinging; }
  std::optional<Action> advance_momentum(Tick now) {
    if (!flinging || now <= sampleTime)
      return {};
    float end = fling_duration_ms();
    float a = float((sampleTime - released).count()), b = std::min(end, float((now - released).count()));
    float dt = (std::pow(.998f, b) - std::pow(.998f, a)) / (1000.f * std::log(.998f));
    sampleTime = now;
    flinging = b < end;
    Action step{Type::pan, GesturePhase::momentum, lastPoint.x, lastPoint.y, x, y};
    step.delta = {speed.x * dt, speed.y * dt};
    return step;
  }
  std::optional<Ticket> ticket() const { return current; }
  bool hold(Ticket id, Tick now, const Offer& accept) {
    if (current != id || claimed || offered || now - began < holdDelay)
      return false;
    offered = true;
    if (!accept || !accept({Type::hold, GesturePhase::begin, x, y, x, y}) || current != id || claimed)
      return false;
    claimed = Type::hold;
    taps = 0;
    return true;
  }
  std::optional<Action> feed(const Event& e, Tick now, const Offer& drag = {}) {
    if (e.pointer != Pointer::touch)
      return {};
    if (e.kind == Kind::down && !current) {
      current = Ticket{e.pointerId, ++serial};
      began = now;
      x = e.x;
      y = e.y;
      offered = false;
      bool caught = flinging && now >= released && float((now - released).count()) < fling_duration_ms();
      flinging = false;
      lastMove = now;
      lastPoint = {x, y};
      speed = {};
      horizontal.reset();
      if (caught) {
        claimed = Type::pan;
        taps = 0;
        return make(Type::pan, GesturePhase::begin, e);
      }
      claimed.reset();
      return {};
    }
    if (!current || current->pointer != e.pointerId)
      return {};
    if (e.kind == Kind::move) {
      if (claimed == Type::pan)
        return pan(e, now, false);
      if (claimed)
        return make(*claimed, GesturePhase::update, e);
      if (std::hypot(e.x - x, e.y - y) < slop)
        return {};
      auto token = current;
      bool took = drag && drag(make(Type::drag, GesturePhase::begin, e));
      if (token != current || claimed)
        return {};
      claimed = took ? Type::drag : Type::pan;
      taps = 0;
      if (!took)
        return pan(e, now, true);
      return make(*claimed, GesturePhase::begin, e);
    }
    if (e.kind != Kind::up && e.kind != Kind::cancel)
      return {};
    current.reset();
    auto type = std::exchange(claimed, {});
    if (type == Type::pan && e.kind == Kind::up && now >= lastMove && now - lastMove <= Tick{100} &&
        std::isfinite(speed.magnitude()) && speed.magnitude() >= 50) {
      flinging = true;
      released = sampleTime = now;
    }
    if (type)
      return make(*type, e.kind == Kind::up ? GesturePhase::end : GesturePhase::cancelled, e);
    if (e.kind == Kind::cancel) {
      taps = 0;
      return {};
    }
    if (now < lastTap || now - lastTap > tapDelay || std::hypot(tapX - x, tapY - y) > slop)
      taps = 0;
    lastTap = now;
    tapX = x;
    tapY = y;
    auto result = make(Type::tap, GesturePhase::end, e);
    result.count = ++taps;
    return result;
  }
};
}  // namespace gpui
