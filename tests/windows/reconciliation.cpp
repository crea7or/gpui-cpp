#include <gpui/collections.h>
#include <gpui/elements.h>
#include <gpui/image_request.h>
#include <gpui/motion.h>
#include <gpui/platform_flags.h>
#include <gpui/profiling.h>
#include <gpui/prompt.h>
#include <gpui/randomized_element_tree.h>
#include <gpui/shaped_line.h>
#include <gpui/shortcut_scope.h>
#include <gpui/testing.h>
#include <gpui/text_geometry.h>
#include <gpui/touch.h>
#include <gpui/windows_application.h>
#include <gpui/windows_graphics.h>

#include <iostream>
#include <sstream>
namespace {
using namespace gpui;
void require(bool ok, const char* message) {
  if (!ok)
    throw std::runtime_error(message);
}
template <class E = std::logic_error, class F>
void rejects(F fn) {
  try {
    fn();
  } catch (const E&) {
    return;
  }
  throw std::runtime_error("expected rejection");
}

void layout_primitives() {
  Window w;
  auto popup = anchored()
                   .anchor(Anchor::topLeft)
                   .position({39, 19})
                   .offset({1, 1})
                   .position_mode(false)
                   .attach(false)
                   .snap_to_window()
                   .place({10, 10}, {0, 0, 40, 20});
  require(popup == Rect{30, 10, 10, 10}, "anchored clipping");
  auto menu = anchored().attach(Rect{80, 10, 15, 10}, Anchor::topRight).offset({2, 3});
  require(menu.place({20, 15}, {0, 0, 100, 90}) == Rect{58, 13, 20, 15}, "flip offset horizontally");
  menu.position_mode(true).attach(Rect{10, 65, 10, 10}, Anchor::bottomLeft);
  require(menu.place({20, 15}, {0, 0, 100, 90}, {5, 10, 40, 40}) == Rect{17, 57, 20, 15}, "local target above button");
  menu.position_mode(false).position({98, 98}).snap_to_window_with_margin(Edges::all(3));
  require(menu.place({20, 15}, {0, 0, 100, 90}) == Rect{77, 72, 20, 15}, "snap margins");
  auto hash = std::hash<std::string>{};
  require(hash("same") == hash(std::string("same")), "stable string hash in one process");
  require(heartbeat(.2f) > heartbeat(.7f) && turns(.5f) == degrees(180), "animation phases");
  Scene pick;
  Rect area{0, 0, 40, 20};
  w.insert_inspector_hitbox(pick, 3, area, "probe");
  w.commit(std::move(pick));
  w.toggle_inspector();
  require(w.is_inspector_picking() && w.debug_bounds("probe") == area, "inspector ready");
  w.dispatch({Kind::down, 2, 2});
  require(w.active_element_id() == 3 && w.with_inspector_state([](bool open, bool picking, Id id) {
    return open && !picking && id == 3;
  }),
          "inspector selection");
  w.start_picking();
  require(w.is_inspector_picking(), "inspector restart");
  App app;
  InspectorRegistry registry(app);
  registry.register_inspector_element(3, "probe");
  registry.set_inspector_renderer([](const Window&, Id id, std::string_view name) {
    Scene out;
    out.add({id, {0, 0, 10, 10}, std::string(name)});
    return out;
  });
  require(registry.render_inspector_states(w, 3).nodes.at(0).text == "probe" &&
              registry.render_inspector_states(w, 4).nodes.empty(),
          "inspector registry");
  w.request_autoscroll(area);
  require(w.take_autoscroll() == area && !w.take_autoscroll(), "autoscroll consumption");
  w.set_touch_prediction_enabled(true);
  require(w.touch_prediction_enabled(), "touch prediction");
  w.set_rem_size(13);
  require(w.with_rem_size(24,
                          [](Window& inner) {
                            return inner.rem_size();
                          }) == 24 &&
              w.rem_size() == 13 && auto_length().unit == Length::automatic &&
              std::abs(phi().to_pixels(10, 16) - 16.18034f) < .001f,
          "length scope");
  w.set_scale_factor(2);
  require(w.pixel_snap(1.4f) == 1.5f && w.pixel_snap_f64(-1.4) == -1.5 &&
              w.pixel_snap_bounds({1.4f, 2, 3, 4}) == Rect{1.5f, 2, 3, 4},
          "snap bounds");
  auto line = outline(2, area, yellow, 2);
  auto background = fill(1, area, transparent_white);
  require(line.borderColor == yellow.rgb() && line.borderWidth == 2 && background.fillOpacity == 0 &&
              quad(1, area, Rgba::unpack(0xff0000ff)).color == red.rgb(),
          "quad styles");
  auto leaf = canvas(background, [](float width) {
    return Metrics{width / 2, 4};
  });
  auto queried = container_query(leaf, [](float) {
    return Arrangement{Display::leaf};
  });
  require(queried.measure(12).height == 6 && queried.query(10).display == Display::leaf &&
              deferred(line).with_priority(7).into_element().deferredPaint,
          "layout callbacks");
  auto family = font_name_with_fallbacks("A", {"B", "C"});
  auto other = font_name_with_fallbacks_shared("D", family.fallbacks);
  require(family.primary.family == "A" && other.primary.family == "D" && other.fallbacks == family.fallbacks &&
              other.fallbacks->fallback_list().at(1) == "C" && font("E", 19).size == 19,
          "font fallback identity");
  auto variable = list({1, 2, 3}, 10, 20);
  auto rows = uniform_list(3, 10).render({0, 0, 40, 20}, [](size_t index) {
    return Element{index + 1, {}, "row"};
  });
  require(variable.item_count() == 3 && rows.nodes.size() >= 2 && rows.nodes[1].bounds.y == 10, "row placement");
  auto tile = pattern(4, 4, 2, red, blue);
  auto slash = pattern(4, 4, 2, red, blue, true);
  require(tile->bgra != slash->bgra && tile->bgra.at(2) == 255 && img(1, area, tile).image == tile, "pattern pixels");
  auto cache = ImageCache::retain_all();
  int reads = 0;
  auto load = [&] {
    ++reads;
    return tile;
  };
  require(cache->is_empty() && cache->use_asset("tile", load) == tile && cache->use_asset("tile", load) == tile &&
              cache->len() == 1 && reads == 1 && cache->remove("tile") && cache->is_empty(),
          "retained image");
  cache->use_asset("tile", load);
  cache->clear();
  require(cache->is_empty() && reads == 2, "cache flush");
  auto widget = div(7);
  widget.image_cache(cache);
  require(widget.with_image_cache(w,
                                  [&](Window& window) {
                                    return &window == &w;
                                  }) &&
              widget.interactivity().id == 7 && widget.request_layout().element->id == 7,
          "div scope");
  auto mode = profiling::DebugFrameOverlayMode::off;
  require(profiling::next(profiling::next(profiling::next(mode))) == mode, "overlay mode cycle");
}
void geometry() {
  layout_primitives();
  auto p = point(3, 4);
  auto s = size(6, 8);
  auto twice = [](float n) {
    return 2 * n;
  };
  require(p.magnitude() == 5 && p.map(twice) == Point{6, 8} && p.scale(2) == Point{6, 8} &&
              p.relative_to({1, 1}) == Point{2, 3} && p.max({2, 5}) == Point{3, 5} && p.min({4, 2}) == Point{3, 2} &&
              p.clamp({4, 1}, {8, 2}) == Point{4, 2},
          "point components");
  require(s.center() == p && s.map(twice) == Size{12, 16} && s.scale(2) == Size{12, 16} &&
              s.max({4, 9}) == Size{6, 9} && s.min({5, 10}) == Size{5, 8} && s.to_device_pixels(2).to_pixels(2) == s &&
              half(s) == Size{3, 4},
          "size components");
  auto b = bounds(p, s);
  require(b.left() == 3 && b.right() == 9 && b.top() == 4 && b.bottom() == 12 && b.half_perimeter() == 14 &&
              b.top_left() == p && b.top_right() == Point{9, 4} && b.bottom_right() == Point{9, 12} &&
              b.bottom_left() == Point{3, 12} && b.top_center() == Point{6, 4} && b.bottom_center() == Point{6, 12} &&
              b.left_center() == Point{3, 8} && b.right_center() == Point{9, 8} && b.center() == Point{6, 8},
          "bounds edges");
  require(b.contains(p) && !b.contains(b.bottom_right()) && b.localize({4, 6}) == Point{1, 2} &&
              b.is_contained_within({1, 2, 15, 17}) && b.space_within({1, 2, 15, 17}) == Edges{2, 7, 7, 2},
          "bounds containment");
  auto corner = Rect::Corner::bottomRight;
  require(Rect::from_anchor_and_size(corner, b.corner(corner), s) == b && Rect::from_corners(p, {9, 12}) == b &&
              Rect::centered_at({6, 8}, s) == b && b.centered({2, 2}) == Rect{5, 7, 2, 2},
          "anchored bounds");
  Rect empty{-1, -2, 0, 0};
  require(empty.is_empty() && b.united(empty) == Rect{-1, -2, 10, 14} && empty.join(b) == b && b.join(empty) == b &&
              b.intersects({5, 6, 10, 10}) && !b.intersects({9, 4, 3, 3}) &&
              b.intersect({5, 6, 10, 10}) == Rect{5, 6, 4, 6},
          "empty union and clipping");
  require(b.map(twice) == Rect{6, 8, 12, 16} && b.scale(2) == b.map(twice) && b.map_origin([](Point n) {
    return half(n);
  }) == Rect{1.5f, 2, 6, 8} &&
              b.map_size([](Size n) {
                return half(n);
              }) == Rect{3, 4, 3, 4} &&
              b.to_device_pixels(2).to_pixels(2) == b,
          "mapped bounds");
  auto all = Edges::all(2);
  require(b.extend(all) == b.dilate(2) && b.extend(all).inset(all) == b && Edges::zero() == Edges{} &&
              all.any([](float n) {
                return n == 2;
              }) &&
              all.max({1, 3, 1, 4}) == Edges{2, 3, 2, 4} && all.map(twice) == Edges::all(4) &&
              all.scale(2) == Edges::all(4),
          "edge transforms");
  Corners radii{1, 2, 3, 4};
  require(radii.max() == 4 && radii.corner(corner) == 3 && radii.map(twice) == radii.scale(2) &&
              radii.clamp_radii_for_quad_size({4, 8}) == Corners{1, 2, 2, 2} && Corners::all(4) == Corners{4, 4, 4, 4},
          "corner limits");
  std::array<Desktop, 2> desktops{};
  desktops[0].id = 7;
  desktops[0].bounds = b;
  desktops[1].primary = true;
  desktops[1].bounds = {0, 0, 100, 80};
  require(maximized_bounds(desktops, 7) == b && maximized_bounds(desktops, 42) == desktops[1].bounds &&
              maximized_bounds({}) == Rect{0, 0, 1024, 768},
          "display bounds fallback");
  require(invert(Axis::horizontal) == Axis::vertical && along(p, Axis::vertical) == 4 &&
              apply_along(s, Axis::horizontal, twice) == Size{12, 8} && is_center(Anchor::bottomCenter) &&
              is_bottom(Anchor::bottomLeft) && opposite(Anchor::topLeft) == Anchor::bottomRight &&
              other_side_along(Anchor::topLeft, Axis::vertical) == Anchor::bottomLeft,
          "orientation");
  units::Pixels value{-2.75f};
  require(value.abs().value == 2.75f && value.as_f32() == -2.75f && value.to_f64() == -2.75 && value.to_i32() == -2 &&
              value.signum() == -1 && value.round().value == -3 && value.ceil().value == -2 &&
              value.floor().value == -3 && value.pow(2).value == 7.5625f,
          "pixel math");
  auto scaled = value.scale(2);
  require(scaled.as_f32() == -5.5f && scaled.ceil().value == -5 && scaled.floor().value == -6 &&
              scaled.round().value == -6 && units::DevicePixels{4}.to_bytes(4) == 16,
          "device units");
  rejects<std::overflow_error>([] {
    (void)units::DevicePixels{-1}.to_bytes(4);
  });
  Window w;
  auto em = w.rem_size();
  require(units::Rems::from_pixels({em * 2}, w).to_pixels({em}).value == em * 2 && px(0).is_zero() &&
              px(10).to_rems(20) == .5f && rems(2).to_pixels(10, 20) == 40 && relative(.5f).to_pixels(10, 20) == 5,
          "length conversion");
  require(LengthSize::automatic().width.unit == Length::automatic && LengthSize::full().to_pixels(s, 16) == s &&
              LengthEdges::automatic().left.unit == Length::automatic &&
              LengthEdges{relative(.5f), px(3), px(0), px(1)}.to_pixels(s, 16) == Edges{4, 3, 0, 1} &&
              LengthCorners{relative(.5f), px(2), px(1), px(3)}.to_pixels(s, 16) == Corners{3, 2, 1, 3},
          "relative lengths");
  BoxPatch patch{1.0f, 2.0f, 3.0f, 4.0f};
  require(patch.is_some() && !BoxPatch{}.is_some() && patch.resolve(Rect{}) == Rect{1, 2, 3, 4} &&
              patch.resolve(Size{}) == Size{1, 2} && patch.resolve(Point{}) == Point{1, 2} &&
              patch.resolve(Edges{}) == Edges{1, 2, 3, 4} && patch.resolve(Corners{}) == Corners{1, 2, 3, 4},
          "geometry refinements");
  require(AvailableSpace{AvailableSpace::Kind::definite, 18}.min_size() == 18 &&
              AvailableSpace{AvailableSpace::Kind::maxContent, 18}.min_size() == 0,
          "available space");
}

template <class Flags>
void mask_properties(std::string_view first, std::string_view second, unsigned mask) {
  auto a = Flags::from_name(first).value(), b = Flags::from_name(second).value();
  auto all = Flags::all(), none = Flags::empty();
  require(a.bits() == 1 && b.bits() == 2 && all.bits() == mask && all.is_all() && none.is_empty() &&
              !Flags::from_name("UNKNOWN") && !Flags::from_bits(128) && Flags::from_bits_truncate(129) == a &&
              Flags::from_bits_retain(129).bits() == 129,
          "mask parsing");
  auto both = a | b;
  require(both.contains(a) && both.intersects(b) && !a.intersects(b) && both.intersection(a) == a &&
              both.difference(a) == b && both.symmetric_difference(b) == a && a.complement().bits() == (mask ^ 1u),
          "flag operations");
  none.insert(a);
  none.toggle(b);
  require(none == both && none.iter_names().at(1).first == second &&
              Flags::from_bits_retain(129).iter().at(1).bits() == 128,
          "flag iteration");
  none.remove(b);
  none.set(a, false);
  require(none.is_empty(), "clear flags");
}
void colors() {
  std::array<unsigned char, 4> partial{64, 32, 128, 128};
  swap_rgba_pa_to_bgra(partial);
  require(partial == std::array<unsigned char, 4>{255, 64, 128, 128}, "nearest straight alpha");
  auto commands = PathBuilder{}
                      .move_to({0, 1})
                      .line_to({2, 3})
                      .curve_to({4, 5}, {6, 7})
                      .cubic_bezier_to({8, 9}, {10, 11}, {12, 13})
                      .close()
                      .build()
                      .commands;
  require(commands.size() == 5 && commands[0].end.y == 1 && commands[1].end.x == 2 && commands[2].control1.x == 6 &&
              commands[2].end.y == 5 && commands[3].control2.x == 12 && commands[3].end.y == 9,
          "path argument order");
  SpriteAtlas atlas(16);
  int loads = 0;
  auto make = [&] {
    ++loads;
    return BgraImage::from_rgba(1, 1, {3, 4, 5, 255}).bitmap();
  };
  auto tile = atlas.get_or_insert_with("key", TextureKind::color, make);
  auto again = atlas.get_or_insert_with("key", TextureKind::color, make);
  require(atlas.max_texture_dimension() == 16 && tile.id == again.id && loads == 1 &&
              atlas.extract(tile)->bgra[0] == 5 && atlas.remove("key") && !atlas.valid(tile),
          "atlas ownership");
  auto svg = atlas.get_or_insert_svg_with("svg", 1, 1, [&](unsigned, unsigned) {
    return make();
  });
  require(atlas.valid(svg) && loads == 2, "SVG atlas");
  atlas.clear();
  require(!atlas.valid(svg), "atlas generation");
  mask_properties<DisplayChanges>("BOUNDS", "REFRESH_INTERVAL", 3);
  mask_properties<PopupConstraintAdjustment>("SLIDE_X", "SLIDE_Y", 63);
  auto color = Hsla::red().alpha(.5f);
  require(color.to_rgb().packed() == 0xff000080 && color.opacity(.5f).a == .25f && color.grayscale().s == 0 &&
              color.blend(Hsla::green()).to_rgb().packed() == 0x00ff00ff && Hsla::black().is_opaque() &&
              Hsla::transparent_black().is_transparent() && Hsla::white().to_rgb().packed() == 0xffffffff &&
              Hsla::blue().to_rgb().packed() == 0x0000ffff,
          "hsla");
  color.fade_out(.5f);
  std::mt19937 engine(42);
  require(color.a == .25f && opaque_strategy(engine).is_opaque() && opaque_grey(.2f, .4f).l == .2f, "opacity");
  require(red.blend(blue).packed() == blue.packed() && black.rgb() == 0 && white.rgb() == 0xffffff &&
              green.rgb() == 0x00ff00 && red.alpha(.5f).opacity(.5f).a == .25f,
          "rgba");
  auto solid = solid_background(red);
  Fill paint{solid};
  require(paint.color()->as_solid()->rgb() == red.rgb() && solid.color_space() == ColorSpace::srgb &&
              solid.opacity(0).is_transparent() && linear_color_stop(.25f, green).opacity(.5f).color.a == .5f,
          "fill");
  require(SharedString::new_static("ab") == SharedString("ab"), "shared value");
  SharedString name("a");
  require(name.as_str() == "a", "shared bytes");
  StylePatch base, top;
  base.opacity = .75f;
  top.opacity = .25f;
  top.wrap = false;
  top.grid_location_mut().row = 2;
  auto merged = base.refined(top);
  require(merged.is_some() && merged.is_superset_of(top) && !merged.subtract(top).is_some() &&
              merged.gridLocation->row == 2u && base.opacity == .75f,
          "style refinement");
  auto list = std::array{base, top};
  base.refine(top);
  Cascade layers;
  layers.base().opacity = .9f;
  auto id = layers.reserve();
  layers.set(id, top);
  require(layers.merged().opacity == .25f && base.wrap == false && StylePatch::from_cascade(list).opacity == .25f,
          "style cascade");
  auto colors = default_colors();
  App app;
  init_colors(app, true);
  require(Colors::get_global(app).background == Colors::dark().background &&
              colors.background == Colors::light().background &&
              colors.background != Colors::for_appearance(true).background,
          "colors");
  auto shadow = BoxShadow{}.blur_radius(4).spread_radius(-2);
  require(shadow.blur == 4 && shadow.spread == -2, "shadow parameters");
  std::array<unsigned char, 4> bytes{1, 2, 3, 255};
  rgba_premultiplied_to_bgra(bytes);
  require(bytes == std::array<unsigned char, 4>{3, 2, 1, 255}, "premultiplied channels");
  require(quad_depth_scale(3) == .25f && quad_depth(1, .25f) == .5f, "quad ordering");
}
void animation() {
  for (float damping : {5.f, 20.f, 32.f}) {
    SpringConfig model{100, damping, 1};
    SpringState initial{3, -1};
    auto settled = model.settle_time(initial, 4, .001f);
    require(
        model.canonical().first == 10 && settled > Tick{} && settled < Tick::max() &&
            model.is_settled(model.step(initial, 4, std::chrono::duration<float>(settled).count() + .01f), 4, .001f) &&
            SpringConfig{100, 0, 1}.settle_time(initial, 4, .001f) == Tick::max(),
        "conservative settling");
    auto half = model.step_ramp(initial, 4, 2, .25f);
    auto end = model.step_ramp(half, 4.5f, 2, .25f);
    auto full = model.step_ramp(initial, 4, 2, .5f);
    require(std::abs(end.position - full.position) < .0001f && std::abs(end.velocity - full.velocity) < .0001f,
            "moving spring subdivision");
    require(model.is_settled(model.step(initial, 4, 20), 4, .001f) && !model.is_settled({4, 1}, 4, .001f),
            "settling includes speed");
    rejects<std::invalid_argument>([&] {
      model.propagator(-1);
    });
  }
  require(!refresh_interval_from_hz(0) && refresh_interval_from_hz(50)->count() == .02, "display interval");
  require(Transformation::scale({2, 3}).matrix().apply({3, 5}) == Point{6, 15} &&
              Transformation::translate({3, 4}).matrix().apply({1, 2}) == Point{4, 6} &&
              Transformation::rotate(1).rotation == 1 && Transformation::alpha(.5f).opacity == .5f,
          "transform");
  auto end = Transformation{}.with_scaling({3, 5}).with_translation({4, 6}).with_rotation(2).with_alpha(.5f);
  TimedTransformation tween(Tick{100});
  tween.from({})
      .to(end)
      .alternate()
      .with_easing(Ease::smooth)
      .with_scale_easing(Ease::linear)
      .with_alpha_easing(Ease::linear)
      .with_translation_easing(Ease::linear)
      .with_rotation_easing(Ease::linear)
      .with_max_fps(25);
  auto mid = tween.sample(Tick{50});
  require(mid.opacity == .75f && mid.rotation == 1 && mid.translation == Point{2, 3} && mid.scaling == Size{2, 3} &&
              tween.sample(Tick{150}) == mid && tween.min_frame_interval()->count() == .04,
          "timed transform");
  FrameAnimationPhase phase{.75f};
  require(phase.clamp(.1f, .5f).value == .5f && phase.interpolate(0.f, 8.f) == 6 &&
              phase.interpolate_between(.5f, 1.f, 0.f, 10.f) == 5 &&
              phase.interpolate_between_clamped(.25f, .5f, 0.f, 8.f) == 8 &&
              FrameAnimationPhase{2}.interpolate_clamped(2.f, 3.f) == 3,
          "phase");
  require(
      linear(.25f) == .25f && quadratic(.5f) == .25f && ease_in_out(.25f) == .125f && ease_out_quint()(.5f) == .96875f,
      "easing");
}
void clock_cases() {
  TestScheduler virtualTime;
  auto client = virtualTime.foreground();
  auto runner = gpui::executor::LocalExecutor::for_session(client);
  auto timeout = std::move(runner.timer(Tick{12})).fallible();
  require(!runner.block_with_timeout(timeout, Tick{7}) && runner.now() == Tick{7}, "virtual timeout");
  runner.block_on(timeout);
  require(runner.now() == Tick{12}, "virtual timer resumes");
  std::string order;
  auto last = std::move(runner.spawn_when_idle([&] {
                order += "i";
              })).fallible();
  client.post([&] {
    order += "a";
  });
  runner.block_on(last);
  require(order == "ai", "virtual idle priority");
  TestClock limited;
  limited.set_timeout_ticks(1);
  auto session = limited.foreground();
  session.post([] {});
  limited.drain(session);
  session.post([] {});
  session.post([] {});
  rejects<std::runtime_error>([&] {
    limited.run();
  });
  limited.run();
  require(!limited.has_pending_tasks(), "exact scheduler budget");
  limited.release(session);
  rejects([&] {
    limited.post(session.id, [] {}, Tick{});
  });
  TestClock c;
  auto epoch = std::chrono::system_clock::time_point{};
  c.set_utc_now(epoch + Tick{100});
  c.advance(Tick{5});
  require(c.clock().utc() == epoch + Tick{105}, "utc");
  auto fg = c.foreground(), bg = c.background();
  std::string result;
  fg.post(
      [&] {
        result += 'F';
      },
      Tick{7});
  bg.post([&] {
    result += 'B';
  });
  require(c.pending_task_counts().at(fg.id) == 1 && c.has_pending_tasks() && c.tick_background_only() &&
              result == "B" && c.advance_clock_to_next_timer() && c.now == Tick{12},
          "next timer");
  c.run();
  require(result == "BF" && !c.has_pending_tasks(), "clock drain");
  auto executor = gpui::executor::LocalExecutor::for_session(fg);
  auto future = executor.spawn([] {
    return 42;
  });
  require(executor.is_test() && executor.session_id() == fg.id && !future.is_ready(), "local pending");
  c.advance_clock(Tick{1});
  require(future.get() == 42, "local task");
  c.release(fg);
  rejects([&] {
    fg.post([] {});
  });
  rejects([&] {
    (void)executor.spawn([] {});
  });
  auto stale = [] {
    TestScheduler old;
    return old.session();
  }();
  rejects([&] {
    stale.post([] {});
  });
  require(!stale.remaining() && !stale.foreground(), "destroyed scheduler");
  auto many = TestScheduler::many(3, [](TestScheduler& s) {
    return s.rng()();
  });
  require(many.size() == 3 && many.front() == TestScheduler::once([](TestScheduler& s) {
                                return s.rng()();
                              }) &&
              many[1] != many[2],
          "deterministic seeds");
  TestRuntime runtime(7);
  auto scheduler = runtime.scheduler();
  scheduler->with_seed(5).set_timeout_ticks(50);
  require(scheduler->rng()() == std::mt19937(5)(), "scheduler seed");
  scheduler->background().post([] {}, Tick{1});
  rejects([&] {
    runtime.finish();
  });
  scheduler->run_with_clock_advancement();
  runtime.finish();
  require(!runtime.scheduler(), "runtime cleanup");
  SharedRng random(18), copy(18);
  require(random.random() == copy.lock([](auto& r) {
    return r();
  }) && random.random_bool(1) &&
              random.random_range(5, 6) == 5 && !random.random_ratio(0, 2),
          "shared random");
  bool late = false;
  auto released = [&] {
    auto client = TestAppContext::for_test(scheduler, "temporary");
    auto executor = client.executor();
    executor.post([&] {
      late = true;
    });
    return executor;
  }();
  scheduler->run();
  require(!late && !released.remaining(), "released client cancels work");
  rejects([&] {
    released.post([] {});
  });
  auto handle = TestAppContext::for_test(scheduler, "clock");
  handle.set_num_cpus(4);
  handle.set_block_on_ticks(100);
  handle.forbid_parking();
  handle.forbid_blocking_threads();
  require(!handle.scheduler().blocking && !scheduler->parking_allowed() && scheduler->num_cpus_override() == 4 &&
              scheduler->limit == 100,
          "scheduler policy");
  handle.allow_parking();
  handle.allow_blocking_threads();
  require(scheduler->parking_allowed() && scheduler->blocking && !handle.simulate_random_delay(), "restore policy");
  std::promise<int> done;
  auto pending = done.get_future();
  handle.executor().post(
      [&] {
        done.set_value(13);
      },
      Tick{2});
  auto before = scheduler->now;
  require(handle.block_test(pending) == 13 && scheduler->now == before + Tick{2}, "blocking virtual timer");
  int attempts = 0;
  run_test(
      std::array<uint32_t, 2>{31, 42},
      [&](TestAppContext& context) {
        if (!attempts++)
          throw std::runtime_error("retry");
        auto seed = attempts == 2 ? 31u : 42u;
        require(context.rng()() == std::mt19937(seed)(), "repeatable seed");
      },
      1);
  require(attempts == 3, "bounded retry");
  run_test_once(19, [](TestAppContext& a) {
    require(a.rng()() == std::mt19937(19)(), "single seed");
  });
}

struct SurfaceProbe : View {
  int clicks = 0, actions = 0, keys = 0, steps = 0, access = 0;
  std::string input;
  std::optional<Event::Scroll> wheel;
  Scene render(float width, float height, Id) override {
    Scene out;
    Element n{11, {0, 0, width, height}, ""};
    n.color = 0xff0000;
    n.radius = 0;
    n.debugSelector = "probe";
    n.on_click([this](const Event&) {
      ++clicks;
    });
    out.add(n);
    return out;
  }
  void event(const Event& e, Id) override {
    if (e.kind == Kind::key_down)
      ++keys;
    if (e.kind == Kind::input)
      input += e.text;
    if (e.kind == Kind::menu_action)
      actions += int(e.code);
    if (e.scroll)
      wheel = e.scroll;
  }
  std::string title() const override { return "Probe"; }
  bool animating() const override { return steps < 2; }
  void tick(Tick) override { ++steps; }
  void accessibility_active(bool enabled) override { access += enabled ? 1 : -1; }
};
void visual() {
  auto assets = std::make_shared<ImageAssets>();
  auto instance = VisualTestAppContext::with_asset_source(VisualTestPlatform{}, assets);
  require(instance.application_handle().assets() == assets, "visual asset identity");
  auto probe = std::make_shared<SurfaceProbe>();
  auto w = instance.open_offscreen_window({32, 24}, probe);
  w->simulate_capslock_change(true);
  require(w->platform_window().capslock(), "caps lock change");
  instance.wait_for_animations();
  require(probe->steps == 2 && w->window_title() == "Probe", "animation settlement");
  w->simulate_scale_factor_change(2);
  auto bytes = instance.capture_screenshot(*w);
  require(bytes.size() == 64 * 48 * 4 && bytes[(24 * 64 + 32) * 4 + 2] > 245, "scaled target readback");
  w->simulate_resize({20, 18});
  w->simulate_visual_viewport_change({1, 2, 1, 2}, {0, 0, 0, 4});
  auto shot = instance.capture_screenshot(*w);
  require(shot.size() == 40 * 36 * 4 && w->debug_bounds("probe")->w == 18 && w->debug_bounds("probe")->h == 12,
          "resized viewport");
  w->simulate_visual_viewport_change({}, {});
  w->simulate_decorations_change();
  require(w->simulate_scheduled_frame() && !w->simulate_scheduled_frame(), "frame coalescing");
  w->simulate_frame_request();
  int callbacks = 0;
  w->on_next_frame([&] {
    ++callbacks;
  });
  w->run_next_frame_callbacks();
  require(callbacks == 1 && w->simulate_scheduled_frame() && callbacks == 1, "frame callbacks once");
  w->simulate_move_to_display(9);
  require(w->display() == 9, "display move");
  w->simulate_active_status_change(true);
  w->deactivate_window();
  w->simulate_accessibility_activation(true);
  w->set_document_path("file.txt");
  w->preview_file("preview.txt");
  require(!w->is_active() && probe->access == 1 && w->document_path() == "file.txt" &&
              w->previewed_file()->first == "preview.txt",
          "visual metadata");
  instance.simulate_mouse_move(*w, {2, 2});
  require(w->mouse_position() == Point{2, 2}, "mouse move");
  w->dispatch_mouse_move({4, 4});
  require(w->mouse_position() == Point{4, 4}, "window move event");
  instance.simulate_mouse_down(*w, {5, 5});
  instance.simulate_mouse_up(*w, {5, 5});
  instance.simulate_click(*w, {6, 6});
  require(probe->clicks == 2, "button sequence");
  instance.dispatch_action(*w, 8);
  instance.dispatch_keystroke(*w, parse_stroke("ctrl-a"));
  instance.simulate_keystrokes(*w, "b c");
  instance.simulate_input(*w, "typed");
  Event input{Kind::input};
  input.text = "!";
  instance.simulate_event(*w, input);
  require(probe->input == "typed!" && probe->keys == 3 && probe->actions == 8, "keyboard and action");
  Event space{Kind::key_down};
  space.code = 32;
  w->dispatch_event(space);
  space.repeat = true;
  w->dispatch_event(space);
  space.kind = Kind::key_up;
  space.repeat = false;
  w->dispatch_event(space);
  require(probe->clicks == 3, "keyboard activation through test window");
  w->simulate_scroll({3, 3}, ScrollDelta{ScrollDelta::Unit::pages, {0, 1}}, 12);
  require(probe->wheel && probe->wheel->dy == 18, "page delta on resized view");
  auto entity = instance.update([](App& a) {
    return Entity<int>(a, 1);
  });
  instance.executor().post(
      [&] {
        instance.update([&](App& a) {
          entity.write(a, 7);
        });
      },
      Tick{5});
  require(instance.wait_for(
              entity,
              [](int v) {
                return v == 7;
              },
              Tick{9}),
          "wait for value");
  instance.set_global(42);
  instance.update_global<int>([](int& v) {
    ++v;
  });
  instance.advance_clock(Tick{4});
  instance.run_until_parked();
  require(instance.has_global<int>() && instance.read([](const App& a) {
    return a.global<int>();
  }) == 43 && instance.platform().window(0) == w,
          "visual app services");
  auto second = instance.open_offscreen_window_default(std::make_shared<EmptyView>());
  require(second->window_bounds().bounds.w == 640, "default width");
  auto shared = VisualTestPlatform::connected_for_visual_test(Mode::warp);
  VisualTestAppContext sibling(shared);
  bool pending = false;
  sibling.executor().post([&] {
    pending = true;
  });
  instance.run_until_parked();
  require(!pending, "visual sessions isolated");
  sibling.run_until_parked();
  require(pending, "visual session live");
  auto independent = visual_test_platform().build();
  require(independent.application_handle().is_test(), "visual test builder");
  Layout node{};
  node.element.emplace(Element{12, {}, "test"});
  node.style.height = 8;
  auto scene = draw_element_for_test(node, {2, 3}, {20, 8});
  require(scene.nodes.front().bounds.top_left() == Point{2, 3}, "standalone test element");
}
void simulation() {
  using Config = RandomizedElementTreeConfig;
  using Tree = RandomizedElementTree;
  Config cfg(5, 4);
  cfg.with_paint(TreePaint::plain)
      .with_paths(true)
      .with_topology(TreeTopology::wide)
      .with_entity_density(1)
      .with_handler_density(1)
      .with_animation_density(1)
      .with_cached_views(true)
      .with_deferred_views(true)
      .with_hover_styles(true);
  require(cfg.seed == 5 && cfg.element_count == 4 && cfg.entity_density == 1 && cfg.handler_density == 1 &&
              !is_tall(cfg.topology) && cfg.paint == TreePaint::paths && cfg.cached && cfg.deferred && cfg.hover &&
              Config::controls(1, 1).paint == TreePaint::controls &&
              Config::workspace(1, 2).paint == TreePaint::workspace && Config::oracle(1).paint == TreePaint::oracle,
          "random fixture options");
  rejects<std::invalid_argument>([&] {
    cfg.with_handler_density(1.1);
  });
  Tree tree(cfg);
  auto snapshot = tree.snapshot();
  auto replay = Tree::from_snapshot(snapshot);
  require(tree.animating() && snapshot.descendant_count() == 4 && snapshot.entity_count() == 4 &&
              snapshot.handler_count() == 4 && snapshot.max_depth() == 1 &&
              replay.random_element_id() == tree.random_element_id() && replay.apply_random_mutation() == tree.mutate(),
          "fixture deterministic replay");
  Tree simple(1, 0);
  require(!simple.random_element_id() && !simple.remove_child(), "empty mutation");
  auto key = simple.insert_child();
  auto before = simple.snapshot().nodes.at(0).element;
  simple.alternate_element_color(key);
  require(simple.snapshot().nodes.at(0).element.color != before.color, "color mutation");
  simple.recolor_children(1);
  simple.resize_control();
  auto modified = simple.snapshot().nodes.at(0).element;
  require(modified.color == before.color && modified.bounds.w != before.bounds.w, "fixture resize");
  simple.control_update(1);
  simple.workspace_update(2);
  simple.toggle_shared_style();
  auto state = simple.snapshot();
  require(state.nodes[0].element.bounds.w == before.bounds.w && state.nodes[0].element.color != before.color &&
              state.shared,
          "fixture workspace update");
  simple.apply_mutation(Tree::Mutation::churn);
  require(simple.snapshot().element_ids().at(0) != key && simple.remove_child().has_value() &&
              simple.snapshot().descendant_count() == 0,
          "fixture churn and removal");
  std::shared_ptr<TextSystem> engine = windows_text();
  auto assets = std::make_shared<ImageAssets>();
  int creations = 0;
  auto app = TestAppContext::builder()
                 .with_seed(7)
                 .with_name("parent")
                 .with_assets(assets)
                 .with_text_system(engine)
                 .with_renderer_factory([&] {
                   ++creations;
                   return std::make_unique<Recorder>();
                 })
                 .build();
  require(
      app.rng()() == std::mt19937(7)() && app.text_system() == engine && app.application_handle().assets() == assets,
      "configured services");
  auto isolated = app.new_app();
  auto sample = isolated.add_empty_window();
  require(isolated.open_windows().size() == 1 && isolated.to_async().is_test(), "isolated app");
  bool posted = false;
  require(isolated.foreground_executor().post([&] {
    posted = true;
  }),
          "test app foreground");
  auto value = isolated.spawn([](App& a) {
    return a.is_main_thread();
  });
  auto worker = isolated.spawn_blocking([] {
    return 17;
  });
  isolated.tick();
  require(posted && value.get() && worker.get() == 17, "test app dispatch");
  isolated.quit();
  require(!sample->is_open() && isolated.open_windows().empty(), "test quit");
  auto other = app.new_app_builder().build();
  require(other.text_system() == engine && &app.scheduler() == &other.scheduler() &&
              app.executor().id != other.executor().id,
          "new application session");
  app.set_name("renamed");
  app.disable_accessibility();
  require(app.test_function_name() == "parent" && app.get_name() == "renamed" && app.read([](const App& a) {
    return a.get_name() == "renamed" && !a.accessibility_enabled();
  }),
          "application identity");
  auto w = app.add_window(std::make_shared<EmptyView>());
  auto image = app.capture_screenshot(*w, Mode::warp);
  require(creations == 2 && image.size() == 640 * 480 * 4, "configured recorder");
  auto& platform = app.platform();
  PlatformInfo info{};
  info.application = "fixture";
  platform.set_platform_info(info);
  platform.set_app_identity("fixture");
  require(!info.is_mac() && platform.platform_info().application == "fixture" && platform.app_identity() == "fixture",
          "platform identity");
  auto prompt = platform.prompt("confirm", {"OK"});
  require(platform.pending_prompt() == "confirm", "pending question");
  platform.simulate_prompt_answer(0);
  require(prompt.get() == 0 && !platform.pending_prompt(), "answered question");
  int replies = 0;
  platform.on_response([&](std::string key, std::string action) {
    if (key == "first" && action == "ack")
      ++replies;
  });
  platform.show_system_notification("first", "hello");
  platform.show_system_notification("second", "world");
  require(platform.simulate_system_notification_response("first", "ack") &&
              !platform.simulate_system_notification_response("first", "ack") && replies == 1 &&
              platform.dismiss_system_notification("second") && platform.shown_system_notifications().size() == 2 &&
              platform.dismissed_system_notifications().at(0) == "second",
          "notification consumption");
  platform.set_idle_sleep_prevention_fails(true);
  auto denied = platform.prevent_idle_sleep(app.executor());
  app.tick();
  rejects<std::runtime_error>([&] {
    (void)denied.get();
  });
  auto source = app.update([](App& a) {
    return Entity<int>(a, 2);
  });
  auto emitter = app.update([](App& a) {
    return Events<int>(a);
  });
  auto stream = app.events(source, emitter);
  auto changes = app.notifications(source);
  auto start = app.scheduler().now;
  app.update([&](App& a) {
    a.defer(
        [&] {
          emitter.emit(a, 4);
          source.write(a, 5);
        },
        start + Tick{3});
  });
  require(app.next_event(stream, Tick{15}) == 4 && app.scheduler().now == start + Tick{3} &&
              app.next_notification(changes) &&
              app.condition(
                  source,
                  [](int n) {
                    return n == 5;
                  },
                  Tick{1}),
          "first scheduled deadline");
  auto root = app.open_headless_window(8);
  AnyWindowHandle erased(root);
  auto child = erased.build_entity<int, int>([](EntityId, Window&, App&) {
    return 13;
  });
  erased.update<int>([](int& n, Window&, App&) {
    n += 2;
  });
  erased.read<int>([](int n, const Window&) {
    require(n == 10, "erased root");
  });
  require(erased.downcast<int>() && !erased.downcast<float>() && erased.window_id() == root.window_id() &&
              !erased.root_entity_type_name().empty() && root.root().id() == root.entity().id(),
          "erased identity");
  app.update([&](App& a) {
    child.read(a, [](int n) {
      require(n == 13, "erased construction");
    });
  });
  require(app.background_executor()
                  .submit([] {
                    return 7;
                  })
                  .get() == 7,
          "fixture worker");
}

void resources() {
  std::string xml =
      R"(<svg width="10" height="5" xmlns="http://www.w3.org/2000/svg"><rect width="10" height="5" fill="red"/></svg>)";
  Svg icon;
  icon.data(xml);
  ParsedSvg parsed(xml);
  require(parsed.intrinsic_size() == Size{10, 5} && icon.intrinsic_size() == Size{10, 5} &&
              parsed.render(10, 5)->bgra == icon.render(10, 5)->bgra && icon.render(10, 5)->bgra.at(3) == 255,
          "SVG parsed and direct rendering");
  ImageDecoder decoder;
  auto encoded = EncodedImage::from_bytes(ImageFormat::svg, {xml.begin(), xml.end()});
  auto alias = encoded;
  auto exts = decoder.supported_extensions();
  require(!encoded.empty() && encoded.id() == alias.id() && encoded.bytes().size() == xml.size() &&
              encoded.format() == ImageFormat::svg && decoder.formats().size() == 9 &&
              std::find(exts.begin(), exts.end(), "svg") != exts.end() &&
              from_mime_type(mime_type(encoded.format())) == ImageFormat::svg && extension(encoded.format()) == "svg",
          "encoded image format");
  int decoded = 0;
  decoder.extensions["image/svg+xml"] = [&](std::span<const unsigned char> bytes, std::stop_token, DecodeLimits) {
    require(bytes.size() == xml.size(), "decoder receives complete asset");
    ++decoded;
    if (decoded == 1)
      alias.remove_asset();
    return parsed.render(10, 5);
  };
  encoded.claim_asset();
  alias.claim_asset();
  require(encoded.use_render_image(decoder) && !encoded.is_asset_cached(), "evicted while decoding");
  auto cached = alias.use_render_image(decoder);
  require(cached && encoded.get_render_image() == cached && encoded.use_render_image(decoder) == cached &&
              decoded == 2 && !alias.release_asset() && encoded.is_asset_cached() && encoded.release_asset() &&
              !alias.is_asset_cached(),
          "image claims and eviction");
  rejects([&] {
    alias.release_asset();
  });
  ImageAssets assets;
  assets.decoder = decoder;
  assets.mime = "image/svg+xml";
  assets.reader = [&](std::string_view, std::stop_token) {
    return std::vector<unsigned char>(xml.begin(), xml.end());
  };
  assets.enumerate = [](std::string_view) {
    return std::vector<std::string>{"icon"};
  };
  require(assets.list("/").at(0) == "icon" && assets.load("icon") && assets.is_asset_cached("icon") &&
              assets.remove_asset("icon") && !assets.is_asset_cached("icon"),
          "asset cache lifecycle");
  auto engine = windows_text();
  require(Svg::measure_text_width(*engine, "test", 16) > 0, "SVG text measurement");
  PaintedPath painted(9, {0, 0, 10, 5}, icon.render(10, 5));
  Scene paths;
  painted.append_to(paths);
  require(painted.tile_count() > 0 && paths.nodes.at(0).id == 9, "path tiles");
  AtlasTextureList<int> slots;
  auto slot = slots.insert(5);
  slots.iter_mut()[slot] = 8;
  require(slots.drain().at(slot) == 8 && slots.iter_mut().empty(), "atlas storage");
  auto okay = PromptButton::ok(), cancel = PromptButton::cancel();
  auto prompt = fallback_prompt_renderer(PromptLevel::warning, "Continue?", "Choose", {okay, cancel});
  auto context = TestAppContext::single();
  auto surface = context.open_window({240, 120}, prompt.view);
  surface->force_frame();
  surface->simulate_click({10, 100});
  surface->simulate_close();
  require(prompt.response.get() == 0, "first prompt answer wins");
  auto dismissed = fallback_prompt_renderer(PromptLevel::info, "Question", "", {okay, cancel});
  Event escape{Kind::key_down};
  escape.code = 27;
  dismissed.view->event(escape, 0);
  require(dismissed.response.get() == 1, "prompt cancellation index");
  auto orphan = fallback_prompt_renderer(PromptLevel::critical, "Question", "", {okay});
  auto stale = orphan.view->render(200, 100, 0);
  orphan.view.reset();
  stale.nodes.back().clickHandler(Event{Kind::activate});
  require(!orphan.response.get(), "dropped prompt cancels with retained scene");
  require(okay.label() == "OK" && !okay.is_cancel() && cancel.label() == "Cancel" && cancel.is_cancel(),
          "prompt semantics");
  auto action = MenuItem::action("Print", 2);
  action.set_checked(true);
  auto owned = action.owned();
  action.disabled();
  auto submenu = MenuItem::os_submenu("System", {MenuItem::os_action("Quit", 3)});
  Menu menu({action, MenuItem::separator(), submenu, MenuItem::submenu("More", {owned})});
  auto original = menu.owned();
  menu.disabled();
  require(owned.is_checked() && !owned.is_disabled() && original[0].is_disabled() && original[1].id == 0 &&
              original[1].title.empty() && original[2].children.at(0).id == 3 && original[3].enabled &&
              menu.items()[3].is_disabled(),
          "menu ownership");
  require(!PaddedBool32{}.as_bool() && PaddedBool32{2}.as_bool(), "GPU boolean values");
  auto empty = AsyncBody::empty();
  std::istringstream text("abc");
  auto stream = AsyncBody::from_reader(text);
  auto raw = AsyncBody::from_bytes({0, 5});
  require(empty.view().empty() && stream.view().size() == 3 && stream.view()[1] == 'b' && raw.view()[1] == 5,
          "HTTP body");
  CustomHeaders headers;
  require(headers.is_empty(), "new headers");
  headers.set("x-example", "1");
  require(headers.iter().size() == 1, "request headers");
  auto fake = FakeHttpClient::create([](const HttpRequest& r) {
    return HttpResponse{r.post && r.body.view().size() == 2 && !r.headers.is_empty() ? 201u : 400u, {}};
  });
  require(fake->as_fake() == fake.get() && fake->post_json("fixture", "{}").status == 201 && !fake->proxy() &&
              !fake->user_agent().empty(),
          "JSON POST");
  HttpClientWithProxy proxied(fake, "http://localhost:8080");
  require(proxied.as_fake() == fake.get() && proxied.proxy() == "http://localhost:8080" &&
              proxied.user_agent() == fake->user_agent() && proxied.post_json("fixture", "{}").status == 201,
          "explicit proxy metadata");
  auto direct = HttpClientWithProxy::new_url(fake, std::nullopt);
  require(!direct.proxy() && direct.as_fake() == fake.get(), "explicit direct transport");
  rejects<std::invalid_argument>([&] {
    (void)HttpClientWithProxy::new_url(fake, "invalid");
  });
  auto scoped = HttpClientWithUrl::new_url(fake, "https://example.invalid", "http://localhost:8080");
  require(scoped.proxy() == proxied.proxy() && scoped.get("data").status == 400, "base URL transport");
  HttpClientWithUrl client(fake, "https://example.invalid/base/");
  require(client.base_url() == "https://example.invalid/base" &&
              client.build_url("/test") == "https://example.invalid/base/test",
          "relative URL");
  client.set_base_url("https://example.invalid");
  rejects([&] {
    (void)client.build_url("//invalid");
  });
  fake->replace_handler([](const HttpRequest& req) {
    return HttpResponse{req.redirect ? 302u : 200u, {}};
  });
  HttpRequest request{client.build_url("x")};
  request
      .when(true,
            [](auto& r) {
              r.follow_redirects();
            })
      .when_some(std::optional{23}, [](auto& r, int n) {
        r.timeout(Tick{n});
      });
  require(request.limit == Tick{23} && fake->send(request).status == 302 && client.get("x").status == 200,
          "HTTP options");
  require(FakeHttpClient::with_200_response({8})->get("x").bytes.at(0) == 8 &&
              FakeHttpClient::with_404_response()->get("x").status == 404,
          "fake status");
  rejects<std::runtime_error>([] {
    (void)BlockedHttpClient{}.get("unreachable");
  });
  Application application;
  auto handle = application.with_http_client(fake)
                    .with_assets([](std::string_view, std::stop_token) {
                      return std::vector<unsigned char>{1, 2};
                    })
                    .with_image_decoder(ImageDecoder{})
                    .with_restart_arguments({"--test"})
                    .with_clipboard_image_preferences(ClipboardImagePreferences{ImageFormat::bmp})
                    .run_embedded([](App&) {});
  require(handle.http_client() == fake && handle.assets()->reader("x", {}).at(1) == 2 &&
              application.text_system() == handle.text_system() &&
              &application.background_executor() == &handle.background_executor(),
          "shared resources");
  int count = 0;
  require(application.foreground_executor().post([&] {
    ++count;
  }),
          "app queue");
  handle.pump();
  require(count == 1, "application dispatch");
  auto rgba = BgraImage::from_rgba(1, 1, {4, 5, 6, 255});
  require(rgba.as_bytes()[0] == 6 && rgba.size() == std::pair{1u, 1u}, "straight alpha");
  auto bgra = BgraImage::from_bgra(1, 1, {6, 5, 4, 255});
  bgra.pixels()[0] = 9;
  require(std::move(bgra).into_bytes().at(0) == 9, "owned bytes");
  for (unsigned alpha = 1; alpha <= 255; ++alpha) {
    auto c = static_cast<unsigned char>(alpha);
    auto result = BgraImage::from_premultiplied_bgra(1, 1, {c, c, c, c});
    require(result.as_bytes()[0] == 255 && result.as_bytes()[1] == 255 && result.as_bytes()[2] == 255 &&
                result.as_bytes()[3] == alpha,
            "unpremultiply white");
  }
  auto a = ImageFrame::from_rgba(1, 1, {4, 5, 6, 255});
  auto b = ImageFrame::from_bgra(1, 1, {6, 5, 4, 255});
  require(a.size() == std::pair{1u, 1u} && a.as_bytes()[0] == 6 && b.as_bytes()[2] == 4, "frame conversion");
  a.duration = Tick{15};
  b.duration = Tick{25};
  auto sequence = ImageSequence::from_frames({a, b});
  require(sequence.frame_count() == 2 && sequence.size(0) == a.size() && sequence.frame_duration(1) == Tick{25} &&
              sequence.delay(0) == Tick{15} && sequence.as_bytes(0).value()[0] == 6 && !sequence.as_bytes(2),
          "frame index and duration");
  ClipboardString saved("abc");
  saved.with_json_metadata("[1]");
  require(saved.text() == "abc" && saved.metadata_json() == "[1]" &&
              ClipboardString::text_hash("abc") != ClipboardString::text_hash("abd") &&
              std::move(saved).into_text() == "abc",
          "clipboard text");
  auto item = ClipboardItem::new_string_with_metadata("a", "[]");
  require(item.metadata() == "[]" && item.entries().size() == 1 && item.text() == "a" &&
              ClipboardItem::new_string("b").into_entries().size() == 1 &&
              ClipboardItem::new_image(a.image).native().image == a.image,
          "clipboard variants");
  ClipboardImagePreferences prefs{ImageFormat::bmp};
  require(prefs.formats().front() == ImageFormat::bmp, "preferred format");
  require(ContentMask{{0, 0, 10, 12}}.intersect({{3, 4, 12, 10}}).scale(2).bounds == Rect{6, 8, 14, 16},
          "mask intersection");
  PlatformFrameSignal signal;
  signal.record(Tick{5});
  require(signal.take() == Tick{5} && !signal.take(), "signal once");
  signal.capture();
  require(signal.take().has_value(), "capture signal");
  auto centered = WindowBounds::centered({0, 0, 30, 40}, {10, 12});
  require(centered.get_bounds() == Rect{10, 14, 10, 12} && Tiling::tiled().effective(Edges::all(1)) == Edges{},
          "window insets");
}

void scheduler_cases() {
  App app;
  Scheduler scheduler(app, 2);
  auto fg = scheduler.foreground_executor();
  auto& bg = scheduler.background_executor();
  require(scheduler.is_main_thread() && scheduler.num_cpus() == 2 && bg.is_main_thread() && bg.num_cpus() == 2 &&
              !bg.is_test(),
          "executor ownership");
  auto here = std::this_thread::get_id();
  auto worker = [&] {
    return std::this_thread::get_id() != here;
  };
  auto before = bg.now();
  auto wall = bg.utc_now();
  auto priorityWorker = bg.spawn_with_priority(ThreadPriority::normal, worker);
  auto regular = bg.submit(worker);
  auto blocking = bg.spawn_blocking(worker);
  auto realtime = bg.spawn_realtime(worker);
  auto named = bg.dedicated().name("gpui-route").with_priority(ThreadPriority::normal).spawn(worker);
  auto dedicated = bg.dedicated_executor();
  auto thread = dedicated
                    .submit([] {
                      return std::this_thread::get_id();
                    })
                    .get();
  require(thread != here &&
              dedicated
                      .submit([] {
                        return std::this_thread::get_id();
                      })
                      .get() == thread &&
              named.get() && realtime.get() && blocking.get() && regular.get() && priorityWorker.get(),
          "worker routes and dedicated thread identity");
  bg.timer(Tick{}).get();
  rejects<std::invalid_argument>([&] {
    (void)bg.timer(Tick{-1});
  });
  require(bg.now() >= before && wall.time_since_epoch().count() > 0 && &bg.scheduler_executor() == &bg,
          "clock and scheduler identity");
  PriorityChannel<int> closed;
  closed.send(5);
  closed.send(7, 2);
  closed.send(6);
  closed.close();
  require(closed.receive() == 7, "blocking priority pop");
  std::vector<int> tail;
  closed.iter([&](int n) {
    tail.push_back(n);
  });
  require(tail == std::vector<int>{5, 6} && !closed.receive(), "drain then stop");
  auto a = scheduler.schedule_background(worker);
  auto b = scheduler.schedule_background_with_priority(ThreadPriority::normal, worker);
  auto c = scheduler.schedule_blocking(worker);
  require(a.get() && b.get() && c.get() &&
              !scheduler
                   .schedule_background([&] {
                     return bg.is_main_thread();
                   })
                   .get(),
          "worker dispatch");
  std::string order;
  auto normal = scheduler.schedule_local([&] {
    order += "n";
  });
  auto priority = fg.scheduler_executor().spawn_with_priority(10, [&] {
    order += "p";
  });
  auto idle = fg.to_send().spawn_when_idle([&] {
    order += "i";
  });
  auto signal = fg.to_send().spawn([&] {
    order += "s";
  });
  app.pump();
  normal.get();
  priority.get();
  idle.get();
  signal.get();
  require(order == "pnsi", "foreground order");
  auto local = gpui::executor::LocalExecutor(app);
  auto abandoned = [] {
    App temporary;
    return ForegroundExecutor(temporary);
  }();
  rejects([&] {
    (void)abandoned.idle_time_remaining();
  });
  auto result = fg.spawn([] {
    return 32;
  });
  require(fg.idle_time_remaining() == Tick{} && fg.block_on(result) == 32, "foreground pump");
  std::promise<int> deferred;
  auto pending = deferred.get_future();
  require(!fg.block_with_timeout(pending, Tick{}), "timeout leaves future pending");
  deferred.set_value(8);
  require(fg.block_with_timeout(pending, Tick{}) && pending.get() == 8, "ready without pumping");
  auto timer = scheduler.timer(Tick{});
  scheduler.block_on(timer);
  require(&scheduler.clock() == &scheduler && !scheduler.as_test(), "real scheduler clock");
  auto lazy = std::move(local.spawn_when_idle([] {
                return 3;
              })).fallible();
  require(local.block_on(lazy) == 3, "local idle task");
  auto task = local.spawn([] {
    return 71;
  });
  require(!local.is_test() && !task.is_ready(), "local deferred");
  app.pump();
  require(task.get() == 71, "local completion");
  auto completed = gpui::executor::Task<int>::ready(5);
  auto converted = gpui::executor::Task<int>::from_async_task(std::move(completed).fallible());
  require(converted.is_ready() && converted.get() == 5, "task conversion");
  rejects([&] {
    (void)gpui::executor::LocalExecutor::spawn_with_dispatch(
        [] {
          return 0;
        },
        [](Job) {
          return false;
        });
  });
  ThreadedDispatcher dispatcher(app);
  std::string dispatchOrder;
  require(dispatcher.dispatch_on_main_thread_when_idle([&] {
    dispatchOrder += "i";
  }) && dispatcher.dispatch_on_main_thread([&] {
    dispatchOrder += "m";
  }) && dispatcher.dispatch_blocking(worker).get(),
          "dispatcher routes");
  dispatcher.run_until_idle();
  require(dispatchOrder == "mi", "idle after main");
  int ran = 0;
  dispatcher.timer(
      Tick{1},
      [&] {
        ran = 1;
      },
      Tick{});
  dispatcher.cancel_pending_timers();
  require(!dispatcher.debug_state(), "cancel timers");
  require(dispatcher.dispatch([&] {
    ran += 2;
  }),
          "dispatch");
  dispatcher.run_ready_main_tasks(Tick{1});
  dispatcher.run_until_idle(Tick{1});
  require(ran == 2 && dispatcher.spawn_dedicated_thread(worker).get(), "cancelled timers stay cancelled");
  PriorityChannel<int> pipe;
  require(pipe.is_empty() && pipe.send(8, 0) && pipe.spin_send(9, 1) && pipe.spin_try_pop() == 9, "priority order");
  pipe.send(10, 0);
  std::vector<int> values;
  pipe.try_iter([&](int n) {
    values.push_back(n);
  });
  pipe.close();
  require(values == std::vector<int>{8, 10} && !pipe.try_pop() && !pipe.send(12), "FIFO and close");
}

void entities() {
  ApplicationHandle app;
  auto async = app.to_async();
  require(!async.is_test() && !async.has_global<int>() && !async.try_read_global<int>([](int n) {
    return n;
  }) && async.read_default_global<int>([](int n) {
    return n;
  }) == 0,
          "async defaults");
  async.update_global<int>([](int& n) {
    n = 6;
  });
  require(async.read_global<int>([](int n) {
    return n;
  }) == 6 && async.background_executor().get() == &app.background_executor(),
          "async resources");
  int signals = 0;
  auto events = async.update([](App& a) {
    return Events<int>(a);
  });
  auto watch = async.subscribe(events, [&](int n) {
    signals += n;
  });
  async.update([&](App& a) {
    events.emit(a, 9);
  });
  require(signals == 9, "async subscription before return");
  require(async.foreground_executor().post([&] {
    ++signals;
  }),
          "async dispatcher");
  auto work = async.spawn([](App& a) {
    return a.global<int>();
  });
  app.pump();
  require(work.get() == 6 && signals == 10, "async tasks");
  auto weak = AnyEntity::new_invalid();
  require(!weak.is_upgradable(), "invalid weak entity");
  app.update([&](App& a) {
    Entity<int> model(a, 4);
    auto any = model.into_any();
    weak = any.downgrade();
    auto ref = model.weak();
    require(any.id() == model.id() && weak.id() == model.id() && any.entity_type() == typeid(int) &&
                weak.upgraded()->downcast<int>().id() == model.id() && !any.downcast<float>(),
            "type erasure");
    require(ref.update(a,
                       [](int& n) {
                         ++n;
                       }) &&
                ref.read_with(a,
                              [](int n) {
                                require(n == 5, "weak update");
                              }) &&
                ref.lock().id() == model.id() && !WeakEntity<int>::new_invalid().lock(),
            "weak upgrade");
    rejects([&] {
      weak.assert_released();
    });
    Subscription observers(events.subscribe(a, [&](int n) {
      signals += 2 * n;
    }));
    observers.join(Subscription(events.subscribe(a, [&](int n) {
      signals += 3 * n;
    })));
    observers.detach(a);
    events.emit(a, 1);
  });
  weak.assert_released();
  require(!weak.upgraded() && signals == 16, "joined subscriptions and lifetime");
  HeadlessWindows windows(app);
  auto root = windows.open(1);
  root.set_active(true);
  AsyncWindowContext<int> context(root);
  require(root.is_active() && context.window_handle().window_id() == root.window_id(), "window identity");
  context.update_root([](int& n, App&) {
    n += 2;
  });
  context.update([](int& n, Window&, App&) {
    n *= 2;
  });
  context.update_global<int>([](int& n) {
    ++n;
  });
  require(context.read_global<int>([](int n) {
    return n;
  }) == 7,
          "window global");
  Frame frame;
  context.on_next_frame(frame, [](int& n, Window&, App&) {
    ++n;
  });
  frame.run_next_frame_callbacks();
  auto update = context.spawn([](int& n, Window&, App&) {
    n *= 3;
  });
  auto prompt = context.prompt([](Window&, App&) {
    return true;
  });
  app.pump();
  update.get();
  require(prompt.get(), "window prompt");
  app.update([&](App& a) {
    root.read_with(a, [](int n, const Window&) {
      require(n == 21, "window update order");
    });
  });
  auto missing = context.prompt([](Window&, App&) {
    return true;
  });
  windows.close(root);
  app.pump();
  require(!missing.get(), "prompt cancelled on close");
  rejects([&] {
    (void)root.root();
  });
}

void interaction_routes() {
  Element node{3, {0, 0, 40, 10}, "input"};
  int callbacks = 0;
  auto take = [&](const Event&) {
    ++callbacks;
    return true;
  };
  node.track_focus(11)
      .set_group(7)
      .tab_stop()
      .tab_index(3)
      .tab_group({1, 2})
      .in_focus(10)
      .focus(11)
      .focus_visible(12)
      .group_hover(13)
      .hover(14)
      .active(15)
      .group_active(16)
      .hover_listener_mode(HoverMode::descendants)
      .window_control_area(WindowControl::caption)
      .drag_over(17)
      .group_drag_over(18)
      .block_mouse_except_scroll()
      .occlude()
      .tooltip("plain")
      .tooltip_show_delay(Tick{40})
      .hoverable_tooltip("help");
  require(node.id == 11 && node.group == 7 && node.tabStop && node.tabIndex == 3 && node.tabGroup.size() == 2 &&
              node.focusBorder == 11u && node.keyboardFocusBorder == 12u && node.groupHoverColor == 13u &&
              node.hoverColor == 14u && node.pressedColor == 15u && node.groupPressedColor == 16u &&
              node.hoverMode == HoverMode::descendants && node.control == WindowControl::caption &&
              node.dragColor == 17u && node.groupDragColor == 18u && node.blockMouseExceptScroll && node.occludes &&
              node.help == "help" && node.tooltipDelay == Tick{40},
          "interaction style");
  rejects<std::invalid_argument>([&] {
    node.tooltip_show_delay(Tick{-1});
  });
  node.aria_active_descendant(12)
      .aria_description("description")
      .aria_label("label")
      .aria_keyshortcuts("Ctrl+A")
      .aria_selected(true)
      .aria_toggled(false)
      .aria_disabled()
      .aria_position_in_set(1)
      .aria_size_of_set(2)
      .aria_min_numeric_value(1)
      .aria_max_numeric_value(10)
      .aria_numeric_value(4)
      .aria_numeric_value_step(2)
      .on_a11y_action([](AccessibleAction a, double v) {
        return a == AccessibleAction::setRange && v == 8;
      });
  require(node.activeDescendant == 12 && node.accessibleName == "label" && node.help == "description" &&
              node.accelerator == "Ctrl+A" && node.selected == true && node.checked == false && node.ariaDisabled &&
              node.setPosition == 1 && node.setSize == 2 && node.range->value == 4 && node.range->minimum == 1 &&
              node.range->maximum == 10 && node.range->step == 2 && node.onAccessibility(AccessibleAction::setRange, 8),
          "semantic metadata");
  node.capture_any_mouse_down(take)
      .capture_any_mouse_up(take)
      .capture_mouse_pressure(take)
      .capture_pinch(take)
      .on_any_mouse_down(take)
      .on_any_mouse_up(take)
      .on_mouse_pressure(take)
      .on_pinch(take)
      .on_back_gesture(take)
      .on_scroll(take)
      .on_drag(take)
      .on_drag_move(take)
      .on_drop(take)
      .on_file_drop_exit(take)
      .on_aux_click(take)
      .on_mouse_down_out(take)
      .on_mouse_up_out(take)
      .can_drop(take)
      .external_drag_payload([] {
        return std::vector<std::string>{"a"};
      });
  for (auto& handler : node.handlers) {
    Event event{handler->kind};
    if (event.kind == Kind::move) {
      require(!handler->callback(11, handler->phase, event), "move without drag");
      event.code = 1;
    }
    require(handler->callback(11, handler->phase, event), "event handler");
  }
  require(node.handlers.size() == 34 && callbacks == 34 && node.outsideDown(Event{Kind::down}) &&
              node.outsideUp(Event{Kind::up}) && node.dropFilter(Event{Kind::drop}) &&
              node.externalPayload().at(0) == "a",
          "input event routes");
  int hover = 0;
  node.on_hover([&](bool inside) {
        hover += inside ? 1 : 2;
      })
      .on_mouse_exit([&] {
        hover += 4;
      });
  node.hoverCallback(true);
  node.hoverCallback(false);
  require(hover == 7, "hover exit delivery");
}
void context_routes() {
  App app;
  Entity<int> model(app, 1);
  Context<int> ctx(app, model);
  require(
      ctx.entity_id() == model.id() && ctx.entity().id() == model.id() && ctx.weak_entity().lock().id() == model.id(),
      "context identity");
  int calls = 0;
  auto count = [&](int&, Context<int>&) {
    ++calls;
  };
  auto processor = ctx.processor(count);
  require(processor() && calls == 1, "processor");
  Frame frame;
  ctx.on_next_frame(frame, count);
  frame.run_next_frame_callbacks();
  require(calls == 2, "frame callback");
  Element item{2, {0, 0, 20, 20}, "button"};
  ctx.on_action(item, 4, count);
  require(item.actions.front().invoke() && calls == 3, "context action");
  Window window;
  Scene scene;
  scene.add(item);
  window.commit(std::move(scene));
  auto focus = ctx.on_focus(window, 2, count);
  auto blur = ctx.on_blur(window, 2, count);
  auto enter = ctx.on_focus_in(window, 2, count);
  auto leave = ctx.on_focus_out(window, 2, count);
  auto lost = ctx.on_focus_lost(window, count);
  auto buttons = ctx.observe_button_layout_changed(window, count);
  require(ctx.focus_view(window, window.handle(2)) && calls == 5, "focus entered");
  window.blur();
  require(calls == 8, "focus left");
  window.notify_button_layout_changed();
  require(calls == 9, "button layout");
  auto work = ctx.spawn(count);
  app.pump();
  work.get();
  require(calls == 10, "context foreground task");
  Events<int> events(app);
  int sum = 0;
  auto receive = [&](int&, Context<int>&, int n) {
    sum += n;
  };
  auto subscription = ctx.subscribe(events, receive);
  auto self = ctx.subscribe_self(events, receive);
  ctx.emit(events, 7);
  app.pump();
  require(sum == 14, "context event subscriptions");
}
void shortcuts() {
  Window window;
  Scene scene;
  Element editor{1, {0, 0, 40, 20}, "Editor"};
  editor.tab_index(3).key_context("editor").on_action(9, [] {
    return true;
  });
  scene.add(editor);
  Element other{2, {45, 0, 40, 20}, "Pane"};
  other.key_context("pane");
  scene.add(other);
  window.commit(std::move(scene));
  auto target = window.handle(1), pane = window.handle(2);
  require(target.focus(window) && target.tab_stop(window) && target.tab_index(window) == 3 &&
              target.is_focused(window) && target.downgrade().upgrade().has_value(),
          "focus target");
  WindowKeymap manager(window);
  auto& map = manager.key_bindings();
  auto command = Keymap::Binding::load("editor", "ctrl-k", 9);
  auto tagged = command.with_meta("copy");
  command.set_meta("original");
  std::array bindings{
      command, Keymap::Binding::load("pane", "ctrl-k", 6), Keymap::Binding::load("editor", "ctrl-k ctrl-u", 10)};
  manager.bind_keys(bindings);
  auto prefix = command.keystrokes();
  require(command.meta() == "original" && tagged.meta() == "copy" && command.predicate() == "editor" &&
              command.match_keystrokes(prefix) && bindings[2].match_keystrokes(prefix, true) &&
              !bindings[2].match_keystrokes(prefix),
          "binding metadata and prefix");
  auto matches = map.all_bindings_for_input(prefix);
  auto follow = map.possible_next_bindings_for_input(prefix, "editor");
  require(map.bindings.size() == 3 && matches.size() == 2 && matches[0].action == 6 && matches[1].action == 9 &&
              follow.size() == 1 && follow[0].action == 10 && manager.possible_bindings_for_input(prefix).size() == 1,
          "context independent reverse order");
  auto highest = manager.highest_precedence_binding_for_action(9);
  require(highest && map.lookup(*highest).action == 9 && manager.bindings_for_action(9).size() == 1 &&
              manager.bindings_for_action_in(9, pane).empty() && manager.is_action_available_in(9, target) &&
              manager.highest_precedence_binding_for_action_in(6, pane) &&
              manager.bindings_for_action_in_context(6, "pane").size() == 1,
          "targeted keymap");
  auto owner = std::make_shared<int>(1), stranger = std::make_shared<int>(2);
  Event key{Kind::key_down};
  key.code = 'K';
  key.control = true;
  int fired = 0;
  manager.handler().invoke = [&](Id a) {
    if (a == 9)
      ++fired;
  };
  map.timeout = Tick{10};
  require(manager.dispatch_keystroke(key, Tick{}) && manager.has_pending_keystrokes() &&
              manager.pending_input_keystrokes() == prefix &&
              manager.set_pending_input_timeout_paused(owner, true, Tick{2}) &&
              !manager.set_pending_input_timeout_paused(stranger, true, Tick{3}) &&
              !manager.set_pending_input_timeout_paused(stranger, false, Tick{4}),
          "pause ownership");
  manager.handler().expire(Tick{20});
  require(!fired && map.is_paused() && manager.set_pending_input_timeout_paused(owner, false, Tick{20}) &&
              map.timeout_remaining(Tick{21}) == Tick{7},
          "resume remaining deadline");
  manager.handler().expire(Tick{28});
  require(fired == 1 && !manager.has_pending_keystrokes(), "fallback exactly once");
  manager.dispatch_keystroke(key, Tick{30});
  manager.set_pending_input_timeout_paused(owner, true, Tick{31});
  owner.reset();
  manager.handler().expire(Tick{50});
  require(!map.is_paused() && map.timeout_remaining(Tick{50}) == Tick{9}, "release resumes deadline");
  manager.clear_key_bindings();
  require(map.bindings.empty() && !manager.has_pending_keystrokes(), "clear bindings");
  rejects<std::out_of_range>([&] {
    (void)map.lookup(*highest);
  });
  window.commit({});
  require(!manager.highest_precedence_binding_for_action_in(9, target) && !manager.is_action_available_in(9, target),
          "stale focus");
}
void input() {
  shortcuts();
  interaction_routes();
  context_routes();
  KeyboardActivation activation;
  Event press{Kind::key_down}, release{Kind::key_up};
  press.code = release.code = 32;
  activation.feed(press, 1);
  press.repeat = true;
  activation.feed(press, 2);
  require(!activation.feed(release, 2), "repeat cannot arm new focus");
  press.repeat = false;
  activation.feed(press, 1);
  press.repeat = true;
  activation.feed(press, 1);
  activation.feed(press, 1);
  require(activation.feed(release, 1) && !activation.feed(release, 1), "one activation per hold");
  press.repeat = false;
  activation.feed(press, 1);
  press.repeat = true;
  press.code = 'A';
  activation.feed(press, 1);
  require(!activation.feed(release, 1), "unrelated repeat cancels activation");
  for (auto axis : {Point{1, 0}, Point{-1, 0}, Point{0, 1}, Point{0, -1}}) {
    TouchScroll native;
    native.feed({Kind::down, 0, 0, {}, Pointer::touch, 1}, Tick{});
    auto scroll = native.feed({Kind::move, 20 * axis.x, 20 * axis.y, {}, Pointer::touch, 1}, Tick{16});
    require(scroll && scroll->scroll && scroll->scroll->dx == axis.x * 12 && scroll->scroll->dy == axis.y * 12,
            "native pan threshold");
    TouchRecognizer finger;
    auto touch = [&](Kind k, int t, float distance) {
      return finger.feed({k, 100 + axis.x * distance, 100 + axis.y * distance, {}, Pointer::touch, 1}, Tick{t});
    };
    touch(Kind::down, 0, 0);
    auto start = touch(Kind::move, 16, 20);
    auto step = touch(Kind::move, 32, 35);
    require(start && step && start->delta == axis.scale(12) && step->delta == axis.scale(15), "pan threshold");
    auto end = touch(Kind::up, 48, 35);
    require(end && end->delta == Point{} && finger.has_momentum(), "fling starts after release");
    auto momentum = finger.advance_momentum(Tick{80});
    require(momentum && momentum->delta.magnitude() > 0 && !finger.advance_momentum(Tick{80}), "fling advance");
    auto caught = touch(Kind::down, 180, 0);
    auto resumed = touch(Kind::move, 196, 1);
    require(caught && !finger.has_momentum() && resumed && resumed->delta == axis, "catch removes slop");
  }
  TouchRecognizer diagonal;
  diagonal.feed({Kind::down, 0, 0, {}, Pointer::touch, 1}, Tick{});
  auto first = diagonal.feed({Kind::move, 6, 6, {}, Pointer::touch, 1}, Tick{16});
  auto next = diagonal.feed({Kind::move, 6, 20, {}, Pointer::touch, 1}, Tick{32});
  require(first && next && first->delta == Point{} && next->delta == Point{0, 14}, "diagonal pan threshold");
  ListViewport rows;
  rows.reset_with_uniform_height(10, 10, 30);
  require(rows.children_count() == 10 && !rows.item_is_above_viewport(0), "unknown before layout");
  rows.arrange({0, 5, 50, 30});
  rows.set_offset({0, 20});
  require(rows.item_is_above_viewport(1) == true && rows.item_is_above_viewport(2) == false &&
              rows.item_is_below_viewport(4) == false && rows.item_is_below_viewport(5) == true &&
              !rows.item_is_below_viewport(10) && rows.top_item() == 2 && rows.bottom_item() == 4,
          "viewport edges");
  rows.scroll_to_end();
  require(rows.is_scrolled_to_end() && rows.offset().y == 70 && rows.max_offset().y == 70, "list end");
  rows.scroll_to_reveal_item(0);
  rows.arrange({0, 5, 50, 30});
  require(rows.top_item() == 0, "reveal first");
  rows.follow_end(30);
  require(rows.is_following_tail(), "follow tail");
  rows.scrollbar_drag_started();
  require(rows.is_scrollbar_dragging() && !rows.is_following_tail(), "drag suspends follow");
  rows.scrollbar_drag_ended();
  rows.pause_following_tail();
  require(!rows.is_scrollbar_dragging() && !rows.is_following_tail(), "paused");
  Element e{42, {}, "item"};
  e.aria_row_count(3)
      .aria_row_index(2)
      .aria_column_count(5)
      .aria_column_index(4)
      .aria_expanded(false)
      .aria_orientation(Element::Orientation::vertical)
      .aria_value("two")
      .aria_placeholder("empty")
      .aria_level(2)
      .debug_selector("row")
      .set_focusable(true)
      .set_role(Role::button);
  require(e.ariaRowCount == 3 && e.ariaRowIndex == 2 && e.ariaColumnCount == 5 && e.ariaColumnIndex == 4 &&
              e.expanded == false && e.ariaLevel == 2 && e.ariaValue == "two" && e.placeholder == "empty" &&
              e.orientation == Element::Orientation::vertical && e.debugSelector == "row" && e.focusable &&
              e.a11y_role() == Role::button,
          "accessibility properties");
  int calls = 0;
  auto listen = [&](const Event&) {
    ++calls;
    return true;
  };
  e.on_mouse_down(MouseButton::right, listen)
      .on_mouse_up(MouseButton::left, listen)
      .on_mouse_move(listen)
      .capture_key_down(listen)
      .capture_key_up(listen)
      .on_key_down(listen)
      .on_key_up(listen)
      .on_modifiers_changed(listen)
      .on_scroll_wheel(listen)
      .on_boxed_action(10, [] {
        return true;
      });
  auto fire = [&](Kind kind, Phase phase, unsigned button = 0) {
    Event event{kind};
    event.code = button;
    for (auto& h : e.handlers)
      if (h->phase == phase && h->kind == kind && h->callback(42, phase, event))
        return true;
    return false;
  };
  require(!fire(Kind::down, Phase::target) && fire(Kind::mouse_press, Phase::target, 2) &&
              fire(Kind::up, Phase::bubble) && !fire(Kind::mouse_release, Phase::target, 2) &&
              fire(Kind::move, Phase::target) && fire(Kind::key_down, Phase::capture) &&
              fire(Kind::key_down, Phase::target) && fire(Kind::key_up, Phase::capture) &&
              fire(Kind::key_up, Phase::bubble) && fire(Kind::modifiers_changed, Phase::bubble) &&
              fire(Kind::wheel, Phase::target) && fire(Kind::horizontal_wheel, Phase::target) && calls == 10 &&
              e.actions.at(0).invoke(),
          "event phase and button selection");
  ActionRegistry actions;
  actions.bind("show", [] {});
  actions.bind("hide", [] {});
  auto named = actions.build_action("show");
  auto clone = named.boxed_clone();
  require(clone->name_for_type() == "show" && !is_no_action(*clone) && named.partial_eq(*clone) &&
              !named.partial_eq(actions.build_action("hide")) &&
              generate_list_of_all_registered_actions(actions).size() == 2,
          "action identity");
  actions.describe("show", {"open", "{}", "deprecated", {"visible"}});
  require(actions.all_action_names().size() == 2 && actions.build_action("visible").name == "show" &&
              actions.action_schemas().at("show") == "{}" && !actions.action_schema_by_name("unknown") &&
              !actions.action_schema_by_name("hide").value() && actions.action_documentation().at("show") == "open" &&
              actions.action_deprecation_messages().at("show") == "deprecated" &&
              actions.deprecated_actions_to_preferred_actions().at("visible") == "show",
          "action metadata");
  require(actions.unbind("visible") && !actions.action_schema_by_name("show"), "revoked metadata");
  using M = Modifiers;
  require(!M::none().modified() && M::secondary_key().secondary() && M::super_key() == M::windows() &&
              (M::command() | M::shift()) == M::command_shift() && (M::control() | M::shift()) == M::control_shift() &&
              M::alt().is_subset_of(M::alt() | M::function()) &&
              (M::control_shift() | M::alt()).number_of_modifiers() == 3,
          "modifier sets");
  auto k = Keystroke::parse_with_os("ctrl-a", "windows");
  require(!k.is_modifier_key() && !k.display().empty() && k.with_simulated_ime().is_ime_in_progress() &&
              !k.is_ime_in_progress() && k.should_match(Keystroke::parse(k.unparse())),
          "key round trip");
  auto stroke = k.as_keystroke();
  auto binding = KeybindingKeystroke::new_with_mapper(stroke, [](Stroke value) {
    return KeybindingKeystroke(value, "a");
  });
  require(binding.key_char() == "a" && binding.modifiers() == M::control() &&
              KeybindingKeystroke::from_keystroke(stroke).key() == binding.key(),
          "mapped key");
  binding.remove_key_char();
  binding.set_key('B');
  binding.set_modifiers(M::control_shift());
  require(!binding.key_char() && binding.inner().key == 'B' && !binding.display().empty() &&
              Keystroke::parse(binding.unparse()).as_keystroke().shift,
          "modified key");
  rejects<std::invalid_argument>([&] {
    binding.set_modifiers(M::function());
  });
  auto context = KeyContext::new_with_defaults("windows");
  context.add("Editor");
  KeyContext more;
  more.set("os", "other");
  more.add("Pane");
  context.extend(more);
  require(context.get("os") == "windows" && context.primary() && context.primary()->key == "Editor" &&
              context.contains("Pane") && !context.secondary().empty(),
          "context priority");
  context.clear();
  require(context.is_empty() && !context.primary(), "context reset");
  ClickEvent click;
  click.up.pointer = Pointer::mouse;
  click.up.x = 3;
  click.up.y = 4;
  click.up.control = true;
  click.count = 2;
  click.firstMouse = true;
  require(click.standard_click() && click.is_mouse() && click.first_focus() && click.click_count() == 2 &&
              click.modifiers() == M::control() && click.mouse_position()->x == 3,
          "mouse click");
  click.pressed = click.released = ClickEvent::Button::right;
  require(click.is_right_click() && click.is_secondary() && !click.standard_click(), "secondary click");
  click.released = ClickEvent::Button::middle;
  require(!click.is_right_click() && !click.is_middle_click(), "mismatched buttons");
  click.pressed = click.released;
  require(click.is_middle_click(), "middle click");
  click.up.click = KeyboardClick{{}, {10, 20, 30, 40}};
  require(click.is_keyboard() && !click.mouse_position() && click.click_count() == 1 && click.standard_click() &&
              click.position().y == 60,
          "keyboard click");
}
void editing() {
  auto engine = windows_text();
  ApplicationHandle app;
  FontCatalog catalog;
  auto id = catalog.resolve_font("Segoe UI");
  require(!catalog.all_font_names().empty() && id == catalog.resolve_font("Segoe UI"), "font reuse");
  auto face = catalog.get_font_for_id(id);
  auto metrics = face.metrics(18);
  auto glyph = face.glyph(U'm', 18);
  require(face.units_per_em() == metrics.unitsPerEm && face.units_per_em() > 0 && face.ascent(18) == metrics.ascent &&
              face.descent(18) == metrics.descent && face.cap_height(18) == metrics.capHeight &&
              face.x_height(18) == metrics.xHeight && face.baseline_offset(18, 24) == metrics.baseline_offset(24) &&
              metrics.line_gap() == metrics.lineGap && metrics.underline_position() == metrics.underline &&
              metrics.underline_thickness() > 0 && metrics.bounding_box().w > 0,
          "DirectWrite font metrics");
  require(glyph.index && glyph.coverage && glyph.ink.w > 0 && glyph.advance == face.advance(U'm', 18) &&
              face.em_width(18) == face.typographic_bounds(U'm', 18).w && face.em_advance(18) == glyph.advance &&
              face.ch_width(18) > 0 && face.ch_advance(18) == face.advance(U'0', 18),
          "glyph raster and advances");
  auto fontBytes = face.data();
  require(!fontBytes.empty() && !FontFaceInfo::from_font_data(fontBytes, face.face_index()).family.empty(),
          "font table parsing");
  require(engine->layout_width("abc", 18) > 0 && engine->bounding_box("abc", 18).w > 0 &&
              engine->shape_line("m", 18)->width() == engine->em_layout_width(18),
          "layout metrics");
  LayoutCache cache(*engine);
  auto single = cache.layout_line("sample");
  require(single == cache.layout_line("sample") && single != cache.shape_text("sample", 25) && single->width() > 0 &&
              cache.size() == 2,
          "layout reuse and wrapping");
  require(single->len() == 6 && single->original_text() == "sample" && single->wrapped_text() == "sample" &&
              single->bounds().w > 0 && single->line_height() > 0 && single->line_layouts().size() == 1 &&
              single->line_layout_for_index(2) && !single->line_layout_for_index(7) &&
              single->index_for_position(single->position_for_index(0)) == 0,
          "line index round trip");
  auto paint = single->paint_foreground(42, {0, 0, 200, 20}, 0xabcdef);
  Scene selection;
  Id nextId = 100;
  single->paint_background(selection, {5, 7}, 0, 3, 0x112233, [&] {
    return ++nextId;
  });
  require(paint.foreground == 0xabcdefu && paint.text == "sample" && !selection.nodes.empty() &&
              selection.nodes.front().color == 0x112233 && selection.nodes.front().bounds.x >= 5,
          "text scene output");
  using Editor = std::shared_ptr<TextClient>;
  std::optional<EntityInputHandler<Editor>> saved;
  app.update([&](App& a) {
    Entity<Editor> model(a, std::make_shared<TextClient>(*engine, 200.0f, "A\xf0\x9f\x98\x80Z"));
    auto& input = saved.emplace(model, [](Editor& ptr) -> TextClient& {
      return *ptr;
    });
    require(input.accepts_text_input(a) && input.text_length_utf16(a) == 4 &&
                input.text_for_range(a, {1, 3}) == "\xf0\x9f\x98\x80",
            "UTF16 range");
    require(input.set_selected_text_range(a, {1, 3}) && input.selected_text_range(a) == TextRange{1, 3},
            "UTF16 selection");
    auto config = input.text_input_configuration(a);
    require(config && config->acceptsText && config->preferIme &&
                input.text_input_editable_range(a) == TextRange{0, 4} && input.selected_bounds(a) &&
                input.element_bounds(a)->w > 0,
            "editor configuration and geometry");
    Window window;
    Scene controls;
    controls.add({1, {0, 0, 20, 20}, "edit"});
    controls.add({2, {30, 0, 20, 20}, "other"});
    window.commit(std::move(controls));
    auto one = window.handle(1), two = window.handle(2);
    require(one.focus(window) && !input.query_accepts_focused_text_input(a, window), "unregistered editor");
    input.track_focus(one);
    require(input.focus_id() == 1 && input.query_accepts_focused_text_input(a, window, one), "focused editor");
    WindowKeymap keys(window);
    std::array commands{Keymap::Binding::load("editor", "a", 5), Keymap::Binding::load("editor", "ctrl-k ctrl-u", 6)};
    window.set_key_context(1, "editor");
    keys.bind_keys(commands);
    Event printable{Kind::key_down};
    printable.code = 'A';
    printable.text = "a";
    require(input.query_prefers_ime_for_printable_keys(a, keys) &&
                !input.query_prefers_ime_for_keystroke(a, keys, printable),
            "binding before IME");
    printable.code = 'B';
    printable.text = "b";
    require(input.query_prefers_ime_for_keystroke(a, keys, printable), "ordinary printable input");
    Event prefix{Kind::key_down};
    prefix.code = 'K';
    prefix.control = true;
    require(keys.dispatch_keystroke(prefix, Tick{}) && !input.query_prefers_ime_for_printable_keys(a, keys) &&
                !input.query_prefers_ime_for_keystroke(a, keys, printable),
            "chord before IME");
    keys.clear_key_bindings();
    require(two.focus(window) && !input.query_accepts_focused_text_input(a, window, two) &&
                !input.query_prefers_ime_for_keystroke(a, keys, printable),
            "focus moved before repaint");
    window.commit({});
    require(!input.focus_id(), "released focus");
    require(input.replace_and_mark_text_in_range(a, TextRange{1, 3}, "xy", {0, 1}) &&
                input.marked_text_range(a) == TextRange{1, 3} && input.selected_text_range(a) == TextRange{1, 2},
            "composition range");
    require(input.ime_candidate_bounds(a) && input.bounds_for_range(a, {1, 2}) &&
                input.character_index_for_point(a, {0, 0}) == 0 && input.selection_bounds_for_range(a, {1, 2}) &&
                !input.selection_bounds_for_range(a, {1, 2})->empty(),
            "composition placement");
    require(input.unmark_text(a) && !input.marked_text_range(a) &&
                input.replace_text_in_range(a, TextRange{1, 3}, "b") && input.text_for_range(a, {0, 3}) == "AbZ",
            "composition commit");
    struct PasteSource final : Clipboard {
      std::string value = "P";
      void write(std::string text) override { value = std::move(text); }
      std::optional<std::string> read() override { return value; }
    } source;
    require(input.set_selected_text_range(a, {0, 3}) && input.paste(a, source) && input.dispatch_input(a, "q") &&
                input.commit_text_on_pointer_press(a, "r") && input.text_for_range(a, {0, 3}) == "Pqr",
            "paste and input delivery");
    model.update(a, [](Editor& e) {
      e->acceptsText = false;
    });
    require(!input.paste(a, source) && !input.dispatch_input(a, "x") && input.text_for_range(a, {0, 3}) == "Pqr",
            "read only input");
  });
  app.update([&](App& a) {
    require(!saved->text_length_utf16(a) && !saved->accepts_text_input(a) &&
                !saved->replace_text_in_range(a, TextRange{}, "late"),
            "expired editor");
  });
}
void retained_views() {
  App app;
  auto reservation = Entity<int>::reserve(app);
  auto id = reservation.id();
  require(id.as_u64() == id.as_non_zero_u64() && id.as_u64() != 0, "packed id");
  SceneCache cache;
  std::optional<AnyWeakView> weak;
  int paints = 0;
  {
    Entity<int> model(app, std::move(reservation), 1);
    Entity<int> dependency(app, 17);
    AnyView view(model, [&](int v, Size size, Id focus) {
      dependency.read(app, [](int) {});
      ++paints;
      Scene scene;
      scene.add({focus, {0, 0, size.width, size.height}, std::to_string(v), Role::label});
      return scene;
    });
    weak = view.downgrade();
    require(view.entity_id() == id && view.entity_type() == typeid(int) && !view.downcast<float>() &&
                weak->upgrade()->downcast<int>().id() == id,
            "typed view identity");
    auto draw = [&] {
      auto frame = view.cached(cache, 1, app, {20, 10}, 4);
      cache.commit();
      return frame.nodes.at(0).text;
    };
    require(draw() == "1" && draw() == "1" && paints == 1, "unchanged view reuse");
    require(app.is_read_without_view(dependency.id()) && !app.is_read_without_view(id) &&
                app.ref_counts_drop_handle()->live() >= 2,
            "read by view but not rendered");
    AnyView nested(dependency, [](int, Size, Id) {
      return Scene{};
    });
    view.cached(cache, 1, app, {20, 10}, 4);
    nested.cached(cache, 2, app, {20, 10}, 4);
    cache.commit();
    require(!app.is_read_without_view(dependency.id()), "sibling renders dependency");
    model.update(app, [](int& v) {
      ++v;
    });
    require(draw() == "2" && paints == 2, "updated view");
    model.notify(app);
    require(draw() == "2" && paints == 3, "explicit invalidation");
    rejects([&] {
      model.update(app, [](int& v) {
        v = 4;
        throw std::logic_error("after write");
      });
    });
    require(draw() == "4" && paints == 4, "partial mutation invalidates view");
    App foreign;
    rejects([&] {
      view.cached(cache, 1, foreign, {20, 10}, 4);
    });
  }
  require(!weak->upgrade(), "scene does not pin model");
  cache.clear();
  int notices = 0;
  auto observed = app.observe_global<int>([&] {
    ++notices;
  });
  app.default_global<int>() = 3;
  require(app.has_global<int>() && app.global<int>() == 3, "default global");
  app.set_global<int>(5);
  require(app.global<int>() == 5 && app.remove_global<int>() && !app.remove_global<int>(),
          "global replace and release");
  app.pump();
  require(notices == 2, "replace and remove notifications");
  observed.reset();
  app.set_global(10);
  app.clear_globals();
  require(!app.has_global<int>(), "clear");
}
void frame_records() {
  namespace p = gpui::profiling;
  constexpr p::Time ms = 1000000;
  p::FrameTiming missing{{}, {}, 0, 5, 7, {}};
  require(!missing.work_start() && !missing.work() && !missing.is_late() && !missing.missed_refreshes() &&
              !missing.dirty_to_draw_duration() && missing.budget() == 16666667,
          "unknown signal and refresh");
  p::WindowProfiler frames;
  p::JournalCollector reader(frames.foreground_journal());
  frames.set_refresh_interval(4 * ms);
  frames.record_frame_signal(ms);
  frames.begin_input(2 * ms);
  frames.begin_action_handler(3 * ms);
  frames.end_action_handler(4 * ms);
  frames.end_input(5 * ms);
  frames.begin_draw(6 * ms);
  frames.begin_view(7 * ms);
  frames.end_view(8 * ms);
  frames.end_draw(10 * ms);
  auto sample = frames.record_present(2 * ms, 19 * ms, true, true);
  require(sample.budget() == 8333333 && sample.draw_duration() == 4 * ms && sample.present_duration() == 9 * ms &&
              sample.dirty_to_draw_duration() == 8 * ms && sample.work_start() == 2 * ms && sample.work() == 8 * ms &&
              sample.work(ms) == 0 && sample.is_late() == false && sample.is_late(11 * ms) == true &&
              sample.missed_refreshes() == 1 && sample.missed_refreshes(10 * ms + 1) == 2,
          "submission boundary");
  auto log = reader.collect_unseen();
  require(log.events.size() == 6 && log.events.back().kind == p::Kind::present && log.events.at(1).depth == 1 &&
              log.events.at(1).duration() == ms && log.events.at(1).start_time() == 3 * ms &&
              log.events.at(1).end_time() == 4 * ms && log.occupancy() == 7 * ms &&
              log.occupancy_within(3 * ms, 7 * ms) == 3 * ms && log.interval_end() == 19 * ms &&
              log.busy() == 7. / 19 && reader.collect_unseen().events.empty(),
          "nested journal occupancy");
  frames.record_frame_throttled(20 * ms);
  p::Event phases[] = {{21 * ms, 22 * ms, p::Kind::view}};
  frames.record_draw_phases(phases);
  require(reader.collect_unseen().events.size() == 2, "throttle and phase");
  frames.begin_draw(22 * ms);
  frames.end_draw(23 * ms);
  frames.record_present(21 * ms, 25 * ms, true, true);
  require(frames.frame_duration_snapshot() == std::vector<p::Time>{6 * ms} &&
              frames.input_latency_snapshot() == std::vector<p::Time>{17 * ms},
          "presentation and input samples");
  frames.set_debug_frame_overlay_mode(p::DebugFrameOverlayMode::duration);
  frames.cycle_debug_frame_overlay_mode();
  require(frames.debug_frame_overlay_mode() == p::DebugFrameOverlayMode::inputLatency, "overlay mode");
  frames.reset_debug_frame_overlay_stats();
  require(frames.frame_duration_snapshot().empty() && frames.input_latency_snapshot().empty(), "reset samples");
  rejects([&] {
    frames.end_draw(0);
  });
  p::ActionStatistics stats;
  stats.save_action_timing({"slow", 2, 7, 4});
  stats.save_action_timing({"fast", 3, 10, 2});
  auto slow = stats.longest_runtimes(1);
  require(slow.size() == 1 && slow[0].duration() == 5 && slow[0].runtime() == 4 && stats.take().size() == 2 &&
              stats.is_empty(),
          "runtime ordering");
  p::RecorderState trace;
  trace.save_task_timing({1, 2});
  require(!trace.trace_enabled() && trace.get_all_timings().empty(), "trace disabled");
  trace.set_trace_enabled(true);
  trace.save_task_timing({2, 4});
  trace.record_frame_event({5, 8, p::Kind::draw});
  require(trace.get_current_thread_timings().size() == 2 && trace.take_all_stats().size() == 1 &&
              trace.get_all_timings().empty(),
          "trace consumption");
}
void font_runs() {
  constexpr auto tag = FontFeatureTag::expect_valid("ss01");
  static_assert(tag.to_bytes()[3] == '1');
  require(!FontFeatureTag::parse("abc") && !FontFeatureTag::parse("ab c") && FontFeatureTag::parse("ss01") == tag,
          "tag validation");
  FontFeatures features;
  require(!features.is_calt_enabled().has_value(), "unspecified contextual alternates");
  features.set({"liga", 1});
  features.set({"calt", 1});
  require(features.is_calt_enabled() == true, "enabled alternates");
  features.disable_ligatures();
  require(features.is_calt_enabled() == false && features.tag_value_list().size() == 2 &&
              features.tag_value_list()[0].value == 1,
          "retain independent features");
  auto glyphs = ShapedGlyphs::with_capacity(2);
  glyphs.push({10, 0, 0, 0, 4});
  glyphs.append(ShapedGlyphs(std::vector<ShapedGlyph>{{11, 1, 4, 0, 6}}));
  glyphs.translate({2, 3});
  auto vector = std::move(glyphs).into_vec();
  require(vector.size() == 2 && vector[1].x == 6 && vector[1].y == 3, "glyph translation");
  TextRun style{0, 2};
  style.underline = true;
  ShapedLine line{"ab", {{12, false, vector, "Segoe UI"}}, {style}};
  require(line.font_id_for_index(1) == "Segoe UI" && !line.font_id_for_index(2), "cluster family");
  auto cursor = line.cursor();
  auto [a, b] = line.split_at(1);
  require(line.len() == 2 && line.width() == 10 && a.text == "a" && b.text == "b" &&
              b.runs.at(0).glyphs[0].cluster == 0 && line.with_len(1).width() == 4 &&
              cursor.take_until(1).text == "a" && cursor.x_offset() == 4 && cursor.take_until(2).text == "b" &&
              cursor.x_offset() == 10,
          "cursor progression");
  Rect ink{};
  Rect box{2, 3, 20, 15};
  auto painted = line.paint_with_underline_handler(4, box, [&](Rect r) {
    ink = r;
  });
  require(ink == Rect{2, 17, 10, 1} && !painted.runs.at(0).underline && line.paint(5, box).runs.at(0).underline &&
              line.paint_background(3, box, 77).color == 77,
          "underline drawing");
  StyledText styled{"ab", {}};
  styled.with_runs({style});
  rejects<std::invalid_argument>([&] {
    styled.with_runs({TextRun{0, 3}});
  });
  require(styled.runs.size() == 1 && styled.runs[0].underline, "style validation");
  Highlight highlights[] = {{{1, 2}, true, {}, {}, {}, {}}};
  styled.with_highlights(highlights);
  require(styled.runs.back().bold, "highlight");
  styled.with_default_highlights(style, highlights);
  require(styled.runs.back().bold && styled.runs.front().underline, "default highlight");
  WrappedLine row{1, 3, 2, 5, 10};
  require(row.len() == 2 && row.paint(1, "abc", {1, 1}, 20).text == "bc" &&
              row.paint_background(1, {1, 1}, 20, 123).bounds == Rect{3, 6, 18, 10},
          "wrapped row");
  auto fonts = FontFallbacks::from_fonts({"Segoe UI", "Arial"});
  require(fonts.fallback_list().at(1) == "Arial", "ordered fallbacks");
  auto engine = windows_text();
  auto layout = engine->shape_line("sample", 18);
  require(layout->len() == 6 && layout->row_count() == 1 && layout->rows().front().first == 0 && layout->ascent() > 0 &&
              layout->descent() >= 0 && layout->size().width == layout->width() && layout->font_size() > 0 &&
              !layout->runs().empty() && !layout->row_runs(0).empty() && layout->row_width(0) > 0 &&
              layout->start_x(0) == 0 && layout->content_width() > 0 && layout->wrap_boundaries().empty(),
          "native row geometry");
  auto pos = layout->position_for_index(2);
  require(layout->closest_index_for_position(pos) == 2 && layout->index_for_position(pos) == 2 &&
              layout->x_for_index(2) == pos.x && layout->index_for_x(pos.x) == 2 &&
              layout->closest_index_for_x(pos.x) == 2 && !layout->index_for_position({-1, -1}),
          "native hit tests");
}
void window_scopes() {
  LayoutRegistry tree;
  auto measure = [](float) {
    return Metrics{15, 10};
  };
  auto measured = tree.request_measured_layout({}, measure);
  auto keyed = tree.request_keyed_measured_layout(4, {}, measure);
  auto plain = tree.request_layout(Layout{});
  AvailableSpace width{AvailableSpace::Kind::definite, 50};
  require(tree.compute(measured, width).h == 15 && tree.compute(keyed, width) == tree.layout_bounds(measured) &&
              tree.get(keyed).element->id == 4 && tree.compute(plain, width).w == 50,
          "layout registry");
  tree.erase(plain);
  rejects<std::out_of_range>([&] {
    (void)tree.layout_bounds(plain);
  });
  Window w;
  Rect box{0, 0, 40, 30};
  require(w.bounds_changed(box) && !w.bounds_changed(box) && w.viewport_size().width == 40, "viewport");
  w.set_view_id(7);
  require(w.current_view() == 7, "view");
  auto next = [](Window& x) {
    return ++x.use_state<int>([] {
      return 0;
    });
  };
  require(w.with_global_id({1, 2}, next) == 1 &&
              w.with_id(1,
                        [&](Window& x) {
                          return x.with_element_namespace(2, next);
                        }) == 2 &&
              next(w) == 1,
          "state scopes");
  Scene initial;
  initial.add({20, box, "", Role::button});
  w.commit(std::move(initial));
  w.with_element_state_mut<int>(20, [](int& v) {
    v = 17;
  });
  require(w.with_element_state<int>(20,
                                    [](int v) {
                                      return v;
                                    }) == 17 &&
              w.with_optional_element_state<int>(21,
                                                 [](auto p) {
                                                   return !p;
                                                 }),
          "element state");
  rejects([&] {
    w.transact([](Window& x) {
      x.set_view_id(11);
      throw std::logic_error("rollback");
    });
  });
  require(w.current_view() == 7, "rollback view");
  Scene scene;
  LabelStyle style;
  style.lineHeight = 19.0f;
  w.with_text_style(style, [&](Window& x) {
    require(x.line_height() == 19 && x.text_style() == style, "line style");
    x.with_absolute_element_offset({1, 2}, [&](Window& y) {
      y.with_element_offset({2, 3}, [&](Window& z) {
        z.with_tab_group(9, [&](Window& t) {
          t.paint_layer(scene, {3, 4, 50, 50}, [&](Window& u, Scene& target) {
            require(u.fully_visible_bounds() == Rect{3, 4, 37, 26}, "viewport clip");
            u.with_content_mask(box, [&](Window& v) {
              v.paint_glyph(target, 1, box, "A", TextRun{0, 1}, 0xff0000);
            });
          });
        });
      });
    });
  });
  auto& first = scene.nodes.at(0);
  require(first.bounds.x == 3 && first.bounds.y == 5 && first.clip == Rect{3, 4, 37, 26} && first.tabGroup.at(0) == 9 &&
              first.text == "A" && !w.content_mask() && w.element_offset() == Point{},
          "restored scopes");
  auto image = std::make_shared<Image>(1, 1, std::vector<unsigned char>{0, 0, 255, 255});
  w.paint_image(scene, 2, box, image);
  w.paint_emoji(scene, 3, box, image);
  w.paint_svg(scene, 4, box, image);
  w.paint_path(scene, 5, box, image);
  BoxShadow shadow;
  shadow.blur_radius(3).spread_radius(2);
  w.paint_drop_shadows(scene, 6, box, 1, {shadow});
  w.paint_inset_shadows(scene, 7, box, 1, {shadow});
  require(scene.primitive_counts().images == 4 && scene.nodes[5].shadows[0].blur == 3 &&
              !scene.nodes[5].shadows[0].inner && scene.nodes[6].shadows[0].inner &&
              scene.nodes[6].shadows[0].spread == 2,
          "image and shadow layers");
  auto rect = w.underline_bounds({1, 2}, 5, .5f);
  w.paint_underline(scene, 8, rect, 91);
  w.paint_strikethrough(scene, 9, rect, 92);
  require(rect.h == 1 && scene.nodes.back().color == 92 && scene.nodes[7].color == 91, "line positions");
  scene.clear();
  w.insert_window_control_hitbox(scene, 10, box, WindowControl::caption);
  require(scene.hit_control(3, 5) == WindowControl::caption, "caption");
  scene.clear();
  scene.push_layer();
  rejects([&] {
    scene.finish();
  });
  Element button{11, box, "", Role::button};
  button.onAccessibility = [](AccessibleAction action, double v) {
    return action == AccessibleAction::invoke && v == 5;
  };
  button.on_action(68, [] {
    return true;
  });
  scene.insert_primitive(button);
  scene.insert_primitive({12, {40, 0, 10, 10}, "", Role::button});
  scene.pop_layer();
  scene.finish();
  require(scene.len() == 2 && scene.batches().at(0).label == "quad" && scene.batches()[0].count == 2 &&
              scene.report_scene_stats("pair").find("quads=2") != std::string::npos,
          "adjacent batches");
  w.commit(std::move(scene));
  w.set_tooltip(11, "tip");
  w.set_key_context(11, "test");
  require(w.rendered_scene().nodes.at(0).help == "tip" && w.painted_quads() == 2 && w.painted_underlines() == 0 &&
              w.is_hovered_at(11, {2, 3}) && w.should_handle_scroll(11, {2, 3}),
          "hitbox");
  w.set_a11y_active(true);
  require(w.is_a11y_enabled() && w.is_a11y_active() && w.last_a11y_tree_update() == w.debug_a11y_tree_json() &&
              w.on_a11y_action(11, AccessibleAction::invoke, 5),
          "accessible action");
  w.enable_accessibility(false);
  require(!w.last_a11y_tree_update() && !w.on_a11y_action(11, AccessibleAction::invoke, 5), "disabled action");
  auto handle = w.handle(11);
  require(w.set_focus_handle(handle) && handle.is_focused(w) && handle.contains_focused(w) &&
              handle.within_focused(w) && w.focused()->id == 11 && w.context_stack().back() == "test",
          "focus path");
  w.save_focus_for_restore();
  require(w.focus_lost_restore_target()->id == 11 && handle.dispatch_action(68, w) && w.dispatch_action(68), "action");
  require(w.focus_next() == 12 && w.focus_prev() == 11, "tab traversal");
  w.disable_focus();
  require(!w.focused() && !handle.focus(w), "disabled focus");
  w.capture_pointer(11, 2);
  w.capture_long_press(11);
  require(w.captured_hitbox() == 11 && w.has_long_press_capture(), "capture");
  w.release_pointer();
  require(!w.captured_hitbox(), "release");
  std::vector<Window::InputChange> events;
  auto token = w.observe_text_input([&](auto change) {
    events.push_back(change);
  });
  w.invalidate_character_coordinates();
  w.notify_text_input_changed();
  w.notify_text_selection_changed();
  require(events ==
              std::vector{Window::InputChange::coordinates, Window::InputChange::text, Window::InputChange::selection},
          "text notifications");
}
void paths_motion() {
  PathPoint triangle[] = {{0, 0}, {1, 0}, {0, 1}};
  PathStyle style;
  style.cap = LineCap::round;
  PathBuilder p;
  p.with_style(style)
      .stroke(3)
      .dash_array({2, 3})
      .add_polygon(triangle)
      .rotate(0)
      .scale(2, 3)
      .translate(1, 2)
      .transform(Matrix{});
  auto result = p.build();
  require(result.commands.size() == 4 && result.style.stroke == 3 && result.style.cap == LineCap::round &&
              result.style.dashes.size() == 2 && result.style.transform.apply({1, 1}) == Point{3, 5},
          "path recording");
  p.fill(true).move(0, 0).arc_to({5, 5}, 0, false, true, {10, 0}).relative_arc_to({5, 5}, 0, false, true, {10, 0});
  require(p.build().style.stroke == 0 && p.build().style.winding && p.current_point().x == 20, "arc endpoint");
  rejects<std::invalid_argument>([&] {
    p.dash_array({0});
  });
  auto redImage = std::make_shared<Image>(1, 1, std::vector<unsigned char>{0, 0, 255, 255});
  auto blueImage = std::make_shared<Image>(1, 1, std::vector<unsigned char>{255, 0, 0, 255});
  StyledImage img({});
  img.with_loading(redImage).with_fallback(blueImage).object_fit(ObjectFit::contain);
  require(img.image_style() == ObjectFit::contain && img.render(1, 1, true)->bgra[2] == 255 &&
              img.render(1, 1)->bgra[0] == 255,
          "pending and fallback image");
  auto gray = img.grayscale().render(1, 1);
  require(gray->bgra[0] == gray->bgra[2] && blueImage->bgra[2] == 0, "nonmutating grayscale");
  FrameAnimation repeating(Tick{100});
  repeating.repeat().with_steps(4);
  require(repeating.frame(Tick{10}, Tick{140}).phase.value == .25f, "stepped repeat");
  repeating.repeat_synced().with_easing([](float t) {
    return t * t;
  });
  require(repeating.frame(Tick{10}, Tick{155}).phase.value == .25f, "synced animation");
  FrameAnimation smooth(Tick{100});
  smooth.with_max_fps(50);
  AnimationElement element(Element{1, {0, 0, 8, 8}, "", Role::label});
  element
      .map_element([](Element& e) {
        e.text = "changed";
      })
      .with_animation(smooth,
                      [](Element& e, FrameAnimationPhase phase) {
                        e.opacity = phase.value;
                      })
      .with_animations({{smooth, [](Element& e, FrameAnimationPhase phase) {
                           e.radius = phase.interpolate(0.f, 4.f);
                         }}});
  auto [frame, wait] = element.frame({}, Tick{50});
  require(frame.text == "changed" && frame.radius == 2 && frame.opacity == .5f && wait == Tick{20},
          "composed animation");
  FrameAnimationPhase phase{1.25f};
  require(phase.clamp(0, 1).value == 1 && phase.interpolate_clamped(0.f, 2.f) == 2 &&
              phase.interpolate_between(.5f, 1.f, 0.f, 2.f) == 3 &&
              phase.interpolate_between_clamped(.5f, 1.f, 0.f, 2.f) == 2,
          "phase endpoints");
  SpringAnimation spring(Spring{});
  spring.from(2).to(SpringTarget{3, true}.resolve(2)).with_epsilon(.01f);
  SpringAnimationElement bounce(frame, spring, [](Element& e, float v) {
    e.radius = v;
  });
  bounce.map_element([](Element& e) {
    e.text = "spring";
  });
  auto [rest, active] = bounce.frame(Tick{10}, true);
  require(!active && rest.text == "spring" && rest.radius == 5, "reduced spring");
}
void windows_contracts() {
  App app;
  auto& host = WindowsApplication::get(app);
  auto info = host.platform_info();
  require(host.text_rendering_mode() == recommended_rendering_mode(), "default text rendering mode");
  require(!host.app_path().empty() && host.app_path() == info.application &&
              host.text_scale_factor() == info.textScale && info.textScale > 0 &&
              host.should_auto_hide_scrollbars() == info.autoHideScrollbars && host.power_mode() == info.powerSaver &&
              host.keyboard_layout().handle != 0,
          "Windows host properties");
  auto display = host.primary_display();
  require(!host.displays().empty() && display.primary && display.id && !display.bounds.is_empty() &&
              !display.work.is_empty() && host.find_display(display.id)->bounds == display.bounds &&
              !host.find_display(0),
          "display lookup");
  require(host.windows().empty() && !host.active_window() && !host.active_display() && host.window_stack().empty() &&
              !host.activate() && !host.graphical_environment(),
          "no attached windows");
  host.set_window_appearance(!info.dark);
  host.set_reduce_motion(true);
  host.set_cursor_hide_mode(CursorHideMode::typing);
  host.set_text_rendering_mode(TextRenderingMode::grayscale);
  require(host.window_appearance() != info.dark && host.reduce_motion() &&
              host.cursor_hide_mode() == CursorHideMode::typing &&
              host.text_rendering_mode() == TextRenderingMode::grayscale,
          "local overrides");
  host.set_window_appearance({});
  require(host.window_appearance() == info.dark, "restore system appearance");
  require(!host.can_select_mixed_files_and_dirs() && host.compositor_name().empty() && !host.button_layout() &&
              !host.tab_bar_visible() && !host.is_simple_fullscreen() && !host.can_preview_files() &&
              host.apple_press_and_hold_enabled() && host.thermal_state() == WindowsApplication::ThermalState::nominal,
          "platform defaults");
  rejects([&] {
    host.register_url_scheme("gpui-test").get();
  });
  auto environment = GraphicalEnvironment::detect();
  int unmodified = 7;
  environment.apply_to(unmodified);
  require(unmodified == 7 && !environment.desktop_environment(), "no desktop overrides");
  std::string changes;
  auto d = host.observe_displays([&] {
    changes += 'd';
  });
  auto k = host.on_keyboard_layout_change([&] {
    changes += 'k';
  });
  auto m = host.on_memory_warning([&] {
    changes += 'm';
  });
  auto p = host.on_power_mode_change([&] {
    changes += 'p';
  });
  auto s = host.on_system_sleep([&] {
    changes += 's';
  });
  auto r = host.on_system_wake([&] {
    changes += 'r';
  });
  auto t = host.on_text_scale_factor_change([&] {
    changes += 't';
  });
  auto l = host.on_app_lifecycle([&](Lifecycle state) {
    if (state == Lifecycle::running)
      changes += 'l';
  });
  auto q = host.on_app_quit([&] {
    changes += 'q';
  });
  host.announce(Lifecycle::running);
  for (auto change : {WindowChange::display,
                      WindowChange::keyboard,
                      WindowChange::low_memory,
                      WindowChange::power,
                      WindowChange::suspend,
                      WindowChange::resume,
                      WindowChange::textScale})
    host.changed(change);
  host.announce(Lifecycle::stopping);
  require(changes == "ldkmpsrtq", "filtered notifications");
  auto& tabs = SystemWindowTabController::init(app);
  tabs.init_visible(true);
  tabs.init_visible(false);
  require(tabs.is_visible(), "initial visibility once");
  tabs.set_visible(false);
  int selected = 0;
  tabs.sync_tab_group({{1,
                        "first",
                        [&] {
                          selected = 1;
                        }},
                       {2, "second", [&] {
                          selected = 2;
                        }}});
  tabs.add_tab(2, {{3, "third", [&] {
                      selected = 3;
                    }}});
  require(
      !tabs.is_visible() && tabs.get_next_tab_group_window(3)->id == 1 && tabs.get_prev_tab_group_window(1)->id == 3,
      "tab wrap");
  tabs.select_previous_tab(1);
  require(selected == 3 && tabs.last_active() == 3, "previous");
  tabs.select_next_tab(1);
  require(selected == 2, "next");
  tabs.update_last_active(1);
  tabs.update_tab_title(1, "one");
  tabs.update_tab_position(1, 2);
  require(tabs.tabs(3)->at(2).title == "one" && tabs.last_active() == 1, "tab reorder");
  tabs.move_tab_to_new_window(1);
  require(tabs.tab_groups().size() == 2 && tabs.tabs(1)->size() == 1, "split");
  tabs.merge_all_windows(1);
  require(tabs.tab_groups().size() == 1 && tabs.tabs(1)->size() == 3 && tabs.remove_tab(1)->title == "one" &&
              !tabs.tabs(1) && tabs.tabs(2)->size() == 2,
          "merge and remove");
}
void element_lists() {
  Text label("live");
  label.with_id(99);
  Rect rect{0, 0, 30, 10};
  require(label.id() == 99 && label.text() == "live" && label.into_element(rect).accessibleName == "live" &&
              Text::new_inaccessible("silent").into_element(rect).accessibleName.empty(),
          "accessible text");
  int hits = 0;
  InteractiveText link(5, rect, StyledText{"link", {}});
  auto interactive = link.on_click([&](const Event&) {
                           ++hits;
                         })
                         .on_hover([&](bool inside) {
                           if (inside)
                             hits += 2;
                         })
                         .tooltip("open")
                         .into_element();
  interactive.hoverCallback(true);
  interactive.clickHandler(Event{Kind::up});
  require(hits == 3 && interactive.help == "open", "link callbacks");
  Deferred later(label.into_element(rect));
  later.with_priority(3);
  require(later.priority() == 3 && later.into_element().deferredPaint, "deferred priority");
  Div div(1);
  div.child(Element{2, rect, "", Role::button});
  std::vector<Element> extra{{3, rect, "", Role::button}};
  div.extend(extra);
  Layout leaf;
  leaf.element = Element{4, rect, "", Role::button};
  div.children({leaf});
  int selected = 0;
  div.when(true,
           [&](Div&) {
             ++selected;
           })
      .when_else(
          false,
          [&](Div&) {
            selected = 0;
          },
          [&](Div&) {
            selected += 2;
          })
      .when_some(std::optional<int>{4},
                 [&](Div&, int value) {
                   selected += value;
                 })
      .when_none(std::optional<int>{}, [&](Div&) {
        selected += 8;
      });
  require(selected == 15 && div.map([](Div& d) {
    return d.request_layout().children.size();
  }) == 3,
          "builder branches");
  div.overflow_scroll().anchor_scroll(4);
  auto& root = div.request_layout();
  require(root.clipX && root.clipY && root.scrollTop == 4, "tracked axes");
  div.restrict_scroll_to_axis(Axis::vertical).track_scroll(0);
  require(!root.clipX && root.clipY && root.scrollTop == 0, "vertical only");
  Window window;
  Scene output;
  AnyElement erased(Element{10, rect, "first", Role::label});
  require(!erased.downcast_mut<int>() && erased.request_layout().element->text == "first", "erased type");
  erased.downcast_mut<Element>()->text = "second";
  require(erased.layout_as_root(30).w == 30, "root layout");
  erased.prepaint_at({2, 4}, {30, 10});
  erased.paint(window, output);
  require(output.nodes.at(0).bounds.x == 2 && output.nodes[0].text == "second", "prepaint origin");
  rejects([&] {
    erased.paint(window, output);
  });
  erased.prepaint_as_root({30, 10});
  erased.paint(window, output);
  erased.prepaint({30, 10});
  erased.paint(window, output);
  require(output.len() == 3 && output.nodes.back().bounds.x == 0, "repeated prepaint");
  ListViewport list;
  Rect viewport{2, 3, 50, 30};
  list.uniform(10, 10, 30);
  list.arrange(viewport);
  require(list.viewport_bounds() == viewport && list.is_scrollable() && list.max_offset_for_scrollbar() == 70 &&
              list.bounds_for_item(0)->y == 3,
          "uniform viewport");
  int changes = 0;
  list.set_scroll_handler([&](auto) {
    ++changes;
  });
  list.set_offset_from_scrollbar(20);
  list.arrange(viewport);
  require(list.scroll_px_offset_for_scrollbar() == 20 && list.logical_scroll_top()->second == 0 &&
              list.logical_scroll_bottom()->second == 0 && list.top_item() == 2 && changes > 0,
          "logical anchors");
  list.scroll_to_bottom();
  require(list.is_scrolled_to_end(), "bottom");
  list.scroll_to_top_of_item(1);
  list.arrange(viewport);
  require(list.top_item() == 1, "top alignment");
  list.scroll_to_item_strict(4, VirtualList::Align::start);
  list.arrange(viewport);
  require(list.top_item() == 4, "strict alignment");
  list.scroll_to_item_with_offset(0, VirtualList::Align::start, 0);
  list.arrange(viewport);
  require(list.top_item() == 0, "item offset");
  list.set_follow_mode(true);
  require(list.following(), "follow tail");
  list.set_follow_mode(false);
  list.set_item_measurement_readiness([](Id) {
    return true;
  });
  int measured = 0;
  auto measure = [&](Id, float) {
    ++measured;
    return rect;
  };
  list.measure_all(viewport, measure);
  require(measured >= 10, "all rows measured");
  list.remeasure_items(0, 2);
  list.measure_all(viewport, measure);
  require(measured >= 12, "selected remeasure");
  list.remeasure();
  rejects<std::out_of_range>([&] {
    list.remeasure_items(9, 2);
  });
}
void uniform_seeks() {
  using Align = VirtualList::Align;
  auto handle = std::make_shared<UniformRows>();
  require(!handle->is_scrolled_to_end() && !handle->is_scrollable(), "unmeasured list");
  for (float height : {12.5f, 20.f})
    for (bool flipped : {false, true}) {
      UniformList list(15, height);
      list.track_scroll(handle)
          .y_flipped(flipped)
          .with_sizing_behavior(ListSizingBehavior::infer)
          .with_horizontal_sizing_behavior(ListSizingBehavior::infer)
          .with_width_from_item(2);
      auto draw = [&] {
        return list.render({0, 0, 100, height * 5}, [&](size_t i) {
          return Element{Id(i + 1), {0, 0, i == 2 ? 65.f : 80.f, height}, "", Role::button};
        });
      };
      handle->scroll_to_bottom();
      auto end = draw();
      require(handle->is_scrollable() && handle->is_scrolled_to_end() == true && end.nodes.front().bounds.w == 65 &&
                  end.nodes.front().id == (flipped ? 5 : 11),
              "bottom on layout");
      for (auto align : {Align::nearest, Align::start, Align::center, Align::end})
        for (bool strict : {false, true})
          for (size_t extra : {0u, 2u})
            for (int target = 0; target < 15; ++target) {
              handle->set(5 * height);
              size_t index = static_cast<size_t>(flipped ? 14 - target : target);
              if (strict && extra)
                handle->scroll_to_item_strict_with_offset(index, align, extra);
              else if (strict)
                handle->scroll_to_item_strict(index, align);
              else if (extra)
                handle->scroll_to_item_with_offset(index, align, extra);
              else
                handle->scroll_to_item(index, align);
              require(handle->logical_scroll_top_index() == index, "pending target");
              draw();
              int low = align == Align::end ? 0 : static_cast<int>(extra);
              int high = align == Align::end ? 4 - static_cast<int>(extra) : 4;
              bool visible = target >= 5 + low && target <= 5 + high;
              int slot = align == Align::start    ? low
                         : align == Align::end    ? high
                         : align == Align::center ? (low + high) / 2
                                                  : std::clamp(target - 5, low, high);
              int expected = !strict && visible ? 5 : std::clamp(target - slot, 0, 10);
              require(handle->position() == expected * height &&
                          handle->logical_scroll_top_index() == static_cast<size_t>(expected),
                      "logical scroll alignment");
            }
    }
}
void entity_routes() {
  ApplicationHandle app;
  HeadlessWindows windows(app);
  auto root = windows.open(9);
  WindowContext<int> wc(root);
  auto model = wc.new_window_entity(3);
  auto weak = model.weak();
  require(weak.update_in(wc,
                         [](int& n, Window&, App&) {
                           n += 2;
                         }),
          "window-bound update");
  std::vector<std::shared_ptr<void>> tokens;
  int changes = 0, releases = 0;
  std::string route;
  app.update([&](App& a) {
    Context<int> ctx(a, model);
    Entity<int> source(a, 1);
    Events<int> stream(a);
    tokens.push_back(ctx.observe_self([&] {
      ++changes;
    }));
    tokens.push_back(ctx.on_release([&]() noexcept {
      ++releases;
    }));
    tokens.push_back(ctx.on_drop([&]() noexcept {
      ++releases;
    }));
    tokens.push_back(ctx.on_release_in(root, [&](Window&) {
      ++releases;
    }));
    tokens.push_back(ctx.observe(source, [&](int&, auto&) {
      route += 'o';
    }));
    tokens.push_back(ctx.observe_in(root, source, [&](int&, auto&, Window&) {
      route += 'w';
    }));
    tokens.push_back(ctx.observe_global_in<int>(root, [&](int&, auto&, Window&) {
      route += 'g';
    }));
    tokens.push_back(ctx.subscribe_in(root, stream, [&](int&, auto&, Window&, int n) {
      if (n == 4)
        route += 'e';
    }));
    tokens.push_back(ctx.observe_release(source, [&](int&, auto&) {
      route += 'r';
    }));
    tokens.push_back(ctx.observe_release_in(root, source, [&](int&, auto&, Window&) {
      route += 's';
    }));
    ctx.defer_in(root, [&](int&, auto&, Window&) {
      route += 'd';
    });
    ctx.notify();
    source.write(a, 2);
    a.set_global(42);
    ctx.emit(stream, 4);
    // Preserve the source until its change notifications have drained.
    a.defer([source] {});
  });
  app.pump();
  app.pump();
  std::sort(route.begin(), route.end());
  require(route == "degorsw" && changes >= 1, "model and window notifications");
  model = {};
  app.pump();
  require(releases == 3 && !weak.update_in(wc, [](int&, Window&, App&) {}), "release callbacks");
}
void journal_boundaries() {
  namespace p = gpui::profiling;
  p::RecorderState trace;
  trace.update_running_task(4);
  require(trace.get_current_thread_task_timings(8).at(0).duration() == 4, "live poll");
  trace.finish_task(10);
  trace.save_action_timing({"work", 3, 7, 2});
  require(!trace.take_action_stats().is_empty() && trace.take_action_stats().is_empty(), "drain actions");
  p::RefreshStats::Bucket old{1, 1, 0, 0, {{3}}}, current{2, 1, 1, 1, {{3, 5}}};
  require(current.since(old).durations.values == std::vector<p::Time>{5} && !old.since(current).drawn,
          "histogram delta");
  p::ThreadTimings thread("worker", std::this_thread::get_id(), 1);
  p::ProfilingCollector collector(2);
  require(collector.startup_time() == 2 && !p::TaskTiming::placeholder().poll_duration(), "empty poll");
  thread.update_running_task(3, 4);
  require(thread.get_thread_task_timings(6).timings.at(0).poll_duration() == 2, "running snapshot");
  auto completed = thread.save_task_timing(9);
  auto entry = p::SerializedTaskTiming::from(2, completed);
  require(entry.start == 2 && entry.duration == 5, "relative start");
  p::ThreadTaskTimings batch[] = {thread.get_thread_task_timings()};
  auto converted = p::SerializedThreadTaskTimings::convert(2, batch[0]);
  require(converted.name == "worker" && converted.timings.at(0).duration == 5, "thread serialization");
  auto delta = collector.collect_unseen(batch);
  require(delta.at(0).timings.size() == 1 && collector.collect_unseen(batch).empty(), "incremental polling");
  thread.update_running_task(9, 10);
  thread.save_task_timing(12);
  rejects<std::invalid_argument>([&] {
    thread.update_running_task(14, 13);
  });
  thread.update_running_task(13, 14);
  rejects<std::invalid_argument>([&] {
    collector.collect_unseen(std::array{thread.get_thread_task_timings(15)});
  });
  thread.save_task_timing(16);
  batch[0] = thread.collect_and_reset();
  require(collector.collect_unseen(batch).at(0).timings.at(0).start == 12 &&
              thread.get_thread_task_timings().timings.empty(),
          "bounded history");
  collector.reset();
  require(collector.collect_unseen(batch).size() == 1, "replay after reset");
  p::Time bounds[] = {1, 3};
  require(p::histogram_bucket_counts({{1, 0, 2, 4}}, bounds) == std::vector<size_t>{2, 1, 1} &&
              p::as_str(p::ViewPhase::prepaint) == "prepaint",
          "bucket edges");
  p::ActionStatistics actions;
  actions.update_running_action("click", 10);
  actions.save_action_timing(12);
  require(actions.take().at(0).duration() == 2 && actions.is_empty(), "completed action");
  p::WindowProfiler window;
  auto& journal = window.foreground_journal();
  p::HangDetector monitor(journal, 0, 5, 3);
  auto reader = journal.collector();
  p::FrameTimingCollector frames(journal);
  window.begin_input(1);
  window.end_input(3);
  window.begin_draw(4);
  window.end_draw(11);
  require(monitor.poll().empty(), "wait for boundary");
  window.record_present(2, 12, true, true);
  auto issues = monitor.poll();
  require(issues.size() == 1 && monitor.poll().empty() && monitor.first_present_at() == 12 &&
              monitor.take_active_time(13, 8) == 8 && monitor.take_active_time(13, 8) == 0,
          "incident cursor");
  auto& issue = issues.front();
  require(p::as_str(issue.trigger) == "threshold" && issue.active_window().first == 2 &&
              issue.snapshot.dirty_at() == 2 && issue.snapshot.dirty_to_present_duration() == 10 &&
              issue.convert(0, 1).contributors.size() == 1,
          "incident serialization");
  require(frames.collect_unseen().size() == 1 && frames.collect_unseen().empty(), "frame cursor");
  p::IntervalSealer intervals(0);
  intervals.note_lost(2);
  p::Event folds[] = {{0, 1, p::Kind::fold}};
  require(intervals.push_entries(folds).empty(), "split batch");
  auto sealed = intervals.push_entries(reader.collect_unseen().events);
  require(sealed.at(0).data.lost == 2 && sealed.front().end_time() == 12 &&
              sealed.front().small_poll_summary().values == std::vector<p::Time>{1},
          "interval loss and fold");
}
void windows_routing() {
  Window w;
  int inputs = 0;
  auto mouse = w.on_mouse_event([&](const Event&, Phase p) {
    inputs += capture(p) ? 1 : 2;
    return false;
  });
  auto key = w.on_key_event([&](const Event&, Phase p) {
    return capture(p);
  });
  auto modifiers = w.on_modifiers_changed([&](const Event&, Phase p) {
    return bubble(p);
  });
  w.handle_input({Kind::move});
  require(inputs == 3 && w.handle_input({Kind::key_down}) && w.handle_input({Kind::modifiers_changed}),
          "window capture and bubble");
  auto pool = gpui::background_executor();
  ImageCache images;
  auto cached = images.use_asset("icon", [&] {
    return std::make_shared<Image>(1, 1, std::vector<unsigned char>{1, 2, 3, 255});
  });
  require(images.get_asset("icon") == cached && images.drop_image("icon") && !images.drop_image("icon"),
          "cache insertion and eviction");
  auto worker = pool.dedicated().name("gpui-check").executor();
  require(&pool.scheduler() == &pool && worker.submit([] {
                                                return 42;
                                              }).get() == 42,
          "dedicated result");
  namespace ex = gpui::executor;
  App dispatcher;
  ex::LocalExecutor native(dispatcher);
  auto submitted = native.to_send().spawn([] {
    return 19;
  });
  dispatcher.pump();
  require(submitted.get() == 19 && native.dedicated()
                                           .spawn([] {
                                             return 20;
                                           })
                                           .get() == 20,
          "send and dedicated");
  auto meta = ex::RunnableMeta::new_with_callers_location();
  require(meta.site.line() > 0 && ex::weight(ex::Priority::high) > ex::weight(ex::Priority::medium),
          "executor metadata");
  auto released = ex::Task<void>::ready();
  std::move(released).detach();
  rejects([&] {
    std::move(released).detach();
  });
  auto ready = ex::Task<int>::ready(4);
  require(ready.with_timeout(Tick{}) && ready.get() == 4, "completed future");
  std::promise<int> pending;
  ex::Task<int> task(pending.get_future());
  require(!task.with_timeout(Tick{}), "pending future");
  auto failure = std::make_shared<std::promise<bool>>();
  auto seen = failure->get_future();
  std::move(task).detach_and_log_err_with_backtrace([failure](std::exception_ptr error, std::source_location site) {
    failure->set_value(error != nullptr && site.line() > 0);
  });
  pending.set_exception(std::make_exception_ptr(std::runtime_error("planned")));
  require(seen.wait_for(std::chrono::seconds(5)) == std::future_status::ready && seen.get(), "failure log");
  TestScheduler clock;
  clock.with_seed(7);
  auto session = clock.session();
  ex::LocalExecutor local(session);
  require(clock.allocate_session_id() != session.id && local.scheduler().session_id() == session.id &&
              !clock.yield_random(),
          "isolated scheduler");
  rejects([&] {
    local.to_send();
  });
  auto restricted = Application::new_inaccessible(gpui::current_platform(true));
  auto restrictedHandle = restricted.run_embedded([](App&) {});
  require(restrictedHandle.update([](App& a) {
    return a.service<ApplicationEvents>().inaccessible;
  }),
          "inaccessible application");
  auto product = gpui::application();
  int drops = 0, restarts = 0, quits = 0, keys = 0, refreshes = 0;
  KeyDispatch pendingKeys;
  int transitions = 0;
  std::shared_ptr<void> retained;
  {
    auto instance = gpui::headless();
    auto handle = instance.run_embedded([](App&) {});
    retained = handle.to_async().on_drop([&] {
      ++drops;
    });
    auto refresh = handle.update([&](App& a) {
      return a.service<ApplicationEvents>().refresh.subscribe(a, [&](bool value) {
        refreshes += value;
      });
    });
    handle.to_async().refresh();
    require(refreshes == 1 && !drops, "async refresh before drop");
  }
  require(drops == 1 && gpui::current_platform(true) != nullptr, "headless teardown");
  ImageDecoder decoder;
  decoder.extensions["test"] = [](auto, auto, auto) {
    return Bitmap{};
  };
  product.with_assets([](std::string_view, std::stop_token) {
    std::string svg = "<svg xmlns='http://www.w3.org/2000/svg' width='2' height='2'><rect width='2' height='2'/></svg>";
    return std::vector<unsigned char>(svg.begin(), svg.end());
  });
  product.with_image_decoder(std::move(decoder));
  auto handle = product.run_embedded([](App&) {});
  Svg asset;
  rejects<std::exception>([&] {
    asset.external_path("nonexistent-gpui-test-folder/missing.svg");
  });
  asset.path(*handle.assets(), "icon.svg").with_transformation(Transformation{}.with_translation({5, 0}));
  require(asset.render(2, 2)->bgra.at(3) == 0, "translated outside canvas");
  asset.with_timed_transformation(TimedTransformation(Tick{10}));
  require(asset.render(2, 2)->width == 2, "timed SVG");
  CustomHeaders extra;
  extra.set("X-Check", "value");
  HttpRequest request{};
  request.extra_headers(extra);
  require(request.headers.iter().at("x-check") == "value", "additional headers");
  auto proxy = read_proxy_from_env();
  auto exceptions = read_no_proxy_from_env();
  require((!proxy || proxy->find("://") != std::string::npos) && (!exceptions || !exceptions->empty()),
          "environment proxy syntax");
  auto icon = handle.svg_renderer()("icon.svg", 2, 2);
  require(icon && icon->width == 2 && icon->height == 2, "SVG asset");
  require(handle.image_decoder().extensions.contains("test") &&
              product.path_for_auxiliary_executable("worker.exe").ends_with("worker.exe"),
          "application services");
  auto model = handle.update([](App& a) {
    return Entity<int>(a, 3);
  });
  HeadlessWindows windows(handle);
  auto root = windows.open(5);
  int executions = 0;
  handle.update([&](App& a) {
    Context<int> ctx(a, model);
    auto dispatch = [&](int&, Context<int>&, Window&) {
      ++executions;
    };
    auto first = ctx.spawn_in(root, dispatch);
    auto second = ctx.spawn_in_with_priority(root, 3, dispatch);
    a.pump();
    first.get();
    second.get();
    require(executions == 2, "foreground window work");
  });
  std::vector<Subscription> tokens;
  handle.update([&](App& a) {
    require(!a.leak_detector_snapshot().empty(), "live model");
    Context<int> ctx(a, model);
    pendingKeys.bindings.timeout = Tick{56};
    require(pendingKeys.bindings.duration() == Tick{56}, "configured chord timeout");
    ctx.observe_pending_input(pendingKeys, [&](int&, Context<int>&, bool value) {
      transitions += value ? 1 : 2;
    });
    pendingKeys.pendingChanged(true);
    pendingKeys.pendingChanged(false);
    require(transitions == 3, "pending observer");
    tokens.emplace_back(ctx.on_app_restart([&](int&, Context<int>&, bool) {
      ++restarts;
    }));
    tokens.emplace_back(ctx.on_app_quit([&](int&, Context<int>&, bool) {
      ++quits;
    }));
    tokens.emplace_back(ctx.observe_keystrokes([&](int&, Context<int>&, const Event&) {
      ++keys;
    }));
    auto& events = a.service<ApplicationEvents>();
    auto stop = events.intercept_keystrokes([](const Event&) {
      return true;
    });
    require(events.dispatch_keystroke(a, {Kind::down}), "interception");
    stop.reset();
    require(!events.dispatch_keystroke(a, {Kind::up}), "released interceptor");
    auto action = events.on_action(8, [] {
      return true;
    });
    require(events.dispatch_action(8) && !events.dispatch_action(9), "action selection");
    action.reset();
    require(!events.dispatch_action(8), "action released");
  });
  require(keys == 1, "observer only sees unconsumed input");
  product.set_restart_path("fake.exe");
  product.set_restart_arguments({"one two", "three"});
  rejects([&] {
    product.restart([](auto&, auto&) {
      throw std::logic_error("failed");
    });
  });
  bool launched = false;
  product.restart([&](auto& path, auto& args) {
    launched = path == "fake.exe" && args == std::vector<std::string>{"one two", "three"};
  });
  require(launched && restarts == 2 && quits == 1, "retry restart without spawning");
}
void text_and_rows() {
  App app;
  TextStyle style;
  style.font.size = 10;
  Highlight highlight;
  highlight.bold = true;
  highlight.italic = true;
  auto run = style.highlight(highlight).to_run(5);
  require(run.bold && run.italic && run.last == 5 && !style.font.bold &&
              std::abs(style.line_height_in_pixels(16) - 12) < .001f,
          "font and line refinement");
  auto blankGuard = ActivityGuard::noop();
  int releases = 0;
  {
    ActivityGuard acquired([&]() noexcept {
      ++releases;
    });
    auto copy = acquired;
    require(!releases, "guard retained");
  }
  require(releases == 1 && named_usize("item", 1) != named_usize("item", 2), "guard cleanup and named ids");
  auto rows = std::make_shared<UniformRows>(10, 10, 20);
  auto anchor = ScrollAnchor::for_handle(rows);
  require(anchor.scroll_to(5), "live anchor");
  rows.reset();
  require(!anchor.scroll_to(0), "released anchor");
  NoopTextSystem noop;
  require(noop.shape_line("abc", 12)->len() == 3, "no-op layout");
  DragState drag(app);
  drag.start(FileDragPaths{{"one", "two"}});
  drag.set_active_drag_cursor_style(Cursor::hand);
  require(drag.has_active_drag() && drag.active_drag_cursor_style() == Cursor::hand &&
              drag.drag().type() == typeid(FileDragPaths) && drag.dragged_item<FileDragPaths>()->paths()[1] == "two",
          "file drag payload");
  drag.stop_active_drag();
  require(!drag.has_active_drag() && !drag.active_drag_cursor_style(), "cancel drag");
  rejects([&] {
    drag.set_active_drag_cursor_style(Cursor::arrow);
  });
  Element node{1, {0, 0, 10, 10}, "root", Role::button};
  node.background(0x123456).border_color(0x234567).border_widths({1, 2, 3, 4}).corner_radii(Corners::all(3));
  require(node.color == 0x123456 && node.borderColor == 0x234567 && node.borderWidths->left == 4 &&
              node.corners->topLeft == 3 && node.text_style() == node.labelStyle,
          "quad properties");
  GridRefinement grid;
  require(!grid.is_some(), "empty grid refinement");
  grid.repeat = uint16_t{3};
  require(grid.is_some() && grid.resolve({1, GridMinimum::minContent}).expand().size() == 3, "grid repeat override");
  auto seeded = TestAppContext::builder().with_seed(13).with_seed(25).build();
  require(seeded.rng()() == std::mt19937(25)(), "last seed wins");
  TextStyleRefinement refinement;
  require(!refinement.is_some(), "empty text refinement");
  refinement.strike = false;
  require(refinement.is_some() && !refinement.refine(run).strike, "explicitly cleared strike");
  refinement.underline = true;
  require(refinement.refine(run).underline && mouse_buttons.size() == 5 && mouse_buttons.front() == MouseButton::left,
          "underline and mouse buttons");
  require(node.has_opaque_background() && !node.overflow_mask(), "default paint");
  node.clip = node.bounds;
  require(node.overflow_mask() == node.bounds, "overflow mask");
  node.clip.reset();
  AccessibleSubtree tree(node);
  Element leaf{tree.synthetic_node_id(), {}, "leaf", Role::button};
  tree.push_child(leaf);
  require(tree.parent_node().id == 1 && tree.synthetic_node_id() == 3, "unique children");
  rejects<std::invalid_argument>([&] {
    tree.push_child(leaf);
  });
  node.a11y_synthetic_children({leaf}).accessibility_id("stable");
  require(node.automationId == "stable" && node.syntheticChildren.at(0).parent == 1 &&
              !node.syntheticChildren.at(0).hitTest && node.source_location().number == node.source.number,
          "synthetic metadata");
  require(std::get<Element>(LineFragment::element(node).value).id == 1 &&
              std::get<std::string>(LineFragment::text("abc").value) == "abc",
          "fragment variants");
  Window w;
  Scene staged;
  int renders = 0;
  auto any = render_once([&] {
    ++renders;
    return node;
  });
  any.defer_draw(w, staged, {2, 3}, {10, 10}, 7, Rect{0, 0, 20, 20});
  require(
      renders == 1 && staged.nodes.at(0).deferredPaint && staged.nodes[0].zIndex == 7 && staged.nodes[0].bounds.x == 2,
      "deferred offset and priority");
  auto erased = into_any_element(node);
  require(erased.request_layout().element->id == 1, "erased node");
  Scene active;
  bool enabled = false;
  node.on_action_when(
      27,
      [&] {
        return enabled;
      },
      [] {
        return true;
      });
  active.add(node);
  w.commit(std::move(active));
  auto focus = w.handle(1);
  struct Focusable {
    FocusHandle token;
    FocusHandle focus_handle() const { return token; }
  };
  Entity<Focusable> model(app, Focusable{focus});
  Context<Focusable> cx(app, model);
  require(cx.focus_self(w), "focus model");
  int received = 0;
  auto action = w.handler_for(model, [&](Focusable&, Window&, auto&) {
    ++received;
  });
  auto listener = w.listener_for(model, [&](Focusable&, int count, Window&, auto&) {
    received += count;
  });
  require(action(w, app) && listener(3, w, app) && received == 4, "entity callbacks");
  w.set_window_cursor_style(Cursor::arrow);
  w.set_cursor_style(Cursor::hand, 1);
  require(w.cursor_style_at({3, 3}) == Cursor::hand && w.cursor_style_at({30, 30}) == Cursor::arrow,
          "hitbox cursor before window default");
  auto modifiers = w.on_modifiers_changed([&](const Event& e, Phase p) {
    if (capture(p) && e.shift && !e.control)
      ++received;
    return false;
  });
  w.set_modifiers(false, true, false);
  require(received == 5, "modifier state injection");
  TooltipState tooltip;
  tooltip.touch(1);
  require(tooltip.is_hovered(1, node.bounds, {2, 2}) && !tooltip.is_hovered(2, node.bounds, {2, 2}) &&
              !tooltip.is_hovered(1, node.bounds, {12, 12}),
          "tooltip target and bounds");
  require(window_button_id(WindowControl::maximize) == "maximize" && placeholder_hitbox() == 0 &&
              hash_text_location("a") == 0xaf63dc4c8601ec8cULL && PrimitiveCounts{1, 2, 3, 4, 5}.total() == 15,
          "stable identities and counts");
  require(focus.focus(w) && !w.dispatch_action(27), "disabled action");
  enabled = true;
  require(w.dispatch_action(27), "enabled action");
  w.stop_propagation();
  require(w.propagation_stopped(), "stop");
  w.propagate();
  require(!w.propagation_stopped(), "resume");
  w.handle_input({Kind::key_down});
  require(w.last_input_was_keyboard() && !w.last_input_was_touch(), "keyboard modality");
  Event touch{Kind::down, 2, 2};
  touch.pointer = Pointer::touch;
  w.handle_input(touch);
  require(w.last_input_was_touch() && !w.last_input_was_keyboard() && touch.to_platform_input().kind_name() == "down" &&
              touch.touch_event()->x == 2 && ScrollDelta{}.precise() && !Tiling{}.is_tiled() &&
              Tiling::tiled().is_tiled(),
          "touch modality");
  ListViewport focusable;
  focusable.reset_with_uniform_height(2, 10, 10);
  std::pair<Id, FocusHandle> replace[] = {{30, focus}};
  focusable.splice_focusable(0, 1, replace, 10);
  require(focusable.item_focus(30)->id == focus.id, "focusable splice");
  auto expression = KeyBindingContextPredicate::parse("Editor");
  KeyContext tags[] = {KeyContext::parse("Editor")};
  require(expression.eval(tags) && expression.is_superset(expression) &&
              !KeyBindingContextPredicate::parse("Terminal").eval(tags),
          "context predicate");
  SpringAnimationElement motion(node, SpringAnimation(Spring{}), [](Element&, float) {});
  motion.playback().with_epsilon(.125f);
  require(motion.playback().tolerance == .125f, "playback state");
  auto keyboard = WindowsKeyboardLayout::current();
  auto mapper = WindowsApplication::get(app).keyboard_mapper();
  require(!keyboard.id.empty() && !keyboard.name.empty() &&
              mapper.get_key_equivalents() == keyboard.mapper.get_key_equivalents() &&
              !mapper.map_key_equivalent(Stroke{65}, false).key_char(),
          "keyboard layout and opt-out");
  FontReports reports;
  size_t boundaries[] = {0, 1, 2};
  auto absent = FontReports::for_text_indices("ab", boundaries, {1, 1, 0}, [](size_t i) {
    return i == 1;
  });
  for (auto& missingGlyph : absent)
    reports.report(missingGlyph);
  require(absent.size() == 2 && absent.at(1).grapheme == "b" && absent[1].monospace && reports.reports.size() == 2,
          "deduplicated missing clusters");
  FontCatalog catalog;
  auto base = catalog.resolve("Arial");
  int missing = 0;
  catalog.set_missing_glyph_sink([&](char32_t) {
    ++missing;
  });
  auto observation = catalog.on_missing_glyphs([&](char32_t) {
    missing += 2;
  });
  auto other = catalog.resolve("Segoe UI");
  auto face = catalog.get(other);
  require(face.info().fallback_class() == FallbackClass::proportional &&
              !face.is_color_glyph(face.glyph(U'A', 14, false).index),
          "font class and color");
  auto before = catalog.size();
  std::vector<std::vector<unsigned char>> invalidFonts{{0, 1}};
  rejects<std::exception>([&] {
    catalog.add_fonts(invalidFonts);
  });
  require(catalog.size() == before, "rejected font batch");
  catalog.get(base).glyph(0x10ffff, 12, false);
  catalog.set_missing_glyph_sink({});
  catalog.get(other).glyph(0x10ffff, 12, false);
  require(missing == 5 && catalog.fallback_font(base, U'A') == other, "font observations and fallback");
  FontId skip[] = {other};
  require(catalog.fallback_font(base, U'A', skip) != other, "excluded font");
  auto fonts = gpui::text_system();
  auto wrapper = line_wrapper(fonts, 14);
  StyledText text{"abcdef ghijkl mnopqrst", {}};
  auto width = fonts->layout_width("abcdef ", 14);
  auto line = wrapper.truncate_line(text, width, ".");
  auto clipped = wrapper.truncate_wrapped_line(text, width, 2, ".");
  require(line.text.ends_with(".") && clipped.text.ends_with(".") && clipped.text.size() > line.text.size() &&
              wrapper.wrap_line(text.text, width).size() > 2 &&
              wrapper.truncate_wrapped_line(text, width, 0, ".").text.empty(),
          "truncate wrapped paragraph");
  auto layout = text.layout(*fonts, 500, 14);
  RowGeometry row(*layout, 500, TextAlign::center);
  auto start = row.position_for_index(0);
  require(start.x > 0 && row.index_for_position({start.x + 1, start.y + 1}) == 0 &&
              row.closest_index_for_position({0, 1}) == 0,
          "aligned geometry");
  ListViewport list;
  list.reset_with_uniform_height(10, 10, 30);
  list.arrange({0, 0, 50, 30});
  list.set_offset({0, 20});
  list.with_uniform_item_height(15);
  require(list.top_item() == 2 && list.offset().y == 30 && list.max_offset().y == 120, "height hint anchor");
  rejects<std::invalid_argument>([&] {
    list.with_uniform_item_height(-1);
  });
  Event e{Kind::down};
  require(e.is_focusing(), "primary down");
  e.kind = Kind::up;
  require(e.is_focusing(), "primary up");
  e.kind = Kind::move;
  require(!e.dragging(), "no buttons");
  e.code = static_cast<unsigned>(MouseButton::left);
  require(e.dragging(), "primary drag");
}
}  // namespace
int main(int argc, char** argv) {
  if (argc != 2)
    return 2;
  try {
    std::string_view name(argv[1]);
    for (auto [key, fn] :
         std::initializer_list<std::pair<std::string_view, void (*)()>>{{"journal_boundaries", journal_boundaries},
                                                                        {"windows_routing", windows_routing},
                                                                        {"text_and_rows", text_and_rows},
                                                                        {"retained_views", retained_views},
                                                                        {"frame_records", frame_records},
                                                                        {"font_runs", font_runs},
                                                                        {"window_scopes", window_scopes},
                                                                        {"paths_motion", paths_motion},
                                                                        {"windows_contracts", windows_contracts},
                                                                        {"element_lists", element_lists},
                                                                        {"uniform_seeks", uniform_seeks},
                                                                        {"entity_routes", entity_routes},
                                                                        {"geometry", geometry},
                                                                        {"colors", colors},
                                                                        {"animation", animation},
                                                                        {"clock_cases", clock_cases},
                                                                        {"visual", visual},
                                                                        {"simulation", simulation},
                                                                        {"resources", resources},
                                                                        {"scheduler_cases", scheduler_cases},
                                                                        {"entities", entities},
                                                                        {"input", input},
                                                                        {"editing", editing}}) {
      if (key == name) {
        fn();
        return 0;
      }
    }
    return 2;
  } catch (const std::exception& e) {
    std::cerr << argv[1] << " failed with " << e.what() << '\n';
    return 1;
  }
}
