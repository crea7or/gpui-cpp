#include <gpui/application.h>
#include <gpui/collections.h>
#include <gpui/elements.h>
#include <gpui/styled.h>
#include <gpui/text.h>
#include <gpui/ui.h>

#include <array>
#ifdef GPUI_HAS_WINDOWS
#define NOMINMAX
#include <windows.h>

#include <iostream>
struct Demo : gpui::View {
  int frames = 0;
  bool disposed = false;
  gpui::Scene render(float w, float h, gpui::Id) override {
    ++frames;
    gpui::Scene scene;
    scene.add({1, {0, 0, w, h}, "Installed package"});
    return scene;
  }
  void event(const gpui::Event&, gpui::Id) override {}
  void closed() override { disposed = true; }
};
static BOOL CALLBACK closeHost(HWND hwnd, LPARAM found) {
  std::array<wchar_t, 64> name{};
  GetClassNameW(hwnd, name.data(), static_cast<int>(name.size()));
  if (std::wstring_view(name.data()) != L"GPUI.Host")
    return TRUE;
  *reinterpret_cast<bool*>(found) = PostMessageW(hwnd, WM_CLOSE, 0, 0) != 0;
  return FALSE;
}
#endif
int main(int argc, char** argv) {
  // Machines without a GPU can check the software renderer alone.
  [[maybe_unused]] const bool softwareOnly = argc > 1 && std::string_view(argv[1]) == "--warp";
  auto caps = gpui::platform_capabilities();
#ifdef GPUI_HAS_HEADLESS
  auto renderer = gpui::create_renderer(16, 16);
  renderer->draw({}, 1);
  if (caps.native_windows || caps.renderer != gpui::RendererBackend::recording)
    return 7;
#else
  if (!caps.native_windows)
    return 7;
#endif
  gpui::Window probe;
  gpui::Scene sceneProbe;
  probe.paint_quad(sceneProbe, gpui::fill(1, {0, 0, 8, 8}, gpui::red));
  if (sceneProbe.primitive_counts().quads != 1)
    return 4;
  gpui::Layout box;
  gpui::Styled(box, {200, 100}).h_4().max_h_2();
  box.compute(200);
  if (box.bounds.h != 8)
    return 2;
  gpui::ApplicationHandle handle;
  handle.update([](gpui::App& app) {
    app.set_global(7);
  });
  if (handle.read([](const gpui::App& app) {
        return app.global<int>();
      }) != 7)
    return 3;
  auto weak = handle.to_async();
  if (!handle.read([&](const gpui::App&) {
        return handle.read([](const gpui::App& a) {
          return a.global<int>();
        }) == 7 &&
               std::get<0>(weak.try_update([](gpui::App&) {})) == gpui::AppAccessError::conflict;
      }))
    return 5;
  gpui::HeadlessWindows windows(handle);
  auto first = windows.open(1);
  const auto id = first.window_id();
  const gpui::Window* address = nullptr;
  bool refused = false;
  first.update([&](int&, gpui::Window& w, gpui::App&) {
    address = &w;
    try {
      (void)first.root();
    } catch (const std::logic_error&) {
      refused = true;
    }
  });
  auto second = windows.replace_root_view(first, std::string("next"));
  if (first.valid() || second.window_id() != id || !refused)
    return 6;
  bool stable = false;
  second.read([&](const std::string& value, const gpui::Window& w) {
    stable = &w == address && value == "next";
  });
  if (!stable || !windows.close(second) || second.valid())
    return 7;
  handle.shutdown();
  if (std::get<0>(weak.try_read([](const gpui::App&) {})) != gpui::AppAccessError::closed)
    return 8;
  gpui::NoopTextSystem text;
  gpui::TextClient input(text, 80, "abc");
  input.select_with_anchor(2, 1);
  if (input.selection_head() != 1 || input.selection_anchor() != 2 ||
      text.checked_shape(input.text(), 80, false)->original_text() != "abc")
    return 10;
  gpui::Scene scene;
  scene.add({1, {0, 0, 20, 20}, "ok"});
  const auto* source = scene.nodes.front().source_location().file_name();
  if (std::string_view(source) != "main.cpp")
    return 9;
#ifdef GPUI_HAS_WINDOWS
  for (auto mode : {gpui::Mode::hardware, gpui::Mode::warp}) {
    if (softwareOnly && mode == gpui::Mode::hardware)
      continue;
    gpui::App app;
    auto view = std::make_shared<Demo>();
    app.defer([] {
      for (auto name : {L"vulkan-1.dll",
                        L"d3d11sdklayers.dll",
                        L"d3d11_1sdklayers.dll",
                        L"dxcompiler.dll",
                        L"d3dcompiler_47.dll"}) {
        if (GetModuleHandleW(name))
          throw std::runtime_error("unexpected runtime module");
      }
      bool found = false;
      EnumThreadWindows(GetCurrentThreadId(), closeHost, reinterpret_cast<LPARAM>(&found));
      if (!found)
        throw std::runtime_error("no package window");
    });
    if (gpui::windows(false, true)->run(app, {view}, mode) || !view->frames || !view->disposed)
      return 1;
    std::cout << (mode == gpui::Mode::hardware ? "hardware" : "WARP") << " painted=" << view->frames
              << " closed=" << view->disposed << " runtime module check passed\n";
  }
#endif
  return scene.hit(1, 1) != 1;
}

#ifdef GPUI_PACKAGE_MAJOR
#include <gpui/version.h>
static_assert(gpui::version == GPUI_PACKAGE_VERSION);
static_assert(gpui::version_major == GPUI_PACKAGE_MAJOR);
static_assert(gpui::version_minor == GPUI_PACKAGE_MINOR);
static_assert(gpui::version_patch == GPUI_PACKAGE_PATCH);
#endif
