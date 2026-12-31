#pragma once
// Private Win32 conversions shared by the host and its functional fixtures.
#include <gpui/desktop.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl/client.h>

#include <functional>
namespace gpui::services {
namespace penRange {
inline constexpr auto fullPressure = 1024u;
}  // namespace penRange
inline constexpr UINT imeCandidatesChanged = WM_APP + 116;
inline constexpr UINT queryAccessibilityFocus = WM_APP + 117;
Microsoft::WRL::ComPtr<IDataObject> file_data(std::span<const std::string>);
bool drag(HWND, std::span<const std::string>, IDropSource* source = nullptr);
Microsoft::WRL::ComPtr<IObjectCollection> jump_links(std::span<const MenuItem>);
// Prepare shell requests centrally. Only the final user-facing call needs the
// shell.
struct Shell {
  decltype(&ShellExecuteW) execute = ShellExecuteW;
  decltype(&SHOpenFolderAndSelectItems) select = SHOpenFolderAndSelectItems;
  std::function<void(UINT, LPCVOID)> recent = SHAddToRecentDocs;
  std::function<BOOL(UINT)> beep = MessageBeep;
  bool url(std::string_view) const;
  bool reveal(std::string_view) const;
  void remember(std::string_view) const;
  void bell() const { beep(MB_OK); }
};
inline WindowChange power_change(WPARAM event) {
  if (event == PBT_APMSUSPEND)
    return WindowChange::suspend;
  if (event == PBT_APMRESUMEAUTOMATIC || event == PBT_APMRESUMESUSPEND)
    return WindowChange::resume;
  return WindowChange::power;
}
inline float pressure(const POINTER_PEN_INFO& pen) {
  return (pen.penMask & PEN_MASK_PRESSURE)
             ? static_cast<float>(std::min(penRange::fullPressure, pen.pressure)) / float(penRange::fullPressure)
             : 0.f;
}
inline Event pointer_event(UINT msg, const POINTER_INFO& info, POINT pos, float scale, const POINTER_PEN_INFO* pen) {
  auto kind = (info.pointerFlags & POINTER_FLAG_CANCELED) ? Kind::cancel
              : msg == WM_POINTERUPDATE                   ? Kind::move
              : msg == WM_POINTERDOWN                     ? Kind::down
                                                          : Kind::up;
  bool stylus = info.pointerType == PT_PEN;
  return {kind,
          static_cast<float>(pos.x) / scale,
          static_cast<float>(pos.y) / scale,
          {},
          stylus ? Pointer::pen : Pointer::touch,
          info.pointerId,
          stylus && pen ? pressure(*pen) : 0.f};
}
inline bool scale_changed(float& previous, float next) {
  return std::exchange(previous, next) != next;
}
struct Tray {
  static constexpr UINT message = WM_APP + 115;
  std::wstring published;
  bool added = false;
  template <class Send>
  bool sync(HWND hwnd, std::wstring text, std::wstring_view title, Send send) {
    if (text == published && added == !text.empty())
      return true;
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = hwnd;
    data.uID = 1;
    if (text.empty()) {
      if (added && !send(NIM_DELETE, &data))
        return false;
      added = false;
      published.clear();
      return true;
    }
    if (!added) {
      data.uFlags = NIF_MESSAGE | NIF_ICON;
      data.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
      data.uCallbackMessage = message;
      if (!send(NIM_ADD, &data))
        return false;
      added = true;
    }
    data.uFlags = NIF_INFO;
    data.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND;
    wcsncpy_s(data.szInfo, text.c_str(), _TRUNCATE);
    wcsncpy_s(data.szInfoTitle, std::wstring(title).c_str(), _TRUNCATE);
    if (!send(NIM_MODIFY, &data))
      return false;
    published = std::move(text);
    return true;
  }
  std::optional<Kind> response(WPARAM icon, LPARAM code) const {
    if (!added || published.empty() || icon != 1)
      return {};
    if (code == NIN_BALLOONSHOW)
      return Kind::notification_shown;
    if (code == NIN_BALLOONUSERCLICK)
      return Kind::notification_clicked;
    if (code == NIN_BALLOONTIMEOUT)
      return Kind::notification_closed;
    return {};
  }
};
}  // namespace gpui::services
