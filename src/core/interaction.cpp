#include <gpui/interaction.h>
#include "../cache_probe.h"

#include <array>
#include <cmath>
#include <numbers>
namespace gpui {
float Tween::sample(Tick t) const {
  if (!duration.count())
    return to;
  if (duration.count() < 0)
    throw std::invalid_argument("animation duration");
  t = std::max(t, Tick{});
  double x = alternate ? double((t % duration).count()) / static_cast<double>(duration.count())
                       : double(std::min(t, duration).count()) / static_cast<double>(duration.count());
  if (alternate && (t / duration) % 2)
    x = 1 - x;
  if (x <= 0)
    return from;
  if (x >= 1)
    return ease == Ease::pulse || ease == Ease::heartbeat ? from : to;
  switch (ease) {
    case Ease::pulse:
      x = .5 - .5 * std::cos(2 * std::numbers::pi * x);
      break;
    case Ease::heartbeat:
      x = x < .5 ? std::pow(std::sin(4 * std::numbers::pi * x), 4) * (x < .25 ? 1 : .6) : 0;
      break;
    case Ease::quadratic:
      x *= x;
      break;
    case Ease::smooth:
      x = x * x * (3 - 2 * x);
      break;
    case Ease::quint:
      x = 1 - std::pow(1 - x, 5);
      break;
    case Ease::bounce:
      x = 1 - std::abs(std::cos(10 * x)) * (1 - x) * (1 - x);
      break;
    case Ease::spring:
      x = 1 - std::exp(-7 * x) * (std::cos(13 * x) + 7.0 / 13 * std::sin(13 * x));
      break;
    default:
      break;
  }
  return from + (to - from) * float(x);
}
std::optional<Gesture> Gestures::feed(const Event& e, Tick now) {
  auto result = recognize(e, now);
  if (!result)
    return {};
  switch (result->type) {
    case Gesture::Type::hold:
      if (!enabled.hold)
        result->type = Gesture::Type::tap;
      [[fallthrough]];
    case Gesture::Type::tap:
      if (result->type == Gesture::Type::tap && !enabled.tap)
        return {};
      break;
    case Gesture::Type::drag:
    case Gesture::Type::drop:
      if (!enabled.drag)
        return {};
      break;
    case Gesture::Type::pinch:
      if (!enabled.pinch)
        return {};
      break;
    default:
      break;
  }
  return result;
}
std::optional<Gesture> Gestures::recognize(const Event& e, Tick now) {
  using T = Gesture::Type;
  auto it = std::find_if(contacts.begin(), contacts.end(), [&](auto& c) {
    return c.id == e.pointerId;
  });
  if (e.kind == Kind::cancel) {
    if (contacts.empty())
      return {};
    contacts.clear();
    return Gesture{T::cancel, e.x, e.y};
  }
  if (e.kind == Kind::down) {
    if (it != contacts.end() || contacts.size() >= 2)
      return {};
    if (contacts.empty()) {
      startX = e.x;
      startY = e.y;
      began = now;
      multi = dragging = false;
    } else
      multi = true;
    contacts.push_back({e.pointerId, e.x, e.y});
    return {};
  }
  if (it == contacts.end())
    return {};
  if (e.kind == Kind::up) {
    contacts.erase(it);
    if (multi)
      return {};
    auto dx = e.x - startX, dy = e.y - startY;
    return Gesture{dragging || std::hypot(dx, dy) > slop ? T::drop
                   : now - began >= hold                 ? T::hold
                                                         : T::tap,
                   e.x,
                   e.y,
                   dx,
                   dy,
                   1,
                   e.force};
  }
  if (e.kind != Kind::move)
    return {};
  auto old = *it;
  it->x = e.x;
  it->y = e.y;
  if (contacts.size() == 2) {
    auto other = it == contacts.begin() ? contacts.back() : contacts.front();
    auto before = std::hypot(old.x - other.x, old.y - other.y);
    auto after = std::hypot(e.x - other.x, e.y - other.y);
    if (before > 0 && after > 0)
      return Gesture{T::pinch, (e.x + other.x) / 2, (e.y + other.y) / 2, 0, 0, after / before};
  } else if (!multi) {
    if (!dragging && std::hypot(e.x - startX, e.y - startY) <= slop)
      return {};
    Gesture g{T::drag, e.x, e.y, e.x - (dragging ? old.x : startX), e.y - (dragging ? old.y : startY), 1, e.force};
    dragging = true;
    return g;
  }
  return {};
}
namespace {
constexpr unsigned firstFunctionKey = 112;
constexpr unsigned functionKeyCount = 24;
constexpr size_t maxExpressionLength = 4096;
constexpr int maxAncestors = 32;
constexpr int maxPredicateDepth = 64;
constexpr auto names = std::to_array<std::pair<unsigned, std::string_view>>(
    {{8, "Backspace"}, {9, "Tab"},   {13, "Enter"}, {27, "Esc"}, {32, "Space"}, {33, "PageUp"}, {34, "PageDown"},
     {35, "End"},      {36, "Home"}, {37, "Left"},  {38, "Up"},  {39, "Right"}, {40, "Down"},   {45, "Insert"},
     {46, "Delete"},   {186, ";"},   {187, "="},    {188, ","},  {189, "-"},    {190, "."},     {191, "/"},
     {192, "\x60"},    {219, "["},   {220, "\\"},   {221, "]"},  {222, "'"}});
std::string lower(std::string_view s) {
  std::string result(s);
  for (auto& c : result)
    if (c >= 'A' && c <= 'Z')
      c = char(c + ('a' - 'A'));
  return result;
}
// One context's condition in postfix order. Names view the source text.
struct Predicate;
std::vector<Predicate> parse_context(std::string_view, int depth = 0);
bool matches_terms(std::span<const Predicate>, std::string_view);
struct Predicate {
  struct Step {
    enum class Op { tag, equals, differs, negate, both, either, nested } op;
    std::string_view name = {}, value = {};
  };
  std::vector<Step> steps;
  std::vector<std::vector<Predicate>> groups;
  bool matches(std::string_view tags, std::string_view path) const {
    size_t nested = 0;
    // Each nested group leaves at most two pending operands.
    std::array<bool, 2 * maxPredicateDepth + 2> stack{};
    size_t top = 0;
    using Op = Step::Op;
    for (auto& step : steps)
      switch (step.op) {
        case Op::nested:
          stack.at(top++) = matches_terms(groups.at(nested++), path);
          break;
        case Op::negate:
          stack.at(top - 1) = !stack.at(top - 1);
          break;
        case Op::both:
          --top;
          stack.at(top - 1) = stack.at(top - 1) && stack.at(top);
          break;
        case Op::either:
          --top;
          stack.at(top - 1) = stack.at(top - 1) || stack.at(top);
          break;
        default:
          stack.at(top++) = present(step, tags) != (step.op == Op::differs);
      }
    return stack.front();
  }

 private:
  static bool present(const Step& step, std::string_view rest) {
    if (step.name == "*")
      return true;
    while (!rest.empty()) {
      auto item = rest.substr(0, rest.find(' '));
      auto split = item.find('=');
      if (item.substr(0, split) == step.name &&
          (step.op == Step::Op::tag || (split != item.npos && item.substr(split + 1) == step.value)))
        return true;
      rest.remove_prefix(std::min(item.size() + 1, rest.size()));
    }
    return false;
  }
};
struct PredicateParser {
  std::string_view text;
  std::vector<Predicate::Step> steps = {};
  int depth = 0;
  std::vector<std::vector<Predicate>> groups = {};
  using Op = Predicate::Step::Op;
  void skip() {
    while (text.starts_with(' '))
      text.remove_prefix(1);
  }
  bool eat(std::string_view t) {
    skip();
    if (!text.starts_with(t))
      return false;
    text.remove_prefix(t.size());
    return true;
  }
  std::string_view token() {
    skip();
    auto n = text.find_first_of(" !&|()=");
    auto result = text.substr(0, n);
    if (result.empty())
      throw std::invalid_argument("expected context name");
    text.remove_prefix(result.size());
    return result;
  }
  void atom() {
    if (++depth > maxPredicateDepth)
      throw std::invalid_argument("nested context");
    bool neg = false;
    while (eat("!"))
      neg = !neg;
    if (eat("(")) {
      size_t end = 0;
      int level = 1;
      bool hierarchy = false;
      for (; end < text.size(); ++end) {
        if (text[end] == '(')
          ++level;
        if (text[end] == ')' && --level == 0)
          break;
        hierarchy |= text[end] == '>';
      }
      if (hierarchy) {
        groups.push_back(parse_context(text.substr(0, end), depth));
        steps.push_back({Op::nested});
        text.remove_prefix(end);
      } else
        expression();
      if (!eat(")"))
        throw std::invalid_argument("unclosed context");
    } else {
      auto name = token();
      bool differs = eat("!=");
      bool compare = differs || eat("==") || eat("=");
      steps.push_back({differs   ? Op::differs
                       : compare ? Op::equals
                                 : Op::tag,
                       name,
                       compare ? token() : std::string_view{}});
    }
    --depth;
    if (neg)
      steps.push_back({Op::negate});
  }
  void group() {
    atom();
    while (eat("&&") || eat("&")) {
      atom();
      steps.push_back({Op::both});
    }
  }
  void expression() {
    group();
    while (eat("||") || eat("|")) {
      group();
      steps.push_back({Op::either});
    }
  }
  Predicate parse() && {
    expression();
    skip();
    if (!text.empty())
      throw std::invalid_argument("unexpected context token");
    return {std::move(steps), std::move(groups)};
  }
};
// A '>' separates successive contexts from root to focused node.
std::vector<Predicate> parse_context(std::string_view expr, int depth) {
  std::vector<Predicate> terms;
  if (expr.empty())
    return terms;
  if (expr.find('>') != expr.npos &&
      (expr.size() > maxExpressionLength || std::count(expr.begin(), expr.end(), '>') > maxAncestors))
    throw std::invalid_argument("context depth");
  for (;;) {
    auto split = expr.find('>');
    if (split != expr.npos && expr.find('(') < split) {
      int level = 0;
      split = expr.npos;
      for (size_t i = 0; i < expr.size(); ++i) {
        if (expr[i] == '(')
          ++level;
        if (expr[i] == ')')
          --level;
        if (!level && expr[i] == '>') {
          split = i;
          break;
        }
      }
    }
    auto term = expr.substr(0, split);
    if (term.find_first_not_of(' ') == term.npos)
      throw std::invalid_argument("missing context");
    terms.push_back(PredicateParser{term, {}, depth}.parse());
    if (split == expr.npos)
      return terms;
    expr.remove_prefix(split + 1);
  }
}
bool matches_terms(std::span<const Predicate> terms, std::string_view tags) {
  if (terms.empty())
    return tags.empty();
  auto parent = tags.rfind('>');
  auto last = [&] {
    return tags.substr(parent == tags.npos ? 0 : parent + 1);
  };
  if (!terms.back().matches(last(), tags))
    return false;
  for (auto term = terms.rbegin() + 1; term != terms.rend(); ++term) {
    bool found = false;
    while (!found && parent != tags.npos) {
      tags = tags.substr(0, parent);
      parent = tags.rfind('>');
      found = term->matches(last(), tags);
    }
    if (!found)
      return false;
  }
  return true;
}
}  // namespace
struct Keymap::Context {
  std::string source;
  std::vector<Predicate> terms;
  explicit Context(std::string text) : source(std::move(text)), terms(parse_context(source)) {}
  Context(const Context&) = delete;
  Context& operator=(const Context&) = delete;
  Context(Context&&) = delete;
  Context& operator=(Context&&) = delete;
  ~Context() = default;
};
Keystroke Keystroke::parse_with_os(std::string_view s, std::string_view os) {
  const auto platform = lower(os);
  const bool apple = platform == "macos" || platform == "ios";
  if (!apple && platform != "windows" && platform != "linux" && platform != "android")
    throw std::invalid_argument("unsupported shortcut platform");
  std::string normalized;
  while (s.size() > 1) {
    auto i = s.find_first_of("+-");
    if (i == s.npos)
      break;
    auto mod = lower(s.substr(0, i));
    if (mod == "primary")
      mod = apple ? "super" : "ctrl";
    if (apple && (mod == "cmd" || mod == "command"))
      mod = "super";
    if (apple && mod == "option")
      mod = "alt";
    normalized += mod;
    normalized += '-';
    s.remove_prefix(i + 1);
  }
  return parse(normalized + std::string(s));
}
Stroke parse_stroke(std::string_view text) {
  Stroke k{};
  while (text.size() > 1) {
    auto i = text.find_first_of("+-");
    if (i == text.npos)
      break;
    auto mod = lower(text.substr(0, i));
    if (mod == "ctrl" && !k.ctrl)
      k.ctrl = true;
    else if (mod == "alt" && !k.alt)
      k.alt = true;
    else if (mod == "shift" && !k.shift)
      k.shift = true;
    else if ((mod == "win" || mod == "super") && !k.win)
      k.win = true;
    else
      throw std::invalid_argument("invalid modifier");
    text.remove_prefix(i + 1);
  }
  auto name = lower(text);
  if (name == "escape")
    name = "esc";
  for (auto [key, label] : names)
    if (lower(label) == name) {
      k.key = key;
      return k;
    }
  if (name.size() == 1) {
    char c = name.front();
    if (c >= 'a' && c <= 'z')
      k.key = c - ('a' - 'A');
    else if (c >= '0' && c <= '9')
      k.key = c;
  }
  if (name.starts_with("f") && name.size() > 1 && name.size() <= 3 && name[1] != '0' &&
      name.find_first_not_of("0123456789", 1) == name.npos) {
    unsigned n = unsigned(std::stoi(name.substr(1)));
    if (n <= functionKeyCount)
      k.key = firstFunctionKey - 1 + n;
  }
  if (!k.key)
    throw std::invalid_argument("expected modifiers and a single key");
  return k;
}
std::string display_stroke(Stroke k) {
  std::string s;
  if (k.ctrl)
    s += "Ctrl+";
  if (k.shift)
    s += "Shift+";
  if (k.alt)
    s += "Alt+";
  if (k.win)
    s += "Win+";
  for (auto [key, label] : names)
    if (key == k.key)
      return s + std::string(label);
  if (k.key >= firstFunctionKey && k.key < firstFunctionKey + functionKeyCount)
    return s + "F" + std::to_string(k.key - firstFunctionKey + 1);
  if ((k.key >= 'A' && k.key <= 'Z') || (k.key >= '0' && k.key <= '9'))
    return s + char(k.key);
  throw std::invalid_argument("unknown key");
}
bool matches_context(std::string_view expr, std::string_view tags) {
  return matches_terms(parse_context(expr), tags);
}
const Keymap::Context& Keymap::compiled(size_t slot) const {
  if (contexts.empty())
    contexts.resize(bindings.size());
  auto& entry = contexts.at(slot);
  if (auto* p = diagnostics::cacheProbe) {
    p->contexts.lookup(bool(entry));
    p->contexts.retained(contexts.size(), contexts.capacity() * sizeof(contexts.front()));
  }
  if (!entry)
    entry = std::make_shared<const Context>(bindings[slot].context);
  return *entry;
}
static uint64_t stroke_code(const Stroke& s) {
  return uint64_t(s.key) << 4 | uint64_t(s.ctrl) << 3 | uint64_t(s.alt) << 2 | uint64_t(s.shift) << 1 | uint64_t(s.win);
}
std::span<const Keymap::StrokeSlot> Keymap::starting_with(const Stroke& key) const {
  if (auto* p = diagnostics::cacheProbe)
    p->strokes.lookup(!strokes.empty());
  if (strokes.empty() && !bindings.empty()) {
    strokes.reserve(bindings.size());
    for (size_t i = 0; i < bindings.size(); ++i)
      strokes.emplace_back(stroke_code(bindings.items[i].first), i);
    std::sort(strokes.begin(), strokes.end());
  }
  if (auto* p = diagnostics::cacheProbe)
    p->strokes.retained(strokes.size(), strokes.capacity() * sizeof(strokes.front()));
  auto [first, last] = std::ranges::equal_range(strokes, stroke_code(key), {}, &StrokeSlot::first);
  return {first, last};
}
uint64_t Keymap::bind(std::string context, std::vector<Stroke> sequence, Id action) {
  if (sequence.empty())
    throw std::invalid_argument("empty shortcut");
  matches_context(context, {});
  Binding b{std::move(context), sequence.front(), {}, action};
  if (sequence.size() > 1) {
    b.second = sequence[1];
    b.tail.assign(sequence.begin() + 2, sequence.end());
  }
  bindings.push_back(std::move(b));
  reset();
  return version();
}
bool Keymap::unbind(Id action) {
  if (!std::erase_if(bindings.items, [&](auto& b) {
        return b.action == action;
      }))
    return false;
  bindings.dirty = true;
  reset();
  version();
  return true;
}
std::vector<size_t> Keymap::available(std::string_view context, std::span<const Stroke> start, Id action) const {
  (void)version();
  return candidates(context, start, action);
}
std::vector<size_t> Keymap::candidates(std::string_view context, std::span<const Stroke> start, Id action) const {
  struct Candidate {
    size_t slot, depth;
    int priority;
  };
  // Most strokes match just one or two bindings. Spill only on actual
  // matches, since a large keymap may have very few active contexts.
  std::array<Candidate, 8> local;
  size_t count = 0;
  std::vector<Candidate> overflow;
  auto add = [&](Candidate candidate) {
    if (count < local.size()) {
      local[count++] = candidate;
      return;
    }
    if (overflow.empty()) {
      overflow.reserve(2 * local.size());
      overflow.insert(overflow.end(), local.begin(), local.end());
    }
    overflow.push_back(candidate);
  };
  auto consider = [&](size_t i) {
    auto& b = bindings[i];
    if (action && b.action && b.action != action)
      return;
    auto tags = context;
    if (b.context.empty()) {
      add({i, 0, b.priority});
      return;
    }
    auto& terms = compiled(i).terms;
    for (;;) {
      if (matches_terms(terms, tags)) {
        add({i, tags.size() + 1, b.priority});
        break;
      }
      auto p = tags.rfind('>');
      if (p == tags.npos)
        break;
      tags = tags.substr(0, p);
    }
  };
  // A rule only affects bindings that share its first stroke.
  if (start.empty())
    for (size_t i = 0; i < bindings.size(); i++)
      consider(i);
  else
    for (auto& item : starting_with(start.front()))
      consider(item.second);
  auto matches = overflow.empty() ? std::span(local).first(count) : std::span(overflow);
  std::sort(matches.begin(), matches.end(), [](auto a, auto b) {
    if (a.priority != b.priority)
      return a.priority > b.priority;
    if (a.depth != b.depth)
      return a.depth > b.depth;
    return a.slot > b.slot;
  });
  std::vector<size_t> active, blocked;
  active.reserve(matches.size());
  for (auto m : matches) {
    auto& b = bindings[m.slot];
    if (!b.action) {
      blocked.push_back(m.slot);
      continue;
    }
    if (action && b.action != action)
      continue;
    if (!start.empty() &&
        (b.first != start.front() ||
         (start.size() > 1 && (!b.second || *b.second != start[1] || start.size() > 2 + b.tail.size() ||
                               !std::equal(start.begin() + 2, start.end(), b.tail.begin())))))
      continue;
    if (std::none_of(blocked.begin(), blocked.end(), [&](auto j) {
          auto& d = bindings[j];
          return (!d.disables || d.disables == b.action) && d.first == b.first &&
                 (!d.second || (d.second == b.second && d.tail == b.tail));
        }))
      active.push_back(m.slot);
  }
  return active;
}
std::optional<Id> Keymap::press(std::string_view context, Stroke key, Tick now) {
  bool restarted = false;
  return press_impl(context, key, now, restarted);
}
std::optional<Id> Keymap::press_impl(std::string_view context, Stroke key, Tick now, bool& restarted) {
  auto v = version();
  if (expired(now) || scope != context || pendingVersion != v) {
    restarted = pending();
    reset();
  }
  pendingVersion = v;
  if (pending() && key.key == 27) {
    reset();
    return 0;
  }
  for (;;) {
    prefix.push_back(key);
    fallback.reset();
    bool longer = false;
    for (auto slot : candidates(context, prefix, 0)) {
      const auto& b = bindings.items[slot];
      size_t n = b.second ? 2 + b.tail.size() : 1;
      if (prefix.size() > n || (prefix.size() >= 2 && prefix[1] != *b.second))
        continue;
      if (prefix.size() > 2 && !std::equal(prefix.begin() + 2, prefix.end(), b.tail.begin()))
        continue;
      if (prefix.size() == n) {
        if (!fallback)
          fallback = b.action;
      } else
        longer = true;
    }
    if (longer && fallback != 0) {
      scope = context;
      deadline = now + timeout;
      remaining = timeout;
      return 0;
    }
    if (fallback) {
      auto result = fallback;
      reset();
      return result;
    }
    if (prefix.size() == 1)
      for (auto& item : starting_with(key)) {
        const auto i = item.second;
        const auto& b = bindings.items[i];
        if (!b.action && !b.disables && !b.second && (b.context.empty() || matches_terms(compiled(i).terms, context))) {
          reset();
          return 0;
        }
      }
    bool retry = prefix.size() > 1;
    reset();
    if (!retry)
      return {};
    restarted = true;
  }
}
Rect AnchorOptions::place(float x, float y, float w, float h, Rect area, Rect parent) const {
  if (local) {
    x += parent.x;
    y += parent.y;
  }
  auto axis = [&](float p, float start, float length, float& extent, bool end, bool centered) {
    length = std::max(length, 0.f);
    extent = std::clamp(extent, 0.f, length);
    if (centered)
      return std::clamp(p - extent / 2, start, start + std::max(0.f, length - extent));
    float left = p - (end ? extent : 0), other = p - (end ? 0 : extent);
    if (flip && (left < start || left + extent > start + length) && other >= start && other + extent <= start + length)
      left = other;
    return std::clamp(left, start, start + std::max(0.f, length - extent));
  };
  x = axis(x,
           area.x + margins.x,
           area.w - margins.x - margins.w,
           w,
           corner == Anchor::topRight || corner == Anchor::bottomRight || corner == Anchor::rightCenter,
           corner == Anchor::topCenter || corner == Anchor::bottomCenter);
  y = axis(y,
           area.y + margins.y,
           area.h - margins.y - margins.h,
           h,
           is_bottom(corner),
           corner == Anchor::leftCenter || corner == Anchor::rightCenter);
  return {x, y, w, h};
}
Rect Anchored::place(Size size, Rect area, Rect parent) const {
  auto fraction = [](Anchor a, bool x) {
    if (x) {
      if (a == Anchor::topCenter || a == Anchor::bottomCenter)
        return .5f;
      return a == Anchor::topRight || a == Anchor::bottomRight || a == Anchor::rightCenter ? 1.f : 0.f;
    }
    if (a == Anchor::leftCenter || a == Anchor::rightCenter)
      return .5f;
    return is_bottom(a) ? 1.f : 0.f;
  };
  auto axis = [&](bool x, float point, float length, float start, float extent, float before, float after) {
    float origin = point + (options.local ? (x ? parent.x : parent.y) : 0.f);
    float shift = x ? delta.x : delta.y;
    float fixed = fraction(targetCorner, x), moving = fraction(options.corner, x);
    auto desired = [&](bool reverse) {
      float p = origin;
      if (target)
        p += (x ? target->w : target->h) * (reverse ? 1 - fixed : fixed);
      p += reverse && target ? -shift : shift;
      return p - length * (reverse ? 1 - moving : moving);
    };
    float value = desired(false);
    float end = start + extent;
    auto overflow = [&](float p) {
      return std::max(0.f, start - p) + std::max(0.f, p + length - end);
    };
    if (overflow(value) > 0 && (target || (!snap && options.flip))) {
      float alternate = desired(true);
      if (target ? overflow(alternate) < overflow(value) : overflow(alternate) == 0)
        value = alternate;
    }
    if (value + length > end)
      value = end - length - after;
    if (value < start)
      value = start + before;
    return value;
  };
  auto margin = options.margins;
  return {axis(true, target ? target->x : at.x, size.width, area.x, area.w, margin.x, margin.w),
          axis(false, target ? target->y : at.y, size.height, area.y, area.h, margin.y, margin.h),
          size.width,
          size.height};
}
Rect anchored(Rect a, float width, float height, Rect area) {
  auto w = std::clamp(width, 0.f, std::max(0.f, area.w)), h = std::clamp(height, 0.f, std::max(0.f, area.h));
  float y = a.y + a.h;
  if (y + h > area.y + area.h && a.y - area.y > area.y + area.h - y)
    y = a.y - h;
  return {std::clamp(a.x, area.x, area.x + std::max(0.f, area.w - w)),
          std::clamp(y, area.y, area.y + std::max(0.f, area.h - h)),
          w,
          h};
}
void PixelSurface::paint(unsigned w, unsigned h, const std::function<void(std::span<unsigned char>)>& draw) {
  if (!w || !h || w > Image::maxEdge || h > Image::maxEdge || size_t(w) * h > Image::maxPixels)
    throw std::invalid_argument("invalid surface");
  std::vector<unsigned char> data(size_t(w) * h * 4);
  draw(data);
  for (size_t i = 0; i < data.size(); i += 4)
    if (std::max({data[i], data[i + 1], data[i + 2]}) > data[i + 3])
      throw std::invalid_argument("expected premultiplied pixels");
  frame = std::make_shared<Image>(w, h, std::move(data));
}
Bitmap pattern(unsigned size, unsigned repeat, uint32_t a, uint32_t b, bool diagonal) {
  if (!repeat)
    throw std::invalid_argument("zero pattern period");
  PixelSurface target;
  target.paint(size, size, [&](auto pixels) {
    for (unsigned y = 0; y < size; ++y)
      for (unsigned x = 0; x < size; ++x) {
        auto color = ((diagonal ? (x + y) / repeat : x / repeat + y / repeat) % 2) ? a : b;
        unsigned i = 4 * (x + y * size);
        for (unsigned j = 0; j < 3; ++j)
          pixels[i + j] = static_cast<unsigned char>(color >> (8 * j));
        pixels[i + 3] = 255;
      }
  });
  return target.frame;
}
Bitmap transform(const Image& src, float angle, float opacity) {
  if (!std::isfinite(angle) || !(opacity >= 0 && opacity <= 1))
    throw std::invalid_argument("image transform");
  PixelSurface target;
  target.paint(src.width, src.height, [&](auto pixels) {
    float c = std::cos(angle), s = std::sin(angle), cx = static_cast<float>((src.width - 1)) * .5f,
          cy = static_cast<float>((src.height - 1)) * .5f;
    for (unsigned y = 0; y < src.height; ++y)
      for (unsigned x = 0; x < src.width; ++x) {
        long u = std::lround((static_cast<float>(x) - cx) * c + (static_cast<float>(y) - cy) * s + cx),
             v = std::lround((static_cast<float>(y) - cy) * c - (static_cast<float>(x) - cx) * s + cy);
        if (u < 0 || v < 0 || unsigned(u) >= src.width || unsigned(v) >= src.height)
          continue;
        for (unsigned j = 0; j < 4; ++j)
          pixels[4 * (x + y * src.width) + j] = static_cast<unsigned char>(
              std::lround(static_cast<float>(src.bgra[4 * (unsigned(u) + unsigned(v) * src.width) + j]) * opacity));
      }
  });
  return target.frame;
}
void Inspector::overlay(Scene& scene, uint32_t color) const {
  if (!element)
    return;
  Element mark{0, bounds, "", Role::label, color};
  mark.fillOpacity = .1f;
  mark.hitTest = false;
  mark.borderWidth = 2;
  mark.borderColor = color;
  mark.clip = element->clip;
  mark.zIndex = std::numeric_limits<int>::max();
  scene.add(std::move(mark));
}
Inspector inspect(const Scene& scene, float x, float y) {
  Inspector result;
  result.hit = scene.hit(x, y);
  for (Id key = result.hit; key;) {
    auto it = detail::find_control(scene.nodes, key);
    if (it == scene.nodes.end() || result.path.size() >= scene.nodes.size())
      throw std::logic_error("invalid scene ancestry");
    if (key == result.hit) {
      result.bounds = it->bounds;
      result.element = *it;
      for (auto lower = it; lower != scene.nodes.begin();) {
        --lower;
        if (lower->id && lower->visible && lower->bounds.contains(x, y) &&
            (!lower->clip || lower->clip->contains(x, y)))
          result.below.push_back(lower->id);
      }
    }
    result.path.push_back(key);
    key = it->parent;
  }
  std::reverse(result.path.begin(), result.path.end());
  return result;
}
}  // namespace gpui
