#pragma once
#include <gpui/desktop.h>
namespace gpui::detail {
struct NativeWindowState {
  WindowState snapshot{};
  Rect restored{}, fullscreenRestore{};
  bool pending = true, closing = false, decorated = true;
  std::shared_ptr<ClipboardData> board = std::make_shared<ClipboardData>();
};
}  // namespace gpui::detail
