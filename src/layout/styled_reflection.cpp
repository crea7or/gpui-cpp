#include <gpui/styled_reflection.h>

namespace gpui::styled_reflection {
std::span<const Method> methods() {
  static constexpr Method presets[] = {
#define GPUI_REFLECT_SPACE(key)                                                                                        \
  {#key "_0", &Styled::key##_0}, {#key "_neg_0", &Styled::key##_neg_0}, {#key "_0p5", &Styled::key##_0p5},             \
      {#key "_neg_0p5", &Styled::key##_neg_0p5}, {#key "_1", &Styled::key##_1}, {#key "_neg_1", &Styled::key##_neg_1}, \
      {#key "_1p5", &Styled::key##_1p5}, {#key "_neg_1p5", &Styled::key##_neg_1p5}, {#key "_2", &Styled::key##_2},     \
      {#key "_neg_2", &Styled::key##_neg_2}, {#key "_2p5", &Styled::key##_2p5},                                        \
      {#key "_neg_2p5", &Styled::key##_neg_2p5}, {#key "_3", &Styled::key##_3}, {#key "_neg_3", &Styled::key##_neg_3}, \
      {#key "_3p5", &Styled::key##_3p5}, {#key "_neg_3p5", &Styled::key##_neg_3p5}, {#key "_4", &Styled::key##_4},     \
      {#key "_neg_4", &Styled::key##_neg_4}, {#key "_5", &Styled::key##_5}, {#key "_neg_5", &Styled::key##_neg_5},     \
      {#key "_6", &Styled::key##_6}, {#key "_neg_6", &Styled::key##_neg_6}, {#key "_7", &Styled::key##_7},             \
      {#key "_neg_7", &Styled::key##_neg_7}, {#key "_8", &Styled::key##_8}, {#key "_neg_8", &Styled::key##_neg_8},     \
      {#key "_9", &Styled::key##_9}, {#key "_neg_9", &Styled::key##_neg_9}, {#key "_10", &Styled::key##_10},           \
      {#key "_neg_10", &Styled::key##_neg_10}, {#key "_11", &Styled::key##_11},                                        \
      {#key "_neg_11", &Styled::key##_neg_11}, {#key "_12", &Styled::key##_12},                                        \
      {#key "_neg_12", &Styled::key##_neg_12}, {#key "_16", &Styled::key##_16},                                        \
      {#key "_neg_16", &Styled::key##_neg_16}, {#key "_20", &Styled::key##_20},                                        \
      {#key "_neg_20", &Styled::key##_neg_20}, {#key "_24", &Styled::key##_24},                                        \
      {#key "_neg_24", &Styled::key##_neg_24}, {#key "_32", &Styled::key##_32},                                        \
      {#key "_neg_32", &Styled::key##_neg_32}, {#key "_40", &Styled::key##_40},                                        \
      {#key "_neg_40", &Styled::key##_neg_40}, {#key "_48", &Styled::key##_48},                                        \
      {#key "_neg_48", &Styled::key##_neg_48}, {#key "_56", &Styled::key##_56},                                        \
      {#key "_neg_56", &Styled::key##_neg_56}, {#key "_64", &Styled::key##_64},                                        \
      {#key "_neg_64", &Styled::key##_neg_64}, {#key "_72", &Styled::key##_72},                                        \
      {#key "_neg_72", &Styled::key##_neg_72}, {#key "_80", &Styled::key##_80},                                        \
      {#key "_neg_80", &Styled::key##_neg_80}, {#key "_96", &Styled::key##_96},                                        \
      {#key "_neg_96", &Styled::key##_neg_96}, {#key "_112", &Styled::key##_112},                                      \
      {#key "_neg_112", &Styled::key##_neg_112}, {#key "_128", &Styled::key##_128},                                    \
      {#key "_neg_128", &Styled::key##_neg_128}, {#key "_px", &Styled::key##_px},                                      \
      {#key "_neg_px", &Styled::key##_neg_px}, {#key "_full", &Styled::key##_full},                                    \
      {#key "_neg_full", &Styled::key##_neg_full}, {#key "_1_2", &Styled::key##_1_2},                                  \
      {#key "_neg_1_2", &Styled::key##_neg_1_2}, {#key "_1_3", &Styled::key##_1_3},                                    \
      {#key "_neg_1_3", &Styled::key##_neg_1_3}, {#key "_2_3", &Styled::key##_2_3},                                    \
      {#key "_neg_2_3", &Styled::key##_neg_2_3}, {#key "_1_4", &Styled::key##_1_4},                                    \
      {#key "_neg_1_4", &Styled::key##_neg_1_4}, {#key "_2_4", &Styled::key##_2_4},                                    \
      {#key "_neg_2_4", &Styled::key##_neg_2_4}, {#key "_3_4", &Styled::key##_3_4},                                    \
      {#key "_neg_3_4", &Styled::key##_neg_3_4}, {#key "_1_5", &Styled::key##_1_5},                                    \
      {#key "_neg_1_5", &Styled::key##_neg_1_5}, {#key "_2_5", &Styled::key##_2_5},                                    \
      {#key "_neg_2_5", &Styled::key##_neg_2_5}, {#key "_3_5", &Styled::key##_3_5},                                    \
      {#key "_neg_3_5", &Styled::key##_neg_3_5}, {#key "_4_5", &Styled::key##_4_5},                                    \
      {#key "_neg_4_5", &Styled::key##_neg_4_5}, {#key "_1_6", &Styled::key##_1_6},                                    \
      {#key "_neg_1_6", &Styled::key##_neg_1_6}, {#key "_5_6", &Styled::key##_5_6},                                    \
      {#key "_neg_5_6", &Styled::key##_neg_5_6}, {#key "_1_12", &Styled::key##_1_12},                                  \
      {#key "_neg_1_12", &Styled::key##_neg_1_12},
      GPUI_REFLECT_SPACE(size) GPUI_REFLECT_SPACE(w) GPUI_REFLECT_SPACE(h) GPUI_REFLECT_SPACE(min_size)
          GPUI_REFLECT_SPACE(min_w) GPUI_REFLECT_SPACE(min_h) GPUI_REFLECT_SPACE(max_size) GPUI_REFLECT_SPACE(
              max_w) GPUI_REFLECT_SPACE(max_h) GPUI_REFLECT_SPACE(m) GPUI_REFLECT_SPACE(mt) GPUI_REFLECT_SPACE(mr)
              GPUI_REFLECT_SPACE(mb) GPUI_REFLECT_SPACE(ml) GPUI_REFLECT_SPACE(mx) GPUI_REFLECT_SPACE(my)
                  GPUI_REFLECT_SPACE(inset) GPUI_REFLECT_SPACE(top) GPUI_REFLECT_SPACE(right) GPUI_REFLECT_SPACE(bottom)
                      GPUI_REFLECT_SPACE(left) GPUI_REFLECT_SPACE(p) GPUI_REFLECT_SPACE(pt) GPUI_REFLECT_SPACE(pr)
                          GPUI_REFLECT_SPACE(pb) GPUI_REFLECT_SPACE(pl) GPUI_REFLECT_SPACE(px) GPUI_REFLECT_SPACE(
                              py) GPUI_REFLECT_SPACE(gap) GPUI_REFLECT_SPACE(gap_x) GPUI_REFLECT_SPACE(gap_y)
#undef GPUI_REFLECT_SPACE
#define GPUI_REFLECT_BORDER(key)                                                                         \
  {#key "_0", &Styled::key##_0}, {#key "_1", &Styled::key##_1}, {#key "_2", &Styled::key##_2},           \
      {#key "_3", &Styled::key##_3}, {#key "_4", &Styled::key##_4}, {#key "_5", &Styled::key##_5},       \
      {#key "_6", &Styled::key##_6}, {#key "_7", &Styled::key##_7}, {#key "_8", &Styled::key##_8},       \
      {#key "_9", &Styled::key##_9}, {#key "_10", &Styled::key##_10}, {#key "_11", &Styled::key##_11},   \
      {#key "_12", &Styled::key##_12}, {#key "_16", &Styled::key##_16}, {#key "_20", &Styled::key##_20}, \
      {#key "_24", &Styled::key##_24}, {#key "_32", &Styled::key##_32},
                              GPUI_REFLECT_BORDER(border) GPUI_REFLECT_BORDER(border_t) GPUI_REFLECT_BORDER(border_b)
                                  GPUI_REFLECT_BORDER(border_l) GPUI_REFLECT_BORDER(border_r)
                                      GPUI_REFLECT_BORDER(border_x) GPUI_REFLECT_BORDER(border_y)
#undef GPUI_REFLECT_BORDER
#define GPUI_REFLECT_RADIUS(key)                                                                         \
  {#key "_none", &Styled::key##_none}, {#key "_xs", &Styled::key##_xs}, {#key "_sm", &Styled::key##_sm}, \
      {#key "_md", &Styled::key##_md}, {#key "_lg", &Styled::key##_lg}, {#key "_xl", &Styled::key##_xl}, \
      {#key "_2xl", &Styled::key##_2xl}, {#key "_3xl", &Styled::key##_3xl}, {#key "_full", &Styled::key##_full},
                                          GPUI_REFLECT_RADIUS(rounded) GPUI_REFLECT_RADIUS(rounded_t)
                                              GPUI_REFLECT_RADIUS(rounded_r) GPUI_REFLECT_RADIUS(rounded_b)
                                                  GPUI_REFLECT_RADIUS(rounded_l) GPUI_REFLECT_RADIUS(rounded_tl)
                                                      GPUI_REFLECT_RADIUS(rounded_tr) GPUI_REFLECT_RADIUS(rounded_br)
                                                          GPUI_REFLECT_RADIUS(rounded_bl)
#undef GPUI_REFLECT_RADIUS
                                                              {"absolute", &Styled::absolute},
      {"relative", &Styled::relative},
      {"block", &Styled::block},
      {"flex", &Styled::flex},
      {"grid", &Styled::grid},
      {"debug", &Styled::debug},
      {"debug_below", &Styled::debug_below},
      {"self_baseline", &Styled::self_baseline},
      {"hidden", &Styled::hidden},
      {"flex_1", &Styled::flex_1},
      {"flex_auto", &Styled::flex_auto},
      {"flex_initial", &Styled::flex_initial},
      {"flex_none", &Styled::flex_none},
      {"flex_row", &Styled::flex_row},
      {"flex_row_reverse", &Styled::flex_row_reverse},
      {"flex_col", &Styled::flex_col},
      {"flex_col_reverse", &Styled::flex_col_reverse},
      {"flex_wrap", &Styled::flex_wrap},
      {"flex_wrap_reverse", &Styled::flex_wrap_reverse},
      {"flex_nowrap", &Styled::flex_nowrap},
      {"col_end_auto", &Styled::col_end_auto},
      {"row_end_auto", &Styled::row_end_auto},
      {"col_span_full", &Styled::col_span_full},
      {"row_span_full", &Styled::row_span_full},
      {"col_start_auto", &Styled::col_start_auto},
      {"row_start_auto", &Styled::row_start_auto},
      {"cursor_not_allowed", &Styled::cursor_not_allowed},
      {"cursor_no_drop", &Styled::cursor_no_drop},
      {"cursor_nesw_resize", &Styled::cursor_nesw_resize},
      {"cursor_nwse_resize", &Styled::cursor_nwse_resize},
      {"cursor_grab", &Styled::cursor_grab},
      {"cursor_grabbing", &Styled::cursor_grabbing},
      {"cursor_copy", &Styled::cursor_copy},
      {"cursor_alias", &Styled::cursor_alias},
      {"cursor_context_menu", &Styled::cursor_context_menu},
      {"cursor_vertical_text", &Styled::cursor_vertical_text},
      {"italic", &Styled::italic},
      {"not_italic", &Styled::not_italic},
      {"line_through", &Styled::line_through},
      {"overflow_x_hidden", &Styled::overflow_x_hidden},
      {"overflow_y_hidden", &Styled::overflow_y_hidden},
      {"text_ellipsis_start", &Styled::text_ellipsis_start},
      {"text_ellipsis_middle", &Styled::text_ellipsis_middle},
      {"text_decoration_none", &Styled::text_decoration_none},
      {"text_decoration_solid", &Styled::text_decoration_solid},
      {"text_decoration_wavy", &Styled::text_decoration_wavy},
      {"text_decoration_0", &Styled::text_decoration_0},
      {"text_decoration_1", &Styled::text_decoration_1},
      {"text_decoration_2", &Styled::text_decoration_2},
      {"text_decoration_4", &Styled::text_decoration_4},
      {"text_decoration_8", &Styled::text_decoration_8},
      {"shadow_none", &Styled::shadow_none},
      {"shadow_2xs", &Styled::shadow_2xs},
      {"shadow_xs", &Styled::shadow_xs},
      {"shadow_sm", &Styled::shadow_sm},
      {"shadow_md", &Styled::shadow_md},
      {"shadow_lg", &Styled::shadow_lg},
      {"shadow_xl", &Styled::shadow_xl},
      {"shadow_2xl", &Styled::shadow_2xl},
      {"aspect_square", &Styled::aspect_square},
      {"size_auto", &Styled::size_auto},
      {"w_auto", &Styled::w_auto},
      {"h_auto", &Styled::h_auto},
      {"min_size_auto", &Styled::min_size_auto},
      {"min_w_auto", &Styled::min_w_auto},
      {"min_h_auto", &Styled::min_h_auto},
      {"max_size_auto", &Styled::max_size_auto},
      {"max_w_auto", &Styled::max_w_auto},
      {"max_h_auto", &Styled::max_h_auto},
      {"m_auto", &Styled::m_auto},
      {"mt_auto", &Styled::mt_auto},
      {"mr_auto", &Styled::mr_auto},
      {"mb_auto", &Styled::mb_auto},
      {"ml_auto", &Styled::ml_auto},
      {"mx_auto", &Styled::mx_auto},
      {"my_auto", &Styled::my_auto},
      {"inset_auto", &Styled::inset_auto},
      {"top_auto", &Styled::top_auto},
      {"right_auto", &Styled::right_auto},
      {"bottom_auto", &Styled::bottom_auto},
      {"left_auto", &Styled::left_auto},
      {"flex_grow_0", &Styled::flex_grow_0},
      {"flex_grow_1", &Styled::flex_grow_1},
      {"flex_shrink_0", &Styled::flex_shrink_0},
      {"flex_shrink_1", &Styled::flex_shrink_1},
      {"items_start", &Styled::items_start},
      {"items_end", &Styled::items_end},
      {"items_center", &Styled::items_center},
      {"items_stretch", &Styled::items_stretch},
      {"justify_start", &Styled::justify_start},
      {"justify_end", &Styled::justify_end},
      {"justify_center", &Styled::justify_center},
      {"justify_stretch", &Styled::justify_stretch},
      {"justify_between", &Styled::justify_between},
      {"justify_around", &Styled::justify_around},
      {"justify_evenly", &Styled::justify_evenly},
      {"content_start", &Styled::content_start},
      {"content_end", &Styled::content_end},
      {"content_center", &Styled::content_center},
      {"content_stretch", &Styled::content_stretch},
      {"content_between", &Styled::content_between},
      {"content_around", &Styled::content_around},
      {"content_evenly", &Styled::content_evenly},
      {"self_start", &Styled::self_start},
      {"self_end", &Styled::self_end},
      {"self_center", &Styled::self_center},
      {"self_stretch", &Styled::self_stretch},
      {"text_xs", &Styled::text_xs},
      {"text_sm", &Styled::text_sm},
      {"text_base", &Styled::text_base},
      {"text_lg", &Styled::text_lg},
      {"text_xl", &Styled::text_xl},
      {"text_2xl", &Styled::text_2xl},
      {"text_3xl", &Styled::text_3xl},
      {"cursor_default", &Styled::cursor_default},
      {"cursor_pointer", &Styled::cursor_pointer},
      {"cursor_text", &Styled::cursor_text},
      {"cursor_move", &Styled::cursor_move},
      {"cursor_crosshair", &Styled::cursor_crosshair},
      {"cursor_col_resize", &Styled::cursor_col_resize},
      {"cursor_row_resize", &Styled::cursor_row_resize},
      {"cursor_e_resize", &Styled::cursor_e_resize},
      {"cursor_w_resize", &Styled::cursor_w_resize},
      {"cursor_n_resize", &Styled::cursor_n_resize},
      {"cursor_s_resize", &Styled::cursor_s_resize},
      {"cursor_ew_resize", &Styled::cursor_ew_resize},
      {"cursor_ns_resize", &Styled::cursor_ns_resize},
      {"items_baseline", &Styled::items_baseline},
      {"self_flex_start", &Styled::self_flex_start},
      {"self_flex_end", &Styled::self_flex_end},
      {"content_normal", &Styled::content_normal},
      {"visible", &Styled::visible},
      {"invisible", &Styled::invisible},
      {"border_dashed", &Styled::border_dashed},
      {"overflow_hidden", &Styled::overflow_hidden},
      {"whitespace_normal", &Styled::whitespace_normal},
      {"whitespace_nowrap", &Styled::whitespace_nowrap},
      {"text_left", &Styled::text_left},
      {"text_right", &Styled::text_right},
      {"text_center", &Styled::text_center},
      {"text_ellipsis", &Styled::text_ellipsis},
      {"truncate", &Styled::truncate},
      {"underline", &Styled::underline},
  };
  return presets;
}
}  // namespace gpui::styled_reflection
