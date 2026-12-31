#include <gpui/layout.h>
#include <gpui/frame.h>
#include <gpui/text.h>
#include <limits>
#include <unordered_set>
using namespace gpui;
namespace {
void check(bool condition) {
  if (!condition)
    throw std::runtime_error("composition contract");
}
template <class F>
void rejects(F fn) {
  try {
    fn();
  } catch (const std::exception&) {
    return;
  }
  throw std::runtime_error("expected rejection");
}
struct Engine : TextSystem {
  NoopTextSystem base;
  bool fail = false;
  unsigned revision = 0;
  bool rejectInsert = false;
  unsigned attempts = 0;
  std::unique_ptr<PreparedInsertion> prepare_insert(TextLayout&, size_t, const std::string&) override {
    ++attempts;
    if (rejectInsert)
      throw std::runtime_error("insertion preparation failed");
    return {};
  }
  uint64_t font_revision() const noexcept override { return revision; }
  std::unique_ptr<TextLayout> shape(const std::string& t, float w, bool wrap, float size, bool rtl) override {
    if (fail)
      throw std::runtime_error("shape failed");
    return base.shape(t, w, wrap, size, rtl);
  }
};
void styled_cache() {
  struct StyledEngine final : Engine {
    size_t measured = 0;
    std::unique_ptr<TextLayout> shape_styled(const ShapingRequest& request) override {
      ++measured;
      request.validate();
      return shape(request.text, request.width, request.wrap, request.size, request.rtl);
    }
  } system;
  LayoutCache cache(system);
  const std::string text = "x";
  constexpr unsigned count = 2048;
  std::unordered_set<size_t> hashes;
  std::vector<LayoutCache::Value> held;
  auto lookup = [&](unsigned color) {
    TextRun run{0, 1, 15};
    run.color = color;
    hashes.insert(detail::layout_hash({text, 200, false, 15, false, std::span(&run, 1)}));
    return cache.styled(text, 200, false, 15, false, {run});
  };
  for (unsigned i = 1; i <= count; ++i)
    held.push_back(lookup(i));
  // Catch the former single-bucket behavior without relying on wall-clock timings.
  check(hashes.size() >= count * 9 / 10 && system.measured == count);
  for (unsigned i = 1; i <= count; ++i)
    check(lookup(i) == held[i - 1]);
  check(system.measured == count);
  const std::string pair = "ab";
  auto hash = [&](const TextRun& run) {
    return detail::layout_hash({pair, 200, false, 15, false, std::span(&run, 1)});
  };
  TextRun base{0, 1, 15};
  auto changed = [&](auto change) {
    auto run = base;
    change(run);
    check(hash(run) != hash(base));
  };
  changed([](auto& r) {
    r.first = 1;
    r.last = 2;
  });
  changed([](auto& r) {
    r.size = 16;
  });
  changed([](auto& r) {
    r.weight = 600;
  });
  changed([](auto& r) {
    r.bold = true;
  });
  changed([](auto& r) {
    r.italic = true;
  });
  changed([](auto& r) {
    r.strike = true;
  });
  changed([](auto& r) {
    r.underline = true;
  });
  changed([](auto& r) {
    r.family = "Geist";
  });
  changed([](auto& r) {
    r.color = 0;
  });
  base.features = {{"liga", 0}};
  changed([](auto& r) {
    r.features.front().value = 1;
  });
  changed([](auto& r) {
    r.features.front().tag = "kern";
  });
  base.object = InlineMetrics{30, 20, 12};
  changed([](auto& r) {
    r.object->width += 1;
  });
  changed([](auto& r) {
    r.object->height += 1;
  });
  changed([](auto& r) {
    r.object->baseline += 1;
  });
  // Equal edge samples deliberately collide. Full key comparison must still separate the layouts.
  std::string a(512, 'a'), b = a;
  b[256] = 'b';
  check(detail::layout_hash({a, 200}) == detail::layout_hash({b, 200}));
  auto first = cache.shape(a, 200);
  auto second = cache.shape(b, 200);
  check(first != second && cache.shape(a, 200) == first && cache.shape(b, 200) == second);
}
void geometry() {
  Layout root;
  root.bounds = {4, 6, 100, 60};
  root.clipChildren = true;
  root.viewportHeight = 60.0f;
  root.scrollTop = 5;
  root.contentHeight = 70;
  int measured = 0;
  auto& child = root.children.emplace_back();
  child.bounds = {3, 9, 60, 20};
  child.ascent = 12;
  child.measure = [&](float) {
    ++measured;
    return Metrics{5, 4};
  };
  child.element = Element{1, {}, "parent"};
  auto& sub = child.children.emplace_back();
  sub.element = Element{2, {}, "child"};
  sub.bounds = {5, 4, 26, 11};
  bool notified = false;
  child.childrenPrepainted = [&](auto boxes) {
    notified = boxes.size() == 1 && boxes[0] == Rect{12, 14, 26, 11};
  };
  auto scene = root.compose_bounds(120, 80);
  check(measured == 0 && notified && child.ascent == 12 && scene.nodes[0].bounds == Rect{7, 10, 60, 20});
  check(scene.nodes[1].parent == 1 && scene.hit(14, 15) == 2 && scene.nodes[1].clip == Rect{4, 6, 100, 60});
  rejects([&] {
    root.compose_bounds(-1, 80);
  });
  sub.bounds.w = std::numeric_limits<float>::quiet_NaN();
  rejects([&] {
    root.compose_bounds(120, 80);
  });
  Layout native;
  native.element = Element{3, {}, "native"};
  native.style.height = 12;
  auto ordinary = native.compose(70, 30);
  native.compute(70);
  check(ordinary.nodes[0].bounds == std::move(native).compose_bounds(70, 30).nodes[0].bounds);
}
void focus() {
  auto make = []() {
    Scene s;
    s.add({1, {0, 0, 10, 10}, "one"});
    s.add({2, {0, 12, 10, 10}, "two"});
    return s;
  };
  Window a, b;
  auto s = make();
  s.focus_on_commit(1);
  a.commit(std::move(s));
  check(a.focus == 1 && !a.scene.focusIntent);
  auto stale = a.handle(1);
  b.commit(make());
  s = make();
  s.focus_on_commit(stale);
  b.commit(std::move(s));
  check(!b.focus);
  s = make();
  s.nodes[1].ariaDisabled = true;
  s.focus_on_commit(2);
  a.commit(std::move(s));
  check(a.focus == 1);
  s = make();
  s.nodes[1].visible = false;
  s.focus_on_commit(2);
  a.commit(std::move(s));
  check(a.focus == 1);
  a.commit({});
  s = make();
  s.focus_on_commit(stale);
  a.commit(std::move(s));
  check(!a.focus);
  s = make();
  s.focus_on_commit(2);
  a.commit(std::move(s));
  check(a.focus == 2);
  s = make();
  s.clear_focus_on_commit();
  a.commit(std::move(s));
  check(!a.focus);
}
void editing() {
  Engine sys;
  TextClient c(sys, 100, "a");
  c.select({1, 1});
  c.begin_edit_group();
  c.commit("b");
  c.commit("c");
  c.end_edit_group();
  check(c.undo() && c.text() == "a" && !c.can_undo() && c.can_redo());
  sys.fail = true;
  rejects([&] {
    c.commit("d");
  });
  rejects([&] {
    c.redo();
  });
  check(c.text() == "a" && c.can_redo() && c.selection().first == 1);
  sys.fail = false;
  c.mark("x");
  const auto marked = c.composition();
  sys.fail = true;
  rejects([&] {
    c.mark("xy");
  });
  rejects([&] {
    c.cancel();
  });
  check(c.text() == "ax" && c.composition() == marked);
  sys.fail = false;
  c.cancel();
  check(c.redo() && c.text() == "abc");
  c.mark("q");
  c.mark("qr");
  c.unmark();
  check(c.undo() && c.text() == "abc");
  c.commit("!");
  check(!c.can_redo());
  c.reset("text");
  check(!c.can_undo() && !c.can_redo());
  c.editable(TextRange{1, 3});
  rejects([&] {
    c.commit("!");
  });
  c.select({1, 1});
  rejects([&] {
    c.commit("\xff");
  });
  check(c.text() == "text" && !c.can_undo());
  const std::string initial(4096, 'a');
  TextClient document(sys, 200, initial);
  document.select({initial.size(), initial.size()});
  document.begin_edit_group();
  for (auto suffix : {"", "b"}) {
    const auto before = initial + suffix;
    sys.rejectInsert = true;
    rejects([&] {
      document.commit("x");
    });
    check(document.text() == before && document.selection().first == before.size());
    sys.rejectInsert = false;
    document.commit("b");
  }
  check(sys.attempts == 4 && document.text() == initial + "bb");
  check(document.undo() && document.text() == initial && !document.can_undo());
  c.reset("x");
  c.select({1, 1});
  c.begin_edit_group();
  c.commit("y");
  c.replace_utf16({0, 1}, "z", false);
  check(c.text() == "zy" && c.undo() && c.text() == "xy");
  check(c.undo() && c.text() == "x");
  LayoutCache cache(sys, 1);
  auto old = cache.layout_line("abc");
  check(cache.layout_line("abc") == old);
  ++sys.revision;
  check(cache.layout_line("abc") != old);
  std::string t = "a\xc3\xa9";
  std::vector<TextRun> runs{{0, 2}};
  rejects([&] {
    ShapingRequest{t, 50, true, 12, false, runs}.validate();
  });
  runs = {{0, 3}, {1, 3}};
  rejects([&] {
    ShapingRequest{t, 50, true, 12, false, runs}.validate();
  });
}
}  // namespace
int main() {
  geometry();
  focus();
  editing();
  styled_cache();
}
