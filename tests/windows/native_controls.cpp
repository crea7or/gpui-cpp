#include <array>
#include <span>
#define NOMINMAX
#include <gpui/ui.h>
#include <windows.h>

#include <iostream>
using namespace gpui;
namespace {
void require(bool ok, const char* message) {
  if (!ok)
    throw std::runtime_error(message);
}
struct Controls : View {
  std::string text;
  float position = 0;
  float extent = 430000;
  int changes = 0;
  Scene render(float w, float, Id) override {
    Scene scene;
    scene.add({1, {8, 8, w - 16, 40}, text, Role::edit});
    if (extent >= 0)
      scene.vertical = ScrollInfo{position, 300, extent};
    return scene;
  }
  void event(const Event& event, Id id) override {
    if (event.kind == Kind::scroll_to)
      position = event.y;
    if (id == 1 && event.kind == Kind::replace_text) {
      text = event.text;
      ++changes;
    }
  }
};
BOOL CALLBACK findHost(HWND h, LPARAM result) {
  std::array<wchar_t, 64> name{};
  GetClassNameW(h, name.data(), static_cast<int>(name.size()));
  if (std::wstring_view(name.data()) != L"GPUI.Host")
    return TRUE;
  *reinterpret_cast<HWND*>(result) = h;
  return FALSE;
}
void editing(HWND host, Controls& view) {
  SendMessageW(host, WM_KEYDOWN, VK_TAB, 0);
  SendMessageW(host, WM_PAINT, 0, 0);
  auto edit = FindWindowExW(host, nullptr, L"Edit", nullptr);
  require(edit != nullptr, "native EDIT not created");
  for (auto cluster : {L"e\u0301", L"🚀", L"👩‍💻", L"🇯🇵"}) {
    std::wstring source = std::wstring(L"A") + cluster + L"B";
    const auto end = static_cast<LPARAM>(source.size() - 1);
    SetWindowTextW(edit, source.c_str());
    SendMessageW(edit, EM_SETSEL, 1, 2);
    SendMessageW(edit, WM_CHAR, 'X', 1);
    require(view.text == "AXB", "partial selection replacement");
    for (int op = 0; op < 4; ++op) {
      SetWindowTextW(edit, source.c_str());
      auto original = view.text;
      auto before = view.changes;
      SendMessageW(edit, EM_SETSEL, op == 0 ? end : op == 1 ? 1 : 2, op == 0 ? end : op == 1 ? 1 : op == 2 ? end : 2);
      if (op == 1)
        SendMessageW(edit, WM_KEYDOWN, VK_DELETE, 1);
      else
        SendMessageW(edit, WM_CHAR, VK_BACK, 1);
      require(view.text == "AB" && view.changes == before + 1, "partial grapheme deletion");
      require(SendMessageW(edit, EM_GETSEL, 0, 0) == MAKELONG(1, 1), "caret after deletion");
      require(SendMessageW(edit, EM_UNDO, 0, 0) && view.text == original && view.changes == before + 2,
              "grapheme undo");
    }
  }
}
void scrolling(HWND host, Controls& view) {
  SCROLLINFO s{};
  s.cbSize = sizeof(s);
  s.fMask = SIF_ALL;
  require(GetScrollInfo(host, SB_VERT, &s) && s.nMax == 429999 && s.nPage == 300, "native scrollbar range");
  auto move = [&](UINT message, WPARAM command, int expected) {
    SendMessageW(host, message, command, 0);
    SendMessageW(host, WM_PAINT, 0, 0);
    require(view.position == static_cast<float>(expected) && GetScrollInfo(host, SB_VERT, &s) && s.nPos == expected,
            "position mismatch");
  };
  move(WM_VSCROLL, SB_BOTTOM, 429700);
  move(WM_KEYDOWN, VK_PRIOR, 429400);
  move(WM_VSCROLL, SB_PAGEUP, 429100);
  move(WM_VSCROLL, SB_TOP, 0);
  move(WM_VSCROLL, SB_LINEDOWN, 42);
  move(WM_KEYDOWN, VK_NEXT, 342);
  constexpr int thumbBeyondWord = 150000;
  view.position = thumbBeyondWord;
  SendMessageW(host, WM_PAINT, 0, 0);
  require(GetScrollInfo(host, SB_VERT, &s) && s.nPos == 150000, "programmatic scroll");
  move(WM_VSCROLL, MAKEWPARAM(SB_THUMBTRACK, LOWORD(s.nPos)), thumbBeyondWord);
  move(WM_VSCROLL, SB_LINEUP, 149958);
  view.position = 0;
  view.extent = 12;
  SendMessageW(host, WM_PAINT, 0, 0);
  move(WM_VSCROLL, SB_BOTTOM, 0);
  require(GetWindowLongW(host, GWL_STYLE) & WS_VSCROLL, "lost gutter on filter");
  view.extent = -1;
  SendMessageW(host, WM_PAINT, 0, 0);
  require(!(GetWindowLongW(host, GWL_STYLE) & WS_VSCROLL), "stale scrollbar");
  view.extent = 430000;
  SendMessageW(host, WM_PAINT, 0, 0);
  move(WM_VSCROLL, SB_BOTTOM, 429700);
}
}  // namespace
int main(int argc, char** argv) try {
  const std::span args(argv, static_cast<size_t>(argc));
  if (argc != 3)
    return 2;
  const bool edit = std::string_view(args[1]) == "edit";
  auto mode = std::string_view(args[2]) == "warp" ? Mode::warp : Mode::hardware;
  App app;
  auto view = std::make_shared<Controls>();
  app.defer([&] {
    HWND host = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), findHost, reinterpret_cast<LPARAM>(&host));
    require(host != nullptr, "missing host");
    if (edit)
      editing(host, *view);
    else
      scrolling(host, *view);
    PostMessageW(host, WM_CLOSE, 0, 0);
  });
  return windows(false, true)->run(app, {view}, mode);
} catch (const std::exception& e) {
  std::cerr << e.what() << "\n";
  return 1;
}
