#pragma once
#include <gpui/graphics.h>

namespace gpui {
// A non-owning builder. Resolve lengths against the containing block each time
// the application constructs its layout tree.
class Styled {
  Layout& node;
  Size parent;
  float em, scale;
  Element& element() {
    if (!node.element)
      throw std::logic_error("paint style requires an element");
    return *node.element;
  }
  template <class F>
  Styled& refine_runs(F change) {
    auto& e = element();
    std::vector<TextRun> next;
    size_t first = 0;
    for (auto& run : e.runs) {
      if (run.first < first || run.last < run.first || run.last > e.text.size())
        throw std::invalid_argument("invalid text style range");
      if (run.first > first)
        next.push_back(TextRun{first, run.first, e.fontSize});
      next.push_back(run);
      first = run.last;
    }
    if (first < e.text.size() || next.empty())
      next.push_back(TextRun{first, e.text.size(), e.fontSize});
    for (auto& run : next)
      change(run);
    e.runs.swap(next);
    return *this;
  }
  float resolve(Length n, float extent, float fallback = 0) const {
    auto value = n.resolve(extent, em, scale, fallback);
    if (!std::isfinite(value) && value != fallback)
      throw std::invalid_argument("nonfinite style");
    return value;
  }
  float width(Length n) const { return std::max(0.f, resolve(n, parent.width)); }
  float height(Length n) const { return std::max(0.f, resolve(n, parent.height)); }
  enum Side : unsigned { north = 1, east = 2, south = 4, west = 8, all = 15 };
  static void set(Edges& e, unsigned mask, float value) {
    if (mask & north)
      e.top = value;
    if (mask & east)
      e.right = value;
    if (mask & south)
      e.bottom = value;
    if (mask & west)
      e.left = value;
  }
  Styled& padding(unsigned mask, Length n) {
    auto e = node.insets();
    set(e, mask, width(n));
    node.paddingEdges = e;
    return *this;
  }
  Styled& margin(unsigned mask, Length n) {
    const bool automatic = n.unit == Length::automatic;
    set(node.margin, mask, automatic ? 0.f : resolve(n, parent.width));
    auto& flags = node.autoMargins;
    if (mask & north)
      flags.top = automatic;
    if (mask & east)
      flags.right = automatic;
    if (mask & south)
      flags.bottom = automatic;
    if (mask & west)
      flags.left = automatic;
    return *this;
  }
  Styled& position(unsigned mask, Length n) {
    auto& p = node.offsets;
    auto assign = [&](unsigned side, std::optional<float>& target, float extent) {
      if (mask & side) {
        if (n.unit == Length::automatic)
          target.reset();
        else
          target = resolve(n, extent);
      }
    };
    assign(north, p.top, parent.height);
    assign(south, p.bottom, parent.height);
    assign(west, p.left, parent.width);
    assign(east, p.right, parent.width);
    return *this;
  }
  Styled& stroke(unsigned mask, Length n) {
    auto& e = element();
    float b = e.borderWidth;
    auto edge = e.borderWidths.value_or(Edges{b, b, b, b});
    set(edge, mask, width(n));
    e.borderWidths = edge;
    e.borderWidth = std::max({edge.top, edge.right, edge.bottom, edge.left});
    return *this;
  }
  Styled& radius(unsigned mask, Length n) {
    auto& e = element();
    float r = e.radius;
    auto c = e.corners.value_or(Corners{r, r, r, r});
    float v = width(n);
    if (mask & 1)
      c.topLeft = v;
    if (mask & 2)
      c.topRight = v;
    if (mask & 4)
      c.bottomRight = v;
    if (mask & 8)
      c.bottomLeft = v;
    e.corners = c;
    return *this;
  }

 public:
  Styled(Layout& layout, Size containing, float rem = 16, float dpi = 1)
      : node(layout), parent(containing), em(rem), scale(dpi) {
    if (!(rem > 0 && dpi > 0 && containing.width >= 0 && containing.height >= 0) ||
        !std::isfinite(rem + dpi + containing.width + containing.height))
      throw std::invalid_argument("style metrics");
  }
  Layout& style() const { return node; }
  template <class F>
  Styled& styled(F&& f) {
    std::invoke(std::forward<F>(f), *this);
    return *this;
  }
  Styled& w(Length n) {
    node.style.width = width(n);
    node.style.percent = false;
    node.explicitWidth = n.unit != Length::automatic;
    return *this;
  }
  Styled& h(Length n) {
    node.style.height = height(n);
    node.fixedHeight = n.unit == Length::automatic ? std::nullopt : std::optional<float>{node.style.height};
    return *this;
  }
  Styled& min_w(Length n) {
    node.style.minWidth = width(n);
    return *this;
  }
  Styled& min_h(Length n) {
    node.minimumHeight = height(n);
    return *this;
  }
  Styled& max_w(Length n) {
    node.style.maxWidth = n.unit == Length::automatic ? std::numeric_limits<float>::infinity() : width(n);
    return *this;
  }
  Styled& max_h(Length n) {
    node.maximumHeight = n.unit == Length::automatic ? std::numeric_limits<float>::infinity() : height(n);
    return *this;
  }
  Styled& size(Length n) { return w(n).h(n); }
  Styled& min_size(Length n) { return min_w(n).min_h(n); }
  Styled& max_size(Length n) { return max_w(n).max_h(n); }
  Styled& gap_x(Length n) {
    node.horizontalGap = width(n);
    return *this;
  }
  Styled& gap_y(Length n) {
    node.verticalGap = height(n);
    return *this;
  }
  Styled& gap(Length n) { return gap_x(n).gap_y(n); }
  Styled& absolute() {
    node.positioned = true;
    return *this;
  }
  Styled& relative() {
    node.positioned = false;
    return *this;
  }
  Styled& block() {
    node.display = Display::block;
    node.hidden = false;
    return *this;
  }
  Styled& flex() {
    node.display = Display::row;
    node.hidden = false;
    return *this;
  }
  Styled& grid() {
    node.display = Display::grid;
    node.hidden = false;
    return *this;
  }
  Styled& debug() {
    node.debugBorder = true;
    return *this;
  }
  Styled& debug_below() {
    node.debugDescendants = true;
    return *this;
  }
  Styled& self_baseline() {
    node.selfBaseline = true;
    node.selfAlign.reset();
    return *this;
  }
  Styled& scrollbar_width(Length value) {
    node.scrollbarWidth = width(value);
    return *this;
  }
  Styled& hidden() {
    node.hidden = true;
    return *this;
  }
  Styled& flex_basis(Length n) {
    node.flexBasis = n.unit == Length::automatic ? std::nullopt : std::optional<Size>{{width(n), height(n)}};
    return *this;
  }
  Styled& flex_1() {
    node.style.grow = node.style.shrink = 1;
    return flex_basis(gpui::px(0));
  }
  Styled& flex_auto() {
    node.style.grow = node.style.shrink = 1;
    return flex_basis({});
  }
  Styled& flex_initial() {
    node.style.grow = 0;
    node.style.shrink = 1;
    return flex_basis({});
  }
  Styled& flex_none() {
    node.style.grow = node.style.shrink = 0;
    return flex_basis({});
  }
  Styled& flex_row() {
    node.reverse = false;
    return flex();
  }
  Styled& flex_row_reverse() {
    flex();
    node.reverse = true;
    return *this;
  }
  Styled& flex_col() {
    node.display = Display::column;
    node.hidden = false;
    node.reverse = false;
    return *this;
  }
  Styled& flex_col_reverse() {
    flex_col();
    node.reverse = true;
    return *this;
  }
  Styled& flex_wrap() {
    node.wrap = true;
    node.reverseWrap = false;
    return *this;
  }
  Styled& flex_wrap_reverse() {
    node.wrap = node.reverseWrap = true;
    return *this;
  }
  Styled& flex_nowrap() {
    node.wrap = node.reverseWrap = false;
    return *this;
  }
  Styled& grid_cols(unsigned n) {
    if (!n)
      throw std::invalid_argument("columns");
    node.columns = n;
    return *this;
  }
  Styled& grid_rows(unsigned n) {
    if (!n || n > trackLimits::maxRepeat)
      throw std::invalid_argument("rows");
    node.rowTracks.assign(n, Track{});
    return *this;
  }
  Styled& col_end(unsigned n) {
    if (n < 2)
      throw std::invalid_argument("end line");
    node.columnEnd = n - 1;
    return *this;
  }
  Styled& row_end(unsigned n) {
    if (n < 2)
      throw std::invalid_argument("end line");
    node.rowEnd = n - 1;
    return *this;
  }
  Styled& col_end_auto() {
    node.columnEnd.reset();
    return *this;
  }
  Styled& row_end_auto() {
    node.rowEnd.reset();
    return *this;
  }
  Styled& col_span_full() {
    node.fullColumnSpan = true;
    return *this;
  }
  Styled& row_span_full() {
    node.fullRowSpan = true;
    return *this;
  }
  Styled& col_span(unsigned n) {
    node.fullColumnSpan = false;
    node.span = n;
    return *this;
  }
  Styled& row_span(unsigned n) {
    node.fullRowSpan = false;
    node.rowSpan = n;
    return *this;
  }
  Styled& col_start(unsigned n) {
    if (!n)
      throw std::invalid_argument("column");
    node.gridColumn = n - 1;
    return *this;
  }
  Styled& row_start(unsigned n) {
    if (!n)
      throw std::invalid_argument("row");
    node.gridRow = n - 1;
    return *this;
  }
  Styled& col_start_auto() {
    node.gridColumn.reset();
    return *this;
  }
  Styled& row_start_auto() {
    node.gridRow.reset();
    return *this;
  }
  Styled& opacity(float n) {
    element().opacity = std::clamp(n, 0.f, 1.f);
    return *this;
  }
  Styled& border_color(uint32_t rgb) {
    element().borderColor = rgb;
    return *this;
  }
  Styled& bg(uint32_t rgb) {
    element().color = rgb;
    return *this;
  }
  Styled& text_color(uint32_t rgb) {
    node.foreground = rgb;
    if (node.element)
      element().foreground = rgb;
    return *this;
  }
  Styled& cursor_not_allowed() { return cursor(Cursor::forbidden); }
  Styled& cursor_no_drop() { return cursor(Cursor::forbidden); }
  Styled& cursor_nesw_resize() { return cursor(Cursor::resizeNESW); }
  Styled& cursor_nwse_resize() { return cursor(Cursor::resizeNWSE); }
  Styled& cursor_grab() { return cursor(Cursor::hand); }
  Styled& cursor_grabbing() { return cursor(Cursor::move); }
  Styled& cursor_copy() { return cursor(Cursor::arrow); }
  Styled& cursor_alias() { return cursor(Cursor::arrow); }
  Styled& cursor_context_menu() { return cursor(Cursor::arrow); }
  Styled& cursor_vertical_text() { return cursor(Cursor::text); }
  Styled& font_family(std::string value) {
    return refine_runs([&](TextRun& r) {
      r.family = value;
    });
  }
  Styled& font_weight(unsigned value) {
    return refine_runs([&](TextRun& r) {
      r.weight = value;
    });
  }
  Styled& font_features(std::vector<FontFeature> value) {
    return refine_runs([&](TextRun& r) {
      r.features = value;
    });
  }
  Styled& italic() {
    return refine_runs([](TextRun& r) {
      r.italic = true;
    });
  }
  Styled& not_italic() {
    return refine_runs([](TextRun& r) {
      r.italic = false;
    });
  }
  Styled& line_through() {
    return refine_runs([](TextRun& r) {
      r.strike = true;
    });
  }
  Styled& font(TextRun run) {
    run.first = 0;
    run.last = element().text.size();
    element().runs.assign(1, run);
    return *this;
  }
  Styled& text_size(Length n) {
    auto& e = element();
    e.fontSize = height(n);
    for (auto& run : e.runs)
      run.size = e.fontSize;
    return *this;
  }
  Styled& overflow_x_hidden() {
    node.clipX = true;
    return *this;
  }
  Styled& overflow_y_hidden() {
    node.clipY = true;
    return *this;
  }
  Styled& text_align(TextAlign a) {
    element().align = a;
    return *this;
  }
  Styled& cursor(Cursor c) {
    element().cursor = c;
    return *this;
  }
  Styled& aspect_ratio(float n) {
    if (!(n > 0) || !std::isfinite(n))
      throw std::invalid_argument("aspect");
    node.aspectRatio = n;
    return *this;
  }
  LabelStyle& text_style() { return element().labelStyle; }
  Styled& text_bg(uint32_t color) {
    text_style().background = color;
    return *this;
  }
  Styled& text_overflow(TruncateFrom side) {
    element().ellipsis = true;
    text_style().truncateFrom = side;
    return *this;
  }
  Styled& text_ellipsis_start() { return text_overflow(TruncateFrom::start); }
  Styled& text_ellipsis_middle() { return text_overflow(TruncateFrom::middle); }
  Styled& line_height(Length n) {
    float value = resolve(n, element().fontSize);
    if (!(value > 0))
      throw std::invalid_argument("line height");
    text_style().lineHeight = value;
    return *this;
  }
  Styled& line_clamp(size_t count) {
    if (!count)
      throw std::invalid_argument("zero lines");
    text_style().maxLines = count;
    element().wrap = true;
    return overflow_hidden();
  }
  Styled& text_decoration_none() {
    auto& d = text_style();
    d.underlineWidth.reset();
    d.underlineColor.reset();
    d.wavy = false;
    element().underline = false;
    return *this;
  }
  Styled& text_decoration_color(uint32_t color) {
    text_style().underlineColor = color;
    return underline();
  }
  Styled& text_decoration_solid() {
    text_style().wavy = false;
    return underline();
  }
  Styled& text_decoration_wavy() {
    text_style().wavy = true;
    return underline();
  }
  Styled& text_decoration_0() {
    text_style().underlineWidth = 0.0f;
    return underline();
  }
  Styled& text_decoration_1() {
    text_style().underlineWidth = 1.0f;
    return underline();
  }
  Styled& text_decoration_2() {
    text_style().underlineWidth = 2.0f;
    return underline();
  }
  Styled& text_decoration_4() {
    text_style().underlineWidth = 4.0f;
    return underline();
  }
  Styled& text_decoration_8() {
    text_style().underlineWidth = 8.0f;
    return underline();
  }
  Styled& shadow(std::vector<BoxShadow> values) {
    for (auto& layer : values) {
      if (!(layer.blur >= 0 && layer.opacity >= 0 && layer.opacity <= 1) ||
          !std::isfinite(layer.blur + layer.offset.x + layer.offset.y + layer.spread))
        throw std::invalid_argument("shadow");
    }
    element().shadowBlur = 0;
    element().shadows = std::move(values);
    return *this;
  }
  Styled& shadow_none() { return shadow({}); }
  Styled& shadow_2xs() { return shadow({{{0, 1}, 0, 0, .05f}}); }
  Styled& shadow_xs() { return shadow({{{0, 1}, 2, 0, .05f}}); }
  Styled& shadow_sm() { return shadow({{{0, 1}, 3, 0, .1f}, {{0, 1}, 2, -1, .1f}}); }
  Styled& shadow_md() { return shadow({{{0, 4}, 6, -1, .1f}, {{0, 2}, 4, -2, .1f}}); }
  Styled& shadow_lg() { return shadow({{{0, 10}, 15, -3, .1f}, {{0, 4}, 6, -4, .1f}}); }
  Styled& shadow_xl() { return shadow({{{0, 20}, 25, -5, .1f}, {{0, 8}, 10, -6, .1f}}); }
  Styled& shadow_2xl() { return shadow({{{0, 25}, 50, -12, .25f}}); }
  Styled& aspect_square() { return aspect_ratio(1); }
  Styled& m(Length n) {
    margin(15, n);
    return *this;
  }
  Styled& mt(Length n) {
    margin(1, n);
    return *this;
  }
  Styled& mr(Length n) {
    margin(2, n);
    return *this;
  }
  Styled& mb(Length n) {
    margin(4, n);
    return *this;
  }
  Styled& ml(Length n) {
    margin(8, n);
    return *this;
  }
  Styled& mx(Length n) {
    margin(10, n);
    return *this;
  }
  Styled& my(Length n) {
    margin(5, n);
    return *this;
  }
  Styled& p(Length n) {
    padding(15, n);
    return *this;
  }
  Styled& pt(Length n) {
    padding(1, n);
    return *this;
  }
  Styled& pr(Length n) {
    padding(2, n);
    return *this;
  }
  Styled& pb(Length n) {
    padding(4, n);
    return *this;
  }
  Styled& pl(Length n) {
    padding(8, n);
    return *this;
  }
  Styled& px(Length n) {
    padding(10, n);
    return *this;
  }
  Styled& py(Length n) {
    padding(5, n);
    return *this;
  }
  Styled& border(Length n) {
    stroke(15, n);
    return *this;
  }
  Styled& border_t(Length n) {
    stroke(1, n);
    return *this;
  }
  Styled& border_r(Length n) {
    stroke(2, n);
    return *this;
  }
  Styled& border_b(Length n) {
    stroke(4, n);
    return *this;
  }
  Styled& border_l(Length n) {
    stroke(8, n);
    return *this;
  }
  Styled& border_x(Length n) {
    stroke(10, n);
    return *this;
  }
  Styled& border_y(Length n) {
    stroke(5, n);
    return *this;
  }
  Styled& inset(Length n) {
    position(15, n);
    return *this;
  }
  Styled& top(Length n) {
    position(1, n);
    return *this;
  }
  Styled& right(Length n) {
    position(2, n);
    return *this;
  }
  Styled& bottom(Length n) {
    position(4, n);
    return *this;
  }
  Styled& left(Length n) {
    position(8, n);
    return *this;
  }
  Styled& rounded(Length n) {
    radius(15, n);
    return *this;
  }
  Styled& rounded_t(Length n) {
    radius(3, n);
    return *this;
  }
  Styled& rounded_r(Length n) {
    radius(6, n);
    return *this;
  }
  Styled& rounded_b(Length n) {
    radius(12, n);
    return *this;
  }
  Styled& rounded_l(Length n) {
    radius(9, n);
    return *this;
  }
  Styled& rounded_tl(Length n) {
    radius(1, n);
    return *this;
  }
  Styled& rounded_tr(Length n) {
    radius(2, n);
    return *this;
  }
  Styled& rounded_br(Length n) {
    radius(4, n);
    return *this;
  }
  Styled& rounded_bl(Length n) {
    radius(8, n);
    return *this;
  }

#define GPUI_SPACE_PRESETS(key)                                       \
  Styled& key##_0() { return key(gpui::rems(0.0f)); }                 \
  Styled& key##_neg_0() { return key(gpui::rems(-0.0f)); }            \
  Styled& key##_0p5() { return key(gpui::rems(0.125f)); }             \
  Styled& key##_neg_0p5() { return key(gpui::rems(-0.125f)); }        \
  Styled& key##_1() { return key(gpui::rems(0.25f)); }                \
  Styled& key##_neg_1() { return key(gpui::rems(-0.25f)); }           \
  Styled& key##_1p5() { return key(gpui::rems(0.375f)); }             \
  Styled& key##_neg_1p5() { return key(gpui::rems(-0.375f)); }        \
  Styled& key##_2() { return key(gpui::rems(0.5f)); }                 \
  Styled& key##_neg_2() { return key(gpui::rems(-0.5f)); }            \
  Styled& key##_2p5() { return key(gpui::rems(0.625f)); }             \
  Styled& key##_neg_2p5() { return key(gpui::rems(-0.625f)); }        \
  Styled& key##_3() { return key(gpui::rems(0.75f)); }                \
  Styled& key##_neg_3() { return key(gpui::rems(-0.75f)); }           \
  Styled& key##_3p5() { return key(gpui::rems(0.875f)); }             \
  Styled& key##_neg_3p5() { return key(gpui::rems(-0.875f)); }        \
  Styled& key##_4() { return key(gpui::rems(1.0f)); }                 \
  Styled& key##_neg_4() { return key(gpui::rems(-1.0f)); }            \
  Styled& key##_5() { return key(gpui::rems(1.25f)); }                \
  Styled& key##_neg_5() { return key(gpui::rems(-1.25f)); }           \
  Styled& key##_6() { return key(gpui::rems(1.5f)); }                 \
  Styled& key##_neg_6() { return key(gpui::rems(-1.5f)); }            \
  Styled& key##_7() { return key(gpui::rems(1.75f)); }                \
  Styled& key##_neg_7() { return key(gpui::rems(-1.75f)); }           \
  Styled& key##_8() { return key(gpui::rems(2.0f)); }                 \
  Styled& key##_neg_8() { return key(gpui::rems(-2.0f)); }            \
  Styled& key##_9() { return key(gpui::rems(2.25f)); }                \
  Styled& key##_neg_9() { return key(gpui::rems(-2.25f)); }           \
  Styled& key##_10() { return key(gpui::rems(2.5f)); }                \
  Styled& key##_neg_10() { return key(gpui::rems(-2.5f)); }           \
  Styled& key##_11() { return key(gpui::rems(2.75f)); }               \
  Styled& key##_neg_11() { return key(gpui::rems(-2.75f)); }          \
  Styled& key##_12() { return key(gpui::rems(3.0f)); }                \
  Styled& key##_neg_12() { return key(gpui::rems(-3.0f)); }           \
  Styled& key##_16() { return key(gpui::rems(4.0f)); }                \
  Styled& key##_neg_16() { return key(gpui::rems(-4.0f)); }           \
  Styled& key##_20() { return key(gpui::rems(5.0f)); }                \
  Styled& key##_neg_20() { return key(gpui::rems(-5.0f)); }           \
  Styled& key##_24() { return key(gpui::rems(6.0f)); }                \
  Styled& key##_neg_24() { return key(gpui::rems(-6.0f)); }           \
  Styled& key##_32() { return key(gpui::rems(8.0f)); }                \
  Styled& key##_neg_32() { return key(gpui::rems(-8.0f)); }           \
  Styled& key##_40() { return key(gpui::rems(10.0f)); }               \
  Styled& key##_neg_40() { return key(gpui::rems(-10.0f)); }          \
  Styled& key##_48() { return key(gpui::rems(12.0f)); }               \
  Styled& key##_neg_48() { return key(gpui::rems(-12.0f)); }          \
  Styled& key##_56() { return key(gpui::rems(14.0f)); }               \
  Styled& key##_neg_56() { return key(gpui::rems(-14.0f)); }          \
  Styled& key##_64() { return key(gpui::rems(16.0f)); }               \
  Styled& key##_neg_64() { return key(gpui::rems(-16.0f)); }          \
  Styled& key##_72() { return key(gpui::rems(18.0f)); }               \
  Styled& key##_neg_72() { return key(gpui::rems(-18.0f)); }          \
  Styled& key##_80() { return key(gpui::rems(20.0f)); }               \
  Styled& key##_neg_80() { return key(gpui::rems(-20.0f)); }          \
  Styled& key##_96() { return key(gpui::rems(24.0f)); }               \
  Styled& key##_neg_96() { return key(gpui::rems(-24.0f)); }          \
  Styled& key##_112() { return key(gpui::rems(28.0f)); }              \
  Styled& key##_neg_112() { return key(gpui::rems(-28.0f)); }         \
  Styled& key##_128() { return key(gpui::rems(32.0f)); }              \
  Styled& key##_neg_128() { return key(gpui::rems(-32.0f)); }         \
  Styled& key##_px() { return key(gpui::px(1)); }                     \
  Styled& key##_neg_px() { return key(gpui::px(-1)); }                \
  Styled& key##_full() { return key(gpui::relative(1)); }             \
  Styled& key##_neg_full() { return key(gpui::relative(-1)); }        \
  Styled& key##_1_2() { return key(gpui::relative(1.f / 2.f)); }      \
  Styled& key##_neg_1_2() { return key(gpui::relative(-1.f / 2.f)); } \
  Styled& key##_1_3() { return key(gpui::relative(1.f / 3.f)); }      \
  Styled& key##_neg_1_3() { return key(gpui::relative(-1.f / 3.f)); } \
  Styled& key##_2_3() { return key(gpui::relative(2.f / 3.f)); }      \
  Styled& key##_neg_2_3() { return key(gpui::relative(-2.f / 3.f)); } \
  Styled& key##_1_4() { return key(gpui::relative(1.f / 4.f)); }      \
  Styled& key##_neg_1_4() { return key(gpui::relative(-1.f / 4.f)); } \
  Styled& key##_2_4() { return key(gpui::relative(2.f / 4.f)); }      \
  Styled& key##_neg_2_4() { return key(gpui::relative(-2.f / 4.f)); } \
  Styled& key##_3_4() { return key(gpui::relative(3.f / 4.f)); }      \
  Styled& key##_neg_3_4() { return key(gpui::relative(-3.f / 4.f)); } \
  Styled& key##_1_5() { return key(gpui::relative(1.f / 5.f)); }      \
  Styled& key##_neg_1_5() { return key(gpui::relative(-1.f / 5.f)); } \
  Styled& key##_2_5() { return key(gpui::relative(2.f / 5.f)); }      \
  Styled& key##_neg_2_5() { return key(gpui::relative(-2.f / 5.f)); } \
  Styled& key##_3_5() { return key(gpui::relative(3.f / 5.f)); }      \
  Styled& key##_neg_3_5() { return key(gpui::relative(-3.f / 5.f)); } \
  Styled& key##_4_5() { return key(gpui::relative(4.f / 5.f)); }      \
  Styled& key##_neg_4_5() { return key(gpui::relative(-4.f / 5.f)); } \
  Styled& key##_1_6() { return key(gpui::relative(1.f / 6.f)); }      \
  Styled& key##_neg_1_6() { return key(gpui::relative(-1.f / 6.f)); } \
  Styled& key##_5_6() { return key(gpui::relative(5.f / 6.f)); }      \
  Styled& key##_neg_5_6() { return key(gpui::relative(-5.f / 6.f)); } \
  Styled& key##_1_12() { return key(gpui::relative(1.f / 12.f)); }    \
  Styled& key##_neg_1_12() { return key(gpui::relative(-1.f / 12.f)); }
  GPUI_SPACE_PRESETS(size)
  GPUI_SPACE_PRESETS(w)
  GPUI_SPACE_PRESETS(h)
  GPUI_SPACE_PRESETS(min_size)
  GPUI_SPACE_PRESETS(min_w)
  GPUI_SPACE_PRESETS(min_h)
  GPUI_SPACE_PRESETS(max_size)
  GPUI_SPACE_PRESETS(max_w)
  GPUI_SPACE_PRESETS(max_h)
  GPUI_SPACE_PRESETS(m)
  GPUI_SPACE_PRESETS(mt)
  GPUI_SPACE_PRESETS(mr)
  GPUI_SPACE_PRESETS(mb)
  GPUI_SPACE_PRESETS(ml)
  GPUI_SPACE_PRESETS(mx)
  GPUI_SPACE_PRESETS(my)
  GPUI_SPACE_PRESETS(inset)
  GPUI_SPACE_PRESETS(top)
  GPUI_SPACE_PRESETS(right)
  GPUI_SPACE_PRESETS(bottom)
  GPUI_SPACE_PRESETS(left)
  GPUI_SPACE_PRESETS(p)
  GPUI_SPACE_PRESETS(pt)
  GPUI_SPACE_PRESETS(pr)
  GPUI_SPACE_PRESETS(pb)
  GPUI_SPACE_PRESETS(pl)
  GPUI_SPACE_PRESETS(px)
  GPUI_SPACE_PRESETS(py)
  GPUI_SPACE_PRESETS(gap)
  GPUI_SPACE_PRESETS(gap_x)
  GPUI_SPACE_PRESETS(gap_y)
#undef GPUI_SPACE_PRESETS
  Styled& size_auto() {
    size(Length{});
    return *this;
  }
  Styled& w_auto() {
    w(Length{});
    return *this;
  }
  Styled& h_auto() {
    h(Length{});
    return *this;
  }
  Styled& min_size_auto() {
    min_size(Length{});
    return *this;
  }
  Styled& min_w_auto() {
    min_w(Length{});
    return *this;
  }
  Styled& min_h_auto() {
    min_h(Length{});
    return *this;
  }
  Styled& max_size_auto() {
    max_size(Length{});
    return *this;
  }
  Styled& max_w_auto() {
    max_w(Length{});
    return *this;
  }
  Styled& max_h_auto() {
    max_h(Length{});
    return *this;
  }
  Styled& m_auto() {
    m(Length{});
    return *this;
  }
  Styled& mt_auto() {
    mt(Length{});
    return *this;
  }
  Styled& mr_auto() {
    mr(Length{});
    return *this;
  }
  Styled& mb_auto() {
    mb(Length{});
    return *this;
  }
  Styled& ml_auto() {
    ml(Length{});
    return *this;
  }
  Styled& mx_auto() {
    mx(Length{});
    return *this;
  }
  Styled& my_auto() {
    my(Length{});
    return *this;
  }
  Styled& inset_auto() {
    inset(Length{});
    return *this;
  }
  Styled& top_auto() {
    top(Length{});
    return *this;
  }
  Styled& right_auto() {
    right(Length{});
    return *this;
  }
  Styled& bottom_auto() {
    bottom(Length{});
    return *this;
  }
  Styled& left_auto() {
    left(Length{});
    return *this;
  }

#define GPUI_BORDER_PRESETS(key)                   \
  Styled& key##_0() { return key(gpui::px(0)); }   \
  Styled& key##_1() { return key(gpui::px(1)); }   \
  Styled& key##_2() { return key(gpui::px(2)); }   \
  Styled& key##_3() { return key(gpui::px(3)); }   \
  Styled& key##_4() { return key(gpui::px(4)); }   \
  Styled& key##_5() { return key(gpui::px(5)); }   \
  Styled& key##_6() { return key(gpui::px(6)); }   \
  Styled& key##_7() { return key(gpui::px(7)); }   \
  Styled& key##_8() { return key(gpui::px(8)); }   \
  Styled& key##_9() { return key(gpui::px(9)); }   \
  Styled& key##_10() { return key(gpui::px(10)); } \
  Styled& key##_11() { return key(gpui::px(11)); } \
  Styled& key##_12() { return key(gpui::px(12)); } \
  Styled& key##_16() { return key(gpui::px(16)); } \
  Styled& key##_20() { return key(gpui::px(20)); } \
  Styled& key##_24() { return key(gpui::px(24)); } \
  Styled& key##_32() { return key(gpui::px(32)); }
  GPUI_BORDER_PRESETS(border)
  GPUI_BORDER_PRESETS(border_t)
  GPUI_BORDER_PRESETS(border_b)
  GPUI_BORDER_PRESETS(border_l)
  GPUI_BORDER_PRESETS(border_r)
  GPUI_BORDER_PRESETS(border_x)
  GPUI_BORDER_PRESETS(border_y)
#undef GPUI_BORDER_PRESETS

#define GPUI_RADIUS_PRESETS(key)                         \
  Styled& key##_none() { return key(gpui::px(0)); }      \
  Styled& key##_xs() { return key(gpui::rems(0.125f)); } \
  Styled& key##_sm() { return key(gpui::rems(0.25f)); }  \
  Styled& key##_md() { return key(gpui::rems(0.375f)); } \
  Styled& key##_lg() { return key(gpui::rems(0.5f)); }   \
  Styled& key##_xl() { return key(gpui::rems(0.75f)); }  \
  Styled& key##_2xl() { return key(gpui::rems(1.0f)); }  \
  Styled& key##_3xl() { return key(gpui::rems(1.5f)); }  \
  Styled& key##_full() { return key(gpui::px(9999)); }
  GPUI_RADIUS_PRESETS(rounded)
  GPUI_RADIUS_PRESETS(rounded_t)
  GPUI_RADIUS_PRESETS(rounded_r)
  GPUI_RADIUS_PRESETS(rounded_b)
  GPUI_RADIUS_PRESETS(rounded_l)
  GPUI_RADIUS_PRESETS(rounded_tl)
  GPUI_RADIUS_PRESETS(rounded_tr)
  GPUI_RADIUS_PRESETS(rounded_br)
  GPUI_RADIUS_PRESETS(rounded_bl)
#undef GPUI_RADIUS_PRESETS
  Styled& flex_grow(float value) {
    node.style.grow = value;
    return *this;
  }
  Styled& flex_grow_0() {
    flex_grow(0);
    return *this;
  }
  Styled& flex_grow_1() {
    flex_grow(1);
    return *this;
  }
  Styled& flex_shrink(float value) {
    node.style.shrink = value;
    return *this;
  }
  Styled& flex_shrink_0() {
    flex_shrink(0);
    return *this;
  }
  Styled& flex_shrink_1() {
    flex_shrink(1);
    return *this;
  }
  Styled& items_start() {
    node.baseline = false;
    node.align = Align::start;
    return *this;
  }
  Styled& items_end() {
    node.baseline = false;
    node.align = Align::end;
    return *this;
  }
  Styled& items_center() {
    node.baseline = false;
    node.align = Align::center;
    return *this;
  }
  Styled& items_stretch() {
    node.baseline = false;
    node.align = Align::stretch;
    return *this;
  }
  Styled& justify_start() {
    node.justify = Align::start;
    return *this;
  }
  Styled& justify_end() {
    node.justify = Align::end;
    return *this;
  }
  Styled& justify_center() {
    node.justify = Align::center;
    return *this;
  }
  Styled& justify_stretch() {
    node.justify = Align::stretch;
    return *this;
  }
  Styled& justify_between() {
    node.justify = Align::spaceBetween;
    return *this;
  }
  Styled& justify_around() {
    node.justify = Align::spaceAround;
    return *this;
  }
  Styled& justify_evenly() {
    node.justify = Align::spaceEvenly;
    return *this;
  }
  Styled& content_start() {
    node.alignContent = Align::start;
    return *this;
  }
  Styled& content_end() {
    node.alignContent = Align::end;
    return *this;
  }
  Styled& content_center() {
    node.alignContent = Align::center;
    return *this;
  }
  Styled& content_stretch() {
    node.alignContent = Align::stretch;
    return *this;
  }
  Styled& content_between() {
    node.alignContent = Align::spaceBetween;
    return *this;
  }
  Styled& content_around() {
    node.alignContent = Align::spaceAround;
    return *this;
  }
  Styled& content_evenly() {
    node.alignContent = Align::spaceEvenly;
    return *this;
  }
  Styled& self_start() {
    node.selfBaseline = false;
    node.selfAlign = Align::start;
    return *this;
  }
  Styled& self_end() {
    node.selfBaseline = false;
    node.selfAlign = Align::end;
    return *this;
  }
  Styled& self_center() {
    node.selfBaseline = false;
    node.selfAlign = Align::center;
    return *this;
  }
  Styled& self_stretch() {
    node.selfBaseline = false;
    node.selfAlign = Align::stretch;
    return *this;
  }
  Styled& text_xs() {
    text_size(gpui::rems(12.f / 16.f));
    return *this;
  }
  Styled& text_sm() {
    text_size(gpui::rems(14.f / 16.f));
    return *this;
  }
  Styled& text_base() {
    text_size(gpui::rems(16.f / 16.f));
    return *this;
  }
  Styled& text_lg() {
    text_size(gpui::rems(18.f / 16.f));
    return *this;
  }
  Styled& text_xl() {
    text_size(gpui::rems(20.f / 16.f));
    return *this;
  }
  Styled& text_2xl() {
    text_size(gpui::rems(24.f / 16.f));
    return *this;
  }
  Styled& text_3xl() {
    text_size(gpui::rems(30.f / 16.f));
    return *this;
  }
  Styled& cursor_default() {
    cursor(Cursor::arrow);
    return *this;
  }
  Styled& cursor_pointer() {
    cursor(Cursor::hand);
    return *this;
  }
  Styled& cursor_text() {
    cursor(Cursor::text);
    return *this;
  }
  Styled& cursor_move() {
    cursor(Cursor::move);
    return *this;
  }
  Styled& cursor_crosshair() {
    cursor(Cursor::cross);
    return *this;
  }
  Styled& cursor_col_resize() {
    cursor(Cursor::resizeX);
    return *this;
  }
  Styled& cursor_row_resize() {
    cursor(Cursor::resizeY);
    return *this;
  }
  Styled& cursor_e_resize() {
    cursor(Cursor::resizeX);
    return *this;
  }
  Styled& cursor_w_resize() {
    cursor(Cursor::resizeX);
    return *this;
  }
  Styled& cursor_n_resize() {
    cursor(Cursor::resizeY);
    return *this;
  }
  Styled& cursor_s_resize() {
    cursor(Cursor::resizeY);
    return *this;
  }
  Styled& cursor_ew_resize() {
    cursor(Cursor::resizeX);
    return *this;
  }
  Styled& cursor_ns_resize() {
    cursor(Cursor::resizeY);
    return *this;
  }
  Styled& items_baseline() {
    node.baseline = true;
    return *this;
  }
  Styled& self_flex_start() {
    self_start();
    return *this;
  }
  Styled& self_flex_end() {
    self_end();
    return *this;
  }
  Styled& content_normal() {
    content_stretch();
    return *this;
  }
  Styled& visible() {
    element().visible = true;
    return *this;
  }
  Styled& invisible() {
    element().visible = false;
    return *this;
  }
  Styled& border_dashed() {
    element().borderStyle = BorderStyle::dashed;
    return *this;
  }
  Styled& overflow_hidden() {
    node.clipChildren = true;
    return *this;
  }
  Styled& whitespace_normal() {
    element().whiteSpace = WhiteSpace::normal;
    element().wrap = true;
    return *this;
  }
  Styled& whitespace_nowrap() {
    element().whiteSpace = WhiteSpace::nowrap;
    element().wrap = false;
    return *this;
  }
  Styled& text_left() {
    text_align(TextAlign::leading);
    return *this;
  }
  Styled& text_right() {
    text_align(TextAlign::trailing);
    return *this;
  }
  Styled& text_center() {
    text_align(TextAlign::center);
    return *this;
  }
  Styled& text_ellipsis() { return text_overflow(TruncateFrom::end); }
  Styled& truncate() {
    overflow_hidden().whitespace_nowrap().text_ellipsis();
    return *this;
  }
  Styled& underline() {
    element().underline = true;
    return *this;
  }
  Styled& grid_cols_min_content(uint16_t count) {
    node.columnTemplate = GridTemplate{count, GridMinimum::minContent};
    return *this;
  }
  Styled& grid_cols_max_content(uint16_t count) {
    node.columnTemplate = GridTemplate{count, GridMinimum::maxContent};
    return *this;
  }
  Styled& grid_rows_min_content(uint16_t count) {
    node.rowTemplate = GridTemplate{count, GridMinimum::minContent};
    return *this;
  }
  Styled& grid_rows_max_content(uint16_t count) {
    node.rowTemplate = GridTemplate{count, GridMinimum::maxContent};
    return *this;
  }
};
}  // namespace gpui
