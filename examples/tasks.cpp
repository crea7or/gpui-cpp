#include <gpui/application.h>
#include <span>

#include "task_view.h"

using namespace gpui;
using namespace task_example;

int main(int argc, char** argv) try {
  Mode mode = Mode::automatic;
  for (std::string_view arg : std::span(argv, static_cast<size_t>(argc)).subspan(1)) {
    if (arg == "--warp")
      mode = Mode::warp;
    else if (arg == "--hardware")
      mode = Mode::hardware;
    else
      return 2;
  }

  App app;
  Entity<Model> model(app, {});
  auto [first, second] = make_views(app, model);
  return current_platform()->run(app, {first, second}, mode);
} catch (const std::exception& error) {
  std::cerr << error.what() << "\n";
  return 1;
}
