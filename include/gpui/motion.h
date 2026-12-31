#pragma once
#include <gpui/graphics.h>

#include <cfloat>
#include <ratio>
namespace gpui {
struct Hsla {
  float h, s, l, a;
  static constexpr Hsla red() { return {0, 1, .5f, 1}; }
  static constexpr Hsla green() { return {1.f / 3, 1, .5f, 1}; }
  static constexpr Hsla blue() { return {2.f / 3, 1, .5f, 1}; }
  static constexpr Hsla black() { return {0, 0, 0, 1}; }
  static constexpr Hsla white() { return {0, 0, 1, 1}; }
  static constexpr Hsla transparent_black() { return {0, 0, 0, 0}; }
  bool is_opaque() const { return a >= 1; }
  bool is_transparent() const { return a <= 0; }
  Hsla alpha(float value) const { return {h, s, l, std::clamp(value, 0.f, 1.f)}; }
  Hsla opacity(float factor) const { return alpha(a * std::clamp(factor, 0.f, 1.f)); }
  void fade_out(float factor) { a *= 1 - std::clamp(factor, 0.f, 1.f); }
  Hsla grayscale() const { return {h, 0, l, a}; }
  Rgba to_rgb() const { return Rgba::hsla(h, s, l, a); }
  static Hsla from_rgb(Rgba c) {
    float hi = std::max({c.r, c.g, c.b}), lo = std::min({c.r, c.g, c.b});
    float d = hi - lo, mid = (hi + lo) / 2;
    if (d == 0)
      return {0, 0, mid, c.a};
    float hue = hi == c.r ? (c.g - c.b) / d : hi == c.g ? 2 + (c.b - c.r) / d : 4 + (c.r - c.g) / d;
    return {(hue < 0 ? hue + 6 : hue) / 6, d / (1 - std::abs(2 * mid - 1)), mid, c.a};
  }
  Hsla blend(Hsla other) const {
    if (other.a >= 1)
      return other;
    if (other.a <= 0)
      return *this;
    return from_rgb(to_rgb().blend(other.to_rgb()));
  }
  Hsla toward(Hsla b, float t) const {
    auto hue = h + std::remainder(b.h - h, 1.f) * t;
    return {hue - std::floor(hue), std::lerp(s, b.s, t), std::lerp(l, b.l, t), std::lerp(a, b.a, t)};
  }
};
inline constexpr Hsla opaque_grey(float l, float opacity) {
  return {0, 0, l, opacity};
}
struct Transformation {
  Size scaling{1, 1};
  Point translation{};
  float rotation = 0, opacity = 1;
  bool operator==(const Transformation&) const = default;
  Transformation with_scaling(Size value) const {
    auto t = *this;
    t.scaling = value;
    return t;
  }
  Transformation with_translation(Point value) const {
    auto t = *this;
    t.translation = value;
    return t;
  }
  Transformation with_rotation(float value) const {
    auto t = *this;
    t.rotation = value;
    return t;
  }
  Transformation with_alpha(float value) const {
    auto t = *this;
    t.opacity = value;
    return t;
  }
  static Transformation scale(Size v) { return Transformation{}.with_scaling(v); }
  static Transformation translate(Point v) { return Transformation{}.with_translation(v); }
  static Transformation rotate(float v) { return Transformation{}.with_rotation(v); }
  static Transformation alpha(float v) { return Transformation{}.with_alpha(v); }
  Matrix matrix(Point center = {}) const {
    return Matrix::translate(-center.x, -center.y)
        .then(Matrix::scale(scaling.width, scaling.height))
        .then(Matrix::rotate(rotation))
        .then(Matrix::translate(center.x + translation.x, center.y + translation.y));
  }
};
class TimedTransformation {
  Tick period;
  Transformation start, end;
  Ease zoom = Ease::linear, move = Ease::linear, spin = Ease::linear, fade = Ease::linear;
  bool pingPong = false;
  std::optional<std::chrono::duration<double>> minimum;

 public:
  explicit TimedTransformation(Tick duration) : period(duration) {
    if (duration.count() < 0)
      throw std::invalid_argument("negative animation period");
  }
  TimedTransformation& from(Transformation v) {
    start = v;
    return *this;
  }
  TimedTransformation& to(Transformation v) {
    end = v;
    return *this;
  }
  static TimedTransformation rotation(Tick period, Transformation initial = {}) {
    TimedTransformation result(period);
    result.from(initial).to(initial.with_rotation(initial.rotation + turns(1)));
    return result;
  }
  TimedTransformation& alternate() {
    pingPong = true;
    return *this;
  }
  TimedTransformation& with_alpha_easing(Ease e) {
    fade = e;
    return *this;
  }
  TimedTransformation& with_rotation_easing(Ease e) {
    spin = e;
    return *this;
  }
  TimedTransformation& with_scale_easing(Ease e) {
    zoom = e;
    return *this;
  }
  TimedTransformation& with_translation_easing(Ease e) {
    move = e;
    return *this;
  }
  TimedTransformation& with_easing(Ease e) {
    fade = spin = zoom = move = e;
    return *this;
  }
  TimedTransformation& with_max_fps(float fps) {
    if (fps > 0 && std::isfinite(fps))
      minimum = std::chrono::duration<double>(1.0 / fps);
    return *this;
  }
  auto min_frame_interval() const { return minimum; }
  Transformation sample(Tick elapsed) const {
    auto interpolate = [&](float a, float b, Ease e) {
      return Tween{a, b, period, e, pingPong}.sample(elapsed);
    };
    return {{interpolate(start.scaling.width, end.scaling.width, zoom),
             interpolate(start.scaling.height, end.scaling.height, zoom)},
            {interpolate(start.translation.x, end.translation.x, move),
             interpolate(start.translation.y, end.translation.y, move)},
            interpolate(start.rotation, end.rotation, spin),
            interpolate(start.opacity, end.opacity, fade)};
  }
};
inline float linear(float t) {
  return t;
}
inline float quadratic(float t) {
  return t * t;
}
inline float ease_in_out(float t) {
  return t < .5f ? 2 * t * t : 1 - 2 * (1 - t) * (1 - t);
}
inline auto ease_out_quint() {
  return [](float t) {
    float x = 1 - t;
    return 1 - x * x * x * x * x;
  };
}
inline float heartbeat(float t) {
  return std::exp(-quadratic((t - .2f) / .06f)) + .58f * std::exp(-quadratic((t - .4f) / .05f));
}
struct FrameAnimationPhase {
  float value;
  FrameAnimationPhase clamp(float a, float b) const { return {std::clamp(value, std::min(a, b), std::max(a, b))}; }
  template <class T>
  T interpolate(T a, T b) const {
    if constexpr (std::is_same_v<T, Hsla>)
      return a.toward(b, value);
    else if constexpr (std::is_same_v<T, Point>)
      return {std::lerp(a.x, b.x, value), std::lerp(a.y, b.y, value)};
    else if constexpr (std::is_same_v<T, Size>)
      return {std::lerp(a.width, b.width, value), std::lerp(a.height, b.height, value)};
    else
      return static_cast<T>(std::lerp(a, b, value));
  }
  template <class T>
  T interpolate_clamped(T a, T b) const {
    return clamp(0, 1).interpolate(a, b);
  }
  template <class T>
  T interpolate_between(float begin, float end, T a, T b) const {
    auto t = end == begin ? (value < begin ? 0.f : 1.f) : (value - begin) / (end - begin);
    return FrameAnimationPhase{t}.interpolate(a, b);
  }
  template <class T>
  T interpolate_between_clamped(float begin, float end, T a, T b) const {
    return clamp(begin, end).interpolate_between(begin, end, a, b);
  }
};
class FrameAnimation {
  Tick duration;
  bool repeating = false, synced = false;
  size_t steps = 0;
  std::optional<Tick> minimum;
  std::function<float(float)> easing;

 public:
  explicit FrameAnimation(Tick period) : duration(period) {
    if (period.count() < 0)
      throw std::invalid_argument("animation duration");
  }
  FrameAnimation& repeat() {
    repeating = true;
    return *this;
  }
  FrameAnimation& repeat_synced() {
    synced = true;
    return repeat();
  }
  FrameAnimation& with_steps(size_t count) {
    steps = count;
    return *this;
  }
  FrameAnimation& with_max_fps(float fps) {
    if (fps > 0 && std::isfinite(fps)) {
      double ms = std::ceil(1000. / fps);
      minimum = ms >= static_cast<double>(Tick::max().count()) ? Tick::max() : Tick{static_cast<Tick::rep>(ms)};
    }
    return *this;
  }
  FrameAnimation& with_easing(std::function<float(float)> fn) {
    easing = std::move(fn);
    return *this;
  }
  struct Sample {
    FrameAnimationPhase phase;
    std::optional<Tick> next;
  };
  Sample frame(Tick start, Tick now, Tick epoch = {}, bool reduce = false) const {
    auto origin = synced ? epoch : start;
    if (origin.count() < 0 || now < origin)
      throw std::invalid_argument("animation clock");
    if (reduce || !duration.count())
      return {{repeating ? 0.f : 1.f}, {}};
    auto elapsed = now - origin;
    if (!repeating && elapsed >= duration)
      return {{1}, {}};
    auto t = elapsed % duration;
    auto n = static_cast<long double>(duration.count());
    auto fraction = t.count() / n;
    auto wait = minimum.value_or(Tick{});
    if (steps) {
      auto step = std::floor(fraction * steps);
      fraction = step / steps;
      auto remaining = std::ceil((step + 1) * n / steps) - t.count();
      wait = remaining >= static_cast<long double>(Tick::max().count())
                 ? Tick::max()
                 : Tick{std::max<Tick::rep>(1, static_cast<Tick::rep>(remaining))};
    }
    float v = static_cast<float>(fraction);
    if (easing)
      v = easing(v);
    if (!repeating)
      wait = std::min(wait, duration - elapsed);
    return {{v}, wait};
  }
};
class AnimationElement {
  Element base;
  using Transform = std::function<void(Element&, FrameAnimationPhase)>;
  std::vector<std::pair<FrameAnimation, Transform>> transforms;

 public:
  explicit AnimationElement(Element item) : base(std::move(item)) {}
  AnimationElement& with_animation(FrameAnimation animation, Transform transform) {
    if (!transform)
      throw std::invalid_argument("missing animation");
    transforms.emplace_back(std::move(animation), std::move(transform));
    return *this;
  }
  AnimationElement& with_animations(std::vector<std::pair<FrameAnimation, Transform>> entries) {
    for (auto& e : entries)
      with_animation(std::move(e.first), std::move(e.second));
    return *this;
  }
  template <class F>
  AnimationElement& map_element(F fn) {
    std::invoke(fn, base);
    return *this;
  }
  std::pair<Element, std::optional<Tick>> frame(Tick start, Tick now, bool reduced = false) const {
    Element result = base;
    std::optional<Tick> deadline;
    for (auto& [animation, apply] : transforms) {
      auto sample = animation.frame(start, now, {}, reduced);
      apply(result, sample.phase);
      if (sample.next && (!deadline || sample.next < deadline))
        deadline = sample.next;
    }
    return {std::move(result), deadline};
  }
};
class SpringAnimationElement {
  Element base;
  SpringAnimation animation;
  std::function<void(Element&, float)> transform;

 public:
  SpringAnimationElement(Element item, SpringAnimation motion, std::function<void(Element&, float)> change)
      : base(std::move(item)), animation(std::move(motion)), transform(std::move(change)) {
    if (!transform)
      throw std::invalid_argument("missing spring transform");
  }
  SpringAnimation& playback() { return animation; }
  template <class F>
  SpringAnimationElement& map_element(F fn) {
    std::invoke(fn, base);
    return *this;
  }
  std::pair<Element, bool> frame(Tick elapsed, bool reduced = false) {
    auto active = animation.step(elapsed, reduced);
    auto result = base;
    transform(result, animation.current().position);
    return {std::move(result), active};
  }
};
struct SpringPhase {
  float value;
};
inline SpringPhase spring_output(bool, float value) {
  return {value};
}
inline float spring_output(float, float value) {
  return value;
}
inline Spring ramp(Spring s, float speed, Tick dt) {
  if (!(s.stiffness > 0))
    throw std::invalid_argument("spring stiffness");
  float lag = -s.damping * speed / s.stiffness, initial = s.target;
  s.target += lag;
  s.velocity -= speed;
  s.advance(dt, std::numeric_limits<float>::min());
  float distance = speed * (1.f / std::milli::den) * static_cast<float>(dt.count());
  s.target = initial + distance;
  s.position += distance;
  s.velocity += speed;
  return s;
}
// Mechanical energy decreases monotonically even when displacement does not.
inline Tick settle_time(Spring s, float tolerance) {
  if (!(tolerance > 0 && s.mass > 0 && s.stiffness > 0 && s.damping >= 0))
    throw std::invalid_argument("spring");
  auto bounded = [&](int ms) {
    auto sample = s;
    sample.advance(Tick(ms), std::numeric_limits<float>::min());
    return std::hypot(double(sample.position) - s.target, sample.velocity * std::sqrt(double(s.mass) / s.stiffness)) <=
           tolerance;
  };
  constexpr int maxSettleMs = 60000;
  int lo = 0, hi = maxSettleMs;
  if (bounded(0))
    return Tick(0);
  if (s.damping == 0)
    return Tick::max();
  if (!bounded(hi))
    throw std::range_error("spring exceeds 60 seconds");
  while (hi - lo > 1) {
    int mid = (lo + hi) / 2;
    if (bounded(mid))
      hi = mid;
    else
      lo = mid;
  }
  return Tick(hi);
}
struct PredictedPan {
  float actual = 0, displayed = 0, velocity = 0;
  std::optional<Tick> last;
  float sample(float position, float prediction, Tick timestamp) {
    if (last && timestamp <= *last)
      return 0;
    float step = position - actual;
    if (last)
      velocity = step * static_cast<float>(std::milli::den) / static_cast<float>((timestamp - *last).count());
    last = timestamp;
    actual = position;
    float delta = prediction - displayed;
    if (step * delta <= 0)
      return 0;
    displayed = prediction;
    return delta;
  }
  float release(float momentum = 0) {
    float remaining = actual + momentum - displayed;
    if (momentum * remaining < 0)
      remaining = 0;
    displayed += remaining;
    return remaining;
  }
};
inline float fling_spline(float t) {
  auto cubic = [](float u, float a, float b) {
    float v = 1 - u;
    return 3 * u * v * (a * v + b * u) + u * u * u;
  };
  if (t <= 0)
    return 0;
  if (t >= 1)
    return 1;
  float l = 0, h = 1;
  constexpr float x1 = .175f, x2 = .35f, y1 = .5f, y2 = 1.f;
  constexpr int bisectionSteps = 22;
  for (int i = 0; i < bisectionSteps; ++i) {
    auto m = (l + h) / 2;
    if (cubic(m, x1, x2) < t)
      l = m;
    else
      h = m;
  }
  return cubic((l + h) / 2, y1, y2);
}
struct PathTiles {
  double left, top, width, height;
  unsigned cols, rows;
  static PathTiles bin(float x, float y, float right, float bottom, float scale) {
    double w = (double(right) - x) * scale, h = (double(bottom) - y) * scale;
    if (!(scale > 0 && w > 0 && h > 0 && w <= FLT_MAX && h <= FLT_MAX && std::abs(double(x) * scale) <= FLT_MAX &&
          std::abs(double(y) * scale) <= FLT_MAX && std::abs(double(right) * scale) <= FLT_MAX &&
          std::abs(double(bottom) * scale) <= FLT_MAX))
      return {};
    constexpr double preferredTiles = 3;
    constexpr double minEdge = 256., maxEdge = 384., maxTiles = 96.;
    auto edge = std::max(std::clamp(std::max(w, h) / preferredTiles, minEdge, maxEdge), std::max(w, h) / maxTiles);
    return {double(x) * scale, double(y) * scale, w, h, unsigned(std::ceil(w / edge)), unsigned(std::ceil(h / edge))};
  }
  unsigned visible(Rect clip) const {
    if (!rows || !cols || clip.w <= 0 || clip.h <= 0)
      return 0;
    auto count = [](double at, double size, double low, double span, unsigned n) {
      double a = std::clamp((at - low) / span, 0., 1.), b = std::clamp((at + size - low) / span, 0., 1.);
      return b > a ? unsigned(std::ceil(b * n) - std::floor(a * n)) : 0u;
    };
    return count(clip.x, clip.w, left, width, cols) * count(clip.y, clip.h, top, height, rows);
  }
};
}  // namespace gpui
