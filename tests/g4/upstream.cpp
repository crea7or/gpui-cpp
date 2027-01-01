#include "../../src/core/caught.h"
#include <gpui/clipboard.h>
#include <gpui/image_request.h>
#include <gpui/shortcut_scope.h>
#include <gpui/styled_reflection.h>
#include <gpui/testing.h>
#include <gpui/text_geometry.h>
#include <gpui/windows_application.h>
#include <gpui/windows_graphics.h>
#include <gpui/windows_input.h>

#include <array>
#include <limits>

#include "suite.h"

namespace g4 {
namespace {
struct Pad : TestView {
  int clicks = 0, enters = 0, exits = 0;
  std::string keys, text;
  std::function<void()> keyDown;
  Scene render(float w, float h, Id) override {
    Scene s;
    Element item{1, {0, 0, w, h}, "button", Role::button, 0x123456};
    item.hover(0xabcdef).on_click([this](const Event&) {
      ++clicks;
    });
    s.add(std::move(item));
    return s;
  }
  void changed(WindowChange c) override {
    enters += c == WindowChange::hover;
    exits += c == WindowChange::leave;
  }
  void event(const Event& e, Id id) override {
    TestView::event(e, id);
    if (e.kind == Kind::key_down) {
      keys += 'D';
      if (keyDown)
        keyDown();
    }
    if (e.kind == Kind::key_up)
      keys += 'U';
    if (e.kind == Kind::input)
      text += e.text;
  }
};
struct Visual {
  TestAppContext app = TestAppContext::single();
  std::shared_ptr<Pad> pad = std::make_shared<Pad>();
  std::shared_ptr<TestWindow> w = app.open_window({120, 80}, pad);
  bool hot() {
    w->simulate_scheduled_frame();
    return w->rendered_scene().nodes.at(0).color == 0xabcdef;
  }
};
struct SharedClock {
  std::shared_ptr<TestScheduler> clock = std::make_shared<TestScheduler>();
  TestAppContext a = TestAppBuilder{}.with_scheduler(clock).build();
  TestAppContext b = TestAppBuilder{}.with_scheduler(clock).build();
};
}  // namespace
PORT(1051) {
  Visual v;
  int tasks = 0;
  v.app.executor().post([&] {
    ++tasks;
  });
  v.app.run_until_parked();
  REQUIRE(tasks == 1 && v.w->frame_scheduled() && !v.w->draw_count());
}
PORT(1052) {
  Visual v;
  REQUIRE(v.w->window_bounds().bounds == Rect{0, 0, 120, 80});
  REQUIRE(v.w->frame_scheduled() && !v.w->draw_count());
  REQUIRE(v.w->simulate_scheduled_frame() && !v.w->frame_scheduled());
}
PORT(1053) {
  SharedClock clock;
  auto one = clock.a.add_empty_window(), two = clock.a.add_empty_window(), sibling = clock.b.add_empty_window();
  REQUIRE(one->simulate_scheduled_frame() && !two->draw_count());
  REQUIRE(clock.a.run_frame() == 1 && two->draw_count() == 1 && !sibling->draw_count());
  REQUIRE(clock.b.run_frame() == 1 && sibling->draw_count() == 1);
}
PORT(1054) {
  Visual v;
  std::string order;
  v.app.executor().post([&] {
    order += 'a';
  });
  v.w->on_next_frame([&] {
    order += 'b';
    v.app.executor().post([&] {
      order += 'c';
    });
  });
  v.app.run_until_parked_with_frame();
  REQUIRE(order == "abc" && v.w->draw_count() == 1);
}
PORT(1055) {
  Visual v;
  bool ran = false;
  v.app.update([&](App&) {
    v.app.executor().post([&] {
      ran = true;
    });
  });
  REQUIRE(!ran);
  v.app.tick();
  REQUIRE(ran && !v.w->draw_count());
}
PORT(1057) {
  Visual v;
  v.app.run_frame();
  bool ran = false;
  v.app.executor().post([&] {
    ran = true;
  });
  REQUIRE(v.w->force_frame() && !ran && v.w->draw_count() == 2);
  v.app.tick();
  REQUIRE(ran);
}
PORT(1058) {
  Visual v;
  v.app.run_frame();
  v.w->simulate_resize({99, 43});
  REQUIRE(v.app.run_frame() == 1);
  REQUIRE(v.w->rendered_scene().nodes.at(0).bounds == Rect{0, 0, 99, 43});
}
PORT(1059) {
  Visual v;
  v.app.run_frame();
  v.w->simulate_resize({300, 100});
  v.w->simulate_click({250, 90});
  REQUIRE(v.pad->clicks == 1);
}
PORT(1060) {
  Visual v;
  REQUIRE(v.w->simulate_close());
  reject<std::logic_error>([&] {
    v.w->simulate_click({1, 2});
  });
  REQUIRE(v.pad->clicks == 0);
}
PORT(1061) {
  Visual v;
  v.w->simulate_close();
  reject<std::logic_error>([&] {
    v.w->deactivate_window();
  });
}
PORT(1062) {
  Visual v;
  try {
    v.app.simulate_keystrokes(*v.w, "a ctrl-BadKey b");
  } catch (const std::invalid_argument&) {
    const auto& e = gpui::detail::caught<std::invalid_argument>();
    REQUIRE(std::string_view(e.what()).find("ctrl-BadKey") != std::string_view::npos);
    REQUIRE(v.pad->keys == "DU");
    return;
  }
  fail("accepted invalid key");
}
PORT(1063) {
  Visual v;
  v.w->simulate_mouse_move({1, 1});
  v.w->simulate_mouse_move({2, 1});
  REQUIRE(v.w->is_hovered() && v.pad->enters == 1);
  v.w->simulate_mouse_exit();
  REQUIRE(!v.w->is_hovered() && v.pad->exits == 1);
}
PORT(1064) {
  auto a = TestAppContext::single();
  auto w = a.add_empty_window();
  a.run_until_parked_with_frame();
  auto start = w->draw_count();
  w->simulate_mouse_move({10, 10});
  a.run_frame();
  REQUIRE(w->draw_count() == start + 1);
  w->simulate_mouse_move({20, 20});
  a.run_frame();
  REQUIRE(w->draw_count() == start + 1 && w->mouse_position() == Point{20, 20});
}
PORT(1065) {
  Visual v;
  v.app.simulate_keystrokes(*v.w, "a b c");
  REQUIRE(v.pad->keys == "DUDUDU");
}
PORT(1066) {
  Visual v;
  v.pad->keyDown = [&] {
    v.w->simulate_close();
  };
  v.app.simulate_keystrokes(*v.w, "a b");
  REQUIRE(!v.w->is_open() && v.pad->keys == "D");
}
PORT(1067) {
  Visual v;
  v.w->simulate_mouse_move({5, 8});
  v.w->simulate_modifiers_change(Modifiers::shift());
  v.w->simulate_active_status_change(true);
  v.w->force_frame();
  REQUIRE(v.w->mouse_position() == Point{5, 8} && v.w->modifiers().shifted);
}
PORT(1068) {
  Visual v;
  v.w->simulate_capslock(true);
  v.w->simulate_active_status_change(true);
  v.w->deactivate_window();
  v.w->simulate_active_status_change(true);
  REQUIRE(v.w->capslock());
}
PORT(1069) {
  Visual v;
  REQUIRE(!v.w->platform_window().is_active());
  v.w->simulate_active_status_change(true);
  REQUIRE(v.w->platform_window().is_active());
  v.w->deactivate_window();
  REQUIRE(!v.w->platform_window().is_active());
}
PORT(1070) {
  Visual v;
  for (auto state : {WindowBounds{{12, 34, 90, 60}},
                     WindowBounds{{12, 34, 90, 60}, true},
                     WindowBounds{{12, 34, 90, 60}, false, true}}) {
    v.w->set_window_bounds(state);
    REQUIRE(v.w->window_bounds().bounds == state.bounds && v.w->is_fullscreen() == state.fullscreen &&
            v.w->is_maximized() == state.maximized);
  }
}
PORT(1071) {
  Visual v;
  REQUIRE(!v.w->window_menu_position() && !v.w->window_move_count());
  v.w->start_window_move();
  v.w->show_window_menu({21, 7});
  v.w->simulate_visibility_change(false);
  REQUIRE(v.w->window_move_count() == 1 && v.w->minimize_count() == 1 && v.w->window_menu_position() == Point{21, 7});
}
PORT(1073) {
  Visual v;
  REQUIRE(!v.hot() && !v.w->is_hovered());
  REQUIRE(v.w->force_frame() && !v.hot());
}
PORT(1074) {
  Visual v;
  v.w->simulate_mouse_move({10, 10});
  REQUIRE(v.hot());
  v.w->simulate_mouse_exit();
  REQUIRE(!v.hot() && v.w->force_frame() && !v.hot());
}
PORT(1075) {
  Visual v;
  v.w->simulate_mouse_move({10, 10});
  v.w->simulate_file_drag({10, 10}, {"sample.txt"});
  v.w->dispatch_event({Kind::file_drop_exit});
  REQUIRE(!v.hot() && !v.w->is_hovered() && v.pad->exits == 1);
}
PORT(1076) {
  Visual v;
  v.w->simulate_mouse_move({10, 10});
  REQUIRE(v.hot() && v.w->mouse_position() == Point{10, 10});
}
PORT(1077) {
  Visual v;
  v.w->simulate_mouse_move({10, 10});
  REQUIRE(v.hot());
  v.w->simulate_mouse_exit();
  REQUIRE(v.w->frame_scheduled() && !v.hot() && !v.w->frame_scheduled());
}
PORT(1084) {
  Visual v;
  auto& p = v.app.platform();
  REQUIRE(!p.read_credentials("server"));
  REQUIRE(p.write_credentials("server", "alice", {0, 1, 255}));
  REQUIRE(p.read_credentials("server")->second == std::vector<unsigned char>{0, 1, 255});
  REQUIRE(p.write_credentials("server", "bob", {3}));
  REQUIRE(p.read_credentials("server")->first == "bob");
  REQUIRE(p.delete_credentials("server") && !p.read_credentials("server"));
}
PORT(1085) {
  Visual v;
  auto& p = v.app.platform();
  REQUIRE(!p.revealed_path() && !p.app_path() && !p.path_for_auxiliary_executable("helper"));
  p.reveal_path("first");
  p.open_path("second");
  REQUIRE(p.revealed_path() == "first" && p.opened_path() == "second");
}
PORT(1087) {
  Visual v;
  REQUIRE(v.app.update([&](App&) {
    return v.app.from_window(0) == v.w && v.app.platform().window(0) == v.w;
  }));
}
PORT(1088) {
  Visual v;
  v.w->simulate_close();
  try {
    (void)v.app.from_window(0);
  } catch (const std::logic_error&) {
    const auto& e = gpui::detail::caught<std::logic_error>();
    REQUIRE(std::string_view(e.what()).find(std::to_string(v.w->window_id())) != std::string_view::npos);
    return;
  }
  fail("closed window lookup");
}
PORT(1089) {
  Visual v;
  v.w->simulate_active_status_change(true);
  REQUIRE(v.w->simulate_close() && !v.w->is_active() && !v.app.platform().window(0));
  REQUIRE(v.app.open_windows().empty());
}
PORT(1093) {
  Visual v;
  auto model = v.app.update([](App& a) {
    return Entity<int>(a, 1);
  });
  auto emit = v.app.update([](App& a) {
    return Events<int>(a);
  });
  auto stream = v.app.events(model, emit);
  v.app.update([&](App& a) {
    emit.emit(a, 7);
    emit.emit(a, 11);
  });
  model = {};
  REQUIRE(stream.try_next() == 7 && stream.try_next() == 11 && stream.ended());
}
PORT(1096) {
  SharedClock c;
  REQUIRE(c.a.executor().id != c.b.executor().id);
  bool ran = false;
  c.a.executor().post([&] {
    ran = true;
  });
  c.b.tick();
  REQUIRE(!ran);
  c.a.tick();
  REQUIRE(ran);
}
PORT(1097) {
  Visual v;
  REQUIRE(v.app.text_system() && v.app.text_system() == v.app.application_handle().text_system());
}
PORT(1106) {
  Visual v;
  v.w->force_frame();
  v.w->simulate_close();
  reject<std::logic_error>([&] {
    v.w->simulate_click({3, 2});
  });
  reject<std::logic_error>([&] {
    (void)v.w->capture_screenshot();
  });
}
PORT(1119) {
  auto seq = ImageSequence::from_rgba_frames({{0, 1, {}}, {1, 0, {}}, {1, 1, {1, 2, 3, 255}}});
  REQUIRE(seq.frame_count() == 1 && seq.image()->bgra[0] == 3);
}
PORT(1120) {
  auto seq = ImageSequence::from_rgba_frames({{0, 1, {}}, {1, 0, {}}});
  REQUIRE(!seq.frame_count() && !seq.image());
}
PORT(1122) {
  for (auto value : {0x3b82f6ffu, 0x000001ffu, 0xf5f5f5ffu, 0x12345678u})
    REQUIRE(Hsla::from_rgb(Rgba::unpack(value)).to_rgb().packed() == value);
}
PORT(1123) {
  REQUIRE(Rgba{1.5f, -.5f, 0.f, 1.f}.packed() == 0xff0000ffu);
  REQUIRE(Rgba{0, 1, 2, -1}.packed() == 0x00ffff00u);
}
PORT(1124) {
  for (unsigned a = 1; a <= 255; ++a) {
    auto c = static_cast<unsigned char>(a);
    auto img = BgraImage::from_premultiplied_bgra(1, 1, {c, c, c, c});
    REQUIRE(img.as_bytes()[0] == 255 && img.as_bytes()[1] == 255 && img.as_bytes()[2] == 255 && img.as_bytes()[3] == c);
  }
}
}  // namespace g4

#include <gpui/touch.h>
namespace g4 {
namespace {
Event activationKey(Kind kind, unsigned code = 32, bool repeat = false) {
  Event e{kind};
  e.code = code;
  e.repeat = repeat;
  return e;
}
}  // namespace
PORT(1131) {
  KeyboardActivation a;
  a.feed(activationKey(Kind::key_down), 1);
  a.focus_changed();
  a.feed(activationKey(Kind::key_down, 32, true), 2);
  REQUIRE(!a.feed(activationKey(Kind::key_up), 2));
}
PORT(1132) {
  KeyboardActivation a;
  a.feed(activationKey(Kind::key_down), 1);
  for (int i = 0; i < 2; ++i)
    REQUIRE(!a.feed(activationKey(Kind::key_down, 32, true), 1));
  REQUIRE(a.feed(activationKey(Kind::key_up), 1));
  REQUIRE(!a.feed(activationKey(Kind::key_up), 1));
}
PORT(1133) {
  for (unsigned other : {65u, 66u}) {
    KeyboardActivation a;
    a.feed(activationKey(Kind::key_down, other), 1);
    a.feed(activationKey(Kind::key_down, 13), 1);
    a.feed(activationKey(Kind::key_down, other, true), 1);
    REQUIRE(!a.feed(activationKey(Kind::key_up, 13), 1));
  }
  KeyboardActivation b;
  b.feed(activationKey(Kind::key_down, 13), 1);
  b.feed(activationKey(Kind::key_down, 32, true), 1);
  REQUIRE(b.feed(activationKey(Kind::key_up, 32), 1));
}
PORT(1140) {
  SharedClock c;
  auto s = c.a.executor();
  bool current = false;
  s.post(
      [&] {
        current = s.foreground() && !c.b.executor().foreground();
      },
      Tick{5});
  c.clock->elapse(Tick{5});
  c.a.tick();
  REQUIRE(current && !s.foreground());
}
PORT(1141) {
  auto quarter = radians(1.5707963267948966f);
  REQUIRE(degrees(90) == quarter && gradians(100) == quarter && turns(.25f) == quarter);
  REQUIRE(degrees(-90) == -quarter && gradians(-100) == -quarter && turns(-.25f) == -quarter);
  REQUIRE(turns(2.5f) == radians(2.5f * 6.283185307179586f));
}
namespace {
auto panEvent(TouchRecognizer& t, Kind kind, float x, float y, int ms) {
  return t.feed({kind, x, y, {}, Pointer::touch, 1}, Tick{ms}, {});
}
}  // namespace
PORT(1142) {
  TouchRecognizer t;
  panEvent(t, Kind::down, 0, 0, 0);
  auto first = panEvent(t, Kind::move, 0, 14, 10);
  REQUIRE(first && first->phase == GesturePhase::begin && first->delta == Point{0, 6});
  auto next = panEvent(t, Kind::move, 0, 16, 20);
  REQUIRE(next && next->delta == Point{0, 2});
}
PORT(1143) {
  TouchRecognizer t;
  panEvent(t, Kind::down, 0, 0, 0);
  auto first = panEvent(t, Kind::move, 6, 6, 10);
  REQUIRE(first && first->type == TouchRecognizer::Type::pan && first->delta == Point{});
}
PORT(1144) {
  TouchRecognizer t;
  panEvent(t, Kind::down, 0, 0, 0);
  panEvent(t, Kind::move, 0, 60, 10);
  panEvent(t, Kind::up, 0, 60, 15);
  auto caught = panEvent(t, Kind::down, 0, 50, 20);
  REQUIRE(caught && caught->phase == GesturePhase::begin);
  auto first = panEvent(t, Kind::move, 0, 51, 21);
  REQUIRE(first && first->delta == Point{0, 1});
}
PORT(1145) {
  for (auto key : {"Editor.main", "Editor > Pane", "extension=c++", "!Editor", "= visible"})
    reject<std::invalid_argument>([&] {
      (void)KeyContext::parse(key);
    });
}
PORT(1149) {
  Visual v;
  auto other = v.app.add_empty_window();
  REQUIRE(v.app.open_windows().size() == 2);
  REQUIRE(v.w->simulate_close() && v.app.open_windows().size() == 1 && v.app.open_windows().front() == other);
  REQUIRE(other->simulate_close() && v.app.open_windows().empty());
}
PORT(1150) {
  REQUIRE(Keystroke::parse("-").as_keystroke() == Stroke{189});
  REQUIRE(Keystroke::parse("ctrl--").as_keystroke() == Stroke{189, true});
  REQUIRE(Keystroke::parse("ctrl-shift--").as_keystroke() == Stroke{189, true, true});
}
PORT(1151) {
  for (auto key : {"a-", "ctrl-k-", "ctrl-k--", "enter-"})
    reject<std::invalid_argument>([&] {
      (void)Keystroke::parse(key);
    });
}
PORT(1153) {
  Visual v;
  auto first = v.w->window_id();
  auto w = v.app.add_empty_window();
  REQUIRE(w->window_id() != first);
  v.w->simulate_close();
  v.app.run_frame();
  REQUIRE(v.app.open_windows().size() == 1 && v.app.open_windows()[0] == w);
}
namespace {
void badImage(float value, bool bounds) {
  for (auto mode : {ObjectFit::fill, ObjectFit::contain, ObjectFit::cover, ObjectFit::scale_down, ObjectFit::none}) {
    for (bool horizontal : {true, false}) {
      Rect box{4, 8, 100, 100};
      Size image{200, 100};
      if (bounds)
        (horizontal ? box.w : box.h) = value;
      else
        (horizontal ? image.width : image.height) = value;
      REQUIRE(object_fit_bounds(mode, box, image) == Rect{4, 8, 0, 0});
    }
  }
}
}  // namespace
PORT(1165) {
  badImage(0, false);
}
PORT(1166) {
  badImage(0, true);
}
PART(1167) {
  badImage(-32, false);
}
PORT(1168) {
  for (float x : {INFINITY, -INFINITY, std::numeric_limits<float>::quiet_NaN()}) {
    badImage(x, true);
    badImage(x, false);
  }
}
PORT(1169) {
  badImage(-.5f, true);
  badImage(-.5f, false);
}
PORT(1170) {
  Rect box{4, 8, 100, 100};
  REQUIRE(object_fit_bounds(ObjectFit::contain, box, {200, 100}) == Rect{4, 33, 100, 50});
  REQUIRE(object_fit_bounds(ObjectFit::cover, box, {200, 100}) == Rect{-46, 8, 200, 100});
  REQUIRE(object_fit_bounds(ObjectFit::none, box, {10, 20}) == Rect{4, 8, 10, 20});
  REQUIRE(object_fit_bounds(ObjectFit::scale_down, box, {10, 20}) == Rect{49, 48, 10, 20});
  REQUIRE(object_fit_bounds(ObjectFit::fill, box, {150, 20}) == box);
}
PORT(1171) {
  Visual v;
  auto source = v.app.update([](App& a) {
    return Entity<int>(a, 1);
  });
  auto stream = v.app.notifications(source);
  v.app.update([&](App& a) {
    source.write(a, 2);
  });
  REQUIRE(v.app.next_notification(stream, Tick{}) && !stream.try_next());
}
PORT(1172) {
  Visual v;
  auto source = v.app.update([](App& a) {
    return Entity<int>(a, 1);
  });
  auto stream = v.app.notifications(source);
  v.app.executor().post(
      [&] {
        v.app.executor().post([&] {
          v.app.update([&](App& a) {
            source.write(a, 2);
          });
        });
      },
      Tick{9});
  REQUIRE(v.app.next_notification(stream, Tick{9}));
}
PORT(1173) {
  Visual v;
  auto source = v.app.update([](App& a) {
    return Entity<int>(a, 1);
  });
  v.app.executor().post(
      [&] {
        v.app.update([&](App& a) {
          source.write(a, 2);
        });
      },
      Tick{7});
  REQUIRE(!v.app.wait_for(
      source,
      [](int x) {
        return x == 2;
      },
      Tick{6}));
  REQUIRE(v.app.wait_for(
      source,
      [](int x) {
        return x == 2;
      },
      Tick{1}));
}
PART(1179) {
  TestSession t;
  TestView view;
  auto item = button();
  item.hover(0xabcdef);
  view.scene.add(item);
  t.draw(view);
  t.input(view, {Kind::move, 5, 5});
  for (float x : {0.f, 50.f, 0.f}) {
    view.scene.nodes.at(0).bounds.x = x;
    t.draw(view);
    REQUIRE(t.renderer.last.nodes.at(0).color == (x == 0 ? 0xabcdef : item.color));
  }
}
PORT(1181) {
  for (auto kind : {Kind::key_down, Kind::leave}) {
    Visual v;
    v.w->simulate_mouse_move({10, 10});
    REQUIRE(v.hot());
    v.w->dispatch_event(activationKey(kind, 65));
    REQUIRE(!v.hot());
    v.w->simulate_mouse_move({10, 10});
    REQUIRE(v.hot());
  }
}
PORT(1184) {
  Visual v;
  v.w->simulate_mouse_move({1, 1});
  REQUIRE(v.hot() && !v.w->frame_scheduled());
  REQUIRE(v.app.run_frame() == 0);
}
PORT(1190) {
  SharedClock c;
  auto w = c.a.add_empty_window();
  REQUIRE(!w->is_active() && c.a.run_frame() == 1 && c.clock->now == Tick{});
  w->simulate_frame_request();
  REQUIRE(c.a.run_frame() == 1 && c.clock->now == Tick{});
}
PORT(1199) {
  HeadlessWindows windows;
  auto w = windows.open(42);
  auto root = w.root();
  w.read([&](int value, const Window&) {
    REQUIRE(value == 42);
  });
  REQUIRE(root.id() == w.root().id());
}
PORT(1200) {
  HeadlessWindows windows;
  auto w = windows.open(42);
  w.update([&](int&, Window&, App&) {
    reject<std::logic_error>([&] {
      (void)w.root();
    });
  });
}
PORT(1201) {
  HeadlessWindows windows;
  auto w = windows.open(42);
  REQUIRE(windows.close(w));
  reject<std::logic_error>([&] {
    (void)w.root();
  });
}
PORT(1202) {
  HeadlessWindows windows;
  auto w = windows.open(42);
  auto id = w.window_id();
  auto next = windows.replace_root_view(w, std::string("new"));
  REQUIRE(!w.valid() && next.valid() && next.window_id() == id);
  next.read([](const std::string& s, const Window&) {
    REQUIRE(s == "new");
  });
  reject<std::logic_error>([&] {
    (void)w.root();
  });
}
PORT(1204) {
  Visual v;
  v.w->simulate_visual_viewport_change({4, 5, 6, 7}, {0, 0, 0, 20});
  REQUIRE(v.app.run_frame() == 1);
  REQUIRE(v.w->rendered_scene().nodes.at(0).bounds == Rect{4, 5, 110, 55});
}
PORT(1205) {
  Visual v;
  v.app.simulate_keystrokes(*v.w, "  a  \tb\n");
  v.app.simulate_input(*v.w, "ctrl-x   a");
  REQUIRE(v.pad->keys == "DUDU" && v.pad->text == "ctrl-x   a");
}
PORT(1209) {
  SharedClock c;
  bool called = false;
  auto client = c.clock->session();
  client.post([&] {
    called = client.foreground();
  });
  c.a.tick();
  REQUIRE(!called);
  c.clock->drain(client);
  REQUIRE(called);
}
PORT(1210) {
  auto broken = TestAppBuilder{}
                    .with_renderer_factory([]() -> std::unique_ptr<Renderer> {
                      throw std::runtime_error("renderer unavailable");
                    })
                    .build();
  reject<std::runtime_error>([&] {
    broken.add_empty_window();
  });
  REQUIRE(broken.open_windows().empty());
  Visual working;
  REQUIRE(working.w->force_frame());
}
PORT(1211) {
  std::weak_ptr<int> held;
  {
    Visual v;
    auto token = std::make_shared<int>(1);
    held = token;
    v.app.executor().post([token] {}, Tick{90});
  }
  REQUIRE(held.expired());
}
PORT(1212) {
  auto clock = std::make_shared<TestScheduler>();
  auto client = clock->session();
  bool called = false;
  { auto context = TestAppBuilder{}.with_scheduler(clock).build(); }
  client.post([&] {
    called = true;
  });
  clock->drain(client);
  REQUIRE(called);
}
PORT(1213) {
  auto clock = std::make_shared<TestScheduler>();
  auto first = TestAppBuilder{}.with_scheduler(clock).build();
  int work = 0;
  first.executor().post([&] {
    ++work;
  });
  {
    auto second = TestAppBuilder{}.with_scheduler(clock).build();
    second.executor().post([&] {
      work += 10;
    });
  }
  clock->run();
  REQUIRE(work == 1);
}
}  // namespace g4

namespace g4 {
PORT(1225) {
  auto page = wheel_scroll_delta(false, 1, UINT32_MAX);
  REQUIRE(page.unit == ScrollDelta::Unit::pages && page.delta == Point{0, 1});
}
PORT(1226) {
  const std::array<unsigned char, 4> buf{65, 0, 66, 0};
  for (long n : {-1L, -2L, 1L, 3L, 5L, 6L})
    REQUIRE(!ime_composition_text(buf, n));
  REQUIRE(ime_composition_text(buf, 0) == u"");
}
PORT(1227) {
  const std::array<unsigned char, 6> buf{65, 0, 66, 0, 67, 0};
  REQUIRE(ime_composition_text(buf, 4) == u"AB");
  REQUIRE(ime_composition_text(buf, 6) == u"ABC");
}
PORT(1228) {
  alignas(2) std::array<unsigned char, 7> buf{0, 0x41, 0, 0x34, 0x12, 0xde, 0x56};
  REQUIRE(ime_composition_text(std::span(buf).subspan(1), 6) == u"A\u1234\u56de");
}
PORT(1229) {
  REQUIRE(wheel_scroll_delta(false, -1, UINT32_MAX).pixel_delta(16, {320, 640}) == Point{0, -640});
  REQUIRE(wheel_scroll_delta(true, 1, UINT32_MAX).pixel_delta(16, {320, 640}) == Point{320, 0});
}
PORT(1230) {
  auto line = wheel_scroll_delta(false, .5f, 3);
  REQUIRE(line.unit == ScrollDelta::Unit::lines && line.delta == Point{0, 1.5f});
  REQUIRE(line.pixel_delta(20, {120, 400}) == Point{0, 30});
  REQUIRE(wheel_scroll_delta(true, -.5f, UINT32_MAX).pixel_delta(20, {120, 400}) == Point{-60, 0});
  REQUIRE(wheel_scroll_delta(true, -1, 0).delta == Point{});
}
namespace {
Bitmap solidTile(unsigned width, unsigned height, unsigned char value = 255) {
  return std::make_shared<Image>(width, height, std::vector<unsigned char>(size_t(width) * height * 4, value));
}
Scene square(float x = 0, float y = 0) {
  Scene scene;
  scene.add({1, {x, y, 4, 4}, "", Role::label, 0xff0000, 0});
  return scene;
}
}  // namespace
PORT(1239) {
  SpriteAtlas atlas(16);
  auto wide = atlas.insert("wide", TextureKind::color, [] {
    return solidTile(33, 5);
  });
  REQUIRE(atlas.valid(wide) && wide.width == 33 && wide.height == 5);
  REQUIRE(atlas.texture_bytes(wide) == 33 * 5 * 4);
  REQUIRE(atlas.extract(wide)->bgra == solidTile(33, 5)->bgra);
}
PORT(1240) {
  D3D11Session device(Mode::warp);
  auto first = device.create_renderer(12, 8);
  auto expected = first->render_to_image(square(), 1);
  {
    auto second = device.create_renderer(16, 10);
    REQUIRE(second->render_to_image(square(4), 1).size() == 16 * 10 * 4);
  }
  REQUIRE(first->render_to_image(square(), 1) == expected);
}
PART(1242) {
  D3D11HeadlessRenderer r(Mode::warp);
  auto a = r.render_scene_to_image(square(), 12, 8);
  auto b = r.render_scene_to_image(square(4), 12, 8);
  REQUIRE(a.size() == b.size() && a.as_bytes()[2] == 255 && b.as_bytes()[2] == 0);
  REQUIRE(b.as_bytes()[18] == 255);
}
PORT(1245) {
  TestScheduler clock;
  auto worker = clock.session();
  worker.post([] {});
  worker.post([] {}, Tick{1});
  REQUIRE(clock.pending_task_counts().at(worker.id) == 2);
  clock.drain(worker);
  REQUIRE(clock.pending_task_counts().at(worker.id) == 1);
  clock.release(worker);
  REQUIRE(!worker.valid() && clock.pending_task_counts().empty());
}
PORT(1250) {
  TestScheduler clock;
  auto worker = clock.session();
  clock.run();
  REQUIRE(worker.valid() && !worker.remaining());
  int n = 0;
  worker.post([&] {
    ++n;
  });
  clock.run();
  REQUIRE(worker.valid() && n == 1);
}
PORT(1252) {
  TestScheduler clock;
  auto worker = clock.session();
  worker.post([] {
    throw std::logic_error("expected");
  });
  reject<std::logic_error>([&] {
    clock.tick();
  });
  REQUIRE(!worker.foreground() && !worker.remaining() && !clock.inJob);
}
PORT(1259) {
  TestScheduler clock;
  auto s = clock.session();
  bool ran = false;
  s.post([&] {
    ran = true;
  });
  clock.release(s);
  clock.run();
  REQUIRE(!ran && !s.valid() && !clock.has_pending_tasks());
}
PORT(1294) {
  SharedClock c;
  auto x = c.a.executor(), y = c.b.executor();
  x.post([] {}, Tick{5});
  y.post([] {});
  REQUIRE(c.clock->pending_task_counts().size() == 2);
  c.b.tick();
  REQUIRE(!c.clock->pending_task_counts().contains(y.id));
  REQUIRE(c.clock->pending_task_counts().at(x.id) == 1);
  c.a.advance_clock(Tick{5});
  REQUIRE(c.clock->pending_task_counts().empty());
}
PORT(1320) {
  TestScheduler clock;
  auto f = clock.foreground();
  std::string order;
  f.post([&] {
    order += 'a';
    f.post([&] {
      order += 'c';
    });
  });
  f.post([&] {
    order += 'b';
  });
  clock.run();
  REQUIRE(order == "abc");
}
PORT(1323) {
  TestScheduler clock;
  auto s = clock.session();
  std::string order;
  for (auto n : {3, 1, 2, 1})
    s.post(
        [&, n] {
          order += char('0' + n);
        },
        Tick{n});
  clock.advance(Tick{1});
  REQUIRE(order == "11");
  clock.run_with_clock_advancement();
  REQUIRE(order == "1123" && clock.now == Tick{3});
}
PORT(1356) {
  TestScheduler clock;
  auto s = clock.session();
  clock.release(s);
  bool ran = false;
  reject<std::logic_error>([&] {
    s.post([&] {
      ran = true;
    });
  });
  REQUIRE(!clock.tick() && !ran);
}
PORT(1383) {
  Visual v;
  REQUIRE(v.app.run_frame() == 1);
  REQUIRE(v.w->rendered_scene().nodes.at(0).bounds == Rect{0, 0, 120, 80});
}
PORT(1384) {
  Visual v;
  v.w->set_window_bounds({{10, 22, 120, 60}});
  REQUIRE(v.w->window_bounds().bounds == Rect{10, 22, 120, 60});
  REQUIRE(v.app.run_frame() == 1 && v.w->rendered_scene().nodes.at(0).bounds == Rect{0, 0, 120, 60});
}
PORT(1388) {
  Visual v;
  for (int i = 1; i <= 15; ++i)
    v.w->simulate_resize({float(i * 20), float(i * 10)});
  REQUIRE(v.app.run_frame() == 1 && v.w->draw_count() == 1);
  REQUIRE(v.w->rendered_scene().nodes.at(0).bounds == Rect{0, 0, 300, 150});
}
PORT(1389) {
  Visual v;
  v.w->simulate_resize({0, 0});
  REQUIRE(!v.w->run_frame() && v.w->is_open());
  v.w->simulate_resize({20, 30});
  REQUIRE(v.w->simulate_scheduled_frame() && v.w->rendered_scene().nodes.at(0).bounds == Rect{0, 0, 20, 30});
}
PORT(1391) {
  Visual v;
  v.w->force_frame();
  v.w->set_window_bounds({{10, 12, 75, 62}});
  v.app.run_frame();
  REQUIRE(v.w->window_bounds().bounds == Rect{10, 12, 75, 62});
  REQUIRE(v.w->rendered_scene().nodes.at(0).bounds == Rect{0, 0, 75, 62});
}
PORT(1396) {
  Visual v;
  std::weak_ptr<Pad> weak = v.pad;
  v.pad.reset();
  v.w->simulate_visibility_change(false);
  REQUIRE(!weak.expired() && v.w->simulate_close() && weak.expired());
}
PORT(1399) {
  Visual v;
  v.w->simulate_resize({250, 120});
  v.w->simulate_close();
  auto other = v.app.open_window({55, 60}, std::make_shared<Pad>());
  REQUIRE(v.app.run_frame() == 1 && !v.w->draw_count());
  REQUIRE(other->rendered_scene().nodes.at(0).bounds == Rect{0, 0, 55, 60});
}
PORT(1400) {
  Visual v;
  auto other = v.app.add_empty_window();
  v.w->simulate_close();
  REQUIRE(other->is_open() && other->force_frame());
}
PORT(1401) {
  Visual v;
  bool ran = false;
  v.w->on_next_frame([&] {
    ran = true;
  });
  v.w->simulate_close();
  REQUIRE(v.app.run_frame() == 0 && !ran && !v.w->frame_scheduled());
}
PORT(1404) {
  Visual v;
  v.w->set_window_bounds({{40, 60, 80, 90}});
  v.w->simulate_resize({250, 180});
  REQUIRE(v.w->window_bounds().bounds == Rect{40, 60, 250, 180});
}
PORT(1409) {
  D3D11HeadlessRenderer r(Mode::warp);
  Scene scene = square();
  scene.add({2, {4, 0, 4, 4}, "", Role::label, 0x0000ff, 0});
  auto image = r.render_scene_to_image(scene, 8, 4);
  auto bytes = image.as_bytes();
  REQUIRE(bytes[0] == 0 && bytes[2] == 255 && bytes[16] == 255 && bytes[18] == 0);
}
PORT(1410) {
  D3D11HeadlessRenderer r(Mode::warp);
  for (unsigned w : {1u, 300u, 10u, 300u}) {
    auto image = r.render_scene_to_image(square(), w, 8);
    REQUIRE(image.size() == std::pair{w, 8u} && image.as_bytes().size() == w * 8 * 4);
  }
}
PORT(1411) {
  D3D11HeadlessRenderer r(Mode::warp);
  reject<std::invalid_argument>([&] {
    r.render_scene({}, 0, 10);
  });
  reject<std::invalid_argument>([&] {
    r.render_scene({}, 10, 0);
  });
  REQUIRE(r.render_scene_to_image({}, 2, 2).size() == std::pair{2u, 2u});
}
PORT(1416) {
  SpriteAtlas a(16);
  auto one = a.insert("a", TextureKind::color, [] {
    return solidTile(4, 4);
  });
  REQUIRE(a.remove("a") && !a.valid(one));
  auto two = a.insert("b", TextureKind::color, [] {
    return solidTile(4, 4, 17);
  });
  REQUIRE(one.x == two.x && one.y == two.y && !a.valid(one) && a.valid(two));
}
PORT(1417) {
  SpriteAtlas a(16);
  auto one = a.insert("a", TextureKind::color, [] {
    return solidTile(4, 4);
  });
  REQUIRE(!a.remove("missing") && a.valid(one) && a.contains("a"));
}
PORT(1418) {
  SpriteAtlas a(16);
  auto b = a.insert("wide", TextureKind::color, [] {
    return solidTile(17, 1, 99);
  });
  REQUIRE(a.extract(b)->width == 17 && a.extract(b)->bgra[0] == 99);
  REQUIRE(a.texture_bytes(b) == 68);
}
PORT(1419) {
  SpriteAtlas a(16);
  auto saved = a.insert("saved", TextureKind::color, [] {
    return solidTile(2, 2);
  });
  for (unsigned i = 1; i < 200; ++i) {
    auto temp = a.insert("temp", TextureKind::color, [i] {
      return solidTile(1, 1, static_cast<unsigned char>(i));
    });
    REQUIRE(a.extract(temp)->bgra[0] == i);
    REQUIRE(a.remove("temp") && a.valid(saved) && a.extract(saved)->bgra == solidTile(2, 2)->bgra);
  }
}
PORT(1485) {
  D3D11HeadlessRenderer renderer(Mode::warp);
  auto first = renderer.render_scene_to_image(square(), 12, 8);
  auto again = renderer.render_scene_to_image(square(), 12, 8);
  REQUIRE(std::move(first).into_bytes() == std::move(again).into_bytes());
}
PORT(1486) {
  D3D11HeadlessRenderer renderer(Mode::warp);
  auto first = renderer.render_scene_to_image(square(), 12, 10);
  auto second = renderer.render_scene_to_image(square(3, 2), 12, 10);
  for (size_t y = 0; y < 10; ++y)
    for (size_t x = 0; x < 12; ++x) {
      auto redChannel = second.as_bytes()[(y * 12 + x) * 4 + 2];
      REQUIRE(redChannel == (x >= 3 && y >= 2 ? first.as_bytes()[((y - 2) * 12 + x - 3) * 4 + 2] : 0));
    }
}
}  // namespace g4

namespace g4 {
PORT(1050) {
  auto clock = std::make_shared<TestScheduler>();
  std::weak_ptr<int> capture;
  {
    auto app = TestAppBuilder{}.with_scheduler(clock).build();
    auto resource = std::make_shared<int>(1);
    capture = resource;
    app.executor().post([resource] {}, Tick{100});
  }
  REQUIRE(capture.expired() && !clock->has_pending_tasks());
}
PORT(1056) {
  auto a = TestAppContext::single();
  struct Closing : TestView {
    Job onClose;
    void closed() override { onClose(); }
  };
  auto v = std::make_shared<Closing>();
  auto w = a.add_window_view(v);
  bool observed = false;
  v->onClose = [&] {
    observed = a.open_windows().empty() && !a.platform().window(0);
  };
  REQUIRE(w->simulate_close() && observed);
}
PORT(1078) {
  Visual v;
  Desktop d{};
  d.id = 71;
  auto& p = v.app.platform();
  v.app.run_frame();
  p.simulate_display_added(d);
  REQUIRE(v.w->display() == 71 && v.w->frame_scheduled());
  v.app.run_frame();
  p.simulate_display_refresh_interval_change(71, 144);
  REQUIRE(v.w->frame_scheduled() && p.display(71).refreshHz == 144);
  p.simulate_display_removed(71);
  REQUIRE(v.w->display() == 0);
}
PORT(1080) {
  auto clock = std::make_shared<TestScheduler>();
  Entity<int> source;
  {
    auto a = TestAppBuilder{}.with_scheduler(clock).build();
    source = a.update([](App& app) {
      return Entity<int>(app, 4);
    });
    auto weak = source.weak();
    a.executor().post([source] {}, Tick{10});
    source = {};
    REQUIRE(weak.lock());
    clock->release(a.executor());
    REQUIRE(!weak.lock());
  }
  REQUIRE(!clock->has_pending_tasks());
}
PORT(1092) {
  Visual v;
  auto model = v.app.update([](App& a) {
    return Entity<int>(a, 2);
  });
  auto emitter = v.app.update([](App& a) {
    return Events<int>(a);
  });
  auto stream = v.app.events(model, emitter);
  v.app.update([&](App& a) {
    model.update(a, [&](int& x) {
      emitter.emit(a, ++x);
    });
  });
  REQUIRE(stream.try_next() == 3);
}
PORT(1098) {
  SharedClock c;
  bool sibling = false;
  c.b.executor().post([&] {
    sibling = true;
  });
  auto w = c.a.add_empty_window();
  c.a.run_until_parked_with_frame();
  REQUIRE(!sibling && w->draw_count() == 1);
  c.b.tick();
  REQUIRE(sibling);
}
PORT(1105) {
  auto text = std::shared_ptr<TextSystem>(windows_text());
  int creations = 0;
  auto a = TestAppBuilder{}
               .with_text_system(text)
               .with_renderer_factory([&] {
                 ++creations;
                 return std::make_unique<Recorder>();
               })
               .build();
  auto first = a.add_empty_window();
  REQUIRE(a.text_system() == text && creations == 1 && !first->draw_count());
  REQUIRE(a.run_frame() == 1 && first->draw_count() == 1);
}
PORT(1129) {
  Visual v;
  for (auto kind : {Kind::down, Kind::move, Kind::up})
    v.w->dispatch_event({kind, 4, 5, {}, Pointer::touch, 7});
  REQUIRE(!v.w->is_hovered() && v.pad->enters == 0 && !v.hot());
}
PART(1180) {
  TestSession t;
  TestView v;
  auto a = button(1), b = button(2, 80);
  a.hover(35);
  b.hover(35);
  v.scene.add(a);
  v.scene.add(b);
  t.draw(v);
  for (int i : {0, 1, 0}) {
    t.input(v, {Kind::move, 5.f + 80 * i, 5});
    t.draw(v);
    REQUIRE(t.renderer.last.nodes.at(i).color == 35 && t.renderer.last.nodes.at(1 - i).color != 35);
  }
}
PART(1182) {
  TestSession t;
  TestView v;
  v.scene.add(button(1));
  v.scene.add(button(2, 0, 30));
  t.draw(v);
  t.input(v, {Kind::move, 5, 15});
  for (int step = 0; step < 30; ++step) {
    v.scene.nodes[0].bounds.y = -float(step);
    v.scene.nodes[1].bounds.y = 30.f - step;
    t.draw(v);
    REQUIRE(t.frame.window.hover == (step < 15 ? 1 : 2));
  }
}
PORT(1243) {
  D3D11HeadlessRenderer r(Mode::warp);
  r.enable_gpu_stats(true);
  r.render_scene(square(), 12, 12);
  r.render_scene(square(3), 12, 12);
  auto stats = r.take_gpu_stats();
  REQUIRE(stats.vertex_shader_invocations.size() == 2 && stats.fragment_shader_invocations.size() == 2);
  REQUIRE(stats.frame_times.size() <= 2);
  REQUIRE(r.take_gpu_stats().vertex_shader_invocations.empty());
}
PORT(1246) {
  TestScheduler clock;
  auto s = clock.session();
  std::string order;
  s.post([&] {
    order += 'a';
    s.post([&] {
      order += 'b';
    });
    REQUIRE(clock.tick() && s.foreground());
    order += 'c';
  });
  clock.run();
  REQUIRE(order == "abc" && !s.foreground());
}
PORT(1296) {
  TestScheduler clock;
  auto s = clock.foreground();
  bool ran = false;
  s.post([&] {
    ran = clock.is_main_thread() && s.foreground();
  });
  REQUIRE(!ran && !clock.tick_background_only());
  REQUIRE(clock.tick() && ran);
}
PORT(1300) {
  auto app = TestAppContext::single();
  auto calling = std::this_thread::get_id();
  auto result = app.spawn_blocking([] {
    return std::this_thread::get_id();
  });
  REQUIRE(result.get() != calling);
}
PORT(1302) {
  App app;
  Scheduler scheduler(app, 1);
  auto first = scheduler.start_dedicated_session(), second = scheduler.start_dedicated_session();
  auto id = [] {
    return std::this_thread::get_id();
  };
  auto a = first.submit(id).get();
  REQUIRE(a != id() && first.submit(id).get() == a && second.submit(id).get() != a);
}
PORT(1311) {
  auto thread = DedicatedExecutor::start_thread();
  auto bad = thread.submit([]() -> int {
    throw std::logic_error("deliberate");
  });
  reject<std::logic_error>([&] {
    (void)bad.get();
  });
  REQUIRE(thread
              .submit([] {
                return 5;
              })
              .get() == 5);
}
PORT(1315) {
  auto thread = DedicatedExecutor::start_thread();
  auto value = thread
                   .submit([] {
                     return std::make_pair(std::this_thread::get_id(), 99);
                   })
                   .get();
  REQUIRE(value.first != std::this_thread::get_id() && value.second == 99);
}
PORT(1318) {
  std::weak_ptr<int> parked;
  TestScheduler::Session stale;
  {
    TestScheduler t;
    auto item = std::make_shared<int>(1);
    parked = item;
    stale = t.foreground();
    stale.post([item] {}, Tick{30});
  }
  REQUIRE(parked.expired() && !stale.valid());
}
PORT(1319) {
  std::weak_ptr<int> parked;
  {
    TestScheduler t;
    auto item = std::make_shared<int>(1);
    parked = item;
    t.background().post([item] {}, Tick{30});
  }
  REQUIRE(parked.expired());
}
PORT(1325) {
  TestScheduler t;
  auto f = t.foreground();
  std::string trace;
  t.background().post([&] {
    trace += 'b';
    f.post([&] {
      trace += 'f';
    });
  });
  REQUIRE(t.tick_background_only() && trace == "b");
  REQUIRE(t.tick() && trace == "bf");
}
PORT(1332) {
  auto sample = [](TestScheduler& scheduler) {
    return scheduler.rng()();
  };
  auto values = TestScheduler::many(8, sample);
  REQUIRE(values == TestScheduler::many(8, sample));
  for (unsigned i = 0; i < 8; ++i)
    REQUIRE(values.at(i) == std::mt19937(i)());
}
PORT(1340) {
  App app;
  Scheduler s(app, 1);
  REQUIRE(s.background_executor()
              .spawn_dedicated([] {
                return 42;
              })
              .get() == 42);
}
PORT(1343) {
  App app;
  Scheduler s(app, 1);
  std::string payload = "work";
  auto result = s.background_executor().spawn_dedicated([payload] {
    return payload + " done";
  });
  payload.clear();
  REQUIRE(result.get() == "work done");
}
PORT(1348) {
  TestScheduler clock;
  auto session = clock.session();
  auto capture = std::make_shared<int>(7);
  std::weak_ptr<int> weak = capture;
  session.post([capture] {}, Tick{100});
  capture.reset();
  clock.release(session);
  REQUIRE(weak.expired());
  reject<std::logic_error>([&] {
    session.post([] {});
  });
}
PORT(1354) {
  auto clock = std::make_shared<TestScheduler>();
  auto sibling = clock->session();
  std::weak_ptr<int> weak;
  {
    auto a = TestAppBuilder{}.with_scheduler(clock).build();
    auto resource = std::make_shared<int>(1);
    weak = resource;
    a.executor().post([resource] {}, Tick{999});
  }
  REQUIRE(weak.expired() && sibling.valid() && !clock->has_pending_tasks());
}
PORT(1360) {
  TestScheduler clock;
  auto session = clock.session();
  int done = 0;
  auto resource = std::make_shared<int>(1);
  std::weak_ptr<int> weak = resource;
  for (int i = 0; i < 100; ++i) {
    session.post([&] {
      ++done;
    });
    session.post([resource] {}, Tick{100});
  }
  resource.reset();
  clock.drain(session);
  REQUIRE(done == 100 && !weak.expired());
  clock.release(session);
  REQUIRE(weak.expired() && !clock.has_pending_tasks());
}
PORT(1361) {
  TestScheduler t;
  t.background().post([&] {
    REQUIRE(!t.is_main_thread());
    throw std::logic_error("expected");
  });
  reject<std::logic_error>([&] {
    t.tick();
  });
  REQUIRE(t.is_main_thread() && !t.inJob && !t.has_pending_tasks());
}
PORT(1363) {
  auto d = DedicatedExecutor::start_thread();
  auto work = d.submit([] {
    return 42;
  });
  REQUIRE(work.get() == 42);
}
PORT(1365) {
  auto d = DedicatedExecutor::start_thread();
  auto expected = d.submit([] {
                     return std::this_thread::get_id();
                   }).get();
  auto result = std::async(std::launch::async, [&] {
    return d
        .submit([] {
          return std::this_thread::get_id();
        })
        .get();
  });
  REQUIRE(result.get() == expected);
}
PORT(1373) {
  TestScheduler clock;
  auto a = clock.session(), b = clock.session();
  struct Release {
    Release(TestScheduler& s, TestScheduler::Session current) : scheduler(s), session(current) {}
    TestScheduler& scheduler;
    TestScheduler::Session session;
    ~Release() { scheduler.release(session); }
  };
  auto guard = std::make_shared<Release>(clock, b);
  a.post([guard] {}, Tick{70});
  b.post([] {}, Tick{80});
  guard.reset();
  clock.release(a);
  REQUIRE(!b.valid() && !clock.has_pending_tasks());
}
PORT(1374) {
  TestScheduler clock;
  auto a = clock.session(), b = clock.session();
  bool work = false;
  a.post([&] {
    clock.release(b);
  });
  b.post([&] {
    work = true;
  });
  clock.run();
  REQUIRE(!work && !b.valid() && a.valid());
}
PORT(1380) {
  TestScheduler t;
  auto start = std::chrono::system_clock::time_point{Tick{1}};
  t.set_utc_now(start);
  auto f = t.foreground();
  t.background().post(
      [&] {
        REQUIRE(t.utc() == start + Tick{2});
      },
      Tick{2});
  f.post(
      [&] {
        REQUIRE(t.utc() == start + Tick{3});
      },
      Tick{3});
  t.run_with_clock_advancement();
  REQUIRE(t.utc() == start + Tick{3});
}
PORT(1392) {
  Visual v;
  Desktop screen{};
  screen.id = 88;
  v.app.platform().simulate_display_added(screen);
  auto saved = v.w->window_bounds().bounds;
  v.app.platform().simulate_display_removed(88);
  REQUIRE(v.w->display() == 0 && v.w->window_bounds().bounds == saved);
}
PORT(1398) {
  Visual v;
  REQUIRE(v.w->window_title() == v.pad->title());
  v.w->simulate_close();
  reject<std::logic_error>([&] {
    (void)v.w->window_title();
  });
}
}  // namespace g4

namespace g4 {
PORT(1081) {
  std::weak_ptr<int> capture;
  {
    Visual v;
    auto item = std::make_shared<int>(2);
    capture = item;
    v.app.executor().post([item] {}, Tick{100});
  }
  REQUIRE(capture.expired());
}
PORT(1082) {
  Application app;
  int reopens = 0;
  app.on_reopen([&] {
    ++reopens;
  });
  REQUIRE(!reopens);
  app.deliver_activation({});
  REQUIRE(reopens == 1);
}
PORT(1083) {
  Application app;
  std::vector<std::string> received;
  app.on_open_urls([&](const auto& urls) {
    received = urls;
  });
  app.deliver_activation({"gpui://one", "gpui://two"});
  REQUIRE(received == std::vector<std::string>{"gpui://one", "gpui://two"});
}
PORT(1094) {
  Observation<int> stream;
  {
    Visual v;
    auto model = v.app.update([](App& a) {
      return Entity<int>(a, 0);
    });
    auto emitter = v.app.update([](App& a) {
      return Events<int>(a);
    });
    stream = v.app.events(model, emitter);
    v.app.update([&](App& a) {
      emitter.emit(a, 13);
    });
  }
  REQUIRE(!stream.ended() && stream.try_next() == 13 && stream.ended());
}
PORT(1104) {
  HeadlessWindows windows;
  auto root = windows.open(4);
  windows.application_handle().shutdown();
  REQUIRE(!root.valid());
  REQUIRE(windows.close(root));
}
PORT(1114) {
  SharedClock c;
  c.a.update([](App& a) {
    a.write_clipboard(ClipboardKind::standard, ClipboardItem::new_string("first"));
    REQUIRE(a.read_clipboard()->text() == "first");
  });
  c.b.update([](App& a) {
    REQUIRE(!a.read_clipboard());
  });
}
PORT(1115) {
  Visual v;
  v.app.update([](App& a) {
    auto& platform = WindowsApplication::get(a);
    platform.write_to_clipboard(ClipboardKind::standard, ClipboardData{"before", {}, {}});
    auto pending = platform.read_from_clipboard_async(a);
    a.write_clipboard(ClipboardKind::standard, ClipboardItem::new_string("after"));
    REQUIRE(pending.get().text == "before" && a.read_clipboard()->text() == "after");
  });
}
PART(1125) {
  auto node = gpui::div(1);
  for (int i = 0; i < 3; ++i) {
    Layout child;
    child.style.height = 10;
    child.element.emplace(Element{Id(2 + i), {}, ""});
    node.child(std::move(child));
  }
  std::vector<Rect> bounds;
  node.on_children_prepainted([&](auto boxes) {
    bounds.assign(boxes.begin(), boxes.end());
  });
  auto scene = node.prepaint_as_root({100, 100});
  REQUIRE(bounds.size() == 3);
  for (size_t i = 0; i < 3; ++i)
    REQUIRE(bounds[i] == scene.nodes.at(i + 1).bounds);
}
PORT(1137) {
  VirtualList list;
  list.replace({1, 2, 3}, [](Id) {
    return 25.f;
  });
  for (float y : {0.f, 50.f, 75.f, 1000.f}) {
    list.scroll = y;
    list.constrain(20);
    auto [start, end] = list.visible(20);
    REQUIRE(start <= end && end <= 3);
    if (y >= 75)
      REQUIRE(end == 3);
  }
}
PORT(1154) {
  BackgroundExecutor worker(1);
  auto timer = worker.timer(Tick::max());
  REQUIRE(timer.wait_for(Tick{}) == std::future_status::timeout);
}
PORT(1163) {
  VirtualList v;
  v.replace({1, 2, 3}, [](Id) {
    return 10.f;
  });
  v.scroll = 33;
  v.constrain(11);
  REQUIRE(v.scroll == 19);
  v.constrain(11);
  REQUIRE(v.scroll == 19);
  v.scroll = -7;
  v.constrain(10);
  REQUIRE(v.scroll == 0);
  v.scroll = 3;
  v.constrain(50);
  REQUIRE(v.scroll == 0);
}
PORT(1164) {
  std::array<Highlight, 2> ranges{};
  ranges[0].range = {0, 4};
  ranges[0].bold = true;
  ranges[0].italic = true;
  ranges[1].range = {1, 3};
  ranges[1].bold = false;
  ranges[1].underline = true;
  auto spans = combine_highlights("abcd", ranges);
  REQUIRE(spans.size() == 3 && spans[0].bold && !spans[1].bold && spans[2].bold);
  REQUIRE(spans[1].italic && spans[1].underline && !spans[0].underline);
}
PORT(1174) {
  auto clock = std::make_shared<TestScheduler>();
  std::weak_ptr<int> parked;
  reject<std::logic_error>([&] {
    auto a = TestAppBuilder{}.with_scheduler(clock).build();
    auto p = std::make_shared<int>(1);
    parked = p;
    a.executor().post([p] {}, Tick{12});
    throw std::logic_error("failed test body");
  });
  REQUIRE(parked.expired() && !clock->has_pending_tasks());
}
PORT(1178) {
  FontMetrics metrics{12, 4, 2, 1, 1};
  REQUIRE(metrics.baseline_offset(16) == 12 && metrics.baseline_offset(20) == 14);
  REQUIRE(metrics.baseline_offset(12) == 10);
}
PORT(1207) {
  Visual v;
  {
    auto sibling = v.app.new_app();
    sibling.add_empty_window();
  }
  REQUIRE(v.app.application_handle().is_open() && v.w->force_frame());
}
PORT(1208) {
  ApplicationHandle app;
  HeadlessWindows windows(app);
  auto w = windows.open(1);
  auto created = w.build_entity<int>([](auto, Window&, App&) {
    return 23;
  });
  app.update([&](App& a) {
    created.read(a, [](int x) {
      REQUIRE(x == 23);
    });
  });
}
PORT(1322) {
  BackgroundExecutor pool(1);
  auto longWait = pool.timer(Tick::max());
  auto shortWait = pool.timer(Tick{2});
  REQUIRE(shortWait.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
  shortWait.get();
  REQUIRE(longWait.wait_for(Tick{}) == std::future_status::timeout);
}
PORT(1349) {
  for (bool failBody : {false, true}) {
    auto clock = std::make_shared<TestScheduler>();
    try {
      auto a = TestAppBuilder{}.with_scheduler(clock).build();
      a.executor().post([] {}, Tick{100});
      if (failBody)
        throw std::logic_error("early exit");
    } catch (const std::logic_error&) {
      REQUIRE(failBody);
    }
    REQUIRE(!clock->has_pending_tasks());
  }
}
PORT(1397) {
  BackgroundExecutor pool(1);
  auto delayed = pool.timer(Tick::max());
  REQUIRE(delayed.wait_for(Tick{1}) == std::future_status::timeout);
}
PORT(1459) {
  FontMetrics metrics{9, 3, 2, 1, 1};
  for (float height : {12.f, 17.f, 32.f}) {
    float baseline = metrics.baseline_offset(height);
    REQUIRE(baseline - metrics.ascent == height - (baseline + metrics.descent));
  }
}
PORT(1488) {
  D3D11HeadlessRenderer renderer(Mode::warp);
  auto initial = renderer.render_scene_to_image(square(), 32, 32);
  Scene busy;
  for (Id i = 1; i <= 550; ++i)
    busy.add({i, {0, 0, 480, 40}, "Long string for atlas rollover " + std::to_string(i), Role::label});
  renderer.render_scene(busy, 32, 32);
  auto last = renderer.render_scene_to_image(square(), 32, 32);
  REQUIRE(std::move(initial).into_bytes() == std::move(last).into_bytes());
}
}  // namespace g4

namespace g4 {
PORT(1090) {
  Visual v;
  auto model = v.app.update([](App& a) {
    return Entity<int>(a, 1);
  });
  auto emitter = v.app.update([](App& a) {
    return Events<std::shared_ptr<int>>(a);
  });
  auto value = std::make_shared<int>(9);
  std::weak_ptr<int> weak = value;
  {
    auto events = v.app.events(model, emitter);
    v.app.update([&](App& a) {
      emitter.emit(a, value);
    });
    REQUIRE(value.use_count() > 1);
  }
  v.app.update([&](App& a) {
    emitter.emit(a, value);
  });
  value.reset();
  REQUIRE(weak.expired());
}
PORT(1091) {
  Visual v;
  auto model = v.app.update([](App& a) {
    return Entity<int>(a, 1);
  });
  auto emitter = v.app.update([](App& a) {
    return Events<int>(a);
  });
  auto events = v.app.events(model, emitter);
  events.cancel();
  v.app.update([&](App& a) {
    emitter.emit(a, 12);
  });
  REQUIRE(events.ended() && !events.try_next());
}
PORT(1136) {
  ScrollDelta horizontal{ScrollDelta::Unit::pages, {1, 0}};
  REQUIRE(horizontal.pixel_delta(13, {300, 140}) == Point{300, 0});
  ScrollDelta vertical{ScrollDelta::Unit::pages, {0, -1}};
  REQUIRE(vertical.pixel_delta(13, {300, 140}) == Point{0, -140});
}
PORT(1152) {
  Visual v;
  int calls = 0;
  v.w->on_next_frame([&] {
    ++calls;
    v.w->on_next_frame([&] {
      calls += 10;
    });
  });
  v.w->run_next_frame_callbacks();
  REQUIRE(calls == 1);
  v.w->run_next_frame_callbacks();
  REQUIRE(calls == 11);
  v.w->run_next_frame_callbacks();
  REQUIRE(calls == 11);
}
}  // namespace g4
namespace g4 {
PORT(1130) {
  TestSession t;
  TestView view;
  auto target = button();
  target.set_group(42);
  view.scene.add(target);
  Element indicator{0, {1, 1, 2, 2}, "", Role::label, 0xff0000};
  indicator.set_group(42).group_drag_over(0x0000ff);
  view.scene.add(indicator);
  t.draw(view);
  REQUIRE(t.renderer.last.nodes.at(1).color == 0xff0000);
  t.input(view, {Kind::drag_move, 5, 5});
  t.draw(view);
  REQUIRE(t.renderer.last.nodes.at(1).color == 0x0000ff);
  t.input(view, {Kind::file_drop_exit});
  t.draw(view);
  REQUIRE(t.renderer.last.nodes.at(1).color == 0xff0000);
}
PORT(1186) {
  Visual v;
  v.w->simulate_mouse_move({5, 5});
  REQUIRE(v.hot());
  v.w->simulate_file_drag({5, 5}, {"example.txt"});
  REQUIRE(!v.hot());
  v.w->simulate_file_drag({5, 5}, {"example.txt"}, true);
  REQUIRE(v.hot());
}
}  // namespace g4
namespace g4 {
using gpui::executor::LocalExecutor;
using gpui::executor::Task;
PORT(1260) {
  TestScheduler clock;
  LocalExecutor local(clock.session());
  auto failedTask = local.spawn([]() -> int {
    throw std::runtime_error("factory boom");
  });
  auto next = local.spawn([] {
    return 42;
  });
  clock.run();
  reject<std::runtime_error>([&] {
    (void)failedTask.get();
  });
  REQUIRE(next.get() == 42);
}
PORT(1297) {
  App app;
  std::atomic<unsigned> wakes{0};
  app.set_waker([&] {
    ++wakes;
  });
  auto owner = std::this_thread::get_id();
  auto worker = std::async(std::launch::async, [local = LocalExecutor(app).to_send()] {
    return local.spawn([] {
      return std::this_thread::get_id();
    });
  });
  auto result = worker.get();
  REQUIRE(wakes == 1 && !result.is_ready());
  app.pump(monotonic_now());
  REQUIRE(result.is_ready() && result.get() == owner);
}
PORT(1327) {
  App app;
  Scheduler runtime(app, 1);
  std::promise<int> channel;
  auto receiver = channel.get_future();
  auto sender = runtime.schedule_background([&] {
    channel.set_value(42);
  });
  REQUIRE(runtime.block_on(receiver) == 42);
  sender.get();
}
PORT(1328) {
  TestScheduler t;
  t.forbid_parking();
  LocalExecutor executor(t.foreground());
  std::promise<int> p;
  auto result = p.get_future();
  reject<std::logic_error>([&] {
    (void)executor.block_on(result);
  });
  REQUIRE(result.valid() && !t.parking_allowed());
}
PORT(1330) {
  TestScheduler t;
  t.allow_parking();
  auto background = t.background();
  LocalExecutor executor(background);
  std::promise<int> channel;
  auto receiver = channel.get_future();
  background.post(
      [&] {
        channel.set_value(42);
      },
      Tick{5});
  REQUIRE(executor.block_on(receiver) == 42 && t.elapsed() == Tick{5});
}
PORT(1367) {
  App app;
  LocalExecutor main(app);
  std::promise<int> a, b;
  auto first = a.get_future(), second = b.get_future();
  auto worker = std::async(std::launch::async, [&] {
    a.set_value(20);
    b.set_value(22);
  });
  int sum = main.block_on(first);
  sum += main.block_on(second);
  worker.get();
  REQUIRE(sum == 42);
}
PORT(1368) {
  App app;
  LocalExecutor main(app);
  std::promise<int> sender;
  auto pending = sender.get_future();
  REQUIRE(!main.block_with_timeout(pending, Tick{1}) && pending.valid());
  sender.set_value(42);
  REQUIRE(main.block_with_timeout(pending, Tick{100}) && pending.get() == 42);
}
PORT(1369) {
  App app;
  LocalExecutor main(app);
  std::promise<int> sender;
  auto pending = sender.get_future();
  auto busy = main.spawn([] {
    return 1;
  });
  REQUIRE(!main.block_with_timeout(pending, Tick{}) && !busy.is_ready());
  app.pump(monotonic_now());
  REQUIRE(busy.get() == 1);
}
PORT(1370) {
  auto driver = std::make_shared<TestScheduler>();
  auto a = driver->foreground(), b = driver->foreground(), c = driver->background();
  std::weak_ptr<TestScheduler> weak = driver;
  driver.reset();
  REQUIRE(weak.expired() && !a.valid() && !b.valid() && !c.valid());
}
PORT(1371) {
  TestScheduler t;
  auto session = t.foreground();
  t.run();
  auto sibling = t.foreground();
  auto work = LocalExecutor(session).spawn([] {
    return 19;
  });
  t.run();
  REQUIRE(work.get() == 19 && session.valid());
  t.release(session);
  REQUIRE(!session.valid() && sibling.valid());
}
PORT(1375) {
  TestScheduler t;
  auto session = t.foreground();
  LocalExecutor local(session);
  std::promise<int> p;
  auto receiver = p.get_future();
  session.post([] {
    throw std::runtime_error("expected error");
  });
  reject<std::runtime_error>([&] {
    (void)local.block_on(receiver);
  });
  session.post([&] {
    p.set_value(42);
  });
  REQUIRE(local.block_on(receiver) == 42 && !t.inJob);
}
PORT(1381) {
  TestScheduler t;
  auto session = t.foreground();
  LocalExecutor local(session);
  auto done = Task<int>::ready(1);
  REQUIRE(done.is_ready() && done.get() == 1);
  auto success = local.spawn([] {
    return 42;
  });
  auto cancelled = local.spawn([] {
    return -1;
  });
  REQUIRE(!success.is_ready() && !cancelled.is_ready());
  REQUIRE(t.tick() && success.is_ready() && success.get() == 42);
  t.release(session);
  REQUIRE(cancelled.is_ready());
  reject<std::future_error>([&] {
    (void)cancelled.get();
  });
}
}  // namespace g4
namespace g4 {
PORT(1127) {
  auto app = TestAppContext::single();
  auto view = std::make_shared<TestView>();
  Element item{0, {0, 0, 50, 50}, "", Role::label, 0x101010};
  item.hover(0xff0000);
  view->scene.add(item);
  auto window = app.open_window({120, 80}, view);
  auto hot = [&](float x) {
    window->simulate_mouse_move({x, 10});
    app.run_frame();
    return window->rendered_scene().nodes.at(0).color == 0xff0000;
  };
  REQUIRE(!hot(100));
  const auto initial = window->draw_count();
  REQUIRE(hot(10) && window->draw_count() == initial + 1);
  REQUIRE(hot(20) && window->draw_count() == initial + 1);
  REQUIRE(!hot(100) && window->draw_count() == initial + 2);
}
}  // namespace g4
