#include <gpui/layout.h>
#include <gpui/text.h>

#include <cmath>
#include <iostream>
using namespace gpui;
#define CHECK(x) ((x) ? void() : throw std::runtime_error(#x))
static void reflow(TextSystem& system) {
  Layout grid;
  grid.display = Display::grid;
  grid.columns = 2;
  grid.padding = 4;
  grid.gap = 6;
  grid.children.resize(2);
  auto& block = grid.children.front();
  block.display = Display::block;
  block.children.resize(1);
  auto& row = block.children.front();
  row.display = Display::row;
  row.baseline = true;
  row.children.resize(2);
  row.children.front().style = {16, 10, 0, 0};
  auto& leaf = row.children.back();
  leaf.style.grow = 1;
  std::string content;
  float size = 16;
  leaf.measure = [&](float available) {
    auto text = system.shape(content, available, true, size);
    return Metrics{text->bounds().h, text->baseline()};
  };
  auto run = [&](float w, std::string value, float font) {
    content = std::move(value);
    size = font;
    grid.compute(w);
    auto expected = system.shape(content, (w - 14) / 2 - 16, true, size);
    CHECK(leaf.bounds.w == (w - 14) / 2 - 16);
    CHECK(leaf.bounds.h == expected->bounds().h);
    CHECK(row.ascent == expected->baseline());
    CHECK(grid.bounds.h == leaf.bounds.h + 8);
    return grid.bounds.h;
  };
  std::string value = "Measure this nested text across several lines 日本語";
  auto initial = run(300, value, 16);
  CHECK(run(300, "one", 16) < initial);
  CHECK(run(300, value, 16) == initial);
  CHECK(run(190, value, 16) > initial);
  CHECK(run(300, value, 16) == initial);
  CHECK(run(300, value, 24) > initial);
  CHECK(run(300, value, 16) == initial);
}
int main() {
  auto system = windows_text();
  reflow(*system);
  for (float scale : {1.f, 1.25f, 1.5f, 2.f}) {
    for (const std::string value : {"Latin é", "日本語かな", "👩‍💻 🚀", "אבג 12", "Hello العربية 42"}) {
      auto line = system->shape(value, 76 * scale, true, 16 * scale, value.starts_with("אב"));
      auto& stops = line->stops();
      CHECK(stops.front() == 0 && stops.back() == value.size());
      for (size_t i = 1; i < stops.size(); ++i) {
        auto caret = line->caret(stops[i - 1]);
        CHECK(caret.h > 0 && std::isfinite(caret.x));
        auto ranges = line->selection(stops[i - 1], stops[i]);
        CHECK(!ranges.empty());
        for (auto box : ranges) {
          if (box.w <= 0)
            continue;
          auto hit = line->hit(box.x + box.w * .25f, box.y + box.h / 2);
          CHECK(hit == stops[i - 1] || hit == stops[i]);
        }
      }
    }
  }
  std::cout << "Real nested reflow and 20 script/scale cases passed\n";
  TextClient client(*system, 200, "one\ntwo");
  struct LocalClipboard : Clipboard {
    std::optional<std::string> text;
    void write(std::string data) override { text = std::move(data); }
    std::optional<std::string> read() override { return text; }
  } clipboard;
  client.select({1, 5});
  client.copy(clipboard);
  CHECK(clipboard.text == "ne\nt");
  client.select({7, 7});
  client.paste(clipboard);
  CHECK(client.text() == "one\ntwone\nt" && client.selection() == (TextRange{11, 11}));
  CHECK(client.undo() && client.text() == "one\ntwo" && client.selection() == (TextRange{7, 7}));
  for (std::string grapheme : {"👩‍💻", "🇺🇸", "👍🏾", "é", "\r\n"}) {
    TextClient editor(*system, 300, "a" + grapheme);
    auto end = editor.text().size();
    editor.select({end, end});
    editor.backspace();
    CHECK(editor.text() == "a" && editor.undo() && editor.text() == "a" + grapheme);
  }
  client.select({1, 5});
  CHECK(client.selected_text() == "ne\nt");
  client.mark("に");
  client.mark("日本");
  CHECK(client.text() == "o日本wo" && client.composition() == (TextRange{1, 7}));
  client.cancel();
  CHECK(client.text() == "one\ntwo" && !client.undo());
  client.mark("に");
  client.commit("日本語");
  CHECK(!client.composition() && client.text() == "o日本語wo");
  CHECK(client.undo() && client.text() == "one\ntwo" && client.selection() == (TextRange{1, 5}));
  client.select({0, 7});
  client.commit("a🚀é");
  client.backspace();
  CHECK(client.text() == "a🚀");
  client.backspace();
  CHECK(client.text() == "a");
  CHECK(client.undo() && client.text() == "a🚀");
  auto empty = system->shape("", 120, true);
  CHECK(empty->stops().size() == 1 && empty->hit(5, 3) == 0 && empty->caret(0).h > 0);
  for (std::string value : {"Latin", "日本語", "🚀", "é", "שלום", "English العربية 42", "👩‍💻"}) {
    auto line = system->shape(value, 500, false);
    auto& stops = line->stops();
    CHECK(stops.front() == 0 && stops.back() == value.size());
    if (value == "🚀" || value == "é")
      CHECK(stops.size() == 2);
    for (size_t i = 1; i < stops.size(); ++i) {
      CHECK(stops[i] > stops[i - 1]);
      auto ranges = line->selection(stops[i - 1], stops[i]);
      CHECK(!ranges.empty());
      for (auto r : ranges) {
        CHECK(r.h > 0);
        auto hit = line->hit(r.x + r.w * .25f, r.y + r.h * .5f);
        CHECK(std::binary_search(stops.begin(), stops.end(), hit));
      }
      CHECK(line->caret(stops[i]).h > 0);
    }
  }
  auto line = system->shape("a🚀b", 100, false);
  CHECK(line->stops() == std::vector<size_t>({0, 1, 5, 6}));
  try {
    line->caret(2);
    return 1;
  } catch (const std::out_of_range&) {}
  try {
    system->shape("\xff", 100, true);
    return 1;
  } catch (const std::invalid_argument&) {}
  CHECK(system->shape("one two three four", 50, true)->bounds().h > line->bounds().h);
  std::cout << "DirectWrite UTF-8 stops, wrapping, selection and caret passed\n";
}
