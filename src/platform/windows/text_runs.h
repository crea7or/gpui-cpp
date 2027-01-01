#pragma once
#include <d2d1.h>
namespace gpui::win_graphics {
// The caller paints the child after the native glyphs. DirectWrite owns its
// placement, bidi ordering, line breaking, hit testing and ascent.
class InlineBox final : public IDWriteInlineObject {
  std::atomic<ULONG> refs{1};
  InlineMetrics box;

 public:
  explicit InlineBox(InlineMetrics metrics) : box(metrics) {
    if (!(box.width >= 0 && box.height >= box.baseline && box.baseline >= 0) || !std::isfinite(box.width + box.height))
      throw std::invalid_argument("inline metrics");
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) noexcept override {
    if (!out)
      return E_POINTER;
    *out = nullptr;
    if (id != __uuidof(IUnknown) && id != __uuidof(IDWriteInlineObject))
      return E_NOINTERFACE;
    *out = static_cast<IDWriteInlineObject*>(this);
    AddRef();
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() noexcept override { return ++refs; }
  ULONG STDMETHODCALLTYPE Release() noexcept override {
    auto n = --refs;
    if (!n)
      delete this;
    return n;
  }
  HRESULT STDMETHODCALLTYPE Draw(void*, IDWriteTextRenderer*, FLOAT, FLOAT, BOOL, BOOL, IUnknown*) noexcept override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMetrics(DWRITE_INLINE_OBJECT_METRICS* metrics) noexcept override {
    *metrics = {box.width, box.height, box.baseline, FALSE};
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetOverhangMetrics(DWRITE_OVERHANG_METRICS* m) noexcept override {
    *m = {};
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetBreakConditions(DWRITE_BREAK_CONDITION* before,
                                               DWRITE_BREAK_CONDITION* after) noexcept override {
    *before = *after = DWRITE_BREAK_CONDITION_CAN_BREAK;
    return S_OK;
  }
};

inline void apply_runs(IDWriteFactory& factory,
                       IDWriteTextLayout* layout,
                       const std::string& value,
                       std::span<const TextRun> runs,
                       ID2D1RenderTarget* canvas = nullptr) {
  if (runs.empty())
    return;
  // A monotonic walk translates every boundary once, without substring allocations.
  ShapingRequest{value, 1, true, 1, false, runs}.validate();
  size_t byte = 0;
  UINT32 units = 0;
  auto position = [&](size_t target) {
    while (byte < target) {
      const auto b = static_cast<unsigned char>(value[byte++]);
      if (b < 128 || b >= 192)
        units += b >= 240 ? 2 : 1;
    }
    return units;
  };
  for (const auto& run : runs) {
    auto start = position(run.first);
    DWRITE_TEXT_RANGE part{start, position(run.last) - start};
    if (canvas) {
      if (run.color) {
        ComPtr<ID2D1SolidColorBrush> brush;
        check(canvas->CreateSolidColorBrush(D2D1::ColorF(*run.color), &brush));
        check(layout->SetDrawingEffect(brush.Get(), part));
      }
      continue;
    }
    if (run.size > 0)
      check(layout->SetFontSize(run.size, part));
    if (run.bold)
      check(layout->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, part));
    if (run.weight > hostMetrics::maxFontWeight)
      throw std::invalid_argument("font weight");
    if (run.weight)
      check(layout->SetFontWeight(DWRITE_FONT_WEIGHT(run.weight), part));
    if (!run.features.empty()) {
      ComPtr<IDWriteTypography> typography;
      check(factory.CreateTypography(&typography));
      for (auto& feature : run.features) {
        auto code = static_cast<DWRITE_FONT_FEATURE_TAG>(feature.code());
        check(typography->AddFontFeature({code, feature.value}));
      }
      check(layout->SetTypography(typography.Get(), part));
    }
    if (run.italic)
      check(layout->SetFontStyle(DWRITE_FONT_STYLE_ITALIC, part));
    if (run.strike)
      check(layout->SetStrikethrough(TRUE, part));
    if (run.underline)
      check(layout->SetUnderline(TRUE, part));
    if (!run.family.empty())
      check(layout->SetFontFamilyName(display(run.family).c_str(), part));
    if (run.face) {
      if (auto collection = run.face->native_collection())
        check(layout->SetFontCollection(static_cast<IDWriteFontCollection*>(collection), part));
      check(layout->SetFontFamilyName(display(run.face->family()).c_str(), part));
    }
    if (run.object) {
      ComPtr<InlineBox> box;
      box.Attach(new InlineBox(*run.object));
      check(layout->SetInlineObject(box.Get(), part));
    }
  }
}
}  // namespace gpui::win_graphics
