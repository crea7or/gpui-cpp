#include <gpui/interaction.h>
#include <gpui/session.h>
#include <gpui/text.h>

#include "measurement.h"
#include <numeric>
using namespace gpui;
using benchmark::ensure;
using benchmark::measure;
int main() {
  App app;
  Entity<int> value(app, 1);
  measure("unobserved", [&] {
    for (int i = 0; i < 100000; ++i)
      value.notify(app);
    ensure(app.idle());
    return 100000;
  });
  int n = 0;
  auto token = value.observe(app, [&] {
    ++n;
  });
  measure("one_observer", [&] {
    n = 0;
    for (int i = 0; i < 10000; ++i) {
      value.notify(app);
      app.pump();
    }
    ensure(n == 10000);
    return n;
  });
  Keymap keys;
  for (int i = 0; i < 512; ++i)
    keys.bind("Pane" + std::to_string(i), {{'A'}}, Id(i + 1));
  keys.bind("Editor", {{'B'}}, 513);
  measure("key_press", [&] {
    int sum = 0;
    for (int i = 0; i < 3000; ++i)
      sum += int(keys.press("Editor", {'B'}, {}).value_or(0));
    ensure(sum == 3000 * 513);
    return sum;
  });
}
