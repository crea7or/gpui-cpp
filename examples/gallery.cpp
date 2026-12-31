#include <gpui/application.h>
#include <span>

#include "gallery_view.h"

using namespace gpui;
using namespace gallery_example;

int main(int argc, char** argv) try {
  const std::span<char* const> arguments(argv, static_cast<size_t>(argc));
  App app;
  auto view = std::make_shared<Gallery>(app);
  view->window.minimumWidth = 360;
  view->window.minimumHeight = 460;
  Mode mode = Mode::automatic;
  std::string capture;
  std::string url;
  for (int i = 1; i < argc; ++i) {
    std::string_view arg = arguments[i];
    if (arg.starts_with("--gpui-action=")) {
      if (!view->jump(arg))
        return 2;
    } else if (arg == "--warp")
      mode = Mode::warp;
    else if (arg == "--hardware")
      mode = Mode::hardware;
    else if (arg == "--image-url" && i + 1 < argc)
      url = arguments[++i];
    else if (arg == "--capture" && i + 1 < argc)
      capture = arguments[++i];
    else if (arg == "--frameless") {
      view->window.decorated = false;
      view->window.dragHeight = 48;
      view->window.origin = {{100, 100}};
    } else if (arg == "--page" && i + 1 < argc) {
      auto n = std::stoul(arguments[++i]);
      if (!n || n > pages.size())
        return 2;
      view->choose(unsigned(n - 1));
    } else
      return 2;
  }
  if (!capture.empty()) {
    auto pixels = render_bgra(view->render(sampleWidth, sampleHeight, 0), sampleWidth, sampleHeight, 1, mode);
    std::ofstream output(capture, std::ios::binary);
    if (!output.write(reinterpret_cast<const char*>(pixels.data()), std::streamsize(pixels.size())))
      throw std::runtime_error("gallery capture");
    return 0;
  }
  if (!url.empty()) {
    view->choose(4);
    view->requestImage(url, fetch_image);
  }
  auto host = current_platform();
  view->session = host.get();
  return host->run(app, {view}, mode);
} catch (const std::exception& error) {
  std::cerr << error.what() << "\n";
  return 1;
}
