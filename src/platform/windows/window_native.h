#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
namespace gpui::detail {
struct NativeWindowState {
  HWND window{};
  LONG_PTR style = 0;
  WINDOWPLACEMENT saved{};
};
}  // namespace gpui::detail
