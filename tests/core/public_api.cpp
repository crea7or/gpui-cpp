#include "../../src/core/caught.h"
#include <gpui/collections.h>
#include <gpui/elements.h>
#include <gpui/motion.h>
#include <gpui/platform_flags.h>
#include <gpui/profiling.h>
#include <gpui/randomized_element_tree.h>
#include <gpui/shortcut_scope.h>
#include <gpui/styled_reflection.h>
#include <gpui/testing.h>
#include <gpui/text_geometry.h>

#include <iostream>
#include <stdexcept>

namespace {
using namespace gpui;
void check(bool value, const char* what) {
  if (!value)
    throw std::runtime_error(what);
}
void preset_contracts() {
  size_t count = 0;
  for (auto& method : styled_reflection::methods()) {
    auto name = method.name;
    auto divide = name.find('_');
    if (divide == name.npos)
      continue;
    std::string key(name.substr(0, divide));
    auto suffix = name.substr(divide + 1);
    if (key == "min" || key == "max" || key == "gap" || key == "rounded" || key == "border") {
      auto side = suffix.substr(0, suffix.find('_'));
      if (side == "size" || side == "w" || side == "h" || side == "x" || side == "y" || side == "t" || side == "b" ||
          side == "l" || side == "r" || side == "tl" || side == "tr" || side == "bl" || side == "br") {
        if (side == suffix)
          continue;
        key += "_";
        key += side;
        suffix.remove_prefix(side.size() + 1);
      }
    }
    if (suffix.empty() || suffix == "auto")
      continue;
    bool neg = suffix.starts_with("neg_");
    if (neg)
      suffix.remove_prefix(4);
    auto value = [&](float extent) -> std::optional<float> {
      if (key.starts_with("rounded")) {
        if (suffix == "full")
          return 9999.0f;
        static const std::map<std::string_view, float> scale{{"none", 0.0f},
                                                             {"xs", 2.5f},
                                                             {"sm", 5.0f},
                                                             {"md", 7.5f},
                                                             {"lg", 10.0f},
                                                             {"xl", 15.0f},
                                                             {"2xl", 20.0f},
                                                             {"3xl", 30.0f}};
        if (auto i = scale.find(suffix); i != scale.end())
          return i->second;
        return {};
      }
      if (suffix == "full")
        return extent;
      if (suffix == "px")
        return 1.0f;
      if (suffix.find_first_not_of("0123456789p_") != suffix.npos)
        return {};
      auto str = std::string(suffix);
      std::replace(str.begin(), str.end(), 'p', '.');
      auto split = str.find('_');
      if (split != str.npos)
        return extent * std::stof(str) / std::stof(str.substr(split + 1));
      return std::stof(str) * (key.starts_with("border") ? 1.f : 5.f);
    };
    auto x = value(120), y = value(60);
    if (!x || !y)
      continue;
    float sx = neg ? -*x : *x, sy = neg ? -*y : *y;
    float w = std::max(0.f, sx), h = std::max(0.f, sy);
    Layout n{};
    n.element.emplace(Element{1, {}, ""});
    n.element->radius = 0;
    Styled builder(n, {120, 60}, 20);
    method.invoke(builder);
    auto expect = [&](float result, float expected) {
      if (!(std::abs(result - expected) < .001f))
        throw std::runtime_error(std::string(name));
    };
    if (key == "size" || key == "w" || key == "h") {
      if (key != "h")
        expect(n.style.width, w);
      if (key != "w")
        expect(n.fixedHeight.value(), h);
    } else if (key.starts_with("min_") || key.starts_with("max_")) {
      if (!key.ends_with("_h"))
        expect(key[1] == 'i' ? n.style.minWidth : n.style.maxWidth, w);
      if (!key.ends_with("_w"))
        expect(key[1] == 'i' ? n.minimumHeight : n.maximumHeight, h);
    } else if (key == "gap" || key == "gap_x" || key == "gap_y") {
      if (key != "gap_y")
        expect(n.horizontalGap.value(), w);
      if (key != "gap_x")
        expect(n.verticalGap.value(), h);
    } else if (key == "inset" || key == "top" || key == "bottom" || key == "left" || key == "right") {
      if (key == "inset" || key == "top")
        expect(n.offsets.top.value(), sy);
      if (key == "inset" || key == "bottom")
        expect(n.offsets.bottom.value(), sy);
      if (key == "inset" || key == "left")
        expect(n.offsets.left.value(), sx);
      if (key == "inset" || key == "right")
        expect(n.offsets.right.value(), sx);
    } else if (key.starts_with("rounded")) {
      auto c = n.element->corners.value();
      auto side = key == "rounded" ? "" : key.substr(8);
      auto radius = [&](std::string_view corner) {
        return corner.find(side) != corner.npos ? w : 0.f;
      };
      expect(c.topLeft, radius("tl"));
      expect(c.topRight, radius("tr"));
      expect(c.bottomLeft, radius("bl"));
      expect(c.bottomRight, radius("br"));
    } else if (key.starts_with("border") || (key.size() <= 2 && (key.front() == 'm' || key.front() == 'p'))) {
      bool border = key.starts_with("border");
      auto e = border ? n.element->borderWidths.value() : key.front() == 'p' ? n.insets() : n.margin;
      auto side = border ? (key == "border" ? "" : key.substr(7)) : key.substr(1);
      float v = key.front() == 'm' ? sx : w;
      expect(e.left, side.empty() || side == "x" || side == "l" ? v : 0);
      expect(e.right, side.empty() || side == "x" || side == "r" ? v : 0);
      expect(e.top, side.empty() || side == "y" || side == "t" ? v : 0);
      expect(e.bottom, side.empty() || side == "y" || side == "b" ? v : 0);
    } else
      continue;
    ++count;
  }
  check(count == 2990 && styled_reflection::find_method("h_neg_full") && !styled_reflection::find_method("unknown"),
        "style reflection coverage");
}
void scoped_contracts() {
  ApplicationHandle app;
  HeadlessWindows windows(app);
  auto win = windows.open(12);
  auto id = win.window_id();
  int created = 0;
  Entity<int> observed, other;
  std::shared_ptr<void> scope, observer;
  app.update([&](App& a) {
    scope = a.observe_new<int>([&](Entity<int> e) {
      created += int(bool(e));
    });
    observed = Entity<int>(a, 0);
    other = Entity<int>(a, 0);
    Context<int> cx(a, observed);
    observer = cx.observe_in(win, other, [](int& v, auto&, Window&) {
      ++v;
    });
    other.notify(a);
  });
  check(created == 2, "creation effects");
  auto next = windows.replace_root_view(win, std::string("next"));
  check(!win.valid() && next.window_id() == id, "window identity");
  app.update([&](App& a) {
    other.notify(a);
  });
  app.update([&](App& a) {
    observed.read(a, [](int v) {
      check(v == 1, "expired window subscription");
    });
    a.assert_no_new_leaks([](App& owner) {
      Entity<int> temp(owner, 0);
    });
  });
}
void runtime_contracts() {
  Application app;
  int effects = 0, deferred = 0;
  Entity<int> entity;
  std::shared_ptr<Job> watch;
  auto handle = app.run_embedded([&](App& a) {
    AppContext cx(a);
    entity = cx.new_entity<int>([](EntityId, App&) {
      return 3;
    });
    watch = entity.observe(a, [&] {
      ++effects;
    });
    cx.update_default_global<int>([](int& n) {
      n = 7;
    });
    a.defer([&] {
      ++deferred;
    });
  });
  auto weak = handle.to_async();
  handle.read([&](const App& a) {
    check(a.global<int>() == 7 && a.try_global<double>() == nullptr, "global access");
    bool entered = false;
    auto attempt = weak.try_update([&](App&) {
      entered = true;
    });
    check(!entered && !attempt.index() && std::get<0>(attempt) == AppAccessError::conflict, "write conflict");
    check(handle.read([](const App& b) {
      return b.global<int>();
    }) == 7,
          "nested read");
  });
  auto result = handle.try_update([&](App& a) {
    entity.write(a, 5);
    auto read = handle.try_read([](const App&) {
      return true;
    });
    check(read.index() == 0 && std::get<0>(read) == AppAccessError::conflict, "read conflict");
    check(effects == 0, "early effects");
    return 42;
  });
  check(std::get<1>(result) == 42 && effects == 1 && deferred == 0, "effect boundary");
  handle.pump();
  check(deferred == 1, "explicit pump");
  bool caught = false;
  try {
    handle.update([](App& a) {
      if (a.global<int>() == 7)
        throw 1;
    });
  } catch (int) {
    caught = gpui::detail::caught<int>() == 1;
  }
  check(caught, "update propagated failure");
  check(handle.try_read([](const App&) {}).index() == 1, "guard unwind");
  auto worker = handle.background_executor().submit([weak] {
    return weak.try_read([](const App&) {
      return true;
    });
  });
  check(std::get<0>(worker.get()) == AppAccessError::wrong_thread, "thread affinity");
  handle.shutdown();
  check(std::get<0>(weak.try_update([](App&) {})) == AppAccessError::closed, "closed app");
  auto dispatch = DedicatedExecutor::from_dispatch([](Job work, int priority) {
    check(priority == 3, "priority");
    work();
    return true;
  });
  check(dispatch.submit(
                    [] {
                      return 9;
                    },
                    3)
                .get() == 9,
        "dispatch result");
}
void window_contracts() {
  HeadlessWindows windows;
  check(windows.is_empty(), "initial window collection");
  auto a = windows.open(3);
  auto b = windows.open(17);
  WindowContext<int> cx(a);
  auto child = cx.new_window_entity(7);
  cx.update_window_entity(child, [](int& n, Window&, App&) {
    ++n;
  });
  a.update([&](int& n, Window&, App& app) {
    child.read(app, [&](int value) {
      n += value;
    });
  });
  a.read([](int n, const Window&) {
    check(n == 11, "entity update");
  });
  b.read([](int n, const Window&) {
    check(n == 17, "window isolation");
  });
  auto c = cx.replace_root_view(windows, std::string("new"));
  check(!a.valid() && c.valid(), "root replacement");
  check(windows.close(c) && !windows.close(c), "repeated close");
  check(windows.close(b) && windows.is_empty(), "last close");
}
void style_contracts() {
  Layout n{};
  n.element.emplace(Element{1, {}, "sample"});
  auto& e = *n.element;
  Styled s(n, {120, 60});
  check(&s.style() == &n, "Styled.style");
  s.styled([](Styled& builder) {
    builder.opacity(.25f);
  });
  check(e.opacity == .25f, "Styled.styled");
  s.flex_basis(px(42));
  check(n.flexBasis->width == 42 && n.flexBasis->height == 42 && !n.explicitWidth, "Styled.flex_basis");
  s.w(px(17));
  s.flex_grow(2);
  check(n.style.grow == 2, "Styled.flex_grow");
  s.flex_shrink(3);
  check(n.style.shrink == 3, "Styled.flex_shrink");
  s.gap(px(14));
  check(n.horizontalGap == 14.f && n.verticalGap == 14.f, "Styled.gap");
  s.gap_x(px(9));
  check(n.horizontalGap == 9.f && n.verticalGap == 14.f, "Styled.gap_x");
  s.gap_y(px(11));
  check(n.horizontalGap == 9.f && n.verticalGap == 11.f, "Styled.gap_y");
  s.overflow_hidden();
  check(n.clipChildren, "Styled.overflow_hidden");
  s.font(TextRun{0, 1, 15, true});
  check(e.runs.size() == 1 && e.runs.front().last == 6 && e.runs.front().bold, "Styled.font");
  s.font_features({{"liga", 0}});
  check(e.runs.front().features.at(0) == FontFeature{"liga", 0}, "Styled.font_features");
  s.text_size(px(19));
  check(e.fontSize == 19 && e.runs.front().size == 19, "Styled.text_size");
  s.text_align(TextAlign::center);
  check(e.align == TextAlign::center, "Styled.text_align");
  s.text_overflow(TruncateFrom::middle);
  check(e.ellipsis && e.labelStyle.truncateFrom == TruncateFrom::middle, "Styled.text_overflow");
  check(&s.text_style() == &e.labelStyle, "Styled.text_style");
  s.shadow({BoxShadow{{1, 3}, 7, -1, .5f}});
  check(e.shadows.size() == 1 && e.shadows.front().spread == -1, "Styled.shadow");
  s.rounded(px(1));
  check(
      e.corners->topLeft == 1 && e.corners->topRight == 1 && e.corners->bottomRight == 1 && e.corners->bottomLeft == 1,
      "Styled.rounded");
  s.rounded_t(px(2));
  check(e.corners->topLeft == 2 && e.corners->topRight == 2, "Styled.rounded_t");
  s.rounded_b(px(3));
  check(e.corners->bottomRight == 3 && e.corners->bottomLeft == 3, "Styled.rounded_b");
  s.rounded_r(px(4));
  check(e.corners->topRight == 4 && e.corners->bottomRight == 4, "Styled.rounded_r");
  s.rounded_l(px(5));
  check(e.corners->topLeft == 5 && e.corners->bottomLeft == 5, "Styled.rounded_l");
  s.rounded_tl(px(6));
  check(e.corners->topLeft == 6, "Styled.rounded_tl");
  s.rounded_tr(px(7));
  check(e.corners->topRight == 7, "Styled.rounded_tr");
  s.rounded_br(px(8));
  check(e.corners->bottomRight == 8, "Styled.rounded_br");
  s.rounded_bl(px(9));
  check(e.corners->bottomLeft == 9, "Styled.rounded_bl");
  s.justify_end();
  check(n.justify == Align::end, "Styled.justify_end");
  s.justify_center();
  check(n.justify == Align::center, "Styled.justify_center");
  s.justify_stretch();
  check(n.justify == Align::stretch, "Styled.justify_stretch");
  s.justify_start();
  check(n.justify == Align::start, "Styled.justify_start");
  s.justify_between();
  check(n.justify == Align::spaceBetween, "Styled.justify_between");
  s.justify_around();
  check(n.justify == Align::spaceAround, "Styled.justify_around");
  s.justify_evenly();
  check(n.justify == Align::spaceEvenly, "Styled.justify_evenly");
  s.content_end();
  check(n.alignContent == Align::end, "Styled.content_end");
  s.content_center();
  check(n.alignContent == Align::center, "Styled.content_center");
  s.content_stretch();
  check(n.alignContent == Align::stretch, "Styled.content_stretch");
  s.content_start();
  check(n.alignContent == Align::start, "Styled.content_start");
  s.content_between();
  check(n.alignContent == Align::spaceBetween, "Styled.content_between");
  s.content_around();
  check(n.alignContent == Align::spaceAround, "Styled.content_around");
  s.content_evenly();
  check(n.alignContent == Align::spaceEvenly, "Styled.content_evenly");
  s.items_end();
  check(n.align == Align::end, "Styled.items_end");
  s.items_center();
  check(n.align == Align::center, "Styled.items_center");
  s.items_stretch();
  check(n.align == Align::stretch, "Styled.items_stretch");
  s.items_start();
  check(n.align == Align::start, "Styled.items_start");
  s.self_end();
  check(n.selfAlign == Align::end, "Styled.self_end");
  s.self_center();
  check(n.selfAlign == Align::center, "Styled.self_center");
  s.self_stretch();
  check(n.selfAlign == Align::stretch, "Styled.self_stretch");
  s.self_start();
  check(n.selfAlign == Align::start, "Styled.self_start");
  s.content_normal();
  check(n.alignContent == Align::stretch, "Styled.content_normal");
  s.self_flex_end();
  check(n.selfAlign == Align::end, "Styled.self_flex_end");
  s.self_flex_start();
  check(n.selfAlign == Align::start, "Styled.self_flex_start");
  s.self_baseline();
  check(n.selfBaseline && !n.selfAlign, "Styled.self_baseline");
  s.items_baseline();
  check(n.baseline, "Styled.items_baseline");
  s.cursor_pointer();
  check(e.cursor == Cursor::hand, "Styled.cursor_pointer");
  s.cursor_default();
  check(e.cursor == Cursor::arrow, "Styled.cursor_default");
  s.cursor_text();
  check(e.cursor == Cursor::text, "Styled.cursor_text");
  s.cursor_move();
  check(e.cursor == Cursor::move, "Styled.cursor_move");
  s.cursor_crosshair();
  check(e.cursor == Cursor::cross, "Styled.cursor_crosshair");
  s.cursor_col_resize();
  check(e.cursor == Cursor::resizeX, "Styled.cursor_col_resize");
  s.cursor_row_resize();
  check(e.cursor == Cursor::resizeY, "Styled.cursor_row_resize");
  s.cursor_e_resize();
  check(e.cursor == Cursor::resizeX, "Styled.cursor_e_resize");
  s.cursor_n_resize();
  check(e.cursor == Cursor::resizeY, "Styled.cursor_n_resize");
  s.cursor_w_resize();
  check(e.cursor == Cursor::resizeX, "Styled.cursor_w_resize");
  s.cursor_s_resize();
  check(e.cursor == Cursor::resizeY, "Styled.cursor_s_resize");
  s.cursor_ew_resize();
  check(e.cursor == Cursor::resizeX, "Styled.cursor_ew_resize");
  s.cursor_ns_resize();
  check(e.cursor == Cursor::resizeY, "Styled.cursor_ns_resize");
  s.cursor_nesw_resize();
  check(e.cursor == Cursor::resizeNESW, "Styled.cursor_nesw_resize");
  s.cursor_nwse_resize();
  check(e.cursor == Cursor::resizeNWSE, "Styled.cursor_nwse_resize");
  s.cursor_grab();
  check(e.cursor == Cursor::hand, "Styled.cursor_grab");
  s.cursor_grabbing();
  check(e.cursor == Cursor::move, "Styled.cursor_grabbing");
  s.cursor_copy();
  check(e.cursor == Cursor::arrow, "Styled.cursor_copy");
  s.cursor_not_allowed();
  check(e.cursor == Cursor::forbidden, "Styled.cursor_not_allowed");
  s.cursor_alias();
  check(e.cursor == Cursor::arrow, "Styled.cursor_alias");
  s.cursor_no_drop();
  check(e.cursor == Cursor::forbidden, "Styled.cursor_no_drop");
  s.cursor_context_menu();
  check(e.cursor == Cursor::arrow, "Styled.cursor_context_menu");
  s.cursor_vertical_text();
  check(e.cursor == Cursor::text, "Styled.cursor_vertical_text");
  s.cursor(Cursor::wait);
  check(e.cursor == Cursor::wait, "Styled.cursor");
  s.grid_cols(3);
  check(n.columns == 3, "Styled.grid_cols");
  s.grid_rows(3);
  check(n.rowTracks.size() == 3, "Styled.grid_rows");
  s.col_start(3);
  check(n.gridColumn == 2u, "Styled.col_start");
  s.col_start_auto();
  check(!n.gridColumn, "Styled.col_start_auto");
  s.col_end(3);
  check(n.columnEnd == 2u, "Styled.col_end");
  s.col_end_auto();
  check(!n.columnEnd, "Styled.col_end_auto");
  s.col_span_full();
  check(n.fullColumnSpan, "Styled.col_span_full");
  s.col_span(2);
  check(n.span == 2 && !n.fullColumnSpan, "Styled.col_span");
  s.grid_cols_min_content(3);
  check(n.columnTemplate->repeat == 3 && n.columnTemplate->minimum == GridMinimum::minContent,
        "Styled.grid_cols_min_content");
  s.grid_cols_max_content(3);
  check(n.columnTemplate->repeat == 3 && n.columnTemplate->minimum == GridMinimum::maxContent,
        "Styled.grid_cols_max_content");
  s.row_start(3);
  check(n.gridRow == 2u, "Styled.row_start");
  s.row_start_auto();
  check(!n.gridRow, "Styled.row_start_auto");
  s.row_end(3);
  check(n.rowEnd == 2u, "Styled.row_end");
  s.row_end_auto();
  check(!n.rowEnd, "Styled.row_end_auto");
  s.row_span_full();
  check(n.fullRowSpan, "Styled.row_span_full");
  s.row_span(2);
  check(n.rowSpan == 2 && !n.fullRowSpan, "Styled.row_span");
  s.grid_rows_min_content(3);
  check(n.rowTemplate->repeat == 3 && n.rowTemplate->minimum == GridMinimum::minContent,
        "Styled.grid_rows_min_content");
  s.grid_rows_max_content(3);
  check(n.rowTemplate->repeat == 3 && n.rowTemplate->minimum == GridMinimum::maxContent,
        "Styled.grid_rows_max_content");
  s.text_xs();
  check(e.fontSize == 12, "Styled.text_xs");
  s.text_sm();
  check(e.fontSize == 14, "Styled.text_sm");
  s.text_base();
  check(e.fontSize == 16, "Styled.text_base");
  s.text_lg();
  check(e.fontSize == 18, "Styled.text_lg");
  s.text_xl();
  check(e.fontSize == 20, "Styled.text_xl");
  s.text_2xl();
  check(e.fontSize == 24, "Styled.text_2xl");
  s.text_3xl();
  check(e.fontSize == 30, "Styled.text_3xl");
  s.font_family("Example");
  check(e.runs.at(0).family == "Example", "Styled.font_family");
  s.font_weight(700);
  check(e.runs.at(0).weight == 700, "Styled.font_weight");
  s.italic();
  check(e.runs.at(0).italic, "Styled.italic");
  s.not_italic();
  check(!e.runs.at(0).italic, "Styled.not_italic");
  s.line_through();
  check(e.runs.at(0).strike, "Styled.line_through");
  s.underline();
  check(e.underline, "Styled.underline");
  s.invisible();
  check(!e.visible, "Styled.invisible");
  s.visible();
  check(e.visible, "Styled.visible");
  s.whitespace_nowrap();
  check(!e.wrap, "Styled.whitespace_nowrap");
  s.whitespace_normal();
  check(e.wrap, "Styled.whitespace_normal");
  s.border_dashed();
  check(e.borderStyle == BorderStyle::dashed, "Styled.border_dashed");
  s.text_center();
  check(e.align == TextAlign::center, "Styled.text_center");
  s.text_right();
  check(e.align == TextAlign::trailing, "Styled.text_right");
  s.text_left();
  check(e.align == TextAlign::leading, "Styled.text_left");
  s.text_ellipsis_start();
  check(e.labelStyle.truncateFrom == TruncateFrom::start, "Styled.text_ellipsis_start");
  s.text_ellipsis_middle();
  check(e.labelStyle.truncateFrom == TruncateFrom::middle, "Styled.text_ellipsis_middle");
  s.text_ellipsis();
  check(e.labelStyle.truncateFrom == TruncateFrom::end, "Styled.text_ellipsis");
  s.text_decoration_1();
  check(e.labelStyle.underlineWidth == 1.f, "Styled.text_decoration_1");
  s.text_decoration_2();
  check(e.labelStyle.underlineWidth == 2.f, "Styled.text_decoration_2");
  s.text_decoration_4();
  check(e.labelStyle.underlineWidth == 4.f, "Styled.text_decoration_4");
  s.text_decoration_8();
  check(e.labelStyle.underlineWidth == 8.f, "Styled.text_decoration_8");
  s.text_decoration_0();
  check(e.labelStyle.underlineWidth == 0.f, "Styled.text_decoration_0");
  s.text_decoration_wavy();
  check(e.labelStyle.wavy, "Styled.text_decoration_wavy");
  s.text_decoration_solid();
  check(!e.labelStyle.wavy && e.underline, "Styled.text_decoration_solid");
  s.text_decoration_none();
  check(!e.underline && !e.labelStyle.underlineWidth, "Styled.text_decoration_none");
  s.truncate();
  check(e.ellipsis && !e.wrap && n.clipChildren, "Styled.truncate");
  s.overflow_x_hidden();
  check(n.clipX, "Styled.overflow_x_hidden");
  s.overflow_y_hidden();
  check(n.clipY, "Styled.overflow_y_hidden");
  s.text_bg(0x204060u);
  check(e.labelStyle.background == 0x204060u, "Styled.text_bg");
  s.text_color(0x204060u);
  check(e.foreground == 0x204060u, "Styled.text_color");
  s.border_color(0x204060u);
  check(e.borderColor == 0x204060u, "Styled.border_color");
  s.bg(0x204060u);
  check(e.color == 0x204060u, "Styled.bg");
  s.text_decoration_color(0x204060u);
  check(e.labelStyle.underlineColor == 0x204060u, "Styled.text_decoration_color");
  s.shadow_2xs();
  check(e.shadows.size() == 1 && e.shadows.front().blur == 0, "Styled.shadow_2xs");
  s.shadow_xs();
  check(e.shadows.size() == 1 && e.shadows.front().blur == 2, "Styled.shadow_xs");
  s.shadow_sm();
  check(e.shadows.size() == 2 && e.shadows.front().blur == 3, "Styled.shadow_sm");
  s.shadow_md();
  check(e.shadows.size() == 2 && e.shadows.front().blur == 6, "Styled.shadow_md");
  s.shadow_lg();
  check(e.shadows.size() == 2 && e.shadows.front().blur == 15, "Styled.shadow_lg");
  s.shadow_xl();
  check(e.shadows.size() == 2 && e.shadows.front().blur == 25, "Styled.shadow_xl");
  s.shadow_2xl();
  check(e.shadows.size() == 1 && e.shadows.front().blur == 50, "Styled.shadow_2xl");
  s.shadow_none();
  check(e.shadows.empty(), "Styled.shadow_none");
  s.aspect_ratio(2);
  check(n.aspectRatio == 2.f, "Styled.aspect_ratio");
  s.line_height(px(2));
  check(e.labelStyle.lineHeight == 2.f, "Styled.line_height");
  s.line_clamp(2);
  check(e.labelStyle.maxLines == 2u && e.wrap, "Styled.line_clamp");
  s.opacity(2);
  check(e.opacity == 1.f, "Styled.opacity");
  s.scrollbar_width(px(2));
  check(n.scrollbarWidth == 2, "Styled.scrollbar_width");
  s.aspect_square();
  check(n.aspectRatio == 1.f, "Styled.aspect_square");
  s.hidden();
  check(n.hidden, "Styled.hidden");
  s.block();
  check(!n.hidden && n.display == Display::block, "Styled.block");
  s.grid();
  check(n.display == Display::grid, "Styled.grid");
  s.flex();
  check(n.display == Display::row, "Styled.flex");
  s.flex_col_reverse();
  check(n.reverse && n.display == Display::column, "Styled.flex_col_reverse");
  s.flex_row();
  check(!n.reverse && n.display == Display::row, "Styled.flex_row");
  s.flex_row_reverse();
  check(n.reverse && n.display == Display::row, "Styled.flex_row_reverse");
  s.flex_col();
  check(!n.reverse && n.display == Display::column, "Styled.flex_col");
  s.flex_wrap_reverse();
  check(n.wrap && n.reverseWrap, "Styled.flex_wrap_reverse");
  s.flex_nowrap();
  check(!n.wrap && !n.reverseWrap, "Styled.flex_nowrap");
  s.flex_wrap();
  check(n.wrap && !n.reverseWrap, "Styled.flex_wrap");
  s.absolute();
  check(n.positioned, "Styled.absolute");
  s.relative();
  check(!n.positioned, "Styled.relative");
  s.debug();
  check(n.debugBorder, "Styled.debug");
  s.debug_below();
  check(n.debugDescendants, "Styled.debug_below");
  s.flex_1();
  check(n.flexBasis->width == 0 && n.style.width == 17 && n.style.grow == 1, "Styled.flex_1");
  s.flex_initial();
  check(!n.flexBasis && n.style.width == 17 && n.style.grow == 0 && n.style.shrink == 1, "Styled.flex_initial");
  s.flex_auto();
  check(!n.flexBasis && n.explicitWidth && n.style.grow == 1, "Styled.flex_auto");
  s.flex_none();
  check(!n.flexBasis && n.style.width == 17 && !n.style.grow && !n.style.shrink, "Styled.flex_none");
  s.flex_grow_1();
  check(n.style.grow == 1, "Styled.flex_grow_1");
  s.flex_grow_0();
  check(n.style.grow == 0, "Styled.flex_grow_0");
  s.flex_shrink_1();
  check(n.style.shrink == 1, "Styled.flex_shrink_1");
  s.flex_shrink_0();
  check(n.style.shrink == 0, "Styled.flex_shrink_0");
  s.w(px(11));
  check(n.style.width == 11.f, "Styled.w");
  s.w_auto();
  check(n.style.width == 0.f, "Styled.w_auto");
  s.h(px(11));
  check(n.fixedHeight == 11.f, "Styled.h");
  s.h_auto();
  check(!n.fixedHeight, "Styled.h_auto");
  s.size(px(11));
  check(n.style.width == 11.f && n.fixedHeight == 11.f, "Styled.size");
  s.size_auto();
  check(n.style.width == 0.f && !n.fixedHeight, "Styled.size_auto");
  s.min_w(px(11));
  check(n.style.minWidth == 11.f, "Styled.min_w");
  s.min_w_auto();
  check(n.style.minWidth == 0.f, "Styled.min_w_auto");
  s.min_h(px(11));
  check(n.minimumHeight == 11.f, "Styled.min_h");
  s.min_h_auto();
  check(n.minimumHeight == 0.f, "Styled.min_h_auto");
  s.min_size(px(11));
  check(n.style.minWidth == 11.f && n.minimumHeight == 11.f, "Styled.min_size");
  s.min_size_auto();
  check(n.style.minWidth == 0.f && n.minimumHeight == 0.f, "Styled.min_size_auto");
  s.max_w(px(11));
  check(n.style.maxWidth == 11.f, "Styled.max_w");
  s.max_w_auto();
  check(std::isinf(n.style.maxWidth), "Styled.max_w_auto");
  s.max_h(px(11));
  check(n.maximumHeight == 11.f, "Styled.max_h");
  s.max_h_auto();
  check(std::isinf(n.maximumHeight), "Styled.max_h_auto");
  s.max_size(px(11));
  check(n.style.maxWidth == 11.f && n.maximumHeight == 11.f, "Styled.max_size");
  s.max_size_auto();
  check(std::isinf(n.style.maxWidth) && std::isinf(n.maximumHeight), "Styled.max_size_auto");
  s.inset(px(5));
  check(n.offsets.top == 5.f && n.offsets.bottom == 5.f && n.offsets.left == 5.f && n.offsets.right == 5.f,
        "Styled.inset");
  s.inset_auto();
  check(!n.offsets.top && !n.offsets.bottom && !n.offsets.left && !n.offsets.right, "Styled.inset_auto");
  s.top(px(5));
  check(n.offsets.top == 5.f, "Styled.top");
  s.top_auto();
  check(!n.offsets.top, "Styled.top_auto");
  s.left(px(5));
  check(n.offsets.left == 5.f, "Styled.left");
  s.left_auto();
  check(!n.offsets.left, "Styled.left_auto");
  s.right(px(5));
  check(n.offsets.right == 5.f, "Styled.right");
  s.right_auto();
  check(!n.offsets.right, "Styled.right_auto");
  s.bottom(px(5));
  check(n.offsets.bottom == 5.f, "Styled.bottom");
  s.bottom_auto();
  check(!n.offsets.bottom, "Styled.bottom_auto");
  s.m_auto();
  check(n.autoMargins.top && n.autoMargins.right && n.autoMargins.bottom && n.autoMargins.left, "Styled.m_auto");
  s.m(px(7));
  check(n.margin.top == 7 && n.margin.right == 7 && n.margin.bottom == 7 && n.margin.left == 7 && !n.autoMargins.top,
        "Styled.m");
  s.mx_auto();
  check(n.autoMargins.right && n.autoMargins.left, "Styled.mx_auto");
  s.mx(px(7));
  check(n.margin.right == 7 && n.margin.left == 7 && !n.autoMargins.right, "Styled.mx");
  s.my_auto();
  check(n.autoMargins.top && n.autoMargins.bottom, "Styled.my_auto");
  s.my(px(7));
  check(n.margin.top == 7 && n.margin.bottom == 7 && !n.autoMargins.top, "Styled.my");
  s.ml_auto();
  check(n.autoMargins.left, "Styled.ml_auto");
  s.ml(px(7));
  check(n.margin.left == 7 && !n.autoMargins.left, "Styled.ml");
  s.mr_auto();
  check(n.autoMargins.right, "Styled.mr_auto");
  s.mr(px(7));
  check(n.margin.right == 7 && !n.autoMargins.right, "Styled.mr");
  s.mt_auto();
  check(n.autoMargins.top, "Styled.mt_auto");
  s.mt(px(7));
  check(n.margin.top == 7 && !n.autoMargins.top, "Styled.mt");
  s.mb_auto();
  check(n.autoMargins.bottom, "Styled.mb_auto");
  s.mb(px(7));
  check(n.margin.bottom == 7 && !n.autoMargins.bottom, "Styled.mb");
  s.p(px(7));
  check(n.insets().top == 7 && n.insets().right == 7 && n.insets().bottom == 7 && n.insets().left == 7, "Styled.p");
  s.px(px(7));
  check(n.insets().right == 7 && n.insets().left == 7, "Styled.px");
  s.py(px(7));
  check(n.insets().top == 7 && n.insets().bottom == 7, "Styled.py");
  s.pl(px(7));
  check(n.insets().left == 7, "Styled.pl");
  s.pr(px(7));
  check(n.insets().right == 7, "Styled.pr");
  s.pt(px(7));
  check(n.insets().top == 7, "Styled.pt");
  s.pb(px(7));
  check(n.insets().bottom == 7, "Styled.pb");
  s.border(px(7));
  check((*e.borderWidths).top == 7 && (*e.borderWidths).right == 7 && (*e.borderWidths).bottom == 7 &&
            (*e.borderWidths).left == 7,
        "Styled.border");
  s.border_x(px(7));
  check((*e.borderWidths).right == 7 && (*e.borderWidths).left == 7, "Styled.border_x");
  s.border_y(px(7));
  check((*e.borderWidths).top == 7 && (*e.borderWidths).bottom == 7, "Styled.border_y");
  s.border_l(px(7));
  check((*e.borderWidths).left == 7, "Styled.border_l");
  s.border_r(px(7));
  check((*e.borderWidths).right == 7, "Styled.border_r");
  s.border_t(px(7));
  check((*e.borderWidths).top == 7, "Styled.border_t");
  s.border_b(px(7));
  check((*e.borderWidths).bottom == 7, "Styled.border_b");
}
void automatic_margin_contracts() {
  for (auto mode : {Display::row, Display::column, Display::block, Display::grid}) {
    Layout parent;
    parent.display = mode;
    parent.children.resize(1);
    auto& child = parent.children.front();
    Styled outer(parent, {100, 80});
    outer.h(px(80)).content_stretch();
    Styled inner(child, {100, 80});
    inner.w(px(20)).h(px(10)).mx_auto();
    if (mode == Display::row || mode == Display::column)
      inner.my_auto();
    parent.compute(100);
    check(child.bounds.x == 40 && child.bounds.w == 20, "horizontal auto margins");
    if (mode == Display::row || mode == Display::column)
      check(child.bounds.y == 35 && child.bounds.h == 10, "vertical auto margins");
    inner.mr(px(0));
    parent.compute(120);
    check(child.bounds.x == 100, "auto margin after resize and override");
    inner.ml(px(5));
    parent.compute(100);
    check(child.bounds.x == 5, "explicit margin after auto");
  }
  Layout parent;
  parent.children.resize(2);
  Styled outer(parent, {100, 80});
  outer.flex_row_reverse().justify_center();
  Styled(parent.children[0], {100, 80}).size(px(10)).mr_auto();
  Styled(parent.children[1], {100, 80}).size(px(10)).ml_auto();
  parent.compute(100);
  check(parent.children[0].bounds.x == 50 && parent.children[1].bounds.x == 40, "reverse auto margin distribution");
}
void layout_contracts() {
  Layout row;
  Styled(row, {200, 100}).flex_row().p_2().pl_4().gap_x_2().gap_y_3();
  row.children.resize(2);
  auto& a = row.children[0];
  a.element = Element{1, {}, "A"};
  Styled(a, {176, 84}).w_1_2().h_4().ml_1().border_2().border_t_4().rounded_md().rounded_tl_none();
  Styled(row.children[1], {176, 84}).w_4().h_4();
  row.compute(200);
  check(a.bounds == Rect{20, 8, 88, 16}, "padding margin and fraction");
  check(row.children[1].bounds.x == 116, "horizontal gap");
  check(a.element->borderWidths->top == 4 && a.element->borderWidths->left == 2, "edge override");
  check(a.element->corners->topLeft == 0 && a.element->corners->bottomLeft == 6, "corner override");
  Layout container;
  Styled(container, {200, 100}).block().h_full().max_h_16();
  container.children.resize(2);
  Styled(container.children[0], {200, 64}).absolute().inset_2().right_4();
  Styled(container.children[1], {200, 64}).hidden();
  container.compute(200);
  check(container.bounds.h == 64 && container.children[0].bounds == Rect{8, 8, 176, 48}, "opposing insets");
  check(container.children[1].bounds.is_empty(), "hidden layout");
  auto rotation = Matrix::rotate(degrees(90)).apply({1, 0});
  check(std::abs(rotation.x) < .0001f && std::abs(rotation.y - 1) < .0001f, "angle conversion");
  check(turns(.25f) == gradians(100), "gradian conversion");
}
void input_contracts() {
  using Unit = ScrollDelta::Unit;
  for (auto [unit, expected] : std::array{std::pair{Unit::pixels, Point{1, -2}},
                                          std::pair{Unit::lines, Point{16, -32}},
                                          std::pair{Unit::pages, Point{800, -1200}}}) {
    ScrollDelta d{unit, {1, -2}};
    check(d.pixel_delta(16, {800, 600}) == expected, "scroll conversion");
    check(d.coalesce({unit, {2, 1}}).delta == Point{3, 1}, "axis reversal");
  }
  ListViewport rows;
  rows.uniform(10, 20, 40);
  rows.arrange({0, 0, 100, 40});
  rows.scroll_by(ScrollDelta{Unit::pages, {0, 1}}, 16);
  check(rows.bounds_for_item(2)->y == 0 && rows.item_count() == 10, "list page");
  Window w;
  Scene scene;
  scene.add({1, {0, 0, 100, 100}, "parent"});
  Element item{2, {5, 5, 20, 20}, "child"};
  item.parent = 1;
  scene.add(item);
  w.commit(std::move(scene));
  std::string phases;
  auto capture = w.listen(1, Kind::down, Phase::capture, [&](Id, Phase, const Event&) {
    phases += 'c';
    return false;
  });
  auto target = w.listen(2, Kind::down, Phase::target, [&](Id, Phase, const Event&) {
    phases += 't';
    w.prevent_default();
    return false;
  });
  auto bubble = w.listen(1, Kind::down, Phase::bubble, [&](Id, Phase, const Event&) {
    phases += 'b';
    return false;
  });
  w.dispatch({Kind::down, 10, 10});
  check(phases == "ctb" && !w.focus && w.default_prevented(), "prevent default");
  target.reset();
  w.dispatch({Kind::down, 10, 10});
  check(phases == "ctbcb" && w.focus == 2 && !w.default_prevented(), "listener removal");
  int calls = 0;
  ActionRegistry actions;
  actions.bind("save", [&] {
    ++calls;
  });
  actions.describe("save", {"Save", "{}", "renamed", {"old"}});
  check(actions.invoke("old") && calls == 1 && actions.build("old").name == "save", "deprecated alias");
  actions.unbind("save");
  check(!actions.invoke("old"), "stale alias");
}
void context_contracts() {
  ApplicationHandle handle;
  Entity<int> model;
  std::shared_ptr<Job> sub;
  std::function<bool(int)> add;
  handle.update([&](App& a) {
    model = Entity<int>(a, 0);
    Context<int> cx(a, model);
    add = cx.listener([](int& v, Context<int>&, int n) {
      v += n;
    });
    sub = cx.observe_global<int>([](int& v, Context<int>& ctx) {
      v += ctx.read_global<int>([](int n) {
        return n;
      });
    });
    cx.set_global(4);
    bool blocked = false;
    cx.update_global<int>([&](int& v) {
      try {
        a.remove_global<int>();
      } catch (const std::logic_error&) {
        blocked = true;
      }
      v = 6;
    });
    check(blocked, "global invalidation");
  });
  handle.update([&](App& a) {
    check(add(1), "listener");
    model.read(a, [](int n) {
      check(n == 13, "effect order");
    });
    sub.reset();
    a.set_global(8);
  });
  model = {};
  check(!add(7), "expired model");
}
void scheduler_contracts() {
  App owner;
  ForegroundExecutor foregroundQueue(owner);
  std::string order;
  auto slow = foregroundQueue.spawn_with_priority(-1, [&] {
    order += 'L';
  });
  auto idle = foregroundQueue.spawn_when_idle([&] {
    order += 'I';
  });
  auto fast = foregroundQueue.spawn_with_priority(3, [&] {
    order += 'H';
  });
  auto timer = foregroundQueue.dispatch_after(
      Tick{5},
      [&] {
        order += 'T';
      },
      Tick{0});
  owner.pump();
  check(order == "HLI", "priority and idle order");
  owner.pump(Tick{5});
  check(order == "HLIT", "delayed dispatch");
  timer.get();
  fast.get();
  slow.get();
  idle.get();
  TestScheduler s;
  auto foreground = s.session();
  std::string trace;
  foreground.post([&] {
    check(foreground.foreground(), "foreground session");
    trace += 'F';
  });
  s.background().post([&] {
    check(!s.is_main_thread(), "worker session");
    trace += 'B';
  });
  foreground.post(
      [&] {
        trace += 'T';
      },
      Tick{5});
  check(s.tick_background_only() && trace == "B" && s.is_main_thread(), "worker tick");
  check(s.tick() && !s.tick() && trace == "BF", "timer isolation");
  s.run_with_clock_advancement();
  check(!s.has_pending_tasks() && trace == "BFT" && s.now == Tick{5}, "timer advancement");
  auto combo = Modifiers::secondary_key() | Modifiers::shift();
  check(combo.secondary() && combo.number_of_modifiers() == 2 && Modifiers::shift().is_subset_of(combo),
        "Windows shortcut modifiers");
  KeybindingKeystroke key(Stroke{'A'}, "a");
  key.set_modifiers(combo);
  key.remove_key_char();
  check(!key.key_char() && parse_stroke(key.unparse()) == key.inner(), "stroke round trip");
  auto purple = Hsla::red().blend(Hsla::blue().opacity(.5f)).to_rgb();
  check(std::abs(purple.r - .5f) < .001f && std::abs(purple.b - .5f) < .001f && purple.a == 1, "blend");
  auto box = Rect::from_anchor_and_size(Rect::Corner::bottomRight, {20, 25}, {10, 5});
  check(box == Rect{10, 20, 10, 5} && box.extend(Edges::all(1)) == Rect{9, 19, 12, 7}, "anchor");
  Desktop first{}, second{};
  second.refreshHz = 120;
  auto flags = display_changes(first, second);
  check(flags == *DisplayChanges::from_name("REFRESH_INTERVAL"), "display refresh");
}
void image_fit_contracts() {
  auto image = BgraImage::from_rgba(1, 1, {255, 0, 64, 128});
  check(image.as_bytes()[0] == 64 && image.bitmap()->bgra[2] == 128, "image channel order");
  auto restored = BgraImage::from_premultiplied_bgra(1, 1, image.bitmap()->bgra);
  check(restored.pixels()[0] == 64 && restored.pixels()[2] == 255, "straight alpha");
  Rect box{4, 8, 100, 100}, empty{4, 8, 0, 0};
  for (auto fit : {ObjectFit::none, ObjectFit::contain, ObjectFit::cover, ObjectFit::fill, ObjectFit::scale_down}) {
    for (float bad : {0.f, -1.f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
      check(object_fit_bounds(fit, box, {bad, 10}) == empty && object_fit_bounds(fit, box, {10, bad}) == empty,
            "degenerate image");
      check(object_fit_bounds(fit, {4, 8, bad, 100}, {10, 10}) == empty &&
                object_fit_bounds(fit, {4, 8, 100, bad}, {10, 10}) == empty,
            "degenerate bounds");
    }
  }
  check(object_fit_bounds(ObjectFit::contain, box, {200, 100}) == Rect{4, 33, 100, 50}, "contain");
  check(object_fit_bounds(ObjectFit::cover, box, {200, 100}) == Rect{-46, 8, 200, 100}, "cover");
  check(object_fit_bounds(ObjectFit::none, box, {10, 20}) == Rect{4, 8, 10, 20}, "unscaled");
  check(object_fit_bounds(ObjectFit::scale_down, box, {10, 20}) == Rect{49, 48, 10, 20}, "scale down");
}
void visual_contracts() {
  struct Probe : View {
    int clicks = 0;
    std::string keys, typed;
    Scene render(float width, float height, Id) override {
      Scene result;
      Element item{1, {0, 0, width, height}, ""};
      item.key_context("editor").aria_label("input").on_click([this](const Event&) {
        ++clicks;
      });
      result.add(std::move(item));
      return result;
    }
    void event(const Event& event, Id) override {
      if (event.kind == Kind::key_down)
        keys += 'D';
      if (event.kind == Kind::key_up)
        keys += 'U';
      if (event.kind == Kind::input)
        typed += event.text;
    }
  };
  auto a = TestAppBuilder{}.build();
  auto view = std::make_shared<Probe>();
  auto w = a.add_window_view(view);
  a.run_until_parked();
  check(w->draw_count() == 0 && w->frame_scheduled(), "explicit render pump");
  w->simulate_resize({100, 120});
  w->simulate_click({50, 60});
  check(view->clicks == 1 && w->rendered_scene().nodes.at(0).bounds == Rect{0, 0, 100, 120}, "pending scene click");
  w->simulate_mouse_exit();
  check(!w->is_hovered(), "mouse exit");
  w->simulate_mouse_move({2, 4});
  w->simulate_capslock(true);
  w->simulate_active_status_change(true);
  check(w->is_active() && w->capslock() && w->is_hovered() && w->mouse_position() == Point{2, 4}, "activation");
  a.simulate_keystrokes(*w, " a  \tb ");
  a.simulate_input(*w, "ctrl-z");
  check(view->keys == "DUDU" && view->typed == "ctrl-z", "literal input and key release");
  auto& p = a.platform();
  Desktop screen{};
  screen.id = 42;
  p.simulate_display_added(screen);
  p.simulate_display_refresh_interval_change(42, 120);
  check(w->display() == 42 && p.display(42).refreshHz == 120, "display change");
  p.simulate_display_removed(42);
  check(w->display() == 0, "removed display");
  auto answer = p.prompt("Save?", {"yes", "no"});
  bool rejected = false;
  try {
    p.simulate_prompt_answer(2);
  } catch (const std::out_of_range&) {
    rejected = true;
  }
  check(rejected && p.has_pending_prompt(), "invalid prompt answer");
  p.simulate_prompt_answer(1);
  check(answer.get() == 1 && !p.has_pending_prompt(), "prompt consumption");
  p.set_app_identity("test");
  p.show_system_notification("task", "done");
  check(p.dismiss_system_notification("task") && !p.dismiss_system_notification("task") &&
            p.delivered_system_notifications().empty(),
        "dismiss once");
  w->simulate_close();
  rejected = false;
  try {
    w->simulate_click({0, 0});
  } catch (const std::logic_error&) {
    rejected = true;
  }
  check(rejected && !w->is_active(), "closed window input");
}
void observation_contracts() {
  auto scheduler = std::make_shared<TestScheduler>();
  TestAppBuilder builder;
  auto a = builder.with_scheduler(scheduler).build();
  auto b = builder.build();
  bool sibling = false;
  b.executor().post([&] {
    sibling = true;
  });
  auto source = a.update([](App& app) {
    return Entity<int>(app, 1);
  });
  auto stream = a.notifications(source);
  a.executor().post(
      [&] {
        a.update([&](App& app) {
          source.write(app, 7);
        });
      },
      Tick{4});
  check(a.next_notification(stream, Tick{4}) && !sibling, "deadline and session isolation");
  b.tick();
  check(sibling, "sibling task retained");
  auto emitter = a.update([](App& app) {
    return Events<int>(app);
  });
  auto events = a.events(source, emitter);
  a.update([&](App& app) {
    emitter.emit(app, 4);
    emitter.emit(app, 5);
  });
  source = {};
  check(events.try_next() == 4 && events.try_next() == 5 && events.ended(), "release drains buffered events");
  check(stream.ended(), "subscription does not hold entity");
  auto& p = a.platform();
  p.set_idle_sleep_prevention_delay(Tick{2});
  auto pending = p.prevent_idle_sleep(a.executor());
  a.advance_clock(Tick{1});
  check(!p.active_idle_sleep_preventions(), "pending lease");
  a.advance_clock(Tick{1});
  auto lease = pending.get();
  check(p.active_idle_sleep_preventions() == 1, "lease acquired");
  lease.reset();
  check(!p.active_idle_sleep_preventions(), "lease released");
}
void tree_contracts() {
  std::array<uint64_t, 2> seeds{8, 12};
  check(calculate_seeds(1, seeds) == std::vector<uint64_t>{8, 12} &&
            calculate_seeds(2, seeds, 3) == std::vector<uint64_t>{3, 4},
        "seed selection");
  TestScheduler scheduler;
  auto config = RandomizedElementTreeBounds(5, 5)
                    .with_entity_density(1, 1)
                    .with_handler_density(1, 1)
                    .with_topologies({TreeTopology::deep})
                    .sample(scheduler.rng());
  RandomizedElementTree source(config);
  auto snapshot = source.snapshot();
  check(snapshot.entity_count() == 5 && snapshot.handler_count() == 5 && snapshot.max_depth() == 5, "deep fixture");
  App app;
  auto copy = RandomizedElementTree::from_snapshot_with_entities(snapshot, app);
  check(source.mutate() == copy.mutate() && source.snapshot().element_ids() == copy.snapshot().element_ids(),
        "snapshot replay");
  auto original = copy.snapshot().element_ids();
  copy.churn_element_ids();
  for (auto id : copy.snapshot().element_ids())
    check(std::find(original.begin(), original.end(), id) == original.end(), "fresh ids");
  Layout text;
  text.element = Element{1, {}, "abcdef"};
  text.element->runs.push_back(TextRun{2, 4, 15, true});
  Styled(text, {100, 100}).italic().font_family("Segoe UI");
  auto& runs = text.element->runs;
  check(runs.size() == 3 && runs[0].last == 2 && runs[1].bold && runs[2].first == 4 && runs[2].last == 6 &&
            runs[2].italic,
        "preserve rich text partitions");
  Window w;
  Scene scene;
  scene.add({1, {0, 0, 80, 80}, "parent"});
  Element e{2, {10, 10, 50, 50}, "child"};
  e.parent = 1;
  scene.add(e);
  w.commit(std::move(scene));
  auto parent = w.handle(1), child = w.handle(2);
  check(parent.focus(w) && child.within_focused(w) && parent.contains(child, w), "focus path");
  check(child.focus(w) && parent.contains_focused(w), "descendant focus");
  w.commit({});
  check(!child.upgrade() && !parent.is_rendered(w), "focus expiry");
  auto candidate =
      compute_ime_candidate_bounds(TextRange{1, 7}, TextRange{7, 7}, false, [](TextRange r) -> std::optional<Rect> {
        if (r.first == 3)
          return {};
        return Rect{float(r.first), r.first < 4 ? 0.f : 20.f, 1, 20};
      });
  check(candidate && candidate->x == 4, "wrapped IME candidate");
  auto rotate = TimedTransformation::rotation(Tick{100});
  auto p = rotate.sample(Tick{50}).matrix().apply({1, 0});
  check(std::abs(p.x + 1) < .0001f && std::abs(p.y) < .0001f, "half rotation");
  check(units::Pixels{-3.75f}.to_i32() == -3 && units::DevicePixels{3}.to_bytes(4) == 12, "pixel conversion");
}
void additional_contracts() {
  auto client = FakeHttpClient::create([](const HttpRequest& request) {
    auto payload = request.body.view();
    check(request.post && request.url == "https://example.invalid/items", "post route");
    check(request.headers.iter().at("content-type") == "application/json" && payload.size() == 2 && payload[0] == '{' &&
              payload[1] == '}',
          "json body");
    return HttpResponse{201, {1, 2}};
  });
  check(client->post_json("https://example.invalid/items", "{}").status == 201, "fake response");
  HttpClientWithUrl api(client, "https://example.invalid/");
  check(api.build_url("/items") == "https://example.invalid/items", "relative URL");
  client->replace_handler([](const HttpRequest& request) {
    return HttpResponse{request.post ? 400u : 204u, {}};
  });
  check(api.get("items").status == 204, "replacement handler");
  bool rejected = false;
  try {
    CustomHeaders{}.set("bad", "a\r\nb");
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  check(rejected, "malformed header");
  Window window;
  window.set_scale_factor(2);
  check(window.pixel_snap_point({1.25f, -1.75f}) == Point{1, -1.5f}, "half toward zero");
  std::string path;
  Scene next;
  Element outer{1, {0, 0, 100, 100}, ""};
  outer.capture_action(7, [&] {
    path += 'c';
    return false;
  });
  outer.on_action(7, [&] {
    path += 'b';
    return true;
  });
  next.add(outer);
  Element inner{2, {4, 4, 50, 50}, ""};
  inner.parent = 1;
  inner.key_context("editor").on_action(7, [&] {
    path += 't';
    return false;
  });
  next.add(inner);
  window.commit(std::move(next));
  auto focus = window.handle(2);
  check(focus.focus(window) && window.is_action_available(7), "active action path");
  WindowKeymap keys(window);
  keys.key_bindings().bind("editor", {parse_stroke("ctrl-s")}, 7);
  Event stroke{Kind::key_down};
  stroke.control = true;
  stroke.code = 'S';
  check(keys.dispatch_keystroke(stroke, {}) && path == "ctb", "action capture and bubble");
  check(keys.keystroke_text_for(7) == "Ctrl+S", "key label");
  window.commit({});
  check(!focus.dispatch_action(7, window), "stale action receiver");
  auto phase = FrameAnimation(Tick{100}).with_steps(4).frame(Tick{}, Tick{47});
  check(phase.phase.value == .25f && phase.next == Tick{3}, "step deadline");
  check(FrameAnimationPhase{.75f}.interpolate_between(1, 0, 0.f, 4.f) == 1.f, "reversed interval");
  ListViewport list;
  list.uniform(8, 10, 20);
  list.arrange({0, 0, 100, 20});
  list.scroll_to(25, 20);
  auto anchor = list.logical_scroll_top();
  std::array<Id, 1> insertion{42};
  list.splice(0, 0, insertion, 7);
  check(list.logical_scroll_top() == anchor && list.item_count() == 9, "preserve splice anchor");
  list.scroll_to_item_strict_with_offset(4, VirtualList::Align::start, 2);
  list.arrange({0, 0, 100, 20});
  check(list.bounds_for_item(4)->y == 2, "strict item inset");
  auto app = TestAppContext::single();
  auto task = app.spawn([](App& state) {
    state.set_global(33);
    return 19;
  });
  check(app.block_test(task) == 19 && app.try_read_global<int>() == 33, "async app dispatch");
  auto handle = app.open_headless_window(4);
  AnyWindowHandle erased(handle);
  check(erased.downcast<int>().has_value() && !erased.downcast<float>(), "typed root downcast");
  AsyncWindowContext<int> cx(handle);
  auto change = cx.spawn([](int& value, Window&, App&) {
    value += 5;
  });
  app.block_test(change);
  erased.read<int>([](int value, const Window&) {
    check(value == 9, "async root update");
  });
}
void platform_fixture_contracts() {
  auto app = TestAppContext::single();
  auto w = app.add_empty_window();
  auto& p = app.platform();
  check(app.update([&](App&) {
    return app.from_window(0) == w && p.window(0) == w;
  }),
        "lookup in update");
  check(app.text_system() == app.application_handle().text_system(), "shared text system");
  for (auto state : {WindowBounds{{10, 20, 300, 200}},
                     WindowBounds{{10, 20, 300, 200}, true},
                     WindowBounds{{10, 20, 300, 200}, false, true}}) {
    w->set_window_bounds(state);
    check(w->window_bounds().get_bounds() == state.bounds && w->is_maximized() == state.maximized &&
              w->is_fullscreen() == state.fullscreen,
          "window placement");
  }
  check(w->minimize_count() == 0 && !w->window_menu_position() && !w->window_move_count(), "initial window requests");
  w->simulate_visibility_change(false);
  w->start_window_move();
  w->show_window_menu({3, 4});
  check(w->minimize_count() == 1 && w->window_move_count() == 1 && w->window_menu_position() == Point{3, 4},
        "window requests");
  w->simulate_visibility_change(true);
  w->simulate_active_status_change(true);
  check(w->is_active() && w->simulate_close() && !w->is_active() && !p.window(0), "active window unregister");
  bool named = false;
  try {
    (void)app.from_window(0);
  } catch (const std::logic_error&) {
    const auto& e = gpui::detail::caught<std::logic_error>();
    named = std::string(e.what()).find(std::to_string(w->window_id())) != std::string::npos;
  }
  check(named, "closed window identity");
  bool refused = false;
  try {
    w->simulate_click({1, 1});
  } catch (const std::logic_error&) {
    refused = true;
  }
  check(refused, "closed click");
#ifdef GPUI_HAS_WINDOWS
  refused = false;
  try {
    (void)w->capture_screenshot();
  } catch (const std::logic_error&) {
    refused = true;
  }
  check(refused, "closed capture");
#endif
  check(!p.read_credentials("one"), "empty credentials");
  p.write_credentials("one", "alice", {0, 1});
  p.write_credentials("two", "carol", {2});
  check(!p.write_credentials("one", "other", {3}, false) && p.read_credentials("one")->first == "alice", "no clobber");
  p.write_credentials("one", "bob", {4, 0});
  auto value = p.read_credentials("one").value();
  check(value.first == "bob" && value.second == std::vector<unsigned char>{4, 0} && p.delete_credentials("one") &&
            !p.read_credentials("one") && p.read_credentials("two")->first == "carol",
        "credential update and delete");
  check(!p.revealed_path() && !p.app_path() && !p.path_for_auxiliary_executable("helper"), "unavailable test paths");
  p.reveal_path("first");
  p.open_path("second");
  p.open_url("app://fixture");
  check(p.revealed_path() == "first" && p.opened_path() == "second" && p.opened_url() == "app://fixture",
        "recorded paths");
  auto selection = p.prompt_for_paths();
  auto save = p.prompt_for_new_path();
  check(p.did_prompt_for_paths() && p.did_prompt_for_new_path(), "prompt state");
  p.simulate_path_prompt_response(std::vector<std::string>{"one", "two"});
  p.simulate_new_path_selection(std::nullopt);
  check(selection.get().value() == std::vector<std::string>{"one", "two"} && !save.get(), "prompt selection");
  int restarted = 0;
  p.expect_restart([&] {
    ++restarted;
  });
  p.restart();
  check(restarted == 1, "restart");
  app.set_global(2);
  app.update_global<int>([](int& n) {
    n *= 3;
  });
  check(app.has_global<int>() && app.try_read_global<int>() == 6 && !app.try_read_global<double>(), "fixture globals");
  auto model = app.update([](App& a) {
    return Entity<int>(a, 1);
  });
  auto events = app.update([](App& a) {
    return Events<int>(a);
  });
  auto stream = app.events(model, events);
  app.update([&](App& a) {
    model.update(a, [&](int&) {
      events.emit(a, 12);
    });
  });
  check(stream.try_next() == 12, "event during mutation");
  stream.cancel();
  app.update([&](App& a) {
    events.emit(a, 13);
  });
  check(stream.ended() && !stream.try_next(), "cancelled subscription");
}
void host_contracts() {
  struct Probe final : View {
    bool fail = false;
    std::function<void()> key;
    Scene render(float w, float h, Id) override {
      if (fail)
        throw std::runtime_error("draw");
      Scene out;
      out.add(Element{11, {0, 0, w, h}, "probe"});
      return out;
    }
    void event(const Event& e, Id) override {
      if (key && e.kind == Kind::key_down)
        key();
    }
  };
  auto probe = std::make_shared<Probe>();
  Point seen{};
  probe->on_hit_test_window_control([&](Point p) -> std::optional<WindowControl> {
    seen = p;
    if (p.x < 30)
      return WindowControl::caption;
    return {};
  });
  check(probe->hit_control(12, 34) == WindowControl::caption && seen == Point{12, 34} &&
            probe->hit_control(41, 55) == WindowControl::client && seen == Point{41, 55},
        "client point hit testing");
  Frame frame;
  int calls = 0;
  check(frame.draw(*probe, {100, 50, 1, {}, {}}), "first draw");
  frame.on_next_frame([&] {
    ++calls;
  });
  probe->fail = true;
  bool failed = false;
  try {
    (void)frame.draw(*probe, {140, 90, 1, {}, {}});
  } catch (const std::runtime_error&) {
    failed = true;
  }
  check(failed && frame.needs_frame() && calls == 0 && frame.window.scene.nodes.at(0).bounds.w == 100,
        "failed draw retention");
  probe->fail = false;
  check(frame.draw(*probe, {140, 90, 1, {}, {}}) && calls == 1 && frame.window.scene.nodes.at(0).bounds.w == 140,
        "draw after failure");

  struct Platform final : Host {
    bool automatic = true, stopped = false;
    std::function<void()> onRun;
    std::shared_ptr<View> opened;
    bool quits_after_last_window_by_default() const override { return automatic; }
    void open(std::shared_ptr<View> v) override { opened = std::move(v); }
    void quit() override { stopped = true; }
    int run(App&, std::vector<std::shared_ptr<View>>, Mode) override {
      if (onRun)
        onRun();
      return 19;
    }
  };
  for (bool automatic : {true, false}) {
    auto host = std::make_shared<Platform>();
    host->automatic = automatic;
    Application a;
    a.with_platform(host);
    auto handle = a.run_embedded([](App& owner) {
      owner.service<ApplicationEvents>();
    });
    host->onRun = [&] {
      if (automatic)
        handle.open_window(probe);
      else
        handle.to_async().open_window(probe);
      handle.shutdown();
    };
    check(a.run({}) == 19 && host->opened == probe && host->stopped &&
              (host->quitMode == QuitMode::lastWindow) == automatic,
          "host default and embedded shutdown");
    Application overridden;
    overridden.with_platform(host).with_quit_mode(automatic ? QuitMode::explicitRequest : QuitMode::lastWindow);
    host->onRun = {};
    check(overridden.run({}) == 19 && (host->quitMode == QuitMode::lastWindow) != automatic, "explicit quit mode");
  }
  auto sim = TestAppContext::single();
  auto window = sim.add_window_view(probe);
  auto sibling = sim.add_empty_window();
  probe->key = [&] {
    window->simulate_close();
  };
  sim.simulate_keystrokes(*window, "ctrl-x ctrl-a");
  auto live = sim.open_windows();
  check(!window->is_open() && live.size() == 1 && live.front() == sibling, "close during key dispatch");
  probe->key = {};
  check(sibling->simulate_close() && sim.open_windows().empty(), "no closed registrations");
}
void resource_contracts() {
#ifdef GPUI_HAS_WINDOWS
  int delivered = 0;
  auto resources = [&] {
    Application app;
    auto shared = std::make_shared<ImageAssets>();
    shared->enumerate = [](std::string_view name) {
      return std::vector<std::string>{std::string(name)};
    };
    auto handle = app.with_shared_assets(shared).run_embedded([](App&) {});
    auto queue = handle.foreground_executor();
    auto system = handle.text_system();
    handle.update([&](App&) {
      check(handle.assets() == shared && handle.text_system() == system && system, "stable services during update");
      check(queue.post([&] {
        ++delivered;
      }),
            "post foreground task");
    });
    check(delivered == 0, "foreground dispatch deferred");
    handle.pump();
    check(delivered == 1, "foreground dispatch");
    return std::tuple{handle.assets(), system, queue};
  }();
  check(
      !std::get<2>(resources).post([] {}) && std::get<0>(resources)->list("asset") == std::vector<std::string>{"asset"},
      "resources outlive app");
#endif
  ApplicationHandle handle;
  std::shared_ptr<Job> watch;
  int observed = 0;
  handle.update([&](App& owner) {
    AppContext a(owner), b(owner);
    watch = owner.observe_global<int>([&] {
      ++observed;
    });
    a.update_default_global<int>([](int& n) {
      n += 2;
    });
    b.update_default_global<int>([](int& n) {
      n += 3;
    });
    check(owner.global<int>() == 5, "default initializes once");
    b.set_global(17);
    check(a.update_global<int>([](int& n) {
      return ++n;
    }) == 18 &&
              b.read_global<int>([](int n) {
                return n;
              }) == 18,
          "cross-context global update");
  });
  check(observed == 4, "global notifications");
}
void default_context_contracts() {
  ApplicationHandle app;
  HeadlessWindows windows(app);
  auto view = windows.open(10);
  WindowContext<int> context(view);
  check(context.window_handle().window_id() == view.window_id(), "typed window identity");
  struct FocusableProbe {
    FocusHandle token;
    FocusHandle focus_handle(const App&) const { return token; }
  };
  Entity<FocusableProbe> focusable;
  context.update_context_window([&](int&, Window& w, App& owner) {
    Scene scene;
    scene.add(Element{23, {0, 0, 80, 80}, "field"});
    w.commit(std::move(scene));
    focusable = Entity<FocusableProbe>(owner, FocusableProbe{w.handle(23)});
    bool refused = false;
    try {
      (void)view.root();
    } catch (const std::logic_error&) {
      refused = true;
    }
    check(refused, "root read during update");
  });
  check(context.focus(focusable), "focus through window entity");
  view.read([](int, const Window& w) {
    check(w.focus == 23, "focus identity");
  });
  auto child = context.new_window_entity(2);
  child.update_in(context, [](int& value, Window&, App&) {
    value *= 3;
  });
  context.update_context_window([](int& value, Window&, App&) {
    ++value;
  });
  app.update([&](App& owner) {
    AppContext cx(owner);
    check(cx.read_app([&](const App& value) {
      return &owner == &value;
    }),
          "read app owner");
    cx.update_app([](App& value) {
      value.set_global(17);
    });
    check(cx.read_global<int>([](int value) {
      return value;
    }) == 17,
          "read app global");
    auto reservation = cx.reserve_entity<int>();
    auto model = cx.insert_entity<int>(std::move(reservation), 3);
    cx.update_entity(model, [](int& n) {
      n *= 4;
    });
    {
      auto borrow = model.as_mut(owner);
      ++*borrow;
    }
    cx.read_entity(model, [](int value) {
      check(value == 13, "reserved entity mutation");
    });
    cx.read_entity(child, [](int value) {
      check(value == 6, "update in window");
    });
    cx.update_for_entity_creation([&](App& value) {
      check(&owner == &value, "creation owner");
    });
    cx.update_window(view, [](int& n, Window&, App&) {
      n *= 2;
    });
    cx.with_window(view, [](int& n, Window&, App&) {
      n += 2;
    });
    cx.read_window(view, [](int n, const Window&) {
      check(n == 24, "window callbacks");
    });
    Scheduler scheduler(owner, 1);
    auto& workers = scheduler.background_executor();
    auto tid = [] {
      return std::this_thread::get_id();
    };
    check(cx.background_spawn(workers, tid).get() != tid(), "background app context");
    auto first = scheduler.start_dedicated_session({"session-one", ThreadPriority::normal});
    auto second = scheduler.start_dedicated_session();
    auto id = first.submit(tid).get();
    check(id != tid() && id == first.submit(tid).get() && id != second.submit(tid).get(), "session affinity");
    auto direct = DedicatedExecutor::start_thread();
    check(direct.submit(tid).get() != tid(), "dedicated thread");
    check(workers.spawn_dedicated(tid).get() != tid() &&
              workers.spawn_dedicated_with_priority(ThreadPriority::background, tid).get() != tid() &&
              executor::LocalExecutor(owner).spawn_dedicated(tid).get() != tid(),
          "dedicated tasks");
  });
}
void revision_contracts() {
  for (auto packed : {0x3b82f6ffu, 0x000001ffu, 0xf5f5f5ffu, 0x12345678u})
    check(Hsla::from_rgb(Rgba::unpack(packed)).to_rgb().packed() == packed, "HSLA round trip");
  check(Rgba{1.5f, -.5f, 0.f, 1.f}.packed() == 0xff0000ffu, "channel saturation");
  constexpr auto quarter = radians(1.5707963267948966f);
  check(degrees(90) == quarter && gradians(100) == quarter && turns(.25f) == quarter && degrees(-90) == -quarter &&
            gradians(-100) == -quarter && turns(-.25f) == -quarter && turns(2.5f) == radians(2.5f * 6.283185307179586f),
        "angle direction and revolutions");
  for (auto source : {"Editor.main", "Editor > Pane", "extension=c++", "!Editor", "= visible"}) {
    try {
      (void)KeyContext::parse(source);
    } catch (const std::invalid_argument&) {
      continue;
    }
    throw std::runtime_error("unexpected context accepted");
  }
  check(Keystroke::parse("-").as_keystroke() == Stroke{189} &&
            Keystroke::parse("ctrl--").as_keystroke() == Stroke{189, true} &&
            Keystroke::parse("ctrl-shift--").as_keystroke() == Stroke{189, true, true},
        "dash as key");
  for (auto source : {"a-", "ctrl-k-", "ctrl-k--", "enter-"}) {
    try {
      (void)Keystroke::parse(source);
    } catch (const std::invalid_argument&) {
      continue;
    }
    throw std::runtime_error("trailing dash accepted");
  }
}
void migration_contracts() {
  Application app;
  int opens = 0, reopens = 0;
  app.on_open_urls([&](const auto& urls) {
    if (urls.size() == 1 && urls.front() == "app://one")
      ++opens;
  });
  app.on_reopen([&] {
    ++reopens;
  });
  app.deliver_activation({"app://one"});
  app.deliver_activation({});
  check(opens == 1 && reopens == 1, "activation delivery");
  auto state = app.run_embedded([](App& a) {
    init_colors(a, true);
  });
  check(state.read([](const App& a) {
    return Colors::get_global(a).background;
  }) == 0x222222,
        "embedded colors");
  state.update([](App& a) {
    ThreadedDispatcher ui(a);
    int fired = 0;
    ui.timer(
        Tick{7},
        [&] {
          ++fired;
        },
        Tick{});
    auto key = ui.timer(
        Tick{5},
        [&] {
          fired += 50;
        },
        Tick{});
    check(ui.cancel(key) && !ui.cancel(key), "cancel timer once");
    ui.run_until_idle(Tick{6});
    check(fired == 0 && ui.debug_state() == 1, "cancelled timer");
    ui.run_until_idle(Tick{7});
    check(fired == 1 && ui.debug_state() == 0, "timer consumption");
    auto task = executor::Task<int>::ready(23);
    check(task.is_ready() && task.get() == 23, "ready future");
    auto root = Entity<int>(a, 13);
    AnyView view(root, [](int n, Size, Id) {
      return Scene{{Element{Id(n), {}, ""}}};
    });
    auto weak = view.downgrade();
    check(weak.upgrade()->render(a, {}).nodes.at(0).id == 13, "weak view");
  });
  Window cache;
  cache.set_view_id(1);
  cache.use_keyed_state<int>(1, [] {
    return 9;
  }) = 18;
  cache.commit({});
  check(cache.use_keyed_state<int>(1,
                                   [] {
                                     return 7;
                                   }) == 18,
        "scoped state retention");
  cache.set_view_id(2);
  check(cache.use_keyed_state<int>(1,
                                   [] {
                                     return 7;
                                   }) == 7,
        "view state isolation");
  cache.commit({});
  cache.commit({});
  cache.set_view_id(1);
  check(cache.use_keyed_state<int>(1,
                                   [] {
                                     return 3;
                                   }) == 3,
        "unused state release");
  auto rows = std::make_shared<UniformRows>(7, 10, 20);
  UniformList listView(7, 10);
  int decorations = 0;
  auto items = listView.track_scroll(rows)
                   .y_flipped()
                   .with_decoration([&](Scene&, auto&) {
                     ++decorations;
                   })
                   .render({0, 0, 50, 20}, [](size_t i) {
                     return Element{Id(i + 1), {}, ""};
                   });
  check(items.nodes.size() == 2 && items.nodes[0].id == 7 && items.nodes[1].id == 6 && decorations == 2,
        "reversed list");
  rows->seek(0);
  check(rows->position() == 50, "reversed list seek");
  OngoingScroll gesture;
  Point delta{3, 4};
  gesture.filter(delta, GesturePhase::begin, Tick{});
  check(delta == Point{0, 4}, "vertical scroll start");
  delta = {8, 1};
  gesture.filter(delta, GesturePhase::update, Tick{10});
  check(delta == Point{8, 1}, "direction unlock");
  delta = {8, 1};
  gesture.filter(delta, GesturePhase::update, Tick{38});
  check(delta == Point{8, 0}, "gesture timeout");
  auto predicate = KeyBindingContextPredicate::parse("Editor");
  std::array tags{KeyContext::parse("Editor"), KeyContext::parse("Dialog")};
  check(predicate.depth_of(tags) == 1, "binding depth");
  auto bind = Keymap::Binding::load("Editor", "Ctrl-K Ctrl-A Ctrl-B", 1, "argument");
  check(bind.keystrokes().size() == 3 && bind.action_input() == "argument", "key sequence");
  auto k = Keystroke::parse("Ctrl-K");
  check(k.should_match(Keystroke::parse(k.unparse())) && !k.should_match(k.with_simulated_ime()), "IME binding guard");
  StyledText text{"a\xc3\xa9z", {}};
  std::array<StyledText::FontOverride, 1> changes{{{{1, 3}, "Other"}}};
  text.with_font_family_overrides(changes);
  check(text.runs.size() == 3 && text.runs[1].family == "Other" && text.runs[2].first == 3, "font splitting");
  auto old = text.runs;
  changes[0].first = {2, 3};
  try {
    text.with_font_family_overrides(changes);
  } catch (const std::invalid_argument&) {}
  check(text.runs == old, "transactional UTF-8 rejection");
  auto reports = FontReports::for_text_indices(text.text, std::array<size_t, 4>{0, 1, 3, 4}, {1, 2, 1}, [](size_t i) {
    return i == 1;
  });
  check(reports.size() == 1 && reports[0].monospace && reports[0].grapheme.size() == 2, "missing glyph coalescing");
  check(seed_strategy(123, 3) == seed_strategy(123, 3) && seed_strategy(456, 3) != seed_strategy(123, 3),
        "seed sequence");
  auto transition = Spring{}.propagator(0);
  check(transition[0][0] == 1 && transition[1][1] == 1 && transition[1][0] == 0, "spring identity");
  auto atlas = AtlasInvalidationFlag{};
  auto flag = atlas;
  flag.mark();
  check(atlas.take() && !flag.take(), "shared atlas invalidation");
  auto msg = PromptButton::cancel();
  check(msg.is_cancel() && !PromptButton::ok().is_cancel(), "prompt cancellation");
}
void prepaint_contracts() {
  auto container = gpui::div(1);
  std::vector<int> order;
  for (int i = 0; i < 2; ++i) {
    Layout child;
    child.style.height = 10;
    child.element.emplace(Element{Id(2 + i), {}, ""});
    child.childrenPrepainted = [&, i](auto) {
      order.push_back(i);
    };
    container.child(std::move(child));
  }
  size_t measured = 0;
  container
      .with_dynamic_prepaint_order([](size_t) {
        return std::vector<size_t>{1, 0};
      })
      .on_children_prepainted([&](auto bounds) {
        measured = bounds.size();
      });
  auto output = container.prepaint_as_root({100, 100});
  check(order == std::vector<int>{1, 0} && measured == 2 && output.nodes.at(1).id == 2, "prepaint ordering");
  Window window;
  Element button{4, {0, 0, 40, 40}, "Button"};
  bool clicked = false;
  button
      .on_any_mouse_down([&](const Event&) {
        window.commit(Scene{{Element{6, {0, 0, 40, 40}, "Replacement"}}});
        return false;
      })
      .on_click([&](const Event&) {
        clicked = true;
      });
  window.commit(Scene{{button}});
  window.dispatch({Kind::down, 10, 10});
  window.dispatch({Kind::up, 10, 10});
  check(!clicked && !window.pressed && window.scene.nodes.at(0).id == 6, "replace during capture");
  Scene strokes;
  Id key = 0;
  window.paint_underline_with_exclusions(
      strokes, {0, 0, 100, 2}, 1, std::array<Rect, 3>{{{45, 0, 10, 2}, {10, 0, 10, 2}, {15, 0, 10, 2}}}, [&] {
        return ++key;
      });
  check(strokes.nodes.size() == 3 && strokes.nodes[1].bounds == Rect{25, 0, 20, 2}, "exclusion union");
  StylePatch start, end;
  start.bold = true;
  end.underline = false;
  end.grid_location_mut().row = 2;
  auto result = start.refined(end);
  check(result.is_superset_of(end) && result.subtract(end).bold == true && !result.subtract(result).is_some(),
        "style refinement");
}
void fixture_contracts() {
  TestAppBuilder builder;
  auto a = builder.with_seed(42).build();
  auto b = builder.build();
  check(a.rng()() == b.rng()(), "seed sharing");
  auto w = a.add_empty_window();
  int count = 0;
  w->on_next_frame([&] {
    ++count;
    w->on_next_frame([&] {
      ++count;
    });
  });
  check(a.run_frame() == 1 && count == 1 && w->frame_scheduled(), "nested frame callback");
  a.run_until_parked_with_frame();
  check(w->draw_count() == 2 && count == 2 && b.run_frame() == 0, "frame isolation");
  check(w->force_frame() && w->draw_count() == 3, "force an idle frame");
  w->simulate_mouse_move({4, 6});
  w->simulate_modifiers_change(Modifiers::control());
  check(w->is_hovered() && w->mouse_position() == Point{4, 6} && w->modifiers().ctrl, "input state");
  w->simulate_mouse_exit();
  check(!w->is_hovered() && w->frame_scheduled(), "exit redraw");
  w->simulate_file_drag({1, 2}, {"fixture.txt"});
  check(w->frame_scheduled(), "file drag redraw");
  bool rejected = false;
  try {
    a.simulate_keystrokes(*w, "Ctrl-BadKey");
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  check(rejected, "invalid test key");
  w->simulate_visibility_change(false);
  check(a.run_frame() == 0 && w->minimize_count() == 1, "hidden window");
  w->simulate_visibility_change(true);
  check(a.run_frame() == 1 && w->simulate_close() && !w->is_open(), "restore and close");
  w->simulate_active_status_change(false);
}
// Both list models place a requested row by the same rules.
void row_alignment() {
  using Align = VirtualList::Align;
  constexpr float height = 20, extent = 100;
  auto place = [&](float from, size_t row, Align align, size_t inset, bool strict) {
    UniformRows uniform(100, height, extent);
    uniform.set(from);
    ListViewport list;
    list.uniform(100, height, extent);
    list.arrange({0, 0, 100, extent});
    list.scroll_to(from, extent);
    if (strict)
      uniform.scroll_to_item_strict_with_offset(row, align, inset);
    else
      uniform.scroll_to_item_with_offset(row, align, inset);
    list.scroll_to_item(row, align, float(inset) * height, strict);
    uniform.apply_pending_scroll();
    list.arrange({0, 0, 100, extent});
    check(uniform.position() == list.list.scroll, "list models disagree");
    return list.list.scroll;
  };
  for (auto align : {Align::nearest, Align::start, Align::center, Align::end})
    for (size_t inset : {0u, 1u, 2u})
      for (bool strict : {false, true})
        for (size_t row = 0; row < 30; ++row)
          for (float from : {0.f, 190.f, 200.f, 1900.f})
            place(from, row, align, inset, strict);
  for (auto align : {Align::nearest, Align::start, Align::center, Align::end})
    check(place(200, 12, align, 0, false) == 200, "visible row stays");
  check(place(200, 12, Align::start, 0, true) == 240, "strict request moves a visible row");
  // An inset keeps the row in view, clear of the aligned edge.
  check(place(0, 12, Align::end, 1, false) == 180, "end inset");
  check(place(0, 12, Align::nearest, 1, false) == 160, "nearest inset");

  // Measuring rows after the move must not leave the target misaligned.
  auto measured = [](Id key, float) {
    return Rect{0, 0, 100, key % 2 ? 50.f : 30.f};
  };
  for (auto align : {Align::start, Align::center, Align::end}) {
    ListViewport list;
    list.uniform(40, 20, 200);
    list.scroll_to_item(25, align);
    list.arrange({0, 0, 100, 200}, measured);
    auto row = *list.bounds_for_item(25);
    float expected = align == Align::start ? 0 : align == Align::end ? 200 - row.h : (200 - row.h) / 2;
    check(row.h == 30 && std::abs(row.y - expected) < .01f, "alignment after measurement");
  }
}
void tree_table() {
  auto make = [] {
    TreeTable table;
    table.widths = {100, 50};
    std::vector<TreeTable::Node> nodes;
    for (Id i = 1; i <= 1000; ++i)
      nodes.push_back({i * 10, {"row " + std::to_string(i), "value"}, {{i * 10 + 1, {"child", "x"}}}});
    table.set_roots(std::move(nodes));
    return table;
  };
  auto table = make();
  const Rect view{5, 7, 150, 100};
  check(table.visible_count() == 2000 && table.visible().size() == 2000, "expanded rows");
  auto scene = table.render(view, 20, 410);
  check(scene.nodes.size() == 12 && scene.nodes[0].id == 110 && scene.nodes[0].bounds.y == -3, "rows in view");
  check(scene.nodes[2].id == 111 && scene.nodes[2].bounds.x == 21 && scene.vertical->position == 410 &&
            scene.vertical->extent == 40000,
        "child row");
  // A stale offset stays within the rows after they shrink.
  scene = table.render(view, 20, 1e6f);
  check(scene.vertical->position == 39900 && scene.nodes.size() == 10 && scene.nodes[8].id == 10001, "offset limit");
  table.toggle(10);
  check(table.visible_count() == 1999 && table.render(view, 20).nodes[2].id == 20, "collapse");
  table.toggle(10);
  check(table.visible_count() == 2000 && table.render(view, 20).nodes[2].id == 11, "expand");
  table.set_collapsed({10, 20});
  check(table.collapsed().size() == 2 && table.visible_count() == 1998, "collapsed set");
  table.set_collapsed({});
  table.update_roots([](auto& roots) {
    roots.resize(1);
    roots[0].cells[0] = "edited";
  });
  check(table.visible_count() == 2 && table.render(view, 20).nodes[0].text == "edited", "edited rows");

  // A copy lists its own rows and outlives the original.
  auto original = std::make_unique<TreeTable>(make());
  check(original->visible_count() == 2000, "original rows");
  TreeTable copy = *original;
  original->toggle(10);
  check(copy.visible_count() == 2000 && original->visible_count() == 1999, "independent copies");
  copy = *original;
  TreeTable moved = std::move(*original);
  original.reset();
  check(copy.visible().back().cells[0] == "child" && copy.visible_count() == 1999, "copied rows");
  check(moved.visible().back().key == 10001 && moved.visible_count() == 1999, "moved rows");

  auto rejects = [](auto run) {
    try {
      run();
    } catch (const std::invalid_argument&) {
      return true;
    }
    return false;
  };
  check(rejects([&] {
          copy.render(view, 0);
        }),
        "row height");
  copy.widths = {100};
  check(rejects([&] {
          copy.render(view, 20);
        }) &&
            rejects([&] {
              copy.visible();
            }),
        "column count");
  copy.widths = {100, 50};
  check(copy.visible_count() == 1999, "recovered columns");
  copy.set_roots({{1, {"a", "b"}}, {1, {"c", "d"}}});
  check(rejects([&] {
          copy.render(view, 20);
        }),
        "duplicate key");
}
void scene_translation() {
  Scene scene;
  Element plain{1, {1, 2, 3, 4}, "plain"};
  Element clipped{2, {10, 20, 30, 40}, "clipped"};
  clipped.clip = Rect{5, 6, 7, 8};
  scene.add(plain);
  scene.add(clipped);
  scene.translate({2, -3});
  check(scene.nodes[0].bounds == Rect{3, -1, 3, 4} && !scene.nodes[0].clip, "translated element");
  check(scene.nodes[1].bounds == Rect{12, 17, 30, 40} && scene.nodes[1].clip == Rect{7, 3, 7, 8}, "translated clip");
}
}  // namespace
int main() {
  try {
    preset_contracts();
    scoped_contracts();
    runtime_contracts();
    window_contracts();
    style_contracts();
    automatic_margin_contracts();
    layout_contracts();
    input_contracts();
    context_contracts();
    scheduler_contracts();
    image_fit_contracts();
    visual_contracts();
    observation_contracts();
    tree_contracts();
    additional_contracts();
    platform_fixture_contracts();
    host_contracts();
    resource_contracts();
    default_context_contracts();
    revision_contracts();
    migration_contracts();
    prepaint_contracts();
    fixture_contracts();
    row_alignment();
    tree_table();
    scene_translation();
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
