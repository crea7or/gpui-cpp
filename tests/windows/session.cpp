#include <gpui/clipboard.h>
#include <gpui/d3d11_renderer.h>
#include <gpui/image_request.h>
#include <gpui/testing.h>
#include <gpui/windows_application.h>
#include <gpui/windows_graphics.h>
#include <gpui/windows_input.h>

#include <iostream>
#include <stdexcept>
using namespace gpui;
namespace {
void require(bool ok, const char* message) {
  if (!ok)
    throw std::runtime_error(message);
}
}  // namespace
static void clipboard_contracts() {
  auto one = TestAppContext::single();
  auto two = TestAppContext::single();
  one.update([](App& app) {
    constexpr auto standard = ClipboardKind::standard;
    auto& platform = WindowsApplication::get(app);
    require(!app.read_clipboard() && !platform.read_clipboard(standard), "initial clipboard");
    app.write_clipboard(standard, ClipboardItem::new_string_with_metadata("first", "[1]"));
    auto pending = app.read_clipboard_async();
    auto other = platform.read_clipboard_async(app);
    require(pending.wait_for(Tick{}) == std::future_status::ready, "ready Windows clipboard");
    platform.write_clipboard(standard, ClipboardItem::new_string("second"));
    require(pending.get()->metadata() == "[1]" && other.get()->text() == "first", "snapshot before overwrite");
    require(app.read_clipboard()->text() == "second", "app and platform share clipboard");
    auto legacy = platform.read_from_clipboard_async(app);
    platform.write_to_clipboard(standard, ClipboardData{"third", {}, {}});
    require(legacy.get().text == "second" && app.read_clipboard()->text() == "third", "legacy delegation");
    App foreign;
    bool refused = false;
    try {
      (void)platform.read_clipboard_async(foreign);
    } catch (const std::logic_error&) {
      refused = true;
    }
    require(refused, "foreign app clipboard");
  });
  two.update([](App& app) {
    require(!app.read_clipboard(), "isolated clipboard");
  });
}
int main() {
  try {
    clipboard_contracts();
    ClipboardImagePreferences prefs{ImageFormat::webp, ImageFormat::jpeg, ImageFormat::webp};
    require(prefs.formats().size() == 9 && prefs.rank(ImageFormat::webp) == 0 && prefs.rank(ImageFormat::png) == 2,
            "clipboard priority");
    auto frames = ImageSequence::from_rgba_frames({{0, 1, {}}, {1, 0, {}}, {1, 1, {1, 2, 3, 255}}});
    require(frames.frame_count() == 1 && frames.image()->bgra[0] == 3, "discard empty frames");
    require(!ImageSequence::from_rgba_frames({{0, 0, {}}}).image(), "no usable frame");
    std::vector<ImageFormat> requested;
    auto selected = preferred_clipboard_image(prefs, [&](ImageFormat format) -> Bitmap {
      requested.push_back(format);
      if (format == ImageFormat::webp)
        throw std::invalid_argument("bad data");
      return format == ImageFormat::png ? frames.image() : Bitmap{};
    });
    require(selected == frames.image() &&
                requested == std::vector<ImageFormat>{ImageFormat::webp, ImageFormat::jpeg, ImageFormat::png},
            "preferred format recovery");
    auto dimensions = ParsedSvg(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 40 20"/>)").intrinsic_size();
    require(dimensions == Size{40, 20}, "SVG intrinsic size");
    auto item = ClipboardItem::new_string_with_json_metadata("abc\r\ndef", "[1,2]");
    ClipboardPacket packet(item.native());
    auto restored = packet.read();
    require(restored.text == "abc\ndef" && restored.metadata == "[1,2]", "clipboard metadata");
    auto page = wheel_scroll_delta(true, -1, std::numeric_limits<uint32_t>::max());
    require(page.unit == ScrollDelta::Unit::pages && page.pixel_delta(18, {300, 600}) == Point{-300, 0},
            "page sentinel");
    auto lines = wheel_scroll_delta(false, .5f, 3);
    require(lines.unit == ScrollDelta::Unit::lines && lines.delta == Point{0, 1.5f}, "wheel lines");
    std::array<unsigned char, 7> data{0, 0x41, 0, 0x34, 0x12, 1, 2};
    auto unaligned = std::span(data).subspan(1);
    require(!ime_composition_text(unaligned, -1) && !ime_composition_text(unaligned, -2) &&
                !ime_composition_text(unaligned, 5) && !ime_composition_text(unaligned, 8),
            "IME errors");
    require(ime_composition_text(unaligned, 4) == u"A\u1234", "IME short unaligned result");
    App app;
    auto& tabs = SystemWindowTabController::init(app);
    int selection = 0;
    tabs.sync_tab_group({{1, "one", {}},
                         {2,
                          "two",
                          [&] {
                            selection = 2;
                          }},
                         {3, "three", {}}});
    tabs.select_next_tab(1);
    require(selection == 2 && tabs.last_active() == 2, "tab activation");
    tabs.update_tab_position(3, 0);
    require(tabs.get_prev_tab_group_window(1)->id == 3, "tab ordering");
    tabs.move_tab_to_new_window(1);
    require(tabs.tabs(3)->size() == 2 && tabs.tabs(1)->size() == 1, "split tabs");
    tabs.merge_all_windows(3);
    require(tabs.tab_groups().size() == 1 && tabs.tabs(1)->size() == 3, "merged tabs");
    auto& desktop = WindowsApplication::get(app);
    int opened = 0, closed = 0, quits = 0;
    int expired = 0, framesSent = 0, openMenus = 0;
    unsigned command = 0;
    std::vector<std::shared_ptr<void>> handlers;
    auto menu = desktop.on_will_open_app_menu([&] {
      ++openMenus;
    });
    auto validate = desktop.on_validate_app_menu_command([](unsigned id) {
      return id == 5;
    });
    auto menuSelection = desktop.on_app_menu_action([&](unsigned id) {
      command = id;
    });
    auto opening = desktop.on_window_opened([&](DesktopWindow w) {
      handlers.push_back(w.on_close([&, w] {
        if (!w.valid())
          ++expired;
      }));
      auto input = w.on_input([](const Event& e) {
        return e.kind == Kind::move;
      });
      auto veto = w.on_window_should_close([] {
        return false;
      });
      auto frame = w.on_request_frame([&](FrameRequest req) {
        if (req.force)
          ++framesSent;
      });
      w.prepare_frame({FrameSource::application, true});
      require(w.filter_input({Kind::move}) && !w.should_close(), "input consumption and close veto");
      veto.reset();
      require(w.should_close(), "veto removal");
      auto state = w.snapshot();
      require(!w.update_ime_position({1, 2, 1, 14}), "no IME focus on hidden window");
      if (auto prior = w.backdrop()) {
        if (w.set_background_appearance(Backdrop::none)) {
          require(w.background_appearance() == Backdrop::none, "DWM backdrop readback");
          w.set_background_appearance(*prior);
        }
      }
      auto dark = w.appearance();
      if (w.dark_titlebar(!dark)) {
        require(w.appearance() != dark, "DWM appearance readback");
        w.dark_titlebar(dark);
      }
      int rejected = 0;
      try {
        w.start_window_resize(static_cast<ResizeEdge>(0));
      } catch (const std::invalid_argument&) {
        ++rejected;
      }
      try {
        w.start_external_drag({});
      } catch (const std::invalid_argument&) {
        ++rejected;
      }
      try {
        desktop.set_dock_menu({});
      } catch (const std::invalid_argument&) {
        ++rejected;
      }
      try {
        desktop.perform_dock_menu_action(0);
      } catch (const std::invalid_argument&) {
        ++rejected;
      }
      require(rejected == 4, "invalid resize, empty drag and invalid shell requests");
      w.set_client_inset(4.0f);
      require(w.client_inset() == Rect{4, 4, 4, 4}, "logical inset override");
      w.set_client_inset({});
      Entity<int> observed(app, 0);
      Context<int> context(app, observed);
      auto bounds = context.observe_window_bounds(w, [](int& value, auto&, DesktopWindow&) {
        ++value;
      });
      w.notify(WindowChange::resized);
      int changes = 0;
      observed.read(app, [&](int value) {
        changes = value;
      });
      require(changes == 1, "window bounds observer");
      auto interval = w.refresh_interval();
      require((!interval || interval->count() > 0) && w.can_start_external_drag() == w.can_drag_files() &&
                  w.capslock() == state.capsLock && w.modifiers().shift == state.shift,
              "display and input snapshots");
      int notifications = 0;
      auto responses = desktop.on_system_notification_response([&](Kind) {
        ++notifications;
      });
      desktop.respond(w, Kind::notification_clicked);
      require(!notifications, "ignore unmatched notification");
      require(w.is_maximized() == state.maximized && w.visibility() == w.is_visible() &&
                  w.is_window_hovered() == state.hovered && w.is_window_active() == state.active &&
                  w.window_bounds().w == state.outer.scale(1.f / state.scale).w &&
                  w.client_inset().x == w.client_insets().scale(1.f / state.scale).x &&
                  std::isfinite(w.mouse_position().x),
              "native window queries");
      if (!opened) {
        desktop.install_menus({MenuItem::action("Select", 5)});
        desktop.will_open_app_menu();
        require(desktop.get_menus().at(0).id == 5 && desktop.validate_app_menu_command(5) &&
                    !desktop.validate_app_menu_command(6),
                "menu validation");
        desktop.perform_dock_menu_action(5);
        desktop.set_prompt_builder([&](const DesktopWindow&, std::string_view, std::string_view) {
          return desktop.has_active_prompt();
        });
        require(desktop.prompt("title", "message") && !desktop.has_active_prompt(), "prompt scope");
        desktop.reset_prompt_builder();
      }
      ++opened;
      require(desktop.windows().size() == static_cast<size_t>(opened), "published before open");
      if (opened == 2)
        for (auto& sibling : desktop.windows())
          sibling.close();
    });
    auto closing = desktop.on_window_closed([&](uintptr_t) {
      ++closed;
      require(desktop.windows().size() == static_cast<size_t>(2 - closed), "unpublished before close");
    });
    auto stopping = desktop.on_app_quit([&] {
      ++quits;
    });
    auto host = windows(false, true);
    require(host->run(app, {std::make_shared<EmptyView>(), std::make_shared<EmptyView>()}, Mode::warp) == 0,
            "hidden windows");
    require(expired == 2 && framesSent == 2 && openMenus == 1 && command == 5, "window lifecycle");
    require(opened == 2 && closed == 2 && quits == 1 && desktop.windows().empty(), "host registration");
    D3D11Session session(Mode::warp);
    auto monitor = session.device_monitor([](const D3D11Session&) {
      throw std::runtime_error("spurious loss");
    });
    require(!monitor(), "healthy D3D11 device");
    auto a = session.create_renderer(32, 32);
    auto b = session.create_renderer(16, 16);
    Scene scene;
    Element box{1, {0, 0, 32, 32}, ""};
    box.radius = 0;
    box.color = 0xff0000;
    box.borderColor = 0x0000ff;
    box.borderWidths = Edges{0, 0, 0, 4};
    scene.add(box);
    auto image = a->render_to_image(scene);
    auto small = b->render_to_image(scene);
    require(image.size() == 32 * 32 * 4 && small.size() == 16 * 16 * 4, "independent targets");
    auto edge = (16 * 32 + 1) * 4, center = (16 * 32 + 16) * 4;
    require(image[edge] > 245 && image[edge + 2] < 10 && image[center + 2] > 245 && image[center] < 10,
            "left blue border and red interior");
    auto shaded = scene;
    BoxShadow shadow{};
    shadow.blur = 3;
    shadow.spread = 2;
    shadow.opacity = 1;
    shaded.nodes[0].shadows.push_back(shadow.inset());
    auto inset = a->render_to_image(shaded);
    require(inset[edge] < image[edge] && inset[center + 2] == image[center + 2], "inset shadow coverage");
    session.recover_renderer(*a);
    require(image == a->render_to_image(scene) && small == b->render_to_image(scene), "device recreation");
    b->resize(32, 32);
    require(image == b->render_to_image(scene), "resize readback");
    D3D11Session second(Mode::warp);
    auto shared = session;
    require(shared.same_session(session) && !session.same_session(second) && !session.uses_direct_composition(),
            "offscreen session identity");
    b->mark_drawable();
    b->draw(scene, 1);
    require(b->gpu_specs().name == session.gpu_specs().name && !b->gpu_specs().name.empty() &&
                &a->sprite_atlas() != &b->sprite_atlas(),
            "session adapter and target-local atlas");
    auto renderer = current_headless_renderer(Mode::warp);
    auto& offscreen = *renderer;
    bool disabled = false;
    try {
      (void)offscreen.take_gpu_stats();
    } catch (const std::logic_error&) {
      disabled = true;
    }
    // No submitted work, timestamps or benchmark. Check only the API lifecycle.
    offscreen.enable_gpu_stats(true);
    auto emptyStats = offscreen.take_gpu_stats();
    offscreen.enable_gpu_stats(false);
    require(disabled && emptyStats.frame_times.empty() && emptyStats.vertex_shader_invocations.empty() &&
                emptyStats.fragment_shader_invocations.empty(),
            "empty GPU statistics");
    auto& atlas = offscreen.sprite_atlas();
    auto flag = atlas.glyphs_invalidated_flag();
    flag.mark();
    require(atlas.take_glyphs_invalidated() && !flag.take(), "shared invalidation consumed once");
    auto glyph = atlas.insert("glyph", TextureKind::mask, [&] {
      return frames.image();
    });
    auto stamp = atlas.insert("photo#1", TextureKind::color, [&] {
      return frames.image();
    });
    require(atlas.texture_bytes(glyph) > 0 && atlas.texture_bytes(stamp) > 0, "tile storage");
    require(glyph.texture_kind() == TextureKind::mask && atlas.contains("glyph") &&
                atlas.has_image_frame_atlas_entry("photo", 1) && atlas.has_image_atlas_entry("photo#1") &&
                atlas.remove_where([](auto key) {
                  return key == "glyph";
                }) == 1 &&
                !atlas.valid(glyph) && flag.take() && atlas.valid(stamp),
            "selective atlas eviction");
    offscreen.render_scene(scene, 16, 16);
    auto blank = offscreen.render_scene_to_image({}, 1, 1);
    require(std::move(blank).into_bytes() == std::vector<unsigned char>{0, 0, 0, 255}, "opaque headless clear");
    auto readback = offscreen.render_scene_to_image(scene, 32, 32);
    require(readback.size() == std::pair{32u, 32u} && std::move(readback).into_bytes() == image && atlas.valid(stamp),
            "headless resize and readback");
    bool invalid = false;
    try {
      offscreen.render_scene(scene, 0, 16);
    } catch (const std::invalid_argument&) {
      invalid = true;
    }
    require(invalid && offscreen.render_scene_to_image({}, 2, 2).size() == std::pair{2u, 2u},
            "invalid extent leaves renderer usable");
    bool refused = false;
    try {
      second.recover_renderer(*a);
    } catch (const std::invalid_argument&) {
      refused = true;
    }
    require(refused && image == a->render_to_image(scene), "foreign session rejection");
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
