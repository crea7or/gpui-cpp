#pragma once
#include <gpui/desktop.h>
#include <gpui/graphics.h>
#include "window_native.h"
namespace gpui {
struct DesktopWindow::State : detail::NativeWindowState {
  std::weak_ptr<int> lifetime;
  std::function<GpuSpecs()> adapter;
  std::thread::id owner = std::this_thread::get_id();
  InputHandler handler = {};
  detail::CallbackList<bool(const Event&)> filters;
  detail::CallbackList<bool()> closeChecks;
  detail::CallbackList<void()> closeHandlers;
  detail::CallbackList<void(FrameRequest)> frames;
  std::optional<float> clientInset;
  bool deliveredClose = false;
  bool checkingClose = false;
  std::vector<std::pair<WindowChange, std::weak_ptr<Observer>>> observers = {};
  std::shared_ptr<SpriteAtlas> sprites = {};
  FrameRequest request = {};
  bool fullscreen = false;
  bool hidden = false;
  std::vector<MenuItem> entries = {};
};
}  // namespace gpui
