#pragma once
#include <gpui/interaction.h>
namespace gpui {
// Coordinates IME routing and printable replay around the chord matcher.
class KeyDispatch {
  std::string buffered;
  Id focus = 0;
  std::weak_ptr<void> pauseOwner;
  bool suspended = false;
  void reset() {
    buffered.clear();
    bindings.reset();
    suspended = false;
    pauseOwner.reset();
  }

 public:
  Keymap bindings;
  std::string context;
  std::function<bool(const Event&)> intercept;
  std::function<bool()> prefersText;
  std::function<void(std::string)> insert;
  std::function<void(Id)> invoke;
  std::function<void(bool)> pendingChanged;
  bool keyboard = false;
  void clear_key_bindings() {
    bool pending = bindings.pending();
    reset();
    bindings.clear();
    if (pending && pendingChanged)
      pendingChanged(false);
  }
  void focused(Id id) {
    if (focus == id)
      return;
    bool prior = bindings.pending();
    focus = id;
    reset();
    if (prior && pendingChanged)
      pendingChanged(false);
  }
  bool set_pending_input_timeout_paused(const std::shared_ptr<void>& owner, bool pause, Tick now) {
    if (!bindings.pending() || !owner)
      return false;
    if (pause) {
      if (suspended)
        return false;
      bindings.pause(now);
      pauseOwner = owner;
      suspended = true;
    } else {
      if (!suspended || pauseOwner.owner_before(owner) || owner.owner_before(pauseOwner))
        return false;
      bindings.resume(now);
      suspended = false;
      pauseOwner.reset();
    }
    return true;
  }
  void pause(const std::shared_ptr<void>& owner, Tick now) { set_pending_input_timeout_paused(owner, true, now); }
  void expire(Tick now) {
    if (suspended && pauseOwner.expired()) {
      bindings.resume(now);
      suspended = false;
    }
    if (!bindings.expired(now))
      return;
    auto action = bindings.expire(now);
    auto text = std::move(buffered);
    reset();
    if (pendingChanged)
      pendingChanged(false);
    if (action && *action) {
      if (invoke)
        invoke(*action);
    } else if (!text.empty() && insert)
      insert(text);
  }
  bool send(Event e, Tick now) {
    expire(now);
    if (intercept && intercept(e))
      return true;
    if (e.kind != Kind::key_down)
      return false;
    keyboard = true;
    auto prior = bindings.pending();
    if (!prior && !e.text.empty() && (e.preference == InputPreference::characters || (prefersText && prefersText()))) {
      if (insert)
        insert(e.text);
      return true;
    }
    bool restarted = false;
    auto result = bindings.press_impl(context, {e.code, e.control, e.shift, e.alt, e.win}, now, restarted);
    if (restarted) {
      auto replay = std::exchange(buffered, {});
      suspended = false;
      pauseOwner.reset();
      if (insert && !replay.empty())
        insert(replay);
    }
    if (bindings.pending()) {
      buffered += e.text;
      if (!prior && pendingChanged)
        pendingChanged(true);
      return true;
    }
    auto text = std::move(buffered);
    reset();
    if (prior && pendingChanged)
      pendingChanged(false);
    if (result) {
      if (*result && invoke)
        invoke(*result);
      return true;
    }
    if (insert && !text.empty())
      insert(text);
    if (insert && !e.text.empty()) {
      insert(e.text);
      return true;
    }
    return false;
  }
};
class WindowKeymap {
  KeyDispatch dispatch;
  Window& window;
  std::string tags(Id target = 0) const {
    std::string result;
    auto stack = window.context_stack_for(target ? target : window.focus);
    for (auto& context : stack) {
      if (!result.empty())
        result += " > ";
      result += context;
    }
    return result;
  }

 public:
  explicit WindowKeymap(Window& owner) : window(owner) {
    dispatch.invoke = [&owner](Id action) {
      owner.dispatch_action(action);
    };
  }
  KeyDispatch& handler() { return dispatch; }
  Keymap& key_bindings() { return dispatch.bindings; }
  void bind_keys(std::span<const Keymap::Binding> keys) { dispatch.bindings.add_bindings(keys); }
  void clear_key_bindings() { dispatch.clear_key_bindings(); }
  bool set_pending_input_timeout_paused(const std::shared_ptr<void>& owner, bool paused, Tick now) {
    dispatch.focused(window.focus);
    return dispatch.set_pending_input_timeout_paused(owner, paused, now);
  }
  auto pending_input_keystrokes() const { return dispatch.bindings.pending_input_keystrokes(); }
  auto bindings_for_action_in_context(Id action, std::string_view context) const {
    return dispatch.bindings.bindings_for_action_in_context(action, context);
  }
  std::vector<Keymap::Index> bindings_for_action_in(Id action, const FocusHandle& handle) const {
    if (!handle.is_rendered(window))
      return {};
    return bindings_for_action_in_context(action, tags(handle.id));
  }
  auto highest_precedence_binding_for_action(Id action) const {
    return dispatch.bindings.highest_precedence_binding_for_action(action, tags());
  }
  std::optional<Keymap::Index> highest_precedence_binding_for_action_in(Id action, const FocusHandle& handle) const {
    if (!handle.is_rendered(window))
      return {};
    return dispatch.bindings.highest_precedence_binding_for_action(action, tags(handle.id));
  }
  bool is_action_available_in(Id action, const FocusHandle& handle) const {
    return handle.is_rendered(window) && window.is_action_available(action, handle.id);
  }
  bool has_pending_keystrokes() const { return dispatch.bindings.pending(); }
  bool is_focused(const FocusHandle& focus) const { return focus.is_focused(window); }
  bool has_complete_binding(const Event& key) const {
    if (key.kind != Kind::key_down)
      return false;
    const Stroke stroke{key.code, key.control, key.shift, key.alt, key.win};
    return !dispatch.bindings.bindings_for_input(std::span{&stroke, 1}, tags()).empty();
  }
  bool dispatch_keystroke(Event e, Tick now) {
    dispatch.focused(window.focus);
    dispatch.context = tags();
    return dispatch.send(std::move(e), now);
  }
  auto bindings_for_action(Id action) const { return dispatch.bindings.bindings_for_action_in_context(action, tags()); }
  auto possible_bindings_for_input(std::span<const Stroke> keys) const {
    return dispatch.bindings.bindings_for_input(keys, tags(), true);
  }
  auto highest_precedence_binding_for_action_in_context(Id action, std::string_view context) const {
    return dispatch.bindings.highest_precedence_binding_for_action(action, context);
  }
  std::optional<std::string> keystroke_text_for(Id action) const {
    auto key = highest_precedence_binding_for_action_in_context(action, tags());
    if (!key)
      return {};
    std::string label;
    for (auto stroke : dispatch.bindings.lookup(*key).keystrokes()) {
      if (!label.empty())
        label += ' ';
      label += display_stroke(stroke);
    }
    return label;
  }
};
}  // namespace gpui
