#pragma once
#include <gpui/ui.h>
namespace gpui {
namespace interactionDefaults {
inline constexpr uint32_t overlayColor = 0x25e5b0;
inline constexpr auto dragSlop = 5;
inline constexpr auto holdMs = 500;
inline constexpr auto keyTimeoutMs = 1000;
}  // namespace interactionDefaults
enum class Ease { linear, smooth, quint, bounce, spring, heartbeat, pulse, quadratic };
struct Tween {
  float from = 0, to = 0;
  Tick duration{};
  Ease ease = Ease::smooth;
  bool alternate = false;
  float sample(Tick elapsed) const;
};
struct Gesture {
  enum class Type { tap, hold, drag, drop, pinch, cancel } type = Type::cancel;
  float x = 0, y = 0, dx = 0, dy = 0, scale = 1, pressure = 0;
};
class Gestures {
  struct Contact {
    unsigned id;
    float x, y;
  };
  std::vector<Contact> contacts;
  float startX = 0, startY = 0;
  Tick began{};
  bool dragging = false, multi = false;

 public:
  struct Kinds {
    bool tap = true, hold = true, drag = true, pinch = true;
  };
  Kinds enabled{};
  float slop = interactionDefaults::dragSlop;
  Tick hold{interactionDefaults::holdMs};
  std::optional<Gesture> feed(const Event&, Tick now);

 private:
  std::optional<Gesture> recognize(const Event&, Tick);
};
struct Stroke {
  unsigned key;
  bool ctrl = false, shift = false, alt = false;
  bool win = false;
  bool operator==(const Stroke&) const = default;
};
Stroke parse_stroke(std::string_view text);
std::string display_stroke(Stroke);
bool matches_context(std::string_view expression, std::string_view tags);
class Keystroke {
  Stroke value;
  bool composing = false;

 public:
  explicit Keystroke(Stroke key) : value(key) {}
  static Keystroke parse(std::string_view s) { return Keystroke(parse_stroke(s)); }
  static Keystroke parse_with_os(std::string_view s, std::string_view os);
  Stroke as_keystroke() const { return value; }
  bool is_modifier_key() const {
    auto k = value.key;
    return (k >= 16 && k <= 18) || k == 91 || k == 92 || (k >= 160 && k <= 165);
  }
  std::string display() const { return display_stroke(value); }
  std::string unparse() const { return display(); }
  Keystroke with_simulated_ime(bool on = true) const {
    auto copy = *this;
    copy.composing = on;
    return copy;
  }
  bool is_ime_in_progress() const { return composing; }
  bool should_match(const Keystroke& key) const { return !composing && !key.composing && key.value == value; }
};
struct Modifiers {
  bool ctrl = false, shifted = false, alternate = false, platform = false, fn = false;
  static constexpr Modifiers none() { return {}; }
  static constexpr Modifiers control() { return {true}; }
  static constexpr Modifiers shift() { return {false, true}; }
  static constexpr Modifiers alt() { return {false, false, true}; }
  static constexpr Modifiers windows() { return {false, false, false, true}; }
  static constexpr Modifiers super_key() { return windows(); }
  static constexpr Modifiers command() { return windows(); }
  static constexpr Modifiers function() { return {false, false, false, false, true}; }
  static constexpr Modifiers command_shift() { return {false, true, false, true}; }
  static constexpr Modifiers control_shift() { return {true, true}; }
  static constexpr Modifiers secondary_key() { return control(); }
  constexpr bool secondary() const { return ctrl; }
  constexpr unsigned number_of_modifiers() const { return ctrl + shifted + alternate + platform + fn; }
  constexpr bool modified() const { return number_of_modifiers() != 0; }
  constexpr bool operator==(const Modifiers&) const = default;
  constexpr Modifiers operator|(Modifiers b) const {
    return {ctrl || b.ctrl, shifted || b.shifted, alternate || b.alternate, platform || b.platform, fn || b.fn};
  }
  constexpr bool is_subset_of(Modifiers b) const { return (*this | b) == b; }
};
struct ClickEvent {
  enum class Button { left, right, middle };
  Event up;
  Button pressed = Button::left, released = Button::left;
  unsigned count = 1;
  bool longPress = false, firstMouse = false;
  bool is_keyboard() const { return up.click.has_value(); }
  bool is_mouse() const { return !is_keyboard() && up.pointer == Pointer::mouse; }
  bool is_right_click() const { return is_mouse() && pressed == Button::right && released == pressed; }
  bool is_middle_click() const { return is_mouse() && pressed == Button::middle && released == pressed; }
  bool is_secondary() const { return is_right_click() || (!is_keyboard() && !is_mouse() && longPress); }
  bool standard_click() const {
    return is_keyboard() || (is_mouse() ? (pressed == Button::left && released == pressed) : !longPress);
  }
  bool first_focus() const { return is_mouse() && firstMouse; }
  unsigned click_count() const { return is_keyboard() ? 1 : count; }
  Point position() const { return up.click ? up.click->bounds.bottom_left() : Point{up.x, up.y}; }
  std::optional<Point> mouse_position() const {
    if (is_mouse())
      return position();
    return {};
  }
  Modifiers modifiers() const { return is_mouse() ? Modifiers{up.control, up.shift, up.alt, up.win} : Modifiers{}; }
};
class KeybindingKeystroke {
  Stroke stroke;
  std::optional<std::string> character;

 public:
  explicit KeybindingKeystroke(Stroke s, std::optional<std::string> c = {}) : stroke(s), character(std::move(c)) {}
  static KeybindingKeystroke from_keystroke(Stroke s) { return KeybindingKeystroke(s); }
  template <class F>
  static KeybindingKeystroke new_with_mapper(Stroke s, F&& mapper) {
    return KeybindingKeystroke(std::invoke(std::forward<F>(mapper), s));
  }
  Stroke inner() const { return stroke; }
  unsigned key() const { return stroke.key; }
  void set_key(unsigned k) { stroke.key = k; }
  const auto& key_char() const { return character; }
  void remove_key_char() { character.reset(); }
  Modifiers modifiers() const { return {stroke.ctrl, stroke.shift, stroke.alt, stroke.win}; }
  void set_modifiers(Modifiers m) {
    if (m.fn)
      throw std::invalid_argument("Fn is not a Windows shortcut modifier");
    stroke = {stroke.key, m.ctrl, m.shifted, m.alternate, m.platform};
  }
  std::string display() const { return display_stroke(stroke); }
  std::string unparse() const {
    auto keyName = display_stroke(Stroke{stroke.key});
    for (auto& c : keyName)
      if (c >= 'A' && c <= 'Z')
        c = char(c - 'A' + 'a');
    std::string s;
    if (stroke.ctrl)
      s += "ctrl-";
    if (stroke.alt)
      s += "alt-";
    if (stroke.shift)
      s += "shift-";
    if (stroke.win)
      s += "win-";
    return s + keyName;
  }
};
class OngoingScroll {
  std::optional<Tick> previous;
  std::optional<bool> vertical;

 public:
  void filter(Point& delta, GesturePhase phase, Tick now = monotonic_now()) {
    bool start = phase == GesturePhase::begin;
    if (phase == GesturePhase::end || phase == GesturePhase::cancelled || (start && delta.x == 0 && delta.y == 0)) {
      previous.reset();
      vertical.reset();
      return;
    }
    float x = std::abs(delta.x), y = std::abs(delta.y);
    if (x == 0 && y == 0)
      return;
    if (start || !previous || now < *previous || now - *previous >= Tick{28})
      vertical = x <= y;
    else if (vertical && std::max(x, y) >= 6 && (*vertical ? x >= y * 1.9f : y >= x * 1.9f))
      vertical.reset();
    previous = now;
    if (vertical) {
      if (*vertical)
        delta.x = 0;
      else
        delta.y = 0;
    }
  }
};
class ModifierTap {
  unsigned held = 0;

 public:
  void cancel() { held = 0; }
  bool pending() const { return held != 0; }
  std::optional<unsigned> update(unsigned mask, bool capsChanged = false, bool consumed = false) {
    auto previous = held;
    held = mask;
    if (capsChanged || consumed || (mask && (mask & (mask - 1))) || (mask && previous && mask != previous))
      held = mask ? ~0u : 0;
    if (!capsChanged && !consumed && !mask && previous && previous != ~0u)
      return previous;
    return {};
  }
  void input(const Event& e, bool dragging = false) {
    if (e.kind != Kind::move || dragging)
      cancel();
  }
};
struct Keymap {
  struct Binding {
    std::string context;
    Stroke first;
    std::optional<Stroke> second;
    Id action;
    std::vector<Stroke> tail = {};
    std::string metadata = {};
    int priority = 0;
    Id disables = 0;
    std::string input = {};
    std::string_view action_input() const& { return input; }
    static Binding load(std::string context, std::string_view sequence, Id action, std::string input = {}) {
      if (!context.empty())
        (void)matches_context(context, {});
      std::vector<Stroke> keys;
      while (!sequence.empty()) {
        auto start = sequence.find_first_not_of(" \t");
        if (start == sequence.npos)
          break;
        sequence.remove_prefix(start);
        auto end = sequence.find_first_of(" \t");
        keys.push_back(parse_stroke(sequence.substr(0, end)));
        if (end == sequence.npos)
          break;
        sequence.remove_prefix(end);
      }
      if (keys.empty())
        throw std::invalid_argument("empty binding");
      Binding result{std::move(context), keys.front(), {}, action};
      if (keys.size() > 1)
        result.second = keys[1];
      if (keys.size() > 2)
        result.tail.assign(keys.begin() + 2, keys.end());
      result.input = std::move(input);
      return result;
    }
    std::vector<Stroke> keystrokes() const {
      std::vector<Stroke> result{first};
      if (second)
        result.push_back(*second);
      result.insert(result.end(), tail.begin(), tail.end());
      return result;
    }
    bool match_keystrokes(std::span<const Stroke> sequence, bool allowPrefix = false) const {
      auto keys = keystrokes();
      return (allowPrefix ? sequence.size() <= keys.size() : sequence.size() == keys.size()) &&
             std::equal(sequence.begin(), sequence.end(), keys.begin());
    }
    std::string_view predicate() const { return context; }
    std::string_view meta() const { return metadata; }
    Binding& set_meta(std::string value) {
      metadata = std::move(value);
      return *this;
    }
    Binding with_meta(std::string value) const {
      auto copy = *this;
      copy.set_meta(std::move(value));
      return copy;
    }
    bool operator==(const Binding&) const = default;
  };
  // Structural edits have a cheap dirty bit. A caller taking a mutable
  // reference may edit it much later, so only that path needs snapshots.
  class BindingList {
    friend struct Keymap;
    using Storage = std::vector<Binding>;
    Storage items;
    mutable Storage snapshot;
    mutable bool dirty = false;
    bool exposed = false;
    Storage& edit() {
      if (!exposed) {
        snapshot = items;
        exposed = true;
      }
      return items;
    }

   public:
    using value_type = Binding;
    using iterator = Storage::iterator;
    using const_iterator = Storage::const_iterator;
    BindingList() = default;
    BindingList(const BindingList&) = default;
    BindingList(BindingList&&) noexcept = default;
    BindingList& operator=(const BindingList& other) {
      if (this != &other)
        *this = other.items;
      return *this;
    }
    BindingList& operator=(BindingList&& other) noexcept {
      if (this != &other) {
        items = std::move(other.items);
        snapshot = std::move(other.snapshot);
        exposed = other.exposed;
        dirty = other.dirty = true;
      }
      return *this;
    }
    BindingList& operator=(const Storage& values) {
      items = values;
      dirty = true;
      return *this;
    }
    BindingList& operator=(std::initializer_list<Binding> values) {
      items = values;
      dirty = true;
      return *this;
    }
    operator const Storage&() const noexcept { return items; }
    size_t size() const noexcept { return items.size(); }
    bool empty() const noexcept { return items.empty(); }
    void reserve(size_t n) { items.reserve(n); }
    void clear() noexcept {
      dirty |= !empty();
      items.clear();
      snapshot.clear();
      exposed = false;
    }
    void push_back(Binding b) {
      items.push_back(std::move(b));
      dirty = true;
    }
    template <class... Args>
    Binding& emplace_back(Args&&... args) {
      return edit().emplace_back(std::forward<Args>(args)...);
    }
    void pop_back() {
      items.pop_back();
      dirty = true;
    }
    iterator erase(const_iterator i) { return edit().erase(i); }
    iterator erase(const_iterator i, const_iterator j) { return edit().erase(i, j); }
    template <class... Args>
    iterator insert(const_iterator i, Args&&... args) {
      return edit().insert(i, std::forward<Args>(args)...);
    }
    Binding& operator[](size_t i) { return edit()[i]; }
    const Binding& operator[](size_t i) const { return items[i]; }
    Binding& at(size_t i) { return edit().at(i); }
    const Binding& at(size_t i) const { return items.at(i); }
    Binding& front() { return edit().front(); }
    const Binding& front() const { return items.front(); }
    Binding& back() { return edit().back(); }
    const Binding& back() const { return items.back(); }
    Binding* data() { return edit().data(); }
    const Binding* data() const { return items.data(); }
    auto begin() { return edit().begin(); }
    auto end() { return edit().end(); }
    auto begin() const { return items.begin(); }
    auto end() const { return items.end(); }
    auto cbegin() const { return items.cbegin(); }
    auto cend() const { return items.cend(); }
    auto rbegin() { return edit().rbegin(); }
    auto rend() { return edit().rend(); }
    auto rbegin() const { return items.rbegin(); }
    auto rend() const { return items.rend(); }
  };
  BindingList bindings;
  std::vector<size_t> available(std::string_view context, std::span<const Stroke> start = {}, Id action = 0) const;
  // nullopt passes to Windows. Zero consumes a prefix or cancellation.
  std::optional<Id> press(std::string_view context, Stroke key, Tick now);
  bool pending() const { return !prefix.empty(); }
  bool is_paused() const { return paused; }
  Tick duration() const { return timeout; }
  Tick timeout_remaining(Tick now) const {
    if (!pending())
      return {};
    if (paused)
      return remaining;
    return now >= deadline ? Tick{} : deadline - now;
  }
  void add_bindings(std::span<const Binding> input) {
    std::vector<Binding> copy(input.begin(), input.end());
    for (auto& binding : copy)
      if (!binding.first.key || (!binding.second && !binding.tail.empty()))
        throw std::invalid_argument("invalid key sequence");
    if (!copy.empty()) {
      auto& items = bindings.items;
      items.insert(items.end(), std::make_move_iterator(copy.begin()), std::make_move_iterator(copy.end()));
      bindings.dirty = true;
    }
    reset();
    (void)version();
  }
  bool expired(Tick now) const { return pending() && !paused && now >= deadline; }
  void reset() {
    prefix.clear();
    fallback.reset();
    paused = false;
  }
  std::optional<Id> expire(Tick now) {
    if (!expired(now))
      return {};
    auto result = pendingVersion == version() ? fallback : std::nullopt;
    reset();
    return result;
  }
  void pause(Tick now) {
    if (pending() && !paused) {
      remaining = std::max(Tick{}, deadline - now);
      paused = true;
    }
  }
  void resume(Tick now) {
    if (paused) {
      deadline = now + remaining;
      paused = false;
    }
  }
  struct Index {
    size_t slot;
    uint64_t version;
  };
  uint64_t version() const {
    if (bindings.dirty || (bindings.exposed && bindings.snapshot != bindings.items)) {
      if (bindings.exposed)
        bindings.snapshot = bindings.items;
      contexts.clear();
      strokes.clear();
      if (bindings.size() < contexts.capacity() / 4)
        decltype(contexts){}.swap(contexts);
      if (bindings.size() < strokes.capacity() / 4)
        decltype(strokes){}.swap(strokes);
      bindings.dirty = false;
      ++revision;
    }
    return revision;
  }
  std::vector<Index> metadata(std::string_view name) const {
    auto v = version();
    std::vector<Index> result;
    for (size_t i = 0; i < bindings.size(); ++i)
      if (bindings[i].metadata == name)
        result.push_back({i, v});
    return result;
  }
  const Binding& lookup(Index index) const {
    if (index.version != version())
      throw std::out_of_range("stale binding index");
    return bindings.at(index.slot);
  }
  void clear() {
    reset();
    bindings.clear();
    (void)version();
  }
  std::vector<Index> bindings_for_action_in_context(Id action, std::string_view context) const {
    std::vector<Index> result;
    auto v = version();
    if (action)
      for (auto slot : candidates(context, {}, action))
        result.push_back({slot, v});
    return result;
  }
  std::optional<Index> highest_precedence_binding_for_action(Id action, std::string_view context) const {
    auto indices = bindings_for_action_in_context(action, context);
    if (indices.empty())
      return {};
    return indices.front();
  }
  std::vector<Index> bindings_for_input(std::span<const Stroke> keys,
                                        std::string_view context,
                                        bool continuations = false) const {
    auto v = version();
    std::vector<Index> result;
    for (auto slot : candidates(context, keys, 0)) {
      const auto& b = bindings[slot];
      size_t length = 1u + size_t(b.second.has_value()) + b.tail.size();
      if (continuations ? length > keys.size() : length == keys.size())
        result.push_back({slot, v});
    }
    return result;
  }
  std::vector<Binding> all_bindings_for_input(std::span<const Stroke> input) const {
    std::vector<Binding> result;
    for (auto it = bindings.rbegin(); it != bindings.rend(); ++it)
      if (it->match_keystrokes(input))
        result.push_back(*it);
    return result;
  }
  std::vector<Binding> possible_next_bindings_for_input(std::span<const Stroke> input, std::string_view context) const {
    std::vector<Binding> result;
    for (auto index : bindings_for_input(input, context, true))
      result.push_back(bindings[index.slot]);
    return result;
  }
  std::vector<Stroke> pending_input_keystrokes() const { return prefix; }
  uint64_t bind(std::string context, std::vector<Stroke> sequence, Id action);
  bool unbind(Id action);
  Tick timeout{interactionDefaults::keyTimeoutMs};

 private:
  mutable uint64_t revision = 0;
  // Context expressions are parsed once, when a binding is first considered.
  struct Context;
  mutable std::vector<std::shared_ptr<const Context>> contexts;
  const Context& compiled(size_t slot) const;
  // Slots ordered by first stroke, then by position. Built for the first key
  // press after a change, so that a press only looks at bindings it may match.
  using StrokeSlot = std::pair<uint64_t, size_t>;
  mutable std::vector<StrokeSlot> strokes;
  std::span<const StrokeSlot> starting_with(const Stroke& key) const;
  // Requires a version() call since the last change to the bindings.
  std::vector<size_t> candidates(std::string_view context, std::span<const Stroke> start, Id action) const;
  friend class KeyDispatch;
  std::optional<Id> press_impl(std::string_view, Stroke, Tick, bool&);
  uint64_t pendingVersion = 0;
  bool paused = false;
  Tick remaining{};
  std::optional<Id> fallback;
  std::vector<Stroke> prefix;
  std::string scope;
  Tick deadline{};
};
Rect anchored(Rect anchor, float width, float height, Rect available);
enum class Anchor { topLeft, topRight, bottomLeft, bottomRight, topCenter, bottomCenter, leftCenter, rightCenter };
inline bool is_center(Anchor a) {
  return a == Anchor::topCenter || a == Anchor::bottomCenter || a == Anchor::leftCenter || a == Anchor::rightCenter;
}
inline bool is_bottom(Anchor a) {
  return a == Anchor::bottomLeft || a == Anchor::bottomRight || a == Anchor::bottomCenter;
}
struct AnchorOptions {
  Anchor corner = Anchor::topLeft;
  bool flip = false, local = false;
  Rect margins{};  // left, top, right, bottom
  Rect place(float x, float y, float width, float height, Rect available, Rect parent = {}) const;
};
class Anchored {
  AnchorOptions options;
  Point at{}, delta{};
  std::optional<Rect> target;
  Anchor targetCorner = Anchor::topLeft;
  bool snap = false;

 public:
  Anchored() { options.flip = true; }
  Anchored& anchor(Anchor value) {
    options.corner = value;
    return *this;
  }
  Anchored& attach(bool flip) {
    options.flip = flip;
    return *this;
  }
  Anchored& attach(Rect bounds, Anchor corner) {
    target = bounds;
    targetCorner = corner;
    return *this;
  }
  Anchored& offset(Point p) {
    delta = p;
    return *this;
  }
  Anchored& position(Point p) {
    target.reset();
    at = p;
    return *this;
  }
  Anchored& position_mode(bool local) {
    options.local = local;
    return *this;
  }
  Anchored& snap_to_window() { return snap_to_window_with_margin({}); }
  Anchored& snap_to_window_with_margin(Edges value) {
    snap = true;
    options.margins = {value.left, value.top, value.right, value.bottom};
    return *this;
  }
  Rect place(Size size, Rect available, Rect parent = {}) const;
};
inline Anchored anchored() {
  return {};
}
struct PixelSurface {
  // Updates are transactional. Scenes retain immutable snapshots across paints.
  Bitmap frame;
  void paint(unsigned width, unsigned height, const std::function<void(std::span<unsigned char>)>& draw);
};
Bitmap pattern(unsigned size, unsigned repeat, uint32_t first, uint32_t second, bool diagonal = false);
Bitmap transform(const Image&, float radians, float opacity = 1);
struct Inspector {
  Id hit = 0;
  std::vector<Id> path;
  Rect bounds{};
  std::optional<Element> element = {};
  std::vector<Id> below;
  void overlay(Scene&, uint32_t color = interactionDefaults::overlayColor) const;
};
Inspector inspect(const Scene&, float x, float y);
}  // namespace gpui
