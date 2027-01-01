#include <gpui/ui.h>

#include <cmath>
#include <unordered_set>

#include "../layout/flow.h"
namespace gpui {
namespace touchMotion {
inline constexpr auto unitsPerWheelStep = 100;
inline constexpr auto coastWindowMs = 90;
inline constexpr auto minCoastSpeed = .05f;
inline constexpr auto panSlop = 8.f;
inline constexpr auto maxVelocity = 4.f;
inline constexpr auto decayMs = 180.f;
inline constexpr auto stopSpeed = .015f;
}  // namespace touchMotion
std::vector<Rect> layout(float width, Flow flow, const std::vector<Style>& items) {
  std::vector<Rect> out(items.size());
  detail::layout_into(width, flow, items, out);
  return out;
}
void detail::layout_into(float width, Flow flow, std::span<const Style> items, std::span<Rect> out) {
  std::array<unsigned char, 128> local;
  std::vector<unsigned char> overflow;
  float y = 0;
  for (size_t i = 0; i < items.size();) {
    size_t j = i;
    float used = 0, h = 0;
    while (j < items.size()) {
      const auto& s = items[j];
      float w = std::max(s.minWidth, std::min(s.maxWidth, s.percent ? s.width * width : s.width));
      if (j > i && (flow == Flow::block || (flow == Flow::wrap && used + w > width)))
        break;
      out[j++] = {used, y, w, s.height};
      used += w;
      h = std::max(h, s.height);
    }
    if (flow != Flow::block) {
      const size_t count = j - i;
      if (count > local.size())
        overflow.resize(count);
      auto frozen = count <= local.size() ? std::span(local).first(count) : std::span(overflow);
      // Resolve flexible lengths as CSS does. Space is shared from the base
      // widths, so a minimum only counts for items that fall below it.
      auto base = [&](size_t k) {
        return items[k].percent ? items[k].width * width : items[k].width;
      };
      const bool growing = used < width;
      auto factor = [&](size_t k) {
        return growing ? items[k].grow : items[k].shrink * base(k);
      };
      for (size_t k = i; k < j; k++)
        frozen[k - i] = factor(k) <= 0 || (growing ? base(k) > out[k].w : base(k) < out[k].w);
      for (;;) {
        float free = width, total = 0;
        for (size_t k = i; k < j; k++) {
          free -= frozen[k - i] ? out[k].w : base(k);
          if (!frozen[k - i])
            total += factor(k);
        }
        if (total <= 0)
          break;
        free = growing ? std::max(0.f, free) : std::min(0.f, free);
        auto proposed = [&](size_t k) {
          return base(k) + free * factor(k) / total;
        };
        float violation = 0;
        for (size_t k = i; k < j; k++)
          if (!frozen[k - i]) {
            const float target = proposed(k);
            out[k].w = std::max(items[k].minWidth, std::min(items[k].maxWidth, target));
            violation += out[k].w - target;
          }
        // Fix the items on the dominant side and share the rest again.
        bool retry = false;
        if (violation != 0)
          for (size_t k = i; k < j; k++)
            if (!frozen[k - i]) {
              const float target = proposed(k);
              if (violation > 0 ? out[k].w > target : out[k].w < target)
                frozen[k - i] = retry = true;
            }
        if (!retry)
          break;
      }
    }
    float x = 0;
    for (; i < j; i++) {
      out[i].x = x;
      x += out[i].w;
    }
    y += h;
  }
}
bool Scene::ancestor(Id parent, Id child) const {
  if (!parent || parent == child)
    return false;
  for (size_t i = 0; i < nodes.size() && child; i++) {
    auto it = detail::find_control(nodes, child);
    if (it == nodes.end() || !it->visible)
      return false;
    child = it->parent;
    if (child == parent)
      return true;
  }
  return false;
}
Id Scene::accessible_focus(Id focus) const {
  if (focus)
    for (auto& e : nodes)
      if (e.id == focus && detail::is_control(e) && e.activeDescendant && ancestor(focus, e.activeDescendant))
        return e.activeDescendant;
  return focus;
}
void Scene::prepare() {
  for (size_t i = 0; i < nodes.size(); ++i) {
    if (nodes[i].syntheticChildren.empty())
      continue;
    auto children = std::exchange(nodes[i].syntheticChildren, {});
    nodes.insert(nodes.end(), std::make_move_iterator(children.begin()), std::make_move_iterator(children.end()));
  }
  for (auto& n : nodes) {
    if (n.whiteSpace == WhiteSpace::preserve)
      continue;
    n.wrap = n.whiteSpace != WhiteSpace::nowrap;
    std::vector<size_t> positions(n.text.size() + 1);
    std::string out;
    bool space = false;
    for (size_t i = 0; i < n.text.size(); ++i) {
      char c = n.text[i];
      positions[i] = out.size();
      if (n.whiteSpace == WhiteSpace::preLine && (c == '\n' || c == '\r')) {
        if (c != '\n' || !i || n.text[i - 1] != '\r')
          out += '\n';
        space = false;
      } else if (c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f') {
        space = !out.empty() && out.back() != '\n';
      } else {
        if (space)
          out += ' ';
        positions[i] = out.size();
        space = false;
        out += c;
      }
    }
    positions.back() = out.size();
    for (auto& run : n.runs) {
      run.first = positions.at(run.first);
      run.last = positions.at(run.last);
    }
    std::erase_if(n.runs, [](const auto& run) {
      return run.first == run.last;
    });
    n.text = std::move(out);
    n.whiteSpace = WhiteSpace::preserve;
  }
  std::unordered_set<Id> hidden;
  for (auto& n : nodes)
    if (!n.visible && detail::is_control(n))
      hidden.insert(n.id);
  if (!hidden.empty()) {
    for (;;) {
      const auto previous = hidden.size();
      for (auto& n : nodes)
        if (detail::is_control(n) && hidden.contains(n.parent))
          hidden.insert(n.id);
      if (previous == hidden.size())
        break;
    }
  }
  std::erase_if(nodes, [&](auto& n) {
    return !n.visible || hidden.contains(n.parent);
  });
  if (!std::is_sorted(nodes.begin(), nodes.end(), [](auto& a, auto& b) {
        return a.deferredPaint == b.deferredPaint ? a.zIndex < b.zIndex : !a.deferredPaint;
      }))
    std::stable_sort(nodes.begin(), nodes.end(), [](auto& a, auto& b) {
      return a.deferredPaint == b.deferredPaint ? a.zIndex < b.zIndex : !a.deferredPaint;
    });
}
const Element* Scene::hit_element(float x, float y) const& {
  for (auto i = nodes.rbegin(); i != nodes.rend(); ++i)
    if ((i->role != Role::label || (!i->id && i->hoverColor)) && detail::hit_bounds(*i, x, y))
      return &*i;
  return nullptr;
}
Id Scene::hit(float x, float y) const {
  // A decorative label can paint its own hover without taking input.
  for (auto i = nodes.rbegin(); i != nodes.rend(); ++i)
    if (i->role != Role::label && detail::hit_bounds(*i, x, y))
      return i->id;
  return 0;
}
FocusHandle Window::handle(Id id) {
  if (detail::find_control(scene.nodes, id) == scene.nodes.end())
    throw std::out_of_range("focus target");
  auto& token = focusTokens[id];
  if (!token)
    token = std::make_shared<int>(0);
  return {id, token};
}
void Window::announce_focus(Id previous) {
  auto current = focus;
  if (previous == current)
    return;
  std::erase_if(focusObservers, [](const auto& token) {
    return token.expired();
  });
  auto observers = focusObservers;
  if (previous && focusOut)
    focusOut(previous);
  for (auto& weak : observers)
    if (auto f = weak.lock())
      (*f)(previous, current);
}
std::string Window::debug_a11y_tree_json() const {
  std::string result = "[";
  for (auto& item : scene.nodes) {
    if (!item.visible || !item.id)
      continue;
    if (result.size() > 1)
      result += ',';
    result += "{\"id\":" + std::to_string(item.id) + ",\"parent\":" + std::to_string(item.parent) + ",\"name\":\"";
    for (unsigned char c : item.accessibleName.empty() ? item.text : item.accessibleName.str()) {
      if (c < 32) {
        constexpr char hex[] = "0123456789abcdef";
        result += "\\u00";
        result += hex[c / 16];
        result += hex[c % 16];
      } else {
        if (c == '"' || c == '\\')
          result += '\\';
        result += static_cast<char>(c);
      }
    }
    result += "\"}";
  }
  return result + "]";
}
bool Window::focus_eligible(Id id) const {
  return id && !focusDisabled && std::ranges::any_of(scene.nodes, [id](const Element& n) {
           return n.id == id && detail::can_focus(n);
         });
}
bool Window::request_focus(const FocusHandle& h) {
  if (!focus_eligible(h.id))
    return false;
  auto it = focusTokens.find(h.id);
  if (it == focusTokens.end() || it->second != h.lifetime.lock())
    return false;
  auto old = std::exchange(focus, h.id);
  announce_focus(old);
  return true;
}
void Window::refine(Scene& s) const {
  refine_indexed(s, nullptr);
}
void Window::refine_indexed(Scene& s, const detail::IdIndex* keys) const {
  if (dragTarget) {
    Id dragGroup = 0;
    for (auto& n : s.nodes)
      if (n.id == dragTarget && detail::is_control(n))
        dragGroup = n.group;
    for (auto& n : s.nodes) {
      if (dragGroup && n.group == dragGroup && n.groupDragColor)
        n.color = *n.groupDragColor;
      if (n.id == dragTarget && n.dragColor && detail::is_control(n))
        n.color = *n.dragColor;
    }
  }
  auto pointed = cursor && !dragTarget && !suppressHoverStyle ? s.hit_element(cursor->first, cursor->second) : nullptr;
  auto hot = pointed && !pointed->id ? s.hit(cursor->first, cursor->second) : pointed ? pointed->id : 0;
  Id hotGroup = 0, downGroup = 0;
  for (auto& n : s.nodes)
    if (detail::is_control(n)) {
      if (n.id == hot)
        hotGroup = n.group;
      if (n.id == pressed)
        downGroup = n.group;
    }
  // The hovered element and its ancestors, found when a style first needs them.
  std::vector<Id> hovered;
  auto hovers = [&](Id id) {
    if (hovered.empty()) {
      for (Id item = hot; item && hovered.size() < s.nodes.size();) {
        hovered.push_back(item);
        if (keys) {
          auto at = keys->find(item);
          item = at ? s.nodes[*at].parent : 0;
          continue;
        }
        auto it = detail::find_control(s.nodes, item);
        item = it == s.nodes.end() ? 0 : it->parent;
      }
      std::sort(hovered.begin(), hovered.end());
    }
    return std::binary_search(hovered.begin(), hovered.end(), id);
  };
  for (auto& n : s.nodes) {
    if (n.group && n.group == hotGroup && n.groupHoverColor)
      n.color = *n.groupHoverColor;
    if (n.group && n.group == downGroup && n.groupPressedColor)
      n.color = *n.groupPressedColor;
    if (!n.id && pointed == &n && n.hoverColor)
      n.color = *n.hoverColor;
    if (!n.id || n.role == Role::label)
      continue;
    if (n.id == focus) {
      auto border = focusVisible && n.keyboardFocusBorder ? n.keyboardFocusBorder : n.focusBorder;
      if (border) {
        n.borderColor = *border;
        n.borderWidth = std::max(1.f, n.borderWidth);
      }
    }
    if (n.hoverColor && hot && (n.id == hot || (n.hoverMode != HoverMode::direct && hovers(n.id))))
      n.color = *n.hoverColor;
    if (n.id == pressed && n.pressedColor)
      n.color = *n.pressedColor;
  }
}
void Window::commit(Scene s) {
  commit_indexed(std::move(s), nullptr);
}
void Window::commit_indexed(Scene s, const detail::IdIndex* incoming) {
  // A key survives sibling reorder, but changing its role or any ancestor
  // replaces the element. Never transfer a press to a replacement.
  auto index = [](const Scene& source) {
    detail::IdIndex result;
    result.reserve(source.nodes.size());
    for (size_t i = 0; i < source.nodes.size(); ++i)
      if (source.nodes[i].role != Role::label)
        result.add(source.nodes[i].id, i);
    result.sort();
    return result;
  };
  // The previous scene is publicly mutable. Index it only when needed.
  std::optional<detail::IdIndex> previous;
  detail::IdIndex fallback;
  auto valid = [&](Id id) {
    for (size_t depth = 0; id && depth < scene.nodes.size(); ++depth) {
      if (!previous)
        previous = index(scene);
      if (!incoming) {
        fallback = index(s);
        incoming = &fallback;
      }
      auto before = previous->find(id), after = incoming->find(id);
      if (!before || !after)
        return false;
      auto &old = scene.nodes[*before], &next = s.nodes[*after];
      if (old.role != next.role || old.parent != next.parent)
        return false;
      id = next.parent;
    }
    return id == 0;
  };
  auto oldFocus = focus;
  std::erase_if(listeners, [&](const auto& weak) {
    auto token = weak.lock();
    return !token || !valid(token->id);
  });
  std::erase_if(focusTokens, [&](auto& item) {
    return !valid(item.first);
  });
  if (!valid(focus))
    focus = 0;
  if (!valid(pressed))
    pressed = 0;
  std::erase_if(retained, [&](const auto& entry) {
    return !valid(entry.first);
  });
  hover = cursor ? s.hit(cursor->first, cursor->second) : 0;
  sceneEvents = std::any_of(s.nodes.begin(), s.nodes.end(), [](const auto& n) {
    return !n.handlers.empty() || n.occludes || n.outsideDown || n.outsideUp || n.blockMouseExceptScroll ||
           bool(n.clickHandler);
  });
  std::erase_if(scoped, [&](auto& entry) {
    return !usedState.contains(entry.first);
  });
  usedState.clear();
  scene = std::move(s);
  ++sceneVersion;
  if (focus && !focus_eligible(focus))
    focus = 0;
  if (auto intent = std::exchange(scene.focusIntent, {})) {
    const std::weak_ptr<int> empty;
    const bool bound = empty.owner_before(intent->lifetime) || intent->lifetime.owner_before(empty);
    if (!intent->id)
      focus = 0;
    else if (focus_eligible(intent->id) && (!bound || intent->is_rendered(*this)))
      focus = intent->id;
  }
  announce_focus(oldFocus);
}
std::vector<Element::ActionRoute> Window::action_path(Id target) const {
  std::vector<const Element*> path;
  std::vector<Element::ActionRoute> result;
  for (auto id = target ? target : focus; id;) {
    auto it = detail::find_control(scene.nodes, id);
    if (it == scene.nodes.end() || !it->visible || it->ariaDisabled)
      return {};
    if (path.size() >= scene.nodes.size())
      throw std::logic_error("invalid action path");
    path.push_back(&*it);
    id = it->parent;
  }
  for (auto it = path.rbegin(); it != path.rend(); ++it)
    for (auto& entry : (*it)->actions)
      if (entry.capture)
        result.push_back(entry);
  for (auto* node : path)
    for (auto& entry : node->actions)
      if (!entry.capture)
        result.push_back(entry);
  return result;
}
std::vector<Id> Window::available_actions(Id target) const {
  std::vector<Id> ids;
  for (auto& entry : action_path(target))
    if ((!entry.enabled || entry.enabled()) && std::find(ids.begin(), ids.end(), entry.action) == ids.end())
      ids.push_back(entry.action);
  return ids;
}
bool Window::dispatch_action(Id action, Id target) {
  for (auto& entry : action_path(target))
    if (entry.action == action && (!entry.enabled || entry.enabled()) && entry.invoke())
      return true;
  return false;
}
Id Window::dispatch(const Event& e) {
  return route(e, {});
}
Id Window::route(const Event& e, const Listener& listener) {
  auto old = focus;
  auto previousHover = hover;
  if (e.kind == Kind::key_down || e.kind == Kind::key_up || e.kind == Kind::input || e.kind == Kind::next ||
      e.kind == Kind::previous) {
    lastKeyboard = true;
    lastTouch = false;
  } else if (e.kind == Kind::down || e.kind == Kind::mouse_press || e.scroll) {
    lastKeyboard = false;
    lastTouch = e.pointer == Pointer::touch || e.scrollSource == ScrollSource::touch;
  }
  const bool previousStopped = std::exchange(stopped, false);
  const bool previousPrevented = std::exchange(prevented, false);
  auto previousDepth = dispatchDepth++;
  detail::ScopeExit restore{[&] {
    --dispatchDepth;
    if (previousDepth) {
      prevented = previousPrevented;
      stopped = previousStopped;
    }
  }};
  std::erase_if(listeners, [](const auto& entry) {
    return entry.expired();
  });
  auto version = sceneVersion;
  auto notify = [&](Phase phase) {
    auto visit = [&](auto& fn) {
      return fn(e, phase) || stopped || version != sceneVersion;
    };
    switch (e.kind) {
      case Kind::modifiers_changed:
        return modifierEvents.until(visit);
      case Kind::key_up:
      case Kind::key_down:
        return keyEvents.until(visit);
      case Kind::move:
      case Kind::leave:
      case Kind::down:
      case Kind::up:
      case Kind::mouse_press:
      case Kind::mouse_release:
      case Kind::mouse_double:
      case Kind::wheel:
      case Kind::horizontal_wheel:
      case Kind::pressure:
        return mouseEvents.until(visit);
      default:
        return false;
    }
  };
  if (notify(Phase::capture)) {
    if (e.kind == Kind::up || e.kind == Kind::mouse_release)
      release_pointer();
    stopped = true;
    return 0;
  }
  const bool down = e.kind == Kind::down || e.kind == Kind::mouse_press;
  if (sceneEvents && (down || e.kind == Kind::up || e.kind == Kind::mouse_release)) {
    auto target = scene.hit(e.x, e.y);
    std::vector<Element::InputCallback> outside;
    for (const auto& node : scene.nodes) {
      auto& callback = down ? node.outsideDown : node.outsideUp;
      if (callback && node.visible && node.id != target && (!target || !scene.ancestor(node.id, target)))
        outside.push_back(callback);
    }
    for (auto& callback : outside)
      if (callback(e) || stopped || version != sceneVersion) {
        if (!down)
          release_pointer();
        stopped = true;
        return 0;
      }
  }
  Id recipient = 0;
  if (listeners.empty() && !sceneEvents)
    recipient = route_event(e, listener);
  else {
    auto snapshot = listeners;
    recipient = route_event(e, [&](Id id, Phase phase, const Event& event) {
      auto node = detail::find_control(scene.nodes, id);
      if (node != scene.nodes.end()) {
        bool block = (node->blockMouseExceptScroll || node->occludes) && phase != Phase::capture &&
                     (event.kind == Kind::down || event.kind == Kind::up || event.kind == Kind::move ||
                      event.kind == Kind::mouse_press || event.kind == Kind::mouse_release);
        auto handlers = node->handlers;
        auto filter = node->dropFilter;
        if ((event.kind == Kind::drop || event.kind == Kind::drag_move) && filter && !filter(event))
          handlers.clear();
        if (version != sceneVersion)
          return true;
        for (const auto& entry : handlers)
          if (entry->kind == event.kind &&
              (entry->phase == phase || (phase == Phase::target && entry->phase == Phase::capture)) &&
              (entry->callback(id, entry->phase, event) || stopped || version != sceneVersion))
            return true;
        if (block)
          return true;
      }
      for (auto& item : snapshot) {
        auto token = item.lock();
        if (token && token->id == id && token->phase == phase && token->kind == event.kind &&
            (token->callback(id, phase, event) || stopped || version != sceneVersion))
          return true;
      }
      return (listener && listener(id, phase, event)) || stopped || version != sceneVersion;
    });
  }
  if (version != sceneVersion)
    return 0;
  if (!stopped && notify(Phase::bubble))
    stopped = true;
  if (version != sceneVersion)
    return 0;
  if (sceneEvents && recipient && (e.kind == Kind::up || e.kind == Kind::activate)) {
    auto node = detail::find_control(scene.nodes, recipient);
    if (node != scene.nodes.end() && !node->ariaDisabled)
      if (auto click = node->clickHandler)
        click(e);
  }
  if (previousHover != hover) {
    Callback<void(bool)> exited, entered;
    for (auto& node : scene.nodes) {
      if (!detail::is_control(node))
        continue;
      if (node.id == previousHover)
        exited = node.hoverCallback;
      if (node.id == hover)
        entered = node.hoverCallback;
    }
    if (exited)
      exited(false);
    if (entered && version == sceneVersion)
      entered(true);
  }
  announce_focus(old);
  return recipient;
}
Id Window::route_event(const Event& e, const Listener& listener) {
  auto target = scene.hit(e.x, e.y);
  if (picking && e.kind == Kind::down && target) {
    inspected = target;
    picking = false;
    stopped = true;
    return 0;
  }
  if (e.kind == Kind::key_down || (e.kind == Kind::down && e.pointer != Pointer::mouse))
    suppressHoverStyle = true;
  if (e.kind == Kind::move && e.pointer == Pointer::mouse) {
    suppressHoverStyle = false;
    cursor = std::pair{e.x, e.y};
    hover = target;
  }
  if (e.kind == Kind::leave || e.kind == Kind::cancel || e.kind == Kind::file_drop_exit) {
    hover = 0;
    cursor.reset();
  }
  if (pressed && (e.kind == Kind::down || e.kind == Kind::up) && (captured != e.pointerId || device != e.pointer))
    return 0;
  auto recipient = e.kind == Kind::move ? (pressed ? pressed : target)
                   : (e.kind == Kind::down || e.kind == Kind::mouse_press || e.kind == Kind::mouse_release ||
                      e.kind == Kind::mouse_double)
                       ? target
                   : (e.kind == Kind::up || e.kind == Kind::cancel) ? pressed
                                                                    : focus;
  if (e.kind == Kind::drag_move || e.kind == Kind::drop)
    recipient = target;
  if (e.kind == Kind::drag_move)
    dragTarget = recipient;
  if (e.kind == Kind::drop) {
    cursor = std::pair{e.x, e.y};
    hover = target;
    suppressHoverStyle = false;
  }
  if (e.kind == Kind::file_drop_exit)
    recipient = dragTarget;
  if (e.kind == Kind::drop || e.kind == Kind::file_drop_exit || e.kind == Kind::cancel || e.kind == Kind::leave)
    dragTarget = 0;
  if (e.scroll)
    recipient = scene.hit(e.scroll->originX, e.scroll->originY);
  if (listener && recipient) {
    std::vector<Id> path;
    for (auto id = recipient; id;) {
      auto it = detail::find_control(scene.nodes, id);
      if (it == scene.nodes.end() || path.size() >= scene.nodes.size())
        throw std::logic_error("invalid event path");
      path.push_back(id);
      id = it->parent;
    }
    bool stop = false;
    for (size_t i = path.size(); i > 1 && !stop; i--)
      stop = listener(path[i - 1], Phase::capture, e);
    if (!stop)
      stop = listener(path[0], Phase::target, e);
    for (size_t i = 1; i < path.size() && !stop; i++)
      stop = listener(path[i], Phase::bubble, e);
    stopped = stop;
    if (stop || prevented) {
      if (e.kind == Kind::up || e.kind == Kind::cancel)
        pressed = 0;
      return 0;
    }
  }
  switch (e.kind) {
    case Kind::wheel:
    case Kind::horizontal_wheel:
      return recipient;
    case Kind::mouse_press:
    case Kind::mouse_release:
    case Kind::mouse_double:
    case Kind::move:
      return recipient;
    case Kind::leave:
      return 0;
    case Kind::previous:
    case Kind::next: {
      focusVisible = true;
      std::vector<const Element*> order;
      for (auto& n : scene.nodes)
        if (!focusDisabled && n.tabStop && detail::can_focus(n))
          order.push_back(&n);
      std::stable_sort(order.begin(), order.end(), [](auto a, auto b) {
        if (a->tabGroup.empty() && b->tabGroup.empty())
          return a->tabIndex < b->tabIndex;
        auto left = a->tabGroup, right = b->tabGroup;
        left.push_back(a->tabIndex);
        right.push_back(b->tabIndex);
        return left < right;
      });
      auto it = std::find_if(order.begin(), order.end(), [&](auto n) {
        return n->id == focus;
      });
      if (order.empty())
        focus = 0;
      else if (e.kind == Kind::previous)
        focus = (it == order.begin() ? order.back() : *std::prev(it))->id;
      else
        focus = (it == order.end() || ++it == order.end() ? order.front() : *it)->id;
      return 0;
    }
    case Kind::down:
      captured = e.pointerId;
      device = e.pointer;
      focusVisible = false;
      pressed = target;
      if ((!target && !focusDisabled) || focus_eligible(target))
        focus = target;
      break;
    case Kind::up:
      return std::exchange(pressed, 0) == target ? target : 0;
    case Kind::cancel:
      pressed = 0;
      break;
    case Kind::activate:
      return focus;

    default:
      return focus;
  }
  return 0;
}
void RowOffsets::resize_row(size_t row, float height) {
  if (edges.empty() || row >= edges.size() - 1)
    throw std::out_of_range("row index");
  if (!std::isfinite(height) || height < 0)
    throw std::invalid_argument("invalid row height");
  const auto edge = row + 1;
  if (shift != 0) {
    auto lo = std::min(edge, split), hi = std::max(edge, split);
    const double delta = split < edge ? shift : -shift;
    if (hi - lo >= 2 * blockSize) {
      if (corrections.empty())
        corrections.resize((edges.size() + blockSize - 1) / blockSize);
      while (lo % blockSize)
        edges[lo++] += delta;
      while (hi % blockSize)
        edges[--hi] += delta;
      for (auto b = lo / blockSize; b < hi / blockSize; ++b)
        corrections[b] += delta;
    } else {
      for (; lo < hi; ++lo)
        edges[lo] += delta;
    }
  }
  split = edge;
  shift = edge_at(row) + height - edge_at(edge);
}
size_t RowOffsets::through(float y) const {
  size_t first = 0, last = size();
  while (first < last) {
    auto mid = first + (last - first) / 2;
    if ((*this)[mid] <= y)
      first = mid + 1;
    else
      last = mid;
  }
  return first;
}
size_t RowOffsets::before(float y) const {
  size_t first = 0, last = size();
  while (first < last) {
    auto mid = first + (last - first) / 2;
    if ((*this)[mid] < y)
      first = mid + 1;
    else
      last = mid;
  }
  return first;
}
void Rows::append(float h) {
  auto end = offsets.back();
  if (!(h > 0) || !std::isfinite(end + h) || end + h <= end)
    throw std::invalid_argument("row height");
  offsets.append(h);
}
size_t Rows::first(float y) const {
  return offsets.through(std::max(y, 0.f)) - 1;
}
// Row intervals are half-open, including at fractional logical coordinates.
static float clamp_to_row(const RowOffsets& edges, size_t index, float offset) {
  const auto start = edges[index];
  return std::clamp(offset, start, std::nextafter(edges[index + 1], start));
}
void VirtualList::replace(std::vector<Id> ids, const std::function<float(Id)>& height) {
  Rows next;
  next.offsets.reserve(ids.size() + 1);
  const bool sorted = std::is_sorted(ids.begin(), ids.end());
  std::unordered_set<Id> unique;
  if (!sorted)
    unique.reserve(ids.size());
  Id previous = 0;
  auto old = rows.first(scroll);
  float anchored = 0;
  bool retained = false;
  for (auto id : ids) {
    if (!id || (sorted ? previous == id : !unique.insert(id).second))
      throw std::invalid_argument("row identity");
    previous = id;
    float h = height(id);
    if (h == 0)
      next.offsets.append(0);
    else
      next.append(h);
    if (old < keys.size() && id == keys[old]) {
      retained = true;
      const auto index = next.offsets.size() - 2;
      anchored = clamp_to_row(next.offsets, index, next.offsets[index] + (scroll - rows.offsets[old]));
    }
  }
  if (!retained && old < keys.size() && !ids.empty()) {
    auto survives = [&](Id id) {
      return sorted ? std::binary_search(ids.begin(), ids.end(), id) : unique.contains(id);
    };
    size_t candidate = old;
    while (candidate < keys.size() && !survives(keys[candidate]))
      ++candidate;
    if (candidate == keys.size()) {
      // An adjacent predecessor preserves a tail deletion. If the entire
      // neighborhood disappeared, this is a reset to a different slice.
      candidate = old ? old - 1 : old;
    }
    auto it = std::find(ids.begin(), ids.end(), keys[candidate]);
    if (it != ids.end()) {
      auto i = size_t(it - ids.begin());
      anchored = clamp_to_row(next.offsets, i, next.offsets[i] + (scroll - rows.offsets[old]));
    }
  }
  rows = std::move(next);
  keys = std::move(ids);
  scroll = anchored;
}
void VirtualList::remeasure(size_t index, float height, float viewport, bool followEnd) {
  if (index >= keys.size() || !std::isfinite(height) || height < 0)
    throw std::invalid_argument("invalid row measurement");
  bool pinned = followEnd && scroll + viewport >= rows.offsets.back();
  auto anchor = rows.first(scroll);
  float delta = height - (rows.offsets[index + 1] - rows.offsets[index]);
  rows.offsets.resize_row(index, height);
  if (pinned)
    scroll = rows.offsets.back() - viewport;
  else if (index < anchor)
    scroll += delta;
  else if (index == anchor)
    scroll = clamp_to_row(rows.offsets, index, scroll);
  constrain(viewport);
}
std::pair<size_t, size_t> VirtualList::overscan(float viewport, size_t extra) const {
  auto [start, end] = visible(viewport);
  if (viewport <= 0)
    return {start, end};
  return {start - std::min(start, extra), end + std::min(keys.size() - end, extra)};
}
void VirtualList::constrain(float viewport) {
  scroll = std::clamp(scroll, 0.f, std::max(0.f, rows.offsets.back() - std::max(0.f, viewport)));
}
std::optional<std::pair<Id, float>> VirtualList::anchor() const {
  auto index = rows.first(scroll);
  if (index >= keys.size())
    return {};
  return std::pair{keys[index], scroll - rows.offsets[index]};
}
bool VirtualList::restore(Id key, float within, float viewport) {
  auto it = std::find(keys.begin(), keys.end(), key);
  if (it == keys.end() || !std::isfinite(within))
    return false;
  auto i = size_t(it - keys.begin());
  scroll = clamp_to_row(rows.offsets, i, rows.offsets[i] + within);
  constrain(viewport);
  return true;
}
void VirtualList::seek(size_t i, float viewport, Align align) {
  if (i >= keys.size())
    return;
  if (align == Align::nearest) {
    reveal(i, viewport);
    return;
  }
  float factor = align == Align::center ? .5f : align == Align::end ? 1.f : 0;
  scroll = rows.offsets[i] + factor * (rows.offsets[i + 1] - rows.offsets[i] - viewport);
  constrain(viewport);
}
void VirtualList::reveal(size_t i, float viewport) {
  if (i >= keys.size())
    return;
  if (rows.offsets[i + 1] > scroll + viewport)
    scroll = rows.offsets[i + 1] - viewport;
  scroll = std::min(scroll, rows.offsets[i]);
  constrain(viewport);
}
std::pair<size_t, size_t> VirtualList::visible(float viewport) const {
  auto first = rows.first(scroll);
  if (viewport <= 0)
    return {first, first};
  return {first, std::min(keys.size(), rows.offsets.before(scroll + viewport))};
}
// Apply the request after layout establishes row height, viewport and inversion.
void UniformRows::apply_pending_scroll() {
  auto request = std::exchange(pending, {});
  if (!request || !count)
    return;
  using Align = VirtualList::Align;
  auto [index, align, rows, strict] = *request;
  if (index == SIZE_MAX)
    index = count - 1;
  else if (inverted)
    index = count - 1 - std::min(count - 1, index);
  const double start = double(index) * stride;
  const double end = start + stride;
  const double padding = double(rows) * stride;
  const double top = align == Align::end ? 0 : padding;
  const double bottom = align == Align::end ? extent - padding : extent;
  const bool above = start<offset + top, below = end> offset + bottom;
  if (!strict && !above && !below)
    return;
  if (align == Align::nearest) {
    if (above)
      align = Align::start;
    else if (below)
      align = Align::end;
  }
  switch (align) {
    case Align::start:
      set(start - top);
      break;
    case Align::end:
      set(end - bottom);
      break;
    case Align::center:
      set(start + stride / 2 - (top + (bottom - top) / 2));
      break;
    case Align::nearest:
      break;
  }
}
void UniformRows::seek(size_t i, VirtualList::Align align, size_t reserve) {
  if (i >= count)
    return;
  if (inverted)
    i = count - 1 - i;
  double start = double(i) * stride, end = double(i + 1 + std::min(reserve, count - i - 1)) * stride;
  switch (align) {
    case VirtualList::Align::nearest:
      set(std::min(start, std::max(offset, end - extent)));
      break;
    case VirtualList::Align::start:
      set(start);
      break;
    case VirtualList::Align::center:
      set((start + end - extent) / 2);
      break;
    case VirtualList::Align::end:
      set(end - extent);
      break;
  }
}
std::vector<std::pair<size_t, float>> UniformRows::visible() const {
  std::vector<std::pair<size_t, float>> result;
  if (extent == 0 || !count || offset / stride >= double(count))
    return result;
  for (size_t i = size_t(offset / stride); i < count; ++i) {
    double y = double(i) * stride - offset;
    if (y >= extent)
      break;
    if (y + stride > 0)
      result.emplace_back(inverted ? count - 1 - i : i, float(y));
  }
  return result;
}
void ListViewport::scroll_to(float offset, float viewport) {
  if (!std::isfinite(offset) || !std::isfinite(viewport) || viewport < 0)
    throw std::invalid_argument("scroll position");
  pending.reset();
  revealChild.reset();
  list.scroll = offset;
  list.constrain(viewport);
  paused = followTail && list.scroll + viewport < list.rows.offsets.back();
}
std::optional<bool> ListViewport::above(size_t i) const {
  if (i >= list.keys.size() || lastHeight < 0)
    return {};
  return list.rows.offsets[i + 1] <= list.scroll;
}
std::optional<bool> ListViewport::below(size_t i) const {
  if (i >= list.keys.size() || lastHeight < 0)
    return {};
  return list.rows.offsets[i] >= list.scroll + lastHeight;
}
void ListViewport::invalidate() {
  widths.clear();
  widest = 0;
}
void ListViewport::reset(std::vector<Id> keys, float estimate, float viewport) {
  bool tail = following() && list.scroll + viewport >= list.rows.offsets.back();
  list.replace(std::move(keys), [&](Id) {
    return itemHeightHint.value_or(estimate);
  });
  if (tail)
    list.scroll = list.rows.offsets.back();
  list.constrain(viewport);
  invalidate();
  lastHeight = -1;
  previousX = previousY = -1;
}
void ListViewport::uniform(size_t n, float h, float viewport) {
  std::vector<Id> keys(n);
  for (size_t i = 0; i < n; ++i)
    keys[i] = i + 1;
  reset(std::move(keys), h, viewport);
}
std::vector<ListViewport::Item> ListViewport::arrange(Rect v,
                                                      const std::function<Rect(Id, float)>& measure,
                                                      bool all,
                                                      size_t extra) {
  if (!(v.w >= 0 && v.h >= 0 && std::isfinite(v.w) && std::isfinite(v.h)))
    throw std::invalid_argument("list viewport");
  if (lastViewport.w != v.w)
    invalidate();
  lastHeight = v.h;
  lastViewport = v;
  list.constrain(v.h);
  if (followTail && list.scroll + v.h >= list.rows.offsets.back())
    paused = false;
  std::optional<size_t> target;
  if (pending) {
    auto it = std::find(list.keys.begin(), list.keys.end(), pending->first);
    if (it != list.keys.end())
      target = it - list.keys.begin();
  }
  // Each repeat measures at least one previously unknown item. A shorter row
  // can expose more items, and a deferred seek can move after measurement.
  for (;;) {
    if (target) {
      if (revealChild && revealChild->key == pending->first) {
        auto y = list.rows.offsets[*target], end = list.rows.offsets[*target + 1];
        auto first = std::min(y + revealChild->top, end), last = std::min(y + revealChild->bottom, end);
        list.scroll = std::min(first, std::max(list.scroll, last - v.h));
        list.constrain(v.h);
      } else {
        auto align = pending->second;
        bool visible = list.rows.offsets[*target] >= list.scroll && list.rows.offsets[*target + 1] <= list.scroll + v.h;
        if (pendingStrict || !visible || pendingOffset == 0) {
          list.seek(*target, v.h, align);
          list.scroll -= pendingOffset;
          list.constrain(v.h);
        }
      }
    }
    if (!measure)
      break;
    auto [start, end] = all ? std::pair<size_t, size_t>{0, list.keys.size()} : list.overscan(v.h, extra);
    bool changed = false;
    for (size_t i = start; i < end; i++) {
      Id key = list.keys[i];
      if (widths.contains(key) || (measurementReady && !measurementReady(key)))
        continue;
      auto rect = measure(key, v.w);
      if (!std::isfinite(rect.w) || rect.w < 0)
        throw std::invalid_argument("item width");
      list.remeasure(i, rect.h, v.h, following());
      if (widths.emplace(key, rect.w).second && widest >= 0)
        widest = std::max(widest, rect.w);
      changed = true;
    }
    if (!changed)
      break;
  }
  if (target) {
    pending.reset();
    pendingOffset = 0;
    pendingStrict = false;
    revealChild.reset();
    paused = followTail && list.scroll + v.h < list.rows.offsets.back();
  }
  float width = v.w;
  if (overflowX) {
    if (widest < 0)
      widest = measured_width();
    width = std::max(width, widest);
  }
  horizontal = std::clamp(horizontal, 0.f, width - v.w);
  auto& offsets = list.rows.offsets;
  float top = v.y - list.scroll + (bottom ? std::max(0.f, v.h - offsets.back()) : 0);
  auto [a, b] = list.overscan(v.h, extra);
  std::vector<Item> items;
  // Collapsed rows are skipped below, even when overscan spans the list.
  if (b > a)
    items.reserve(std::min<size_t>(b - a, 256));
  for (size_t i = a; i < b; ++i)
    if (offsets[i + 1] > offsets[i])
      items.push_back({list.keys[i], i, {v.x - horizontal, top + offsets[i], width, offsets[i + 1] - offsets[i]}});
  if (previousX != horizontal || previousY != list.scroll) {
    previousX = horizontal;
    previousY = list.scroll;
    auto [first, last] = list.visible(v.h);
    if (auto notify = onScroll)
      notify({first, last, horizontal, list.scroll, list.scroll + v.h >= offsets.back()});
  }
  return items;
}
}  // namespace gpui
namespace gpui {
ListViewport::Prepaint ListViewport::prepaint(Rect viewport,
                                              const std::function<Rect(Id, float)>& measure,
                                              size_t overscan) {
  auto items = arrange(viewport, measure, false, overscan);
  return {viewport, std::move(items), horizontal, list.scroll};
}
}  // namespace gpui

namespace gpui {
Event TouchScroll::delta(float dx, float dy, GesturePhase phase) const {
  Event e{Kind::wheel,
          dx / touchMotion::unitsPerWheelStep,
          dy / touchMotion::unitsPerWheelStep,
          {},
          Pointer::touch,
          pointer};
  e.scroll = Event::Scroll{startX, startY, dx, dy, true};
  e.phase = phase;
  e.scrollSource = ScrollSource::touch;
  return e;
}
std::optional<Event> TouchScroll::feed(const Event& e, Tick time) {
  if (e.kind == Kind::cancel) {
    if (e.pointer == Pointer::touch && pointer != e.pointerId)
      return {};
    auto active = panning || coasting;
    reset();
    if (active)
      return delta(0, 0, GesturePhase::cancelled);
    return {};
  }
  if (e.kind == Kind::down) {
    if (tracking || e.pointer != Pointer::touch)
      return {};
    bool interrupt = coasting;
    reset();
    caught = interrupt;
    tracking = true;
    pointer = e.pointerId;
    x = startX = e.x;
    y = startY = e.y;
    last = time;
    if (caught)
      return delta(0, 0, GesturePhase::end);
    return {};
  }
  if (!tracking || e.pointer != Pointer::touch || e.pointerId != pointer)
    return {};
  if (e.kind == Kind::up) {
    tracking = false;
    if (!panning)
      return {};
    panning = false;
    coasting = time - last < Tick(touchMotion::coastWindowMs) && std::hypot(vx, vy) > touchMotion::minCoastSpeed;
    last = time;
    return delta(0, 0, GesturePhase::end);
  }
  if (e.kind != Kind::move)
    return {};
  float dx = e.x - x, dy = e.y - y;
  if (time < last || (!panning && !caught && std::hypot(dx, dy) < touchMotion::panSlop))
    return {};
  if (!panning)
    horizontal = std::abs(dx) > std::abs(dy);
  if (horizontal)
    dy = 0;
  else
    dx = 0;
  if (!panning && !caught) {
    auto& travel = horizontal ? dx : dy;
    travel = std::copysign(std::max(0.f, std::abs(travel) - touchMotion::panSlop), travel);
  }
  auto phase = panning ? GesturePhase::update : GesturePhase::begin;
  float dt = float(std::max(Tick(1), time - last).count());
  vx = std::clamp(dx / dt, -touchMotion::maxVelocity, touchMotion::maxVelocity);
  vy = std::clamp(dy / dt, -touchMotion::maxVelocity, touchMotion::maxVelocity);
  last = time;
  panning = true;
  x = e.x;
  y = e.y;
  return delta(dx, dy, phase);
}
std::optional<Event> TouchScroll::advance(Tick time) {
  if (!coasting || time <= last)
    return {};
  float dt = float((time - last).count());
  last = time;
  float decay = std::exp(-dt / touchMotion::decayMs);
  auto e =
      delta(vx * touchMotion::decayMs * (1 - decay), vy * touchMotion::decayMs * (1 - decay), GesturePhase::momentum);
  vx *= decay;
  vy *= decay;
  if (std::hypot(vx, vy) < touchMotion::stopSpeed)
    reset();
  return e;
}
}  // namespace gpui
