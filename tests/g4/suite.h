#pragma once
#include <gpui/collections.h>
#include <gpui/desktop.h>
#include <gpui/frame.h>
#include <gpui/graphics.h>
#include <gpui/text.h>
#include <gpui/windows_graphics.h>

#include <atomic>
#include <cfloat>
#include <iostream>
#include <numeric>
#include <random>
#include <sstream>

namespace g4 {
using namespace gpui;
struct Test {
  void (*run)();
  bool privateDesktop;
};
void run_on_desktop(int id, const Test& test, std::string_view desktop);
inline std::map<int, Test>& registry() {
  static std::map<int, Test> cases;
  return cases;
}
struct Register {
  Register(int id, Test fn) {
    if (!registry().emplace(id, fn).second)
      throw std::logic_error("duplicate test");
  }
};
#define G4_CASE(n, desktop)                       \
  static void t##n();                             \
  static const Register r##n(n, {t##n, desktop}); \
  static void t##n()
#ifdef G4_PRIVATE_DESKTOP
#define PORT(n) G4_CASE(n, true)
#else
#define PORT(n) G4_CASE(n, false)
#endif
#define PART(n) G4_CASE(n, false)
// A test can dispatch checks to workers. Record failures before throwing so
// a callback boundary (or an expected exception) cannot silently absorb one.
inline std::atomic<unsigned> assertions{0};
inline std::atomic<bool> failed{false};
[[noreturn]] inline void fail(std::string message) {
  failed = true;
  throw std::runtime_error(message);
}
#define REQUIRE(...)                                     \
  ((__VA_ARGS__) ? static_cast<void>(++::g4::assertions) \
                 : ::g4::fail(std::string(__FILE__) + ":" + std::to_string(__LINE__) + " " + #__VA_ARGS__))
template <class Exception = std::exception, class F>
void reject(F fn) {
  try {
    fn();
  } catch (const Exception&) {
    ++assertions;
    return;
  }
  fail("expected exception");
}
inline constexpr double defaultTolerance = 1e-4;
inline constexpr unsigned shiftKeyCode = 16, controlKeyCode = 17;
inline constexpr float buttonWidth = 40, buttonHeight = 30;
inline bool near(double a, double b, double tolerance = defaultTolerance) {
  return std::abs(a - b) <= tolerance;
}
inline Element button(Id key = 1, float x = 0, float y = 0) {
  return {key, {x, y, buttonWidth, buttonHeight}, "Click"};
}
struct TestView : View {
  Scene scene;
  std::vector<std::pair<Kind, Id>> events;
  std::function<void()> during;
  Scene render(float, float, Id) override {
    if (during)
      during();
    return scene;
  }
  void event(const Event& e, Id id) override { events.emplace_back(e.kind, id); }
};
}  // namespace g4
