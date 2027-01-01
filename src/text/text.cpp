#include <gpui/text.h>

#include <cmath>
namespace gpui {
namespace textLimits {
inline constexpr auto undoDepth = 100;
inline constexpr auto maxIndent = 4096;
inline constexpr auto spaceProbeWidth = 4096;
inline constexpr auto unwrappedWidth = 1e6f;
}  // namespace textLimits
namespace {
void validate_utf8(std::string_view text) {
  for (size_t i = 0; i < text.size();) {
    const auto lead = static_cast<unsigned char>(text[i++]);
    if (lead < 128)
      continue;
    const auto count = lead < 224 ? 1u : lead < 240 ? 2u : 3u;
    if (lead < 194 || lead > 244 || count > text.size() - i)
      throw std::invalid_argument("invalid UTF-8");
    for (unsigned j = 0; j < count; ++j) {
      auto b = static_cast<unsigned char>(text[i++]);
      if ((b & 192) != 128 || (!j && ((lead == 224 && b < 160) || (lead == 237 && b >= 160) ||
                                      (lead == 240 && b < 144) || (lead == 244 && b >= 144))))
        throw std::invalid_argument("invalid UTF-8");
    }
  }
}
}  // namespace
void ShapingRequest::validate() const {
  if (!(width > 0 && size > 0 && std::isfinite(width) && std::isfinite(size)))
    throw std::invalid_argument("invalid shaping dimensions");
  validate_utf8(text);
  auto boundary = [&](size_t i) {
    return i == text.size() || (static_cast<unsigned char>(text[i]) & 192) != 128;
  };
  size_t previous = 0;
  for (const auto& run : runs) {
    if (run.first < previous || run.first >= run.last || run.last > text.size() || !boundary(run.first) ||
        !boundary(run.last) || !(run.size >= 0 && std::isfinite(run.size)) || run.weight > 999)
      throw std::invalid_argument("invalid styled range");
    if (auto box = run.object; box && (!(box->width >= 0 && box->height >= box->baseline && box->baseline >= 0) ||
                                       !std::isfinite(box->width + box->height)))
      throw std::invalid_argument("invalid inline metrics");
    previous = run.last;
  }
}
TextClient::TextClient(TextSystem& engine, float w, std::string text) : system(engine), width(w) {
  reset(std::move(text));
}
static auto prepare_state(TextSystem& system, float width, auto& next) {
  auto shape = system.checked_shape(next.text, width, true);
  // Insertion can join clusters on either side of the former caret.
  for (auto p : {&next.selected.first, &next.selected.last})
    *p = shape->ceiling_stop(*p, next.text.size());
  return shape;
}
void TextClient::apply(State next) {
  layout = prepare_state(system, width, next);
  current = std::move(next);
}
void TextClient::reset(std::string value) {
  validate_utf8(value);
  apply({std::move(value), {}});
  original.reset();
  marked.reset();
  protectedEnds.reset();
  undoStack.clear();
  redoStack.clear();
  end_edit_group();
}
void TextClient::select(TextRange range) {
  if (marked)
    throw std::logic_error("finish composition before changing selection");
  if (range.first > range.last || layout->ceiling_stop(range.first, text().size()) != range.first ||
      layout->ceiling_stop(range.last, text().size()) != range.last)
    throw std::out_of_range("invalid selection");
  current.selected = range;
  current.reversed = false;
  end_edit_group();
}
void TextClient::editable(std::optional<TextRange> range) {
  if (marked)
    throw std::logic_error("composition in progress");
  if (range) {
    if (range->first > range->last || layout->ceiling_stop(range->first, text().size()) != range->first ||
        layout->ceiling_stop(range->last, text().size()) != range->last)
      throw std::out_of_range("editable boundaries");
    protectedEnds = {{range->first, text().size() - range->last}};
  } else
    protectedEnds.reset();
  end_edit_group();
  undoStack.clear();
  redoStack.clear();
}
Id InlineActions::hit(const TextLayout& layout, float x, float y) const {
  for (auto i = spans.rbegin(); i != spans.rend(); ++i)
    for (auto r : layout.selection(i->first.first, i->first.second))
      if (r.contains(x, y))
        return i->second;
  return 0;
}
Rect caret_at(const TextLayout& layout, size_t offset, WrapAffinity affinity, float indent) {
  auto result = layout.caret(offset);
  auto lines = layout.lines();
  for (size_t i = 1; i < lines.size(); ++i) {
    auto& prev = lines[i - 1];
    auto& line = lines[i];
    if (line.first == offset && prev.last == offset && affinity == WrapAffinity::preceding) {
      auto cells = layout.selection(prev.first, offset);
      if (!cells.empty()) {
        auto end = cells.back();
        result.x = end.x + end.w;
        result.y = prev.top;
        result.h = prev.height;
        if (i > 1)
          result.x += indent;
      }
      return result;
    }
    if (result.y >= line.top && result.y < line.top + line.height) {
      result.x += indent;
      break;
    }
  }
  return result;
}
// A grouped edit joins the latest step. Cover both ranges, including any
// untouched text between them.
TextClient::Extension TextClient::extend_step(TextRange range, size_t inserted) const {
  const auto& step = undoStack.back();
  const auto end = step.first + step.length;
  const auto first = std::min(step.first, range.first), last = std::max(end, range.last);
  Extension result{first, last - first - (range.last - range.first) + inserted, {}};
  if (first < step.first || last > end) {
    auto& joined = result.text.emplace();
    joined.reserve(step.first - first + step.text.size() + last - end);
    joined.append(current.text, first, step.first - first).append(step.text).append(current.text, end, last - end);
  }
  return result;
}
// A composition only ever replaces its marked range, so the text on either
// side still matches the original.
TextClient::Edit TextClient::composition_step() const {
  const auto tail = current.text.size() - marked->last;
  return {marked->first,
          marked->last - marked->first,
          original->text.substr(marked->first, original->text.size() - tail - marked->first),
          original->selected,
          original->reversed};
}
// The caller has reserved space for the step.
void TextClient::record(Edit step) noexcept {
  if (undoStack.size() == textLimits::undoDepth)
    undoStack.erase(undoStack.begin());
  undoStack.push_back(std::move(step));
}
void TextClient::replace(std::string text,
                         bool composing,
                         std::optional<TextRange> selection,
                         std::optional<TextRange> target) {
  auto range = target.value_or(marked.value_or(current.selected));
  auto allowed = editable_range();
  if (!acceptsText || range.first > range.last || range.first < allowed.first || range.last > allowed.last)
    throw std::out_of_range("protected text");
  if (marked && target && range != *marked)
    throw std::logic_error("finish current composition");
  if (target && !marked &&
      (layout->ceiling_stop(range.first, current.text.size()) != range.first ||
       layout->ceiling_stop(range.last, current.text.size()) != range.last))
    throw std::out_of_range("invalid edit boundaries");
  validate_utf8(text);
  auto retained = current.text.size() - (range.last - range.first);
  if (text.size() > current.text.max_size() - retained)
    throw std::length_error("text size");
  auto length = retained + text.size();
  auto end = range.first + text.size();
  bool merge = grouping && grouped && !composing && !original && !target;
  bool incremental = !composing && !original && !selection && range.first == range.last && !text.empty() &&
                     text.find_first_of("\r\n") == text.npos && current.text.size() >= 4096;
  // All fallible work precedes publication.
  Extension extension;
  Edit step;
  if (merge)
    extension = extend_step(range, text.size());
  else if (!composing) {
    undoStack.reserve(undoStack.size() + 1);
    step = original ? composition_step()
                    : Edit{range.first,
                           0,
                           current.text.substr(range.first, range.last - range.first),
                           current.selected,
                           current.reversed};
    step.length = text.size();
  }
  auto publish_step = [&]() noexcept {
    if (merge) {
      auto& latest = undoStack.back();
      latest.first = extension.first;
      latest.length = extension.length;
      if (extension.text)
        latest.text = std::move(*extension.text);
    } else
      record(std::move(step));
    grouped = grouping;
    redoStack.clear();
    original.reset();
    marked.reset();
  };
  // The incremental operation is restricted to the unique active layout and a
  // pre-reserved string.
  if (incremental) {
    current.text.reserve(length);
    if (auto edit = system.prepare_insert(*layout, range.first, text)) {
      if (edit->caret < end || edit->caret > length)
        throw std::logic_error("invalid insertion caret");
      current.text.insert(range.first, text);
      current.selected = {edit->caret, edit->caret};
      current.reversed = false;
      edit->publish();
      publish_step();
      return;
    }
  }
  State next{{}, selection.value_or(TextRange{end, end})};
  next.text.reserve(length);
  next.text.append(current.text, 0, range.first).append(text).append(current.text, range.last);
  layout = prepare_state(system, width, next);
  if (composing) {
    if (!original)
      original = std::move(current);
    marked = range;
    marked->last = end;
    end_edit_group();
  } else
    publish_step();
  current = std::move(next);
}
void TextClient::cancel() {
  if (original)
    apply(*original);
  original.reset();
  marked.reset();
}
// Applies the latest step of one stack and records its inverse on the other.
bool TextClient::replay(std::vector<Edit>& from, std::vector<Edit>& to) {
  if (from.empty())
    return false;
  const auto& step = from.back();
  const auto end = step.first + step.length;
  State next{{}, step.selected, step.reversed};
  next.text.reserve(current.text.size() - step.length + step.text.size());
  next.text.append(current.text, 0, step.first).append(step.text).append(current.text, end);
  to.push_back(
      {step.first, step.text.size(), current.text.substr(step.first, step.length), current.selected, current.reversed});
  try {
    apply(std::move(next));
  } catch (...) {
    to.pop_back();
    throw;
  }
  from.pop_back();
  end_edit_group();
  return true;
}
bool TextClient::redo() {
  if (!acceptsText || original)
    return false;
  return replay(redoStack, undoStack);
}
bool TextClient::undo() {
  if (!acceptsText)
    return false;
  if (original) {
    cancel();
    return true;
  }
  return replay(undoStack, redoStack);
}
void TextClient::backspace() {
  if (marked) {
    cancel();
    return;
  }
  auto r = current.selected;
  if (r.first == r.last) {
    r.first = layout->adjacent_stop(r.first, false);
    if (r.first == r.last)
      return;
  }
  replace("", false, {}, r);
}
namespace {
size_t convert_offset(std::string_view s, size_t position, bool toUnits) {
  size_t i = 0, u = 0;
  while ((toUnits ? i : u) < position && i < s.size()) {
    auto b = static_cast<unsigned char>(s[i]);
    size_t count = b < 128 ? 1 : b < 224 ? 2 : b < 240 ? 3 : 4;
    i += count;
    u += count == 4 ? 2 : 1;
  }
  if ((toUnits ? i : u) != position || i > s.size())
    throw std::out_of_range("invalid text boundary");
  return toUnits ? u : i;
}
}  // namespace
TextRange TextClient::to_utf16(TextRange r) const {
  if (r.first > r.last)
    throw std::out_of_range("range");
  return {convert_offset(text(), r.first, true), convert_offset(text(), r.last, true)};
}
TextRange TextClient::from_utf16(TextRange r) const {
  if (r.first > r.last)
    throw std::out_of_range("range");
  return {convert_offset(text(), r.first, false), convert_offset(text(), r.last, false)};
}
size_t TextClient::length_utf16() const {
  return convert_offset(text(), text().size(), true);
}
std::string TextClient::text_utf16(TextRange units) const {
  auto r = from_utf16(units);
  return text().substr(r.first, r.last - r.first);
}
void TextClient::replace_utf16(TextRange units, std::string input, bool composing) {
  replace(std::move(input), composing, {}, from_utf16(units));
  end_edit_group();
}
void TextClient::unmark() {
  if (!marked)
    return;
  undoStack.reserve(undoStack.size() + 1);
  record(composition_step());
  redoStack.clear();
  end_edit_group();
  original.reset();
  marked.reset();
}
Rect TextClient::range_bounds(TextRange r) const {
  auto parts = selection_bounds(r);
  if (parts.empty())
    return layout->caret(r.first);
  Rect box = parts.front();
  for (auto p : parts) {
    float right = std::max(box.x + box.w, p.x + p.w), bottom = std::max(box.y + box.h, p.y + p.h);
    box.x = std::min(box.x, p.x);
    box.y = std::min(box.y, p.y);
    box.w = right - box.x;
    box.h = bottom - box.y;
  }
  return box;
}
std::vector<TextRun> combine_highlights(std::string_view text, std::span<const Highlight> layers) {
  std::vector<size_t> edges;
  for (auto& h : layers) {
    if (h.range.first > h.range.last || h.range.last > text.size())
      throw std::out_of_range("highlight");
    for (auto p : {h.range.first, h.range.last}) {
      if (p < text.size() && (text[p] & 0xc0) == 0x80)
        throw std::invalid_argument("split UTF-8");
      edges.push_back(p);
    }
  }
  std::sort(edges.begin(), edges.end());
  std::vector<TextRun> out;
  for (size_t i = 1; i < edges.size(); i++) {
    if (edges[i] == edges[i - 1])
      continue;
    TextRun run{edges[i - 1], edges[i], 0};
    bool active = false;
    for (auto& h : layers)
      if (h.range.first <= run.first && h.range.last >= run.last) {
        active = true;
        if (h.bold)
          run.bold = *h.bold;
        if (h.italic)
          run.italic = *h.italic;
        if (h.size)
          run.size = *h.size;
        if (h.strike)
          run.strike = *h.strike;
        if (h.underline)
          run.underline = *h.underline;
      }
    if (active)
      out.push_back(std::move(run));
  }
  return out;
}
std::string truncate_text(TextSystem& system, const std::string& value, float width, TruncateFrom from, float size) {
  auto shape = system.checked_shape(value, width, false, size);
  if (shape->bounds().w <= width)
    return value;
  std::string ellipsis = "…";
  if (system.checked_shape(ellipsis, width, false, size)->bounds().w > width)
    return {};
  auto& stops = shape->stops();
  size_t lo = 0, hi = stops.size();
  auto candidate = [&](size_t n) {
    if (from == TruncateFrom::middle)
      return value.substr(0, stops[(n + 1) / 2]) + ellipsis + value.substr(stops[stops.size() - 1 - n / 2]);
    return from == TruncateFrom::end ? value.substr(0, stops[n]) + ellipsis
                                     : ellipsis + value.substr(stops[stops.size() - 1 - n]);
  };
  while (lo + 1 < hi) {
    auto mid = lo + (hi - lo) / 2;
    if (system.checked_shape(candidate(mid), width, false, size)->bounds().w <= width)
      lo = mid;
    else
      hi = mid;
  }
  return candidate(lo);
}
std::string clamp_text(TextSystem& system, const std::string& text, float width, size_t rows, float size) {
  if (!rows)
    return {};
  auto layout = system.checked_shape(text, width, true, size);
  auto lines = layout->lines();
  if (lines.size() <= rows)
    return text;
  auto& stops = layout->stops();
  auto line = lines[rows - 1];
  auto limit = std::upper_bound(stops.begin(), stops.end(), line.last);
  while (limit != stops.begin()) {
    auto end = *--limit;
    if (end < line.first)
      break;
    auto result = text.substr(0, end) + "…";
    auto shaped = system.checked_shape(result, width, true, size);
    // DirectWrite includes trailing whitespace on earlier rows in bounds().
    // Only the last visible row needs space for the ellipsis.
    if (shaped->lines().size() <= rows &&
        system.checked_shape(result.substr(line.first), width, false, size)->bounds().w <= width)
      return result;
  }
  return text.substr(0, line.first);
}
}  // namespace gpui
namespace gpui {
std::vector<WrappedLine> wrap_paragraph(
    TextSystem& fonts, std::string_view text, float width, IndentAdjustment mode, unsigned extra, float size) {
  if (!(width > 0) || !std::isfinite(width) || extra > textLimits::maxIndent)
    throw std::invalid_argument("wrap parameters");
  std::vector<WrappedLine> result;
  float top = 0;
  auto space = fonts.checked_shape("  x", textLimits::spaceProbeWidth, false, size)->caret(2).x / 2;
  for (size_t start = 0;;) {
    auto end = text.find_first_of("\r\n", start);
    if (end == text.npos)
      end = text.size();
    size_t blanks = start;
    while (blanks < end && (text[blanks] == ' ' || text[blanks] == '\t'))
      ++blanks;
    float indent = 0;
    if (mode != IndentAdjustment::none) {
      if (blanks != start)
        indent = fonts
                     .checked_shape(
                         std::string(text.substr(start, blanks - start)) + "x", textLimits::unwrappedWidth, false, size)
                     ->caret(blanks - start)
                     .x;
      if (mode == IndentAdjustment::extra)
        indent += space * static_cast<float>(extra);
      indent = std::clamp(indent, 0.f, std::max(0.f, width - space));
    }
    auto cursor = start;
    for (;;) {
      float offset = cursor == start ? 0 : indent;
      auto layout = fonts.checked_shape(std::string(text.substr(cursor, end - cursor)), width - offset, true, size);
      auto lines = layout->lines();
      if (lines.empty()) {
        result.push_back({cursor, end, offset, top, size});
        top += size;
        break;
      }
      for (auto line : lines) {
        if (line.next == 0 && cursor < end)
          throw std::runtime_error("line wrap stalled");
        result.push_back({cursor + line.first, cursor + line.last, offset, top, line.height});
        top += line.height;
        if (cursor == start && indent > 0)
          break;
      }
      cursor = cursor == start && indent > 0 ? cursor + lines.front().next : end;
      if (cursor >= end)
        break;
    }
    if (end == text.size())
      break;
    start = end + 1;
    if (text[end] == '\r' && start < text.size() && text[start] == '\n')
      ++start;
  }
  return result;
}
}  // namespace gpui

namespace gpui {
void TextClient::replace_and_mark(std::optional<TextRange> units, std::string input, TextRange relative) {
  if (relative.first > relative.last)
    throw std::out_of_range("marked selection");
  auto target = units.value_or(marked_utf16().value_or(selected_utf16()));
  auto base = from_utf16(target).first;
  auto first = convert_offset(input, relative.first, false);
  auto last = convert_offset(input, relative.last, false);
  bool composing = !input.empty();
  replace(std::move(input), composing, TextRange{base + first, base + last}, from_utf16(target));
  end_edit_group();
}
void TextClient::delete_forward() {
  if (marked) {
    cancel();
    return;
  }
  auto r = current.selected;
  if (r.first == r.last) {
    r.last = layout->adjacent_stop(r.first, true);
    if (r.first == r.last)
      return;
  }
  replace("", false, {}, r);
}
void TextClient::move_caret(bool right, bool extend) {
  if (marked)
    unmark();
  auto r = current.selected;
  if (extend) {
    select_with_anchor(selection_anchor(), layout->adjacent_stop(selection_head(), right));
    return;
  }
  auto pos = right ? r.last : r.first;
  if (r.first == r.last)
    pos = layout->adjacent_stop(pos, right);
  select({pos, pos});
}
}  // namespace gpui
