#include <filesystem>
#include <span>

#include "suite.h"
int main(int argc, char** argv) {
  const std::span args(argv, static_cast<size_t>(argc));
  int failures = 0, count = 0, skipped = 0;
  if (argc > 3)
    return 2;
  for (auto [id, test] : g4::registry()) {
    if (argc >= 2 && std::to_string(id) != args[1])
      continue;
    ++count;
    // A public checkout need not contain the separate upstream repository.
    // Once present, missing or corrupt individual assets must still fail.
    switch (id) {
      case 86:
      case 88:
      case 652:
      case 657:
      case 685:
      case 688:
      case 689:
      case 951:
        if (!std::filesystem::exists(G4_PIN)) {
          std::cout << "SKIP " << id << " requires the upstream GPUI fixture checkout\n";
          ++skipped;
          continue;
        }
        break;
    }
    try {
      g4::assertions = 0;
      g4::failed = false;
#ifdef GPUI_HAS_WINDOWS
      if (test.privateDesktop)
        g4::run_on_desktop(id, test, argc == 3 ? args[2] : "");
      else
#endif
        test.run();
      if (g4::failed)
        throw std::runtime_error("a failed assertion was caught");
      if (!g4::assertions)
        throw std::runtime_error("no assertions executed");
      if (!test.privateDesktop || argc == 3)
        std::cout << "PASS " << id << " checks=" << g4::assertions.load() << std::endl;
    } catch (const std::exception& e) {
      ++failures;
      std::cerr << "FAIL " << id << " " << e.what() << std::endl;
    }
  }
  return count == 0 ? 2 : failures ? 1 : skipped ? 77 : 0;
}
