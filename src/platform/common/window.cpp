#include <gpui/platform.h>
#include "window_state.h"
namespace gpui {
std::optional<std::chrono::duration<double>> refresh_interval(double hz) {
  if (!(hz > 0) || !std::isfinite(hz) || !std::isfinite(1 / hz))
    return {};
  return std::chrono::duration<double>(1 / hz);
}
Desktop primary_display() {
  for (auto& display : default_backend().displays())
    if (display.primary)
      return display;
  throw std::runtime_error("primary display unavailable");
}
Rect default_bounds(const Desktop& display) {
  auto r = display.bounds;
  float w = std::min(r.w, float(default_window_size.first)), h = std::min(r.h, float(default_window_size.second));
  return {r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h};
}

std::function<bool()> DesktopWindow::frame_waker(App& app) const {
  native_handle();
  app.check();
  // Workers hold only weak references. The window state owns UI callbacks, so
  // it must not be destroyed on a worker.
  return [window = std::weak_ptr(state), alive = state->lifetime, dispatcher = Dispatcher(app)] {
    if (alive.expired())
      return false;
    return dispatcher.post([window] {
      DesktopWindow target;
      target.state = window.lock();
      if (target.valid())
        target.schedule_frame({FrameSource::worker, false});
    });
  };
}
void DesktopWindow::set_input_handler(InputHandler handler) const {
  native_handle();
  state->handler = std::move(handler);
}
DesktopWindow::InputHandler DesktopWindow::take_input_handler() const {
  native_handle();
  return std::exchange(state->handler, {});
}
bool DesktopWindow::filter_input(const Event& event) const {
  if (!valid())
    return false;
  auto pin = state;
  if (pin->filters.until([&](auto& fn) {
        return fn(event) || !valid();
      }))
    return true;
  auto handler = pin->handler;
  return handler && handler(event);
}
std::shared_ptr<DesktopWindow::InputHandler> DesktopWindow::on_input(InputHandler fn) const {
  native_handle();
  return state->filters.subscribe(std::move(fn));
}
std::shared_ptr<DesktopWindow::CloseCheck> DesktopWindow::on_should_close(CloseCheck fn) const {
  native_handle();
  return state->closeChecks.subscribe(std::move(fn));
}
std::shared_ptr<DesktopWindow::CloseHandler> DesktopWindow::on_close(CloseHandler fn) const {
  native_handle();
  return state->closeHandlers.subscribe(std::move(fn));
}
std::shared_ptr<DesktopWindow::FrameHandler> DesktopWindow::on_request_frame(FrameHandler fn) const {
  native_handle();
  return state->frames.subscribe(std::move(fn));
}
bool DesktopWindow::should_close() const {
  if (!valid() || state->checkingClose)
    return false;
  auto pin = state;
  pin->checkingClose = true;
  detail::ScopeExit done{[&] {
    pin->checkingClose = false;
  }};
  return !pin->closeChecks.until([&](auto& fn) {
    return !fn() || !valid();
  });
}
void DesktopWindow::notify_closed() const {
  auto pin = state;
  if (!pin || pin->owner != std::this_thread::get_id() || !pin->lifetime.expired() ||
      std::exchange(pin->deliveredClose, true))
    return;
  pin->closeHandlers.emit();
}
void DesktopWindow::prepare_frame(FrameRequest request) const {
  if (!valid())
    return;
  auto pin = state;
  pin->frames.until([&](auto& fn) {
    fn(request);
    return !valid();
  });
}
PlatformDebug DesktopWindow::debug_state(App& app) const {
  return {platform_info(), snapshot(), gpu(), app.live_snapshot()};
}
SpriteAtlas& DesktopWindow::sprite_atlas() const {
  native_handle();
  if (!state->sprites)
    state->sprites = std::make_shared<SpriteAtlas>();
  return *state->sprites;
}
std::shared_ptr<DesktopWindow::Observer> DesktopWindow::observe(WindowChange kind, Observer fn) const {
  native_handle();
  if (!fn)
    throw std::invalid_argument("empty observer");
  auto token = std::make_shared<Observer>(std::move(fn));
  state->observers.emplace_back(kind, token);
  return token;
}
void DesktopWindow::notify(WindowChange kind) const {
  if (!valid())
    return;
  std::erase_if(state->observers, [](auto& entry) {
    return entry.second.expired();
  });
  auto listeners = state->observers;
  for (auto& [type, weak] : listeners)
    if (type == kind && valid())
      if (auto fn = weak.lock())
        (*fn)(kind);
}
FrameRequest DesktopWindow::consume_request() const {
  native_handle();
  return std::exchange(state->request, FrameRequest{});
}
}  // namespace gpui
