#include "graphics_support.h"
#include "../../cache_probe.h"
#include <d2d1.h>
#include "text_runs.h"
#include <icu.h>
#include <bit>
#include <unordered_map>
namespace gpui {
namespace win_graphics {
// Keep the older Windows profile usable when the system ICU export is absent.
struct Breaks {
  Breaks() = default;
  Breaks(const Breaks&) = delete;
  Breaks& operator=(const Breaks&) = delete;
  Breaks(Breaks&&) = delete;
  Breaks& operator=(Breaks&&) = delete;
  HMODULE lib = LoadLibraryExW(L"icu.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  template <class F>
  F resolve(const char* name) const {
    return lib ? std::bit_cast<F>(GetProcAddress(lib, name)) : nullptr;
  }
  decltype(&ubrk_open) open = resolve<decltype(open)>("ubrk_open");
  decltype(&ubrk_close) close = resolve<decltype(close)>("ubrk_close");
  decltype(&ubrk_next) next = resolve<decltype(next)>("ubrk_next");
  ~Breaks() {
    if (lib)
      FreeLibrary(lib);
  }
};
std::vector<bool> graphemes(std::wstring_view input) {
  static const Breaks api;
  if (input.empty() || !api.open || !api.close || !api.next)
    return {};
  if (input.size() > INT32_MAX)
    throw std::length_error("ICU text too long");
  // Only CR LF joins ASCII characters, so most labels need no iterator.
  if (std::ranges::all_of(input, [](wchar_t c) {
        return c < 0x80 && c != L'\r';
      }))
    return std::vector<bool>(input.size() + 1, true);
  // ICU retains the UTF-16 input until the break iterator closes.
  const std::vector<UChar> units(input.begin(), input.end());
  std::vector<bool> result(input.size() + 1);
  UErrorCode error = U_ZERO_ERROR;
  std::unique_ptr<UBreakIterator, decltype(api.close)> it(
      api.open(UBRK_CHARACTER, "und", units.data(), int32_t(input.size()), &error), api.close);
  if (U_FAILURE(error) || !it)
    throw std::runtime_error("ICU character boundaries");
  result.front() = true;
  for (auto boundary = api.next(it.get()); boundary != UBRK_DONE; boundary = api.next(it.get()))
    result.at(boundary) = true;
  return result;
}
// UTF-8 length of whole UTF-16 characters.
size_t utf8_size(std::wstring_view text) {
  size_t result = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    const unsigned unit = text[i];
    if (unit < 0x80)
      result += 1;
    else if (unit < 0x800)
      result += 2;
    else if (unit < 0xd800 || unit > 0xdfff)
      result += 3;
    else if (unit < 0xdc00 && i + 1 < text.size() && text[i + 1] >= 0xdc00 && text[i + 1] <= 0xdfff) {
      result += 4;
      ++i;
    } else
      throw std::runtime_error("invalid UTF-16 cluster");
  }
  return result;
}
struct DirectLayout final : TextLayout {
  std::string original;
  std::string_view original_text() const override { return original; }
  ComPtr<IDWriteFactory4> origins;
  std::optional<WindowsFont> owner;
  ComPtr<IDWriteTextLayout> layout;
  std::vector<size_t> bytes{0};
  std::vector<UINT32> units{0};
  DirectLayout(IDWriteFactory& factory,
               IDWriteTextFormat* font,
               const std::string& value,
               float width,
               bool wrap,
               float size,
               bool rtl,
               std::span<const TextRun> styles = {}) {
    original = value;
    factory.QueryInterface(IID_PPV_ARGS(&origins));
    if (!(size > 0) || !std::isfinite(size))
      throw std::invalid_argument("invalid font size");
    if (!std::isfinite(width) || width <= 0)
      throw std::invalid_argument("invalid text width");
    auto text = wide(value);
    check(factory.CreateTextLayout(text.data(), UINT32(text.size()), font, width, unboundedTextHeight, &layout));
    check(layout->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP));
    if (!text.empty() && font->GetFontSize() != size)
      check(layout->SetFontSize(size, {0, UINT32(text.size())}));
    if (rtl)
      check(layout->SetReadingDirection(DWRITE_READING_DIRECTION_RIGHT_TO_LEFT));
    apply_runs(factory, layout.Get(), value, styles);
    std::vector<DWRITE_CLUSTER_METRICS> clusters(text.size() + 1);
    UINT32 count = 0;
    check(layout->GetClusterMetrics(clusters.data(), UINT32(clusters.size()), &count));
    bytes.reserve(size_t(count) + 1);
    units.reserve(size_t(count) + 1);
    for (UINT32 i = 0; i < count; ++i) {
      auto len = clusters[i].length;
      if (!len)
        continue;
      if (units.back() > text.size() || len > text.size() - units.back())
        throw std::runtime_error("invalid cluster extent");
      bytes.push_back(bytes.back() + utf8_size(std::wstring_view(text).substr(units.back(), len)));
      units.push_back(units.back() + len);
    }
    auto breaks =
        value.size() == text.size() && value.find("\r\n") == value.npos ? std::vector<bool>{} : graphemes(text);
    if (!breaks.empty()) {
      size_t keep = 1;
      for (size_t i = 1; i < units.size(); ++i)
        if (breaks.at(units[i])) {
          bytes[keep] = bytes[i];
          units[keep++] = units[i];
        }
      units.resize(keep);
      bytes.resize(keep);
    }
    if (bytes.back() != value.size())
      throw std::runtime_error("incomplete cluster map");
  }
  size_t byte_at(UINT32 unit) const {
    auto it = std::upper_bound(units.begin(), units.end(), unit);
    return bytes.at(size_t(it - units.begin() - 1));
  }
  std::vector<VisualRow> lines() const override {
    UINT32 count = 0;
    auto hr = layout->GetLineMetrics(nullptr, 0, &count);
    if (hr != E_NOT_SUFFICIENT_BUFFER)
      check(hr);
    if (!count)
      return {};
    std::vector<DWRITE_LINE_METRICS> native(count);
    check(layout->GetLineMetrics(native.data(), count, &count));
    std::vector<VisualRow> result;
    float top = 0;
    UINT32 p = 0;
    for (auto& line : native) {
      auto next = p + line.length;
      result.push_back(
          {byte_at(p), byte_at(next - line.newlineLength), byte_at(next), top, line.height, line.baseline});
      p = next;
      top += line.height;
    }
    return result;
  }
  std::vector<ShapedRun> runs() const override {
    // IDWriteTextLayout calls this sink synchronously during Draw.
    struct Collector final : IDWriteTextRenderer {
      std::vector<ShapedRun> result;
      HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) noexcept override {
        if (!out)
          return E_POINTER;
        *out = nullptr;
        if (id != __uuidof(IUnknown) && id != __uuidof(IDWritePixelSnapping) && id != __uuidof(IDWriteTextRenderer))
          return E_NOINTERFACE;
        *out = static_cast<IDWriteTextRenderer*>(this);
        AddRef();
        return S_OK;
      }
      ULONG STDMETHODCALLTYPE AddRef() noexcept override { return 2; }
      ULONG STDMETHODCALLTYPE Release() noexcept override { return 1; }
      HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* disabled) noexcept override {
        *disabled = TRUE;
        return S_OK;
      }
      HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* m) noexcept override {
        *m = {1, 0, 0, 1, 0, 0};
        return S_OK;
      }
      HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* scale) noexcept override {
        *scale = 1;
        return S_OK;
      }
      HRESULT STDMETHODCALLTYPE
      DrawUnderline(void*, FLOAT, FLOAT, const DWRITE_UNDERLINE*, IUnknown*) noexcept override {
        return S_OK;
      }
      HRESULT STDMETHODCALLTYPE
      DrawStrikethrough(void*, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH*, IUnknown*) noexcept override {
        return S_OK;
      }
      HRESULT STDMETHODCALLTYPE
      DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL, IUnknown*) noexcept override {
        return S_OK;
      }
      HRESULT STDMETHODCALLTYPE DrawGlyphRun(void* context,
                                             FLOAT x,
                                             FLOAT y,
                                             DWRITE_MEASURING_MODE,
                                             const DWRITE_GLYPH_RUN* run,
                                             const DWRITE_GLYPH_RUN_DESCRIPTION* d,
                                             IUnknown*) noexcept override try {
        auto& source = **static_cast<const DirectLayout* const*>(context);
        ShapedRun row{run->fontEmSize, bool(run->bidiLevel & 1), {}};
        ComPtr<IDWriteFontFace3> face;
        ComPtr<IDWriteLocalizedStrings> names;
        if (SUCCEEDED(run->fontFace->QueryInterface(IID_PPV_ARGS(&face))) && SUCCEEDED(face->GetFamilyNames(&names))) {
          UINT32 length = 0, index = 0;
          BOOL found = FALSE;
          check(names->FindLocaleName(L"en-us", &index, &found));
          if (!found)
            index = 0;
          check(names->GetStringLength(index, &length));
          std::wstring name(length + 1, 0);
          check(names->GetString(index, name.data(), length + 1));
          auto n = WideCharToMultiByte(CP_UTF8, 0, name.data(), int(length), nullptr, 0, nullptr, nullptr);
          row.family.resize(n);
          WideCharToMultiByte(CP_UTF8, 0, name.data(), int(length), row.family.data(), n, nullptr, nullptr);
        }
        std::vector<D2D1_POINT_2F> positions(run->glyphCount);
        bool computed = source.origins && SUCCEEDED(source.origins->ComputeGlyphOrigins(run, {x, y}, positions.data()));
        float sign = row.rtl ? -1.f : 1.f;
        std::vector<UINT32> clusters(run->glyphCount, UINT32(-1));
        if (d && d->clusterMap)
          for (UINT32 i = 0; i < d->stringLength; i++) {
            auto index = std::span(d->clusterMap, d->stringLength)[i];
            if (index < clusters.size())
              clusters[index] = std::min(clusters[index], i + d->textPosition);
          }
        UINT32 unit = d ? d->textPosition : 0;
        for (UINT32 i = 0; i < run->glyphCount; i++) {
          if (clusters[i] != UINT32(-1))
            unit = clusters[i];
          auto shift = run->glyphOffsets ? std::span(run->glyphOffsets, run->glyphCount)[i] : DWRITE_GLYPH_OFFSET{};
          float advance = std::span(run->glyphAdvances, run->glyphCount)[i];
          row.glyphs.push_back({std::span(run->glyphIndices, run->glyphCount)[i],
                                source.byte_at(unit),
                                computed ? positions[i].x : x + sign * shift.advanceOffset - (row.rtl ? advance : 0.f),
                                computed ? positions[i].y : y - shift.ascenderOffset,
                                advance});
          x += sign * advance;
        }
        result.push_back(std::move(row));
        return S_OK;
      } catch (...) {
        return E_OUTOFMEMORY;
      }
    } sink;
    auto source = this;
    check(layout->Draw(&source, &sink, 0, 0));
    return std::move(sink.result);
  }
  UINT32 position(size_t offset) const {
    auto it = std::lower_bound(bytes.begin(), bytes.end(), offset);
    if (it == bytes.end() || *it != offset)
      throw std::out_of_range("not a cluster boundary");
    return units[it - bytes.begin()];
  }
  Rect bounds() const override {
    DWRITE_TEXT_METRICS metrics{};
    check(layout->GetMetrics(&metrics));
    return {metrics.left, metrics.top, metrics.widthIncludingTrailingWhitespace, metrics.height};
  }
  const std::vector<size_t>& stops() const override { return bytes; }
  float baseline() const override {
    UINT32 count = 0;
    DWRITE_LINE_METRICS first{};
    auto status = layout->GetLineMetrics(&first, 1, &count);
    if (status == E_NOT_SUFFICIENT_BUFFER) {
      std::vector<DWRITE_LINE_METRICS> lines(count);
      check(layout->GetLineMetrics(lines.data(), count, &count));
      return lines.front().baseline;
    }
    check(status);
    return first.baseline;
  }
  Rect caret(size_t offset) const override {
    Rect r{};
    DWRITE_HIT_TEST_METRICS m{};
    check(layout->HitTestTextPosition(position(offset), FALSE, &r.x, &r.y, &m));
    r.h = m.height;
    return r;
  }
  size_t hit(float x, float y) const override {
    BOOL trailing{}, inside{};
    DWRITE_HIT_TEST_METRICS m{};
    check(layout->HitTestPoint(x, y, &trailing, &inside, &m));
    auto it = std::lower_bound(units.begin(), units.end(), m.textPosition + (trailing ? m.length : 0));
    if (!trailing && it != units.end() && *it != m.textPosition && it != units.begin())
      --it;
    return it == units.end() ? bytes.back() : bytes[it - units.begin()];
  }
  std::vector<Rect> selection(size_t first, size_t last) const override {
    UINT32 start = position(first), end = position(last);
    if (end < start)
      throw std::invalid_argument("reversed selection");
    if (start == end)
      return {};
    UINT32 count = 0;
    auto hr = layout->HitTestTextRange(start, end - start, 0, 0, nullptr, 0, &count);
    if (hr != E_NOT_SUFFICIENT_BUFFER)
      check(hr);
    std::vector<DWRITE_HIT_TEST_METRICS> ranges(count);
    check(layout->HitTestTextRange(start, end - start, 0, 0, ranges.data(), count, &count));
    std::vector<Rect> result;
    for (auto& m : ranges)
      result.push_back({m.left, m.top, m.width, m.height});
    return result;
  }
};
// A layout shared by equal requests. DirectWrite layouts compute lazily and are
// not thread safe, so every call that reaches one holds its lock.
class SharedLayout final : public TextLayout {
 public:
  struct Entry {
    std::mutex mutex;
    DirectLayout layout;
    template <class... Args>
    explicit Entry(Args&&... args) : layout(std::forward<Args>(args)...) {}
  };

 private:
  std::shared_ptr<Entry> entry;
  // Defined before its callers, which need the deduced return type.
  template <class F>
  auto locked(F fn) const {
    std::lock_guard guard(entry->mutex);
    return fn(std::as_const(entry->layout));
  }

 public:
  explicit SharedLayout(std::shared_ptr<Entry> source) : entry(std::move(source)) {}
  std::string_view original_text() const override { return entry->layout.original; }
  const std::vector<size_t>& stops() const override { return entry->layout.bytes; }
  std::vector<VisualRow> lines() const override {
    return locked([](auto& l) {
      return l.lines();
    });
  }
  std::vector<ShapedRun> runs() const override {
    return locked([](auto& l) {
      return l.runs();
    });
  }
  Rect bounds() const override {
    return locked([](auto& l) {
      return l.bounds();
    });
  }
  float baseline() const override {
    return locked([](auto& l) {
      return l.baseline();
    });
  }
  Rect caret(size_t offset) const override {
    return locked([&](auto& l) {
      return l.caret(offset);
    });
  }
  size_t hit(float x, float y) const override {
    return locked([&](auto& l) {
      return l.hit(x, y);
    });
  }
  std::vector<Rect> selection(size_t first, size_t last) const override {
    return locked([&](auto& l) {
      return l.selection(first, last);
    });
  }
};
struct DirectText final : TextSystem {
  std::optional<WindowsFont> face;
  ComPtr<IDWriteFactory> factory;
  ComPtr<IDWriteTextFormat> font;
  std::unique_ptr<TextLayout> shape_styled(const ShapingRequest& request) override {
    const auto& [text, width, wrap, size, rtl, styles] = request;
    if (styles.empty())
      return shape(text, width, wrap, size, rtl);
    auto result = std::make_unique<DirectLayout>(*factory.Get(), font.Get(), text, width, wrap, size, rtl, styles);
    result->owner = face;
    return result;
  }
  bool uniform_ascii_rows() const noexcept override { return !face; }
  DirectText() {
    factory = writeFactory();
    font = defaultFormat(*factory.Get());
  }
  std::unique_ptr<TextLayout> shape(const std::string& text, float width, bool wrap, float size, bool rtl) override {
    const Request request{text, width, size, wrap, rtl};
    // A cheap index predicts the entry. Always compare the complete request.
    const auto slot = (text.size() ^ (text.empty() ? 0u : static_cast<unsigned char>(text.front()))) % hot.size();
    {
      std::lock_guard guard(mutex);
      const auto last = hot[slot];
      const bool predicted = last && last->first == request;
      if (auto* p = diagnostics::cacheProbe)
        p->predictor.lookup(predicted);
      if (predicted) {
        observe(true);
        return std::make_unique<SharedLayout>(last->second);
      }
      if (auto hit = recent.find(request); hit != recent.end()) {
        hot[slot] = &*hit;
        observe(true);
        return std::make_unique<SharedLayout>(hit->second);
      }
      if (auto hit = older.find(request); hit != older.end()) {
        auto entry = hit->second;
        // A full generation can still serve hits without retaining more data.
        if (fits(text.size())) {
          recent.insert(older.extract(hit));
          recentBytes += text.size();
        }
        observe(true);
        return std::make_unique<SharedLayout>(std::move(entry));
      }
      observe(false);
    }
    auto entry = std::make_shared<SharedLayout::Entry>(*factory.Get(), font.Get(), text, width, wrap, size, rtl);
    entry->layout.owner = face;
    if (text.size() <= retainedText) {
      // The key views the text owned by the entry.
      const Request key{entry->layout.original, width, size, wrap, rtl};
      Generation expired;  // Destroyed after the lock is released.
      std::lock_guard guard(mutex);
      // Another thread may have populated either generation while we shaped.
      if (recent.contains(key) || older.contains(key))
        return std::make_unique<SharedLayout>(std::move(entry));
      if (!fits(text.size())) {
        hot.fill(nullptr);
        expired = std::exchange(older, std::exchange(recent, {}));
        recentBytes = 0;
      }
      if (auto inserted = recent.emplace(key, entry); inserted.second) {
        hot[slot] = &*inserted.first;
        recentBytes += text.size();
        snapshot();
      }
    }
    return std::make_unique<SharedLayout>(std::move(entry));
  }

 private:
  // Two generations bound the cache and keep what recent frames requested.
  static constexpr size_t generationEntries = 2048;
  static constexpr size_t generationBytes = 512 * 1024;
  static constexpr size_t retainedText = 16 * 1024;
  struct Request {
    std::string_view text;
    float width, size;
    bool wrap, rtl;
    bool operator==(const Request&) const = default;
  };
  struct Hash {
    size_t operator()(const Request& r) const {
      auto value = std::hash<std::string_view>{}(r.text);
      for (auto part : {std::hash<float>{}(r.width), std::hash<float>{}(r.size), size_t(r.wrap) * 2 + size_t(r.rtl)})
        value = (value ^ part) * 1099511628211u;
      return value;
    }
  };
  using Generation = std::unordered_map<Request, std::shared_ptr<SharedLayout::Entry>, Hash>;
  std::mutex mutex;
  Generation recent, older;
  // References survive rehash. Clear before rotating generations under mutex.
  std::array<const Generation::value_type*, 16> hot{};
  // Sample under the same lock as the lookup, without repeating the search.
  void snapshot() const {
    if (auto* p = diagnostics::cacheProbe) {
      p->direct.retained(recent.size() + older.size());
      p->predictor.retained(std::count_if(hot.begin(),
                                          hot.end(),
                                          [](auto ptr) {
                                            return ptr != nullptr;
                                          }),
                            sizeof(hot));
    }
  }
  void observe(bool hit) const {
    if (auto* p = diagnostics::cacheProbe) {
      p->direct.lookup(hit);
      snapshot();
    }
  }
  size_t recentBytes = 0;
  bool fits(size_t bytes) const { return recent.size() < generationEntries && recentBytes + bytes <= generationBytes; }
};

}  // namespace win_graphics
using namespace win_graphics;
std::unique_ptr<TextSystem> windows_text() {
  return std::make_unique<DirectText>();
}
std::unique_ptr<TextSystem> windows_text(const WindowsFont& face) {
  auto result = std::make_unique<DirectText>();
  result->face = face;
  auto info = face.info();
  result->font.Reset();
  check(result->factory->CreateTextFormat(wide(info.family).c_str(),
                                          static_cast<IDWriteFontCollection*>(face.native_collection()),
                                          DWRITE_FONT_WEIGHT(info.weight),
                                          info.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
                                          DWRITE_FONT_STRETCH_NORMAL,
                                          uiDefaults::fontSize,
                                          L"en-US",
                                          &result->font));
  return result;
}
}  // namespace gpui
