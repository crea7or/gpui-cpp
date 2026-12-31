#include <array>
#include <span>

#include "../../src/timing.h"
#define NOMINMAX
#include <windows.h>

// The following Windows SDK headers depend on windows.h.
#include <gpui/interaction.h>
#include <gpui/layout.h>
#include <wrl/client.h>

#include <cmath>
#include <iostream>

#include "../../src/platform/windows/accessibility.h"
using namespace gpui;
using Microsoft::WRL::ComPtr;
namespace {
void expect(bool ok, const char* reason) {
  if (!ok)
    throw std::runtime_error(reason);
}
void geometry() {
  Layout grid;
  grid.query = [](float w) {
    return w < 400 ? Arrangement{Display::block} : Arrangement{Display::grid, {{50, 0}, {0, 1}, {0, 2}}};
  };
  grid.gap = 5;
  grid.padding = 10;
  grid.children.resize(5);
  for (auto& c : grid.children)
    c.style.height = 20;
  auto& head = grid.children[0];
  head.span = 3;
  auto& left = grid.children[1];
  left.rowSpan = 2;
  left.stretch = true;
  auto& right = grid.children[2];
  right.span = 2;
  auto& tail = grid.children[4];
  grid.compute(440);
  expect(head.bounds.w == 420 && left.bounds.h == 45 && right.bounds.x == 65 && right.bounds.w == 365 &&
             tail.bounds.x == 190 && tail.bounds.w == 240,
         "grid tracks");
  right.style.width = .75f;
  right.style.percent = true;
  right.style.maxWidth = 200;
  grid.compute(400);
  expect(head.bounds.w == 380 && left.bounds.h == 20 && right.bounds.w == 200 && right.bounds.y == 60 &&
             grid.bounds.h == 140,
         "block reflow");
  grid.compute(440);
  expect(right.bounds.w == 200 && left.bounds.h == 45, "query invalidation");
  right.span = 0;
  try {
    grid.compute(440);
    throw std::runtime_error("invalid span accepted");
  } catch (const std::invalid_argument&) {}
  VirtualList list;
  list.replace({10, 20, 30, 40, 50}, [](Id) {
    return 40.f;
  });
  list.scroll = 85;
  list.remeasure(0, 60, 50);
  expect(list.scroll == 105 && list.overscan(50, 1) == std::pair<size_t, size_t>{1, 5}, "scroll anchor");
  list.reveal(4, 50);
  list.remeasure(4, 64, 50, true);
  expect(list.scroll == 194, "follow end");
  auto p = anchored({280, 180, 10, 10}, 80, 70, {0, 0, 300, 200});
  expect(p.x == 220 && p.y == 110, "anchor flip");
  for (auto ease : {Ease::linear, Ease::smooth, Ease::quint, Ease::bounce, Ease::spring}) {
    Tween curve{5, 25, Tick(100), ease, true};
    expect(curve.sample(Tick(-1)) == 5 && curve.sample(Tick(100)) == 25 && curve.sample(Tick(200)) == 5 &&
               curve.sample(Tick(35)) == curve.sample(Tick(165)),
           "animation endpoint");
  }
}
void input() {
  Gestures g;
  auto touch = [&](Kind k, float x, unsigned id, int t) {
    return g.feed({k, x, 10, {}, Pointer::touch, id, .75f}, Tick(t));
  };
  touch(Kind::down, 1, 1, 0);
  expect(!touch(Kind::move, 3, 1, 2), "drag threshold");
  auto drag = touch(Kind::move, 9, 1, 3);
  expect(drag && drag->dx == 8 && drag->pressure == .75f, "drag");
  expect(touch(Kind::up, 12, 1, 5).value().type == Gesture::Type::drop, "drop");
  touch(Kind::down, 1, 1, 0);
  touch(Kind::down, 11, 2, 5);
  expect(touch(Kind::move, 21, 2, 8).value().scale == 2, "pinch");
  expect(touch(Kind::cancel, 1, 1, 9).value().type == Gesture::Type::cancel && !touch(Kind::up, 1, 1, 10), "cancel");
  touch(Kind::down, 1, 1, 0);
  expect(touch(Kind::up, 1, 1, 500).value().type == Gesture::Type::hold, "hold");
  Keymap keys;
  keys.bindings = {{"page", {'K', true}, Stroke{'R', true}, 89}, {"editor", {'R', true}, {}, 70}};
  auto prefix = [&] {
    expect(keys.press("page", {'K', true}, Tick{}) == 0, "prefix");
  };
  prefix();
  expect(keys.press("page", {'R', true}, Tick(999)) == 89, "chord");
  prefix();
  expect(!keys.press("page", {'R', true}, Tick(1000)), "timeout");
  prefix();
  expect(keys.press("editor", {'R', true}, Tick(1)) == 70, "scope");
  Window win;
  Scene scene;
  scene.add({1, {0, 0, 90, 90}, "parent"});
  scene.add({2, {0, 0, 25, 25}, "pointer"});
  scene.nodes.back().parent = 1;
  scene.nodes.back().tabStop = false;
  scene.add({3, {50, 50, 25, 25}, "next"});
  expect(inspect(scene, 1, 1).path == std::vector<Id>{1, 2}, "inspector");
  win.commit(scene);
  win.dispatch({Kind::next});
  win.dispatch({Kind::next});
  expect(win.focus == 3, "tab skip");
  win.dispatch({Kind::previous});
  expect(win.focus == 1, "reverse tab");
}
void semantics() {
  auto tree = std::make_shared<uia::Tree>();
  std::vector<uia::Node> nodes(4);
  for (unsigned i = 1; i < 4; ++i) {
    nodes[i].id = i;
    nodes[i].role = Role::button;
  }
  nodes[2].parent = 1;
  nodes[2].checked = true;
  nodes[2].help = L"Show details";
  nodes[2].accelerator = L"Ctrl+J";
  tree->publish(nullptr, nodes);
  ComPtr<IRawElementProviderFragment> root, first, nested, sibling, back;
  root = uia::make_owned<uia::Provider>(tree);
  auto nav = [](auto& from, auto dir, auto& to) {
    expect(SUCCEEDED(from->Navigate(dir, &to)) && to.Get(), "UIA navigation");
  };
  nav(root, NavigateDirection_FirstChild, first);
  nav(first, NavigateDirection_FirstChild, nested);
  nav(nested, NavigateDirection_Parent, back);
  nav(first, NavigateDirection_NextSibling, sibling);
  ComPtr<IRawElementProviderSimple> provider;
  expect(SUCCEEDED(nested.As(&provider)), "UIA property provider");
  ComPtr<IToggleProvider> toggle;
  ToggleState state{};
  expect(SUCCEEDED(nested.As(&toggle)) && SUCCEEDED(toggle->get_ToggleState(&state)) && state == ToggleState_On,
         "UIA checked state");
  for (auto property : {UIA_HelpTextPropertyId, UIA_AcceleratorKeyPropertyId}) {
    VARIANT text{};
    expect(SUCCEEDED(provider->GetPropertyValue(property, &text)) && text.vt == VT_BSTR &&
               std::wstring_view(text.bstrVal) == (property == UIA_HelpTextPropertyId ? L"Show details" : L"Ctrl+J"),
           "UIA metadata");
    VariantClear(&text);
  }
  nodes[2].checked = false;
  auto toggled = tree->publish(nullptr, nodes);
  expect(toggled.toggles.size() == 1 && !toggled.toggles.front().checked &&
             SUCCEEDED(toggle->get_ToggleState(&state)) && state == ToggleState_Off,
         "UIA unchecked change");
  nodes[2].parent = 0;
  nodes[2].help = L"Updated";
  auto changes = tree->publish(nullptr, nodes);
  expect(changes.structure && changes.properties.size() == 1, "reparent");
  nodes.erase(nodes.begin() + 2);
  tree->publish(nullptr, nodes);
  UiaRect r{};
  expect(nested->get_BoundingRectangle(&r) == HRESULT(UIA_E_ELEMENTNOTAVAILABLE), "removed nested provider");
}
void surfaces() {
  PixelSurface surface;
  surface.paint(2, 1, [](auto data) {
    data[0] = 100;
    data[3] = 255;
    data[6] = 200;
    data[7] = 255;
  });
  auto snapshot = surface.frame;
  try {
    surface.paint(1, 1, [](auto data) {
      data[1] = 255;
    });
    throw std::runtime_error("invalid alpha");
  } catch (const std::invalid_argument&) {}
  expect(surface.frame == snapshot, "surface transaction");
  auto rotated = transform(*snapshot, 3.14159265f, .5f);
  expect(rotated->bgra[2] == 100 && rotated->bgra[4] == 50 && rotated->bgra[7] == 128,
         "rotation and premultiplication");
  expect(pattern(8, 2, 1, 2)->bgra != pattern(8, 2, 1, 2, true)->bgra, "pattern");
}
struct HostProbe : View {
  HWND host = nullptr;
  int ticks = 0, closedCount = 0;
  WindowOptions options() const override { return {std::pair{64, 72}, false, false, 310, 260, 42}; }
  std::pair<int, int> initial_size() const override { return {900, 330}; }
  bool animating() const override { return ticks < 2; }
  void tick(Tick) override {
    if (++ticks == 2)
      PostMessageW(host, WM_CLOSE, 0, 0);
  }
  void closed() override { ++closedCount; }
  std::string notes = "One\r\nTwo";
  Scene render(float, float, Id) override {
    Scene s;
    s.add({1, {200, 0, 100, 42}, "Action"});
    s.add({2, {0, 50, 240, 110}, notes, Role::edit});
    s.nodes.back().wrap = true;
    s.add({3, {0, 180, 240, 40}, "single", Role::edit});
    return s;
  }
  void event(const Event& e, Id id) override {
    if (id == 2 && e.kind == Kind::replace_text)
      notes = e.text;
  }
};
BOOL CALLBACK findWindow(HWND h, LPARAM result) {
  std::array<wchar_t, 64> name{};
  GetClassNameW(h, name.data(), static_cast<int>(name.size()));
  if (std::wstring_view(name.data()) != L"GPUI.Host")
    return TRUE;
  *reinterpret_cast<HWND*>(result) = h;
  return FALSE;
}
void native(Mode mode) {
  auto displays = windows_displays();
  expect(std::any_of(displays.begin(),
                     displays.end(),
                     [](auto& d) {
                       return d.primary && d.work.w > 0 && d.work.h > 0 && !d.name.empty();
                     }),
         "display inventory");
  expect(!windows_fonts().empty() && windows_app_path().ends_with("coverage_windows.exe"), "Windows services");
  Scene s;
  s.add({1, {0, 0, 340, 95}, "Hello 👋 שלום 世界 text text text", Role::button});
  auto before = render_bgra(s, 340, 95, 1, mode);
  auto& t = s.nodes[0];
  t.wrap = true;
  t.runs = {{0, 5, 31, true, true, true, false, "Georgia"}, {6, 10, 21, false, false, false, true}};
  auto after = render_bgra(s, 340, 95, 1, mode);
  expect(before != after, "styled text pixels");
  t.rtl = true;
  expect(after != render_bgra(s, 340, 95, 1, mode), "RTL pixels");
  t.runs.back().last = 8;
  try {
    render_bgra(s, 340, 95, 1, mode);
    throw std::runtime_error("split UTF-8 accepted");
  } catch (const std::invalid_argument&) {}
  App app;
  auto probe = std::make_shared<HostProbe>();
  app.defer([&] {
    EnumThreadWindows(GetCurrentThreadId(), findWindow, reinterpret_cast<LPARAM>(&probe->host));
    auto h = probe->host;
    expect(h && !(GetWindowLongW(h, GWL_STYLE) & (WS_CAPTION | WS_THICKFRAME)), "window decorations");
    RECT r{};
    GetWindowRect(h, &r);
    expect(r.left == 64 && r.top == 72, "window origin");
    MINMAXINFO limits{};
    SendMessageW(h, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&limits));
    expect(limits.ptMinTrackSize.x >= 310 && limits.ptMinTrackSize.y >= 260, "window limits");
    auto hit = [&](int x) {
      return SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(r.left + x, r.top + 10));
    };
    expect(hit(10) == HTCAPTION && hit(MulDiv(210, static_cast<int>(GetDpiForWindow(h)), 96)) == HTCLIENT,
           "drag region");
    auto advance = [&] {
      {
        diagnostics::ReplayTab forward(false);
        SendMessageW(h, WM_KEYDOWN, VK_TAB, 0);
      }
      SendMessageW(h, WM_PAINT, 0, 0);
      return FindWindowExW(h, nullptr, L"EDIT", nullptr);
    };
    advance();
    auto edit = advance();
    expect(edit && SendMessageW(edit, EM_GETLINECOUNT, 0, 0) == 2, "multiline control");
    SendMessageW(edit, EM_SETSEL, 3, 5);
    SendMessageW(edit, WM_CHAR, VK_BACK, 1);
    expect(probe->notes == "OneTwo", "delete CRLF");
    SendMessageW(edit, EM_UNDO, 0, 0);
    expect(probe->notes == "One\r\nTwo", "undo CRLF");
    edit = advance();
    expect(edit && !(GetWindowLongW(edit, GWL_STYLE) & ES_MULTILINE), "restore single line");
  });
  expect(windows(false, true)->run(app, {probe}, mode) == 0 && probe->ticks == 2 && probe->closedCount == 1,
         "animation shutdown");
}
}  // namespace
int main(int argc, char** argv) try {
  const std::span args(argv, static_cast<size_t>(argc));
  if (argc != 2)
    return 2;
  if (std::string_view(args[1]) == "core") {
    geometry();
    input();
    semantics();
    surfaces();
  } else
    native(std::string_view(args[1]) == "warp" ? Mode::warp : Mode::hardware);
  std::cout << "X01 " << args[1] << " passed\n";
  return 0;
} catch (const std::exception& e) {
  std::cerr << e.what() << "\n";
  return 1;
}
