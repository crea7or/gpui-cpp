#include <gpui/graphics.h>

#include <array>
#include <charconv>
#include <cmath>
#include <numbers>
namespace gpui {
namespace graphicsLimits {
inline constexpr auto maxPatternPeriod = 8192;
inline constexpr auto criticalTolerance = 1e-10;
inline constexpr auto stopVelocity = .01f;
inline constexpr auto maxSpringDurationMs = 60000;
inline constexpr auto sampleTolerance = 1e-9f;
inline constexpr auto maxAtlasSide = 2048;
}  // namespace graphicsLimits
Length Length::parse_percent(std::string_view s) {
  if (!s.ends_with('%'))
    throw std::invalid_argument("percentage");
  s.remove_suffix(1);
  double v{};
  auto result = std::from_chars(s.data(), s.data() + s.size(), v);
  if (result.ec != std::errc{} || result.ptr != s.data() + s.size() || !std::isfinite(float(v / 100)))
    throw std::invalid_argument("percentage");
  return relative(float(v / 100));
}
std::string Length::percentage() const {
  if (unit != percent || !std::isfinite(value))
    throw std::invalid_argument("percentage");
  std::array<char, 64> buffer{};
  auto end = std::to_chars(buffer.data(), std::to_address(buffer.end()), value * 100);
  if (end.ec != std::errc{})
    throw std::range_error("percentage");
  return std::string(buffer.data(), end.ptr) + "%";
}
Rgba Rgba::hex(std::string_view s) {
  constexpr auto spaces = " \t\n\r";
  auto start = s.find_first_not_of(spaces);
  if (start == s.npos)
    throw std::invalid_argument("empty color");
  s = s.substr(start, s.find_last_not_of(spaces) - start + 1);
  if (s.front() == '#')
    s.remove_prefix(1);
  if (s.size() != 3 && s.size() != 4 && s.size() != 6 && s.size() != 8)
    throw std::invalid_argument("color length");
  uint32_t bits = 0;
  for (auto c : s) {
    unsigned digit = 0;
    if (std::from_chars(&c, std::next(&c), digit, 16).ec != std::errc{})
      throw std::invalid_argument("hex digit");
    bits = s.size() <= 4 ? (bits << 8) | (digit * 17) : (bits << 4) | digit;
  }
  if (s.size() == 3 || s.size() == 6)
    bits = (bits << 8) | 255;
  return unpack(bits);
}
Rect device_bounds(Rect r, float scale, bool covering) {
  if (!(scale > 0 && std::isfinite(scale)))
    throw std::invalid_argument("device scale");
  auto edge = [&](float v, bool high) {
    float px = v * scale;
    return covering ? (high ? std::ceil(px) : std::floor(px)) : round_half_toward_zero(px);
  };
  float x = edge(r.x, false), y = edge(r.y, false);
  return {x, y, r.w <= 0 ? 0 : edge(r.x + r.w, true) - x, r.h <= 0 ? 0 : edge(r.y + r.h, true) - y};
}
unsigned PaintOrder::insert(Rect bounds, unsigned kind, unsigned sharedThrough) {
  std::pair<unsigned, unsigned> winner{};
  for (const auto& e : entries)
    if (bounds.intersects(e.bounds))
      winner = std::max(winner, e.key);
  unsigned order = winner.first ? winner.first + (winner.second > sharedThrough) : 1;
  auto key = std::pair{order, kind};
  auto covers = [](Rect a, Rect b) {
    return a.w > 0 && a.h > 0 && b.w > 0 && b.h > 0 && a.x <= b.x && a.y <= b.y && a.x + a.w >= b.x + b.w &&
           a.y + a.h >= b.y + b.h;
  };
  for (const auto& e : entries)
    if (e.key >= key && covers(e.bounds, bounds))
      return order;
  std::erase_if(entries, [&](const Entry& e) {
    return e.key <= key && covers(bounds, e.bounds);
  });
  entries.push_back({bounds, key});
  return order;
}
float Length::resolve(float available, float em, float scale, float fallback) const {
  if (!std::isfinite(value) || !(scale > 0))
    throw std::invalid_argument("invalid length");
  switch (unit) {
    case automatic:
      return fallback;
    case pixels:
      return value;
    case percent:
      return value * available;
    case rems:
      return em * value;
    case device:
      return value / scale;
  }
  throw std::invalid_argument("invalid unit");
}
Matrix Matrix::then(Matrix n) const {
  auto p = n.apply({x, y});
  return {n.a * a + n.c * b, n.b * a + n.d * b, n.a * c + n.c * d, n.b * c + n.d * d, p.x, p.y};
}
Matrix Matrix::inverse() const {
  float det = a * d - b * c;
  if (det == 0 || !std::isfinite(det))
    throw std::invalid_argument("singular transform");
  return {d / det, -b / det, -c / det, a / det, (c * y - d * x) / det, (b * x - a * y) / det};
}
PathPoint PathBuilder::current_point() const {
  if (path.empty())
    throw std::logic_error("path has no current point");
  if (path.back().op != PathCommand::Op::close)
    return path.back().end;
  for (auto it = path.rbegin(); it != path.rend(); ++it)
    if (it->op == PathCommand::Op::move)
      return it->end;
  throw std::logic_error("path has no subpath");
}
PathBuilder& PathBuilder::arc_to(PathPoint radii, float rotationDegrees, bool largeArc, bool sweep, PathPoint to) {
  auto from = current_point();
  for (float value : {from.x, from.y, to.x, to.y, radii.x, radii.y, rotationDegrees})
    if (!std::isfinite(value))
      throw std::invalid_argument("invalid arc");
  if (from.x == to.x && from.y == to.y)
    return *this;
  double rx = std::abs(double(radii.x)), ry = std::abs(double(radii.y));
  if (!rx || !ry)
    return line(to.x, to.y);
  // Transform the endpoint pair into a unit circle and enlarge radii if needed.
  constexpr double pi = std::numbers::pi;
  double phi = std::remainder(double(rotationDegrees), 360.) * pi / 180.;
  double cs = std::cos(phi), sn = std::sin(phi);
  double dx = (double(from.x) - to.x) / 2, dy = (double(from.y) - to.y) / 2;
  double x = (cs * dx + sn * dy) / rx, y = (cs * dy - sn * dx) / ry;
  double ratio = std::hypot(x, y);
  if (ratio > 1) {
    rx *= ratio;
    ry *= ratio;
    x /= ratio;
    y /= ratio;
    ratio = 1;
  }
  double k = (largeArc == sweep ? -1. : 1.) * std::sqrt(std::max(0., 1 - ratio * ratio)) / ratio;
  double cx = k * y, cy = -k * x;
  double theta = std::atan2(y - cy, x - cx);
  double span = std::atan2(-y - cy, -x - cx) - theta;
  if (sweep && span < 0)
    span += 2 * pi;
  if (!sweep && span > 0)
    span -= 2 * pi;
  int segments = std::max(1, static_cast<int>(std::ceil(std::abs(span) / (pi / 2))));
  double step = span / segments;
  double tangent = 4. / 3 * std::tan(step / 4);
  auto projected = [&](double t, double slope) {
    double u = rx * (cx + std::cos(t) - slope * std::sin(t));
    double v = ry * (cy + std::sin(t) + slope * std::cos(t));
    double px = (double(from.x) + to.x) / 2 + cs * u - sn * v;
    double py = (double(from.y) + to.y) / 2 + sn * u + cs * v;
    if (std::abs(px) > std::numeric_limits<float>::max() || std::abs(py) > std::numeric_limits<float>::max())
      throw std::out_of_range("arc extent");
    return PathPoint{static_cast<float>(px), static_cast<float>(py)};
  };
  std::vector<PathCommand> additions;
  for (int i = 0; i < segments; ++i) {
    double end = theta + step;
    additions.push_back({PathCommand::Op::cubic,
                         i + 1 == segments ? to : projected(end, 0),
                         projected(theta, tangent),
                         projected(end, -tangent)});
    theta = end;
  }
  path.insert(path.end(), additions.begin(), additions.end());
  return *this;
}
Matrix Matrix::rotate(float angle) {
  float s = std::sin(angle), co = std::cos(angle);
  // At quarter turns the small residual from sin/cos can push a sprite
  // across the next integer pixel boundary when its raster is rounded up.
  auto zero = [](float n) {
    return std::abs(n) < std::numeric_limits<float>::epsilon() ? 0.f : n;
  };
  return {zero(co), zero(s), -zero(s), zero(co)};
}
namespace {
unsigned char channel(float f) {
  if (!std::isfinite(f))
    throw std::invalid_argument("nonfinite component");
  return static_cast<unsigned char>(std::lround(std::clamp(f, 0.f, 1.f) * 255));
}
float linear(float x) {
  return x <= .04045f ? x / 12.92f : std::pow((x + .055f) / 1.055f, 2.4f);
}
float srgb(float x) {
  return x <= .0031308f ? x * 12.92f : 1.055f * std::pow(x, 1 / 2.4f) - .055f;
}
}  // namespace
uint32_t Rgba::rgb() const {
  return (uint32_t(channel(r)) << 16) | (uint32_t(channel(g)) << 8) | channel(b);
}
uint32_t Rgba::packed() const {
  return rgb() << 8 | channel(a);
}
Rgba Rgba::unpack(uint32_t v) {
  return {float(v >> 24) / 255, float((v >> 16) & 255) / 255, float((v >> 8) & 255) / 255, float(v & 255) / 255};
}
Rgba Rgba::hsla(float h, float s, float l, float alpha) {
  h -= std::floor(h);
  s = std::clamp(s, 0.f, 1.f);
  l = std::clamp(l, 0.f, 1.f);
  auto value = [&](float n) {
    float k = std::fmod(n + 12 * h, 12.f);
    return l - s * std::min(l, 1 - l) * std::clamp(std::min(k - 3, 9 - k), -1.f, 1.f);
  };
  return {value(0), value(8), value(4), alpha};
}
Bitmap linear_gradient(unsigned w, unsigned h, std::span<const ColorStop> stops, float radians, ColorSpace space) {
  if (stops.empty() || !std::isfinite(radians))
    throw std::invalid_argument("gradient");
  float prev = 0;
  for (auto& s : stops) {
    if (!(s.at >= prev && s.at <= 1))
      throw std::invalid_argument("stop order");
    prev = s.at;
  }
  float dx = std::cos(radians), dy = std::sin(radians);
  float length = std::abs(dx) * static_cast<float>((w - 1)) + std::abs(dy) * static_cast<float>((h - 1));
  PixelSurface result;
  result.paint(w, h, [&](auto pixels) {
    for (unsigned y = 0; y < h; ++y)
      for (unsigned x = 0; x < w; ++x) {
        float t = (length != 0) ? .5f + ((static_cast<float>(x) - static_cast<float>((w - 1)) * .5f) * dx +
                                         (static_cast<float>(y) - static_cast<float>((h - 1)) * .5f) * dy) /
                                            length
                                : 0;
        auto it = std::upper_bound(stops.begin(), stops.end(), t, [](float p, auto& s) {
          return p < s.at;
        });
        auto& u = it == stops.begin() ? stops.front() : *(it - 1);
        auto& v = it == stops.end() ? stops.back() : *it;
        auto a = u.color, b = v.color;
        float f = v.at == u.at ? 0 : (t - u.at) / (v.at - u.at);
        float alpha = std::lerp(a.a, b.a, f);
        auto mix = [&](float m, float n) {
          if (space == ColorSpace::linear) {
            m = linear(m);
            n = linear(n);
          }
          float c = std::lerp(m * a.a, n * b.a, f);
          if (space == ColorSpace::linear && alpha > 0)
            c = srgb(c / alpha) * alpha;
          return channel(c);
        };
        auto i = 4 * (y * w + x);
        pixels[i] = mix(a.b, b.b);
        pixels[i + 1] = mix(a.g, b.g);
        pixels[i + 2] = mix(a.r, b.r);
        pixels[i + 3] = channel(alpha);
      }
  });
  return result.frame;
}
Bitmap pattern(unsigned w, unsigned h, unsigned period, Rgba one, Rgba two, bool slash) {
  if (!period || period > graphicsLimits::maxPatternPeriod)
    throw std::invalid_argument("pattern period");
  PixelSurface surface;
  surface.paint(w, h, [&](auto pixels) {
    for (unsigned y = 0; y < h; ++y)
      for (unsigned x = 0; x < w; ++x) {
        auto c = (slash ? ((x + y) / period) % 2 : (x / period + y / period) % 2) ? two : one;
        float a = std::clamp(c.a, 0.f, 1.f);
        size_t i = 4 * (w * y + x);
        pixels[i] = channel(c.b * a);
        pixels[i + 1] = channel(c.g * a);
        pixels[i + 2] = channel(c.r * a);
        pixels[i + 3] = channel(a);
      }
  });
  return surface.frame;
}
Bitmap fitted_image(const Image& image, unsigned w, unsigned h, ObjectFit fit) {
  PixelSurface output;
  output.paint(w, h, [&](auto pixels) {
    float sx = float(w) / static_cast<float>(image.width), sy = float(h) / static_cast<float>(image.height);
    if (fit != ObjectFit::fill) {
      float factor = fit == ObjectFit::cover ? std::max(sx, sy) : std::min(sx, sy);
      if (fit == ObjectFit::none)
        factor = 1;
      if (fit == ObjectFit::scale_down)
        factor = std::min(1.f, factor);
      sx = sy = factor;
    }
    for (unsigned y = 0; y < h; ++y)
      for (unsigned x = 0; x < w; ++x) {
        auto a = (static_cast<float>(x) + .5f - static_cast<float>(w) * .5f) / sx +
                 static_cast<float>(image.width) * .5f,
             b = (static_cast<float>(y) + .5f - static_cast<float>(h) * .5f) / sy +
                 static_cast<float>(image.height) * .5f;
        if (a >= 0 && b >= 0 && a < static_cast<float>(image.width) && b < static_cast<float>(image.height))
          std::copy_n(std::span(image.bgra).subspan(4 * (unsigned(b) * image.width + unsigned(a))).data(),
                      4,
                      std::span(pixels).subspan(4 * (y * w + x)).data());
      }
  });
  return output.frame;
}
bool ImageCache::contains(std::string_view key) const {
  return std::any_of(items.begin(), items.end(), [&](auto& i) {
    return i.key == key;
  });
}
Bitmap ImageCache::get_or_insert(std::string key, const std::function<Bitmap()>& load) {
  for (auto it = items.begin(); it != items.end(); ++it)
    if (it->key == key) {
      items.splice(items.begin(), items, it);
      if (adaptive) {
        items.front().used = ++access;
        items.front().reused = true;
        // Two passes without a touch indicate an inactive tail. Amortize
        // release so a single lookup never destroys a whole large cache.
        for (int n = 0; n < 2 && access - items.back().used > 2 * items.size(); ++n)
          drop_oldest();
      }
      return items.front().bitmap;
    }
  auto image = loads.load(load, [&] {
    return contains(key);
  });
  if (!image)
    throw std::invalid_argument("missing cache image");
  if (adaptive && key.capacity() / 2 > std::max<size_t>(key.size(), 16))
    key = std::string(key.data(), key.size());
  Item next{std::move(key), image, ++access};
  const auto size = charge(next);
  if (size > limit)
    return image;
  while (cost > limit - size || (adaptive && items.size() >= maxEntries)) {
    // Give frequently reused images another turn during one-off scans.
    if (adaptive && std::exchange(items.back().reused, false)) {
      items.back().used = access;
      items.splice(items.begin(), items, std::prev(items.end()));
    } else
      drop_oldest();
  }
  items.push_front(std::move(next));
  bytes += image->bgra.size();
  cost += size;
  return image;
}
size_t ImageCache::remove_where(const std::function<bool(std::string_view)>& match) {
  return items.remove_if([&](auto& i) {
    if (!match(i.key))
      return false;
    cost -= charge(i);
    bytes -= i.bitmap->bgra.size();
    return true;
  });
}
bool Spring::advance(Tick delta, float epsilon) {
  if (!(mass > 0 && stiffness > 0 && damping >= 0 && epsilon > 0) || delta.count() < 0)
    throw std::invalid_argument("invalid spring");
  // Closed form solution for a damped harmonic oscillator, including critical
  // damping.
  double t = static_cast<double>(delta.count()) * .001, rate = .5 * damping / mass,
         w2 = double(stiffness) / mass - rate * rate;
  double u = position - target, v = velocity, k = v + rate * u, a{}, b{};
  if (std::abs(w2) < graphicsLimits::criticalTolerance) {
    a = std::exp(-rate * t);
    b = a * t;
  } else if (w2 > 0) {
    double w = std::sqrt(w2), e = std::exp(-rate * t);
    a = e * std::cos(w * t);
    b = e * std::sin(w * t) / w;
  } else {
    double w = std::sqrt(-w2), m = std::exp((-rate + w) * t), n = std::exp((-rate - w) * t);
    a = (m + n) * .5;
    b = (m - n) / 2 / w;
  }
  position = target + float(u * a + k * b);
  velocity = float(v * a - (rate * k + w2 * u) * b);
  if (settled(epsilon)) {
    position = target;
    velocity = 0;
    return false;
  }
  return true;
}
bool ScrollPhysics::advance(Tick delta, float maximum) {
  if (!(drag > 0 && maximum >= 0) || delta.count() < 0)
    throw std::invalid_argument("scroll parameters");
  float decay = std::exp(-drag * float(delta.count()) * .001f);
  position += velocity * (1 - decay) / drag;
  velocity *= decay;
  if (position < 0 || position > maximum || std::abs(velocity) < graphicsLimits::stopVelocity)
    velocity = 0;
  position = std::clamp(position, 0.f, maximum);
  return velocity != 0;
}
std::string_view ActionRegistry::preferred_name(std::string_view name) const {
  for (auto& [key, info] : descriptions)
    for (auto& alias : info.deprecatedAliases)
      if (alias == name)
        return key;
  return name;
}
const ActionRegistry::Metadata* ActionRegistry::metadata(std::string_view name) const {
  auto it = descriptions.find(preferred_name(name));
  return it == descriptions.end() ? nullptr : &it->second;
}
void ActionRegistry::describe(std::string_view name, Metadata value) {
  if (!actions.contains(name))
    throw ActionBuildError("unknown action");
  for (auto& alias : value.deprecatedAliases) {
    auto resolved = preferred_name(alias);
    if (alias.empty() || alias == "NoAction" || alias == "Unbind" || actions.contains(alias) ||
        (resolved != alias && resolved != name) ||
        std::count(value.deprecatedAliases.begin(), value.deprecatedAliases.end(), alias) > 1)
      throw std::invalid_argument("ambiguous action alias");
  }
  descriptions.insert_or_assign(std::string(name), std::move(value));
}
void ActionRegistry::bind(std::string name, Handler callback) {
  if (preferred_name(name) != name)
    throw std::invalid_argument("action alias reserved");
  if (name.empty() || !callback || !actions.emplace(std::move(name), std::move(callback)).second)
    throw std::invalid_argument("invalid or duplicate action");
}
bool ActionRegistry::invoke(std::string_view name) const {
  auto it = actions.find(preferred_name(name));
  if (it == actions.end())
    return false;
  auto action = it->second;
  action();
  return true;
}
bool ActionRegistry::unbind(std::string_view name) {
  auto key = std::string(preferred_name(name));
  descriptions.erase(key);
  return actions.erase(key) != 0;
}
std::vector<std::string> ActionRegistry::names() const {
  std::vector<std::string> result;
  for (auto& item : actions)
    result.push_back(item.first);
  return result;
}
void rgba_premultiplied_to_bgra(std::span<unsigned char> data) {
  if (data.size() % 4)
    throw std::invalid_argument("RGBA length");
  for (size_t p = 0; p < data.size(); p += 4) {
    std::swap(data[p], data[p + 2]);
    unsigned a = data[p + 3];
    if (a && a < 255)
      for (size_t i = p; i < p + 3; i++)
        data[i] = static_cast<unsigned char>(std::min(255u, (unsigned(data[i]) * 255 + a / 2) / a));
  }
}
std::array<float, 4> gamma_correction(float gamma) {
  // GPUI platform.rs, b3503fcd, DirectWrite correction coefficients.
  constexpr float coefficientScale = 10000.f;
  static constexpr std::array<std::array<int, 4>, 13> coefficients = {{{0, 0, 0, 0},
                                                                       {166, -807, 2227, -751},
                                                                       {350, -1760, 4325, -1370},
                                                                       {543, -2821, 6302, -1876},
                                                                       {739, -3963, 8167, -2287},
                                                                       {933, -5161, 9926, -2616},
                                                                       {1121, -6395, 11588, -2877},
                                                                       {1300, -7649, 13159, -3080},
                                                                       {1469, -8911, 14644, -3234},
                                                                       {1627, -10170, 16051, -3347},
                                                                       {1773, -11420, 17385, -3426},
                                                                       {1908, -12652, 18650, -3476},
                                                                       {2031, -13864, 19851, -3501}}};
  if (!std::isfinite(gamma))
    throw std::invalid_argument("gamma");
  const auto& row = coefficients.at(std::lround(std::clamp(gamma, 1.f, 2.2f) * 10) - 10);
  constexpr float a = 256.f / 255;
  return {static_cast<float>(row[0]) * a * a / coefficientScale,
          static_cast<float>(row[1]) * a / coefficientScale,
          static_cast<float>(row[2]) * a * a / coefficientScale,
          static_cast<float>(row[3]) * a / coefficientScale};
}
float bounce(float x, const std::function<float(float)>& ease) {
  return ease(2 * std::min(x, 1 - x));
}
float pulsating_between(float low, float high, float x) {
  float t = std::sin(2 * std::numbers::pi_v<float> * x);
  return std::lerp(low, high, .5f + .25f * (t * t * t + t));
}
float eased(Ease mode, float x) {
  switch (mode) {
    case Ease::linear:
      return x;
    case Ease::smooth:
      return x < .5f ? 2 * x * x : 1 - 2 * (1 - x) * (1 - x);
    case Ease::quint: {
      float y = 1 - x;
      return 1 - y * y * y * y * y;
    }
    case Ease::quadratic:
      return x * x;
    case Ease::heartbeat: {
      float a = (x - .2f) / .06f, b = (x - .4f) / .05f;
      return std::exp(-a * a) + .58f * std::exp(-b * b);
    }
    case Ease::pulse:
      return pulsating_between(0, 1, x);
    case Ease::bounce:
      return bounce(x, [](float t) {
        return t;
      });
    default:
      return 1 - std::exp(-7 * x) * (std::cos(13 * x) + 7.f / 13 * std::sin(13 * x));
  }
}
SpringCurve sampled_easing(Spring config, float epsilon) {
  config.position = 0;
  config.target = 1;
  config.velocity = 0;
  auto sample = config;
  for (int t = 1; t <= graphicsLimits::maxSpringDurationMs; t++)
    if (!sample.advance(Tick(1), epsilon))
      return {config, Tick(t)};
  throw std::invalid_argument("spring does not settle within 60 seconds");
}
float SpringCurve::sample(float fraction) const {
  if (!(fraction >= 0 && fraction <= 1))
    throw std::invalid_argument("curve fraction");
  if (fraction == 1)
    return initial.target;
  auto s = initial;
  s.advance(Tick(std::lround(double(duration.count()) * fraction)), graphicsLimits::sampleTolerance);
  return s.position;
}
ActionRegistry::Action ActionRegistry::build(std::string_view name) const {
  if (name == "NoAction")
    return {Action::Kind::none, {}};
  if (name == "Unbind")
    return {Action::Kind::unbind, {}};
  name = preferred_name(name);
  if (!actions.contains(name))
    throw ActionBuildError("unknown action " + std::string(name));
  return {Action::Kind::named, std::string(name)};
}
void StylePatch::apply(Layout& l) const {
  if (gridLocation) {
    l.gridRow = gridLocation->row;
    l.gridColumn = gridLocation->column;
  }
  if (display)
    l.display = *display;
  if (dimensions)
    l.style = *dimensions;
  if (columns)
    l.tracks = *columns;
  if (rows)
    l.rowTracks = *rows;
  if (gap)
    l.gap = *gap;
  if (padding)
    l.padding = *padding;
  if (l.element)
    apply(*l.element);
}
void StylePatch::apply(Element& e) const {
  if (whiteSpace)
    e.whiteSpace = *whiteSpace;
  if (corners)
    e.corners = *corners;
  if (cursor)
    e.cursor = *cursor;
  if (align)
    e.align = *align;
  if (borderStyle)
    e.borderStyle = *borderStyle;
  if (hitTest)
    e.hitTest = *hitTest;
  if (ellipsis)
    e.ellipsis = *ellipsis;
  if (tabStop)
    e.tabStop = *tabStop;
  if (runs)
    e.runs = *runs;
  if (color)
    e.color = *color;
  if (foreground)
    e.foreground = *foreground;
  if (borderColor)
    e.borderColor = *borderColor;
  if (radius)
    e.radius = *radius;
  if (opacity)
    e.opacity = *opacity;
  if (fontSize)
    e.fontSize = *fontSize;
  if (shadow)
    e.shadowBlur = *shadow;
  if (border)
    e.borderWidth = *border;
  if (bold)
    e.bold = *bold;
  if (underline)
    e.underline = *underline;
  if (wrap)
    e.wrap = *wrap;
  if (visible)
    e.visible = *visible;
}
SpriteAtlas::SpriteAtlas(unsigned dimension) : side(dimension) {
  if (!side || side > graphicsLimits::maxAtlasSide)
    throw std::invalid_argument("atlas side");
  pixels.resize(size_t(side) * side * 4);
}
bool SpriteAtlas::remove_overflow(uint64_t id) {
  auto found = standalone.find(id);
  if (found == standalone.end())
    return false;
  overflowBytes -= found->second->image->bgra.size();
  overflow.erase(found->second);
  standalone.erase(found);
  return true;
}
void SpriteAtlas::trim_overflow() {
  while (overflowLimit && overflowBytes > *overflowLimit && overflow.size() > 1) {
    // remove() destroys the entry, so it cannot borrow its key.
    const auto key = std::move(overflow.front().key);
    remove(key);
  }
}
bool SpriteAtlas::remove(std::string_view key) {
  auto it = tiles.find(key);
  if (it == tiles.end())
    return false;
  auto tile = it->second;
  if (!remove_overflow(tile.id)) {
    holes.push_back(tile);
    for (unsigned row = 0; row < tile.height; row++)
      std::fill_n(pixels.begin() + 4 * ((tile.y + row) * side + tile.x), 4 * tile.width, static_cast<unsigned char>(0));
  }
  if (tile.kind == TextureKind::mask || tile.kind == TextureKind::subpixel)
    invalidated.mark();
  tiles.erase(it);
  return true;
}
void SpriteAtlas::clear() {
  holes.clear();
  standalone.clear();
  overflow.clear();
  overflowBytes = 0;
  invalidated.mark();
  tiles.clear();
  std::fill(pixels.begin(), pixels.end(), static_cast<unsigned char>(0));
  x = y = line = 0;
  ++generation;
}
bool SpriteAtlas::valid(const AtlasTile& t) const {
  return t.owner.lock() == owner && t.generation == generation && std::any_of(tiles.begin(), tiles.end(), [&](auto& p) {
           auto& a = p.second;
           return t.id == a.id && t.width == a.width && t.height == a.height && t.x == a.x && t.y == a.y &&
                  t.kind == a.kind;
         });
}
AtlasTile SpriteAtlas::insert(std::string key, TextureKind kind, const std::function<Bitmap()>& make) {
  if (auto it = tiles.find(key); it != tiles.end()) {
    if (it->second.kind != kind)
      throw std::invalid_argument("atlas key kind");
    if (auto found = standalone.find(it->second.id); found != standalone.end())
      overflow.splice(overflow.end(), overflow, found->second);
    return it->second;
  }
  auto image = loads.load(make, [&] {
    return tiles.contains(key);
  });
  if (!image)
    throw std::invalid_argument("empty tile");
  auto spill = [&] {
    AtlasTile single{++serial, generation, kind, 0, 0, image->width, image->height, owner};
    std::list<Overflow> added;
    added.push_back({single.id, key, image});
    auto [entry, inserted] = standalone.emplace(single.id, added.begin());
    try {
      tiles.emplace(std::move(key), single);
    } catch (...) {
      standalone.erase(entry);
      throw;
    }
    overflow.splice(overflow.end(), added);
    overflowBytes += image->bgra.size();
    trim_overflow();
    return single;
  };
  if (image->width > side || image->height > side)
    return spill();
  auto hole = std::find_if(holes.begin(), holes.end(), [&](auto& slot) {
    return slot.width == image->width && slot.height == image->height;
  });
  unsigned left{}, top{};
  if (hole != holes.end()) {
    left = hole->x;
    top = hole->y;
    holes.erase(hole);
  } else {
    if (x + image->width > side) {
      y += line;
      line = x = 0;
    }
    if (y + image->height > side)
      return spill();
    left = x;
    top = y;
    x += image->width;
    line = std::max(line, image->height);
  }
  AtlasTile t{++serial, generation, kind, left, top, image->width, image->height, owner};
  tiles.emplace(std::move(key), t);
  for (unsigned j = 0; j < t.height; j++)
    std::copy_n(std::span(image->bgra).subspan(4 * j * t.width).data(),
                4 * t.width,
                std::span(pixels).subspan(4 * ((t.y + j) * side + t.x)).data());

  return t;
}
Bitmap SpriteAtlas::snapshot() const {
  return std::make_shared<Image>(side, side, pixels);
}
Bitmap SpriteAtlas::extract(const AtlasTile& tile) const {
  if (!valid(tile))
    throw std::out_of_range("expired atlas entry");
  if (auto it = standalone.find(tile.id); it != standalone.end())
    return it->second->image;
  std::vector<unsigned char> result(4 * tile.width * tile.height);
  for (unsigned j = 0; j < tile.height; j++)
    std::copy_n(std::span(pixels).subspan(4 * ((tile.y + j) * side + tile.x)).data(),
                4 * tile.width,
                std::span(result).subspan(4 * j * tile.width).data());
  return std::make_shared<Image>(tile.width, tile.height, std::move(result));
}
}  // namespace gpui
