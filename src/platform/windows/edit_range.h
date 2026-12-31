#pragma once
#include <wrl/client.h>
namespace gpui::uia {
// Ranges share the tree lock. Endpoints index grapheme stops, not UTF-16
// units. Reject stale revisions even if a later edit restores identical text.
class EditRange final : public ITextRangeProvider {
  std::atomic<ULONG> refs{1};
  Microsoft::WRL::ComPtr<Provider> owner;
  unsigned revision;
  int first, last;
  const Node* current() const {
    auto n = owner->current();
    return n && n->edit && n->revision == revision ? n : nullptr;
  }
  EditRange* peer(ITextRangeProvider* p) const {
    auto r = dynamic_cast<EditRange*>(p);
    if (!r || r->owner->tree != owner->tree || r->owner->generation != owner->generation || r->revision != revision)
      return nullptr;
    return r;
  }
  int endpoint(TextPatternRangeEndpoint end) const { return end == TextPatternRangeEndpoint_Start ? first : last; }
  void set(TextPatternRangeEndpoint end, int value) {
    if (end == TextPatternRangeEndpoint_Start) {
      first = value;
      last = std::max(first, last);
    } else {
      last = value;
      first = std::min(first, last);
    }
  }
  HRESULT copy(int a, int b, ITextRangeProvider** out) const {
    *out = try_make_owned<EditRange>(owner.Get(), revision, a, b).Detach();
    return *out ? S_OK : E_OUTOFMEMORY;
  }

 public:
  EditRange(Provider* p, unsigned version, int a, int b) : owner(p), revision(version), first(a), last(b) {}
  ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
  ULONG STDMETHODCALLTYPE Release() override {
    auto n = --refs;
    if (!n)
      delete this;
    return n;
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
    if (!out)
      return E_POINTER;
    *out = nullptr;
    if (iid != IID_IUnknown && iid != __uuidof(ITextRangeProvider))
      return E_NOINTERFACE;
    *out = static_cast<ITextRangeProvider*>(this);
    AddRef();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Clone(ITextRangeProvider** out) override {
    std::lock_guard guard(owner->tree->lock);
    *out = nullptr;
    return current() ? copy(first, last, out) : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
  }
  HRESULT STDMETHODCALLTYPE Compare(ITextRangeProvider* p, BOOL* out) override {
    std::lock_guard guard(owner->tree->lock);
    if (!current())
      return UIA_E_ELEMENTNOTAVAILABLE;
    auto r = peer(p);
    *out = r && first == r->first && last == r->last;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CompareEndpoints(TextPatternRangeEndpoint e,
                                             ITextRangeProvider* p,
                                             TextPatternRangeEndpoint other,
                                             int* out) override {
    std::lock_guard guard(owner->tree->lock);
    if (!current())
      return UIA_E_ELEMENTNOTAVAILABLE;
    auto r = peer(p);
    if (!r)
      return E_INVALIDARG;
    *out = endpoint(e) - r->endpoint(other);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ExpandToEnclosingUnit(TextUnit unit) override {
    std::lock_guard guard(owner->tree->lock);
    auto n = current();
    if (!n)
      return UIA_E_ELEMENTNOTAVAILABLE;
    int length = int(n->edit->stops.size()) - 1;
    if (unit == TextUnit_Character && length) {
      first = std::min(first, length - 1);
      last = first + 1;
    } else if (unit == TextUnit_Line && !n->edit->y.empty()) {
      auto& y = n->edit->y;
      while (first > 0 && y[first - 1] == y[first])
        --first;
      last = first;
      while (last < length && y[last] == y[first])
        ++last;
    } else {
      first = 0;
      last = length;
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE FindAttribute(TEXTATTRIBUTEID, VARIANT, BOOL, ITextRangeProvider** out) override {
    *out = nullptr;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE FindText(BSTR text, BOOL backward, BOOL insensitive, ITextRangeProvider** out) override {
    std::lock_guard guard(owner->tree->lock);
    *out = nullptr;
    auto n = current();
    if (!n)
      return UIA_E_ELEMENTNOTAVAILABLE;
    int size = int(SysStringLen(text));
    if (size <= 0)
      return E_INVALIDARG;
    auto& stops = n->edit->stops;
    for (int i = 0; i < last - first; ++i) {
      int a = backward ? last - i - 1 : first + i;
      if (size > stops[last] - stops[a])
        continue;
      auto b = std::lower_bound(stops.begin() + a, stops.end(), stops[a] + size);
      if (b != stops.end() && *b == stops[a] + size &&
          CompareStringOrdinal(std::wstring_view(n->value).substr(stops[a]).data(), size, text, size, insensitive) ==
              CSTR_EQUAL)
        return copy(a, int(b - stops.begin()), out);
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAttributeValue(TEXTATTRIBUTEID attr, VARIANT* out) override {
    VariantInit(out);
    if (attr == UIA_IsReadOnlyAttributeId) {
      out->vt = VT_BOOL;
      out->boolVal = VARIANT_FALSE;
      return S_OK;
    }
    out->vt = VT_UNKNOWN;
    return UiaGetReservedNotSupportedValue(&out->punkVal);
  }
  HRESULT STDMETHODCALLTYPE GetBoundingRectangles(SAFEARRAY** out) override {
    std::lock_guard guard(owner->tree->lock);
    *out = nullptr;
    auto n = current();
    if (!n)
      return UIA_E_ELEMENTNOTAVAILABLE;
    if (owner->tree->offscreen) {
      *out = SafeArrayCreateVector(VT_R8, 0, 0);
      return *out ? S_OK : E_OUTOFMEMORY;
    }
    auto& x = n->edit->x;
    auto b = n->bounds;
    auto& y = n->edit->y;
    if (!y.empty()) {
      std::vector<double> values;
      try {
        for (int start = first; start < last;) {
          int end = start + 1;
          while (end <= last && y[end] == y[start])
            ++end;
          auto [lo, hi] = std::minmax_element(x.begin() + start, x.begin() + end);
          double left = std::max(*lo, b.left), right = std::min(*hi, b.left + b.width);
          double top = std::max(y[start], b.top), bottom = std::min(y[start] + n->edit->lineHeight, b.top + b.height);
          if (top < bottom && left < right)
            values.insert(values.end(), {left, top, right - left, bottom - top});
          start = end;
        }
      } catch (...) {
        return E_OUTOFMEMORY;
      }
      auto array = SafeArrayCreateVector(VT_R8, 0, ULONG(values.size()));
      if (!array)
        return E_OUTOFMEMORY;
      for (LONG i = 0; i < LONG(values.size()); i++)
        if (FAILED(SafeArrayPutElement(array, &i, &values.at(i)))) {
          SafeArrayDestroy(array);
          return E_FAIL;
        }
      *out = array;
      return S_OK;
    }
    auto [lo, hi] = std::minmax_element(x.begin() + first, x.begin() + last + 1);
    double left = std::max(*lo, b.left), right = std::min(*hi, b.left + b.width);
    auto array = SafeArrayCreateVector(VT_R8, 0, right > left ? 4 : 0);
    if (!array)
      return E_OUTOFMEMORY;
    if (right > left) {
      std::array<double, 4> values = {left, b.top, right - left, b.height};
      for (LONG i = 0; i < 4; ++i)
        if (FAILED(SafeArrayPutElement(array, &i, &values.at(i)))) {
          SafeArrayDestroy(array);
          return E_FAIL;
        }
    }
    *out = array;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetEnclosingElement(IRawElementProviderSimple** out) override {
    std::lock_guard guard(owner->tree->lock);
    *out = nullptr;
    if (!current())
      return UIA_E_ELEMENTNOTAVAILABLE;
    *out = owner.Get();
    owner->AddRef();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetText(int maxLength, BSTR* out) override {
    std::lock_guard guard(owner->tree->lock);
    *out = nullptr;
    auto n = current();
    if (!n)
      return UIA_E_ELEMENTNOTAVAILABLE;
    if (maxLength < -1)
      return E_INVALIDARG;
    auto& s = n->edit->stops;
    int end = last;
    if (maxLength >= 0 && maxLength < s[last] - s[first])
      end = int(std::upper_bound(s.begin() + first, s.begin() + last, s[first] + maxLength) - s.begin()) - 1;
    *out = SysAllocStringLen(std::wstring_view(n->value).substr(s[first]).data(), UINT(s[end] - s[first]));
    return *out ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE Move(TextUnit unit, int count, int* moved) override {
    std::lock_guard guard(owner->tree->lock);
    auto n = current();
    if (!n)
      return UIA_E_ELEMENTNOTAVAILABLE;
    *moved = 0;
    if (!count)
      return S_OK;
    int length = int(n->edit->stops.size()) - 1;
    if (unit != TextUnit_Character) {
      if (first != last) {
        first = 0;
        last = length;
      } else {
        int next = count > 0 ? length : 0;
        *moved = (next > first) - (next < first);
        first = last = next;
      }
      return S_OK;
    }
    int width = first != last;
    *moved = std::clamp(count, -first, length - width - first);
    first += *moved;
    last = first + width;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE MoveEndpointByUnit(TextPatternRangeEndpoint e,
                                               TextUnit unit,
                                               int count,
                                               int* moved) override {
    std::lock_guard guard(owner->tree->lock);
    auto n = current();
    if (!n)
      return UIA_E_ELEMENTNOTAVAILABLE;
    int at = endpoint(e), length = int(n->edit->stops.size()) - 1;
    int next = at + std::clamp(count, -at, length - at);
    if (unit != TextUnit_Character && count)
      next = count > 0 ? length : 0;
    *moved = unit == TextUnit_Character ? next - at : (next > at) - (next < at);
    set(e, next);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE MoveEndpointByRange(TextPatternRangeEndpoint e,
                                                ITextRangeProvider* p,
                                                TextPatternRangeEndpoint other) override {
    std::lock_guard guard(owner->tree->lock);
    if (!current())
      return UIA_E_ELEMENTNOTAVAILABLE;
    auto r = peer(p);
    if (!r)
      return E_INVALIDARG;
    set(e, r->endpoint(other));
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Select() override {
    try {
      auto& tree = *owner->tree;
      std::lock_guard guard(tree.lock);
      auto n = current();
      if (!n)
        return UIA_E_ELEMENTNOTAVAILABLE;
      auto& s = n->edit->stops;
      tree.actions.push_back({n->id, n->generation, false, {}, {}, revision, std::pair{s[first], s[last]}});
      if (PostMessageW(tree.hwnd, dispatch, 0, 0))
        return S_OK;
      tree.actions.pop_back();
      return E_FAIL;
    } catch (...) {
      return E_OUTOFMEMORY;
    }
  }
  HRESULT STDMETHODCALLTYPE AddToSelection() override { return UIA_E_INVALIDOPERATION; }
  HRESULT STDMETHODCALLTYPE RemoveFromSelection() override { return UIA_E_INVALIDOPERATION; }
  HRESULT STDMETHODCALLTYPE ScrollIntoView(BOOL) override { return UIA_E_NOTSUPPORTED; }
  HRESULT STDMETHODCALLTYPE GetChildren(SAFEARRAY** out) override {
    *out = SafeArrayCreateVector(VT_UNKNOWN, 0, 0);
    return *out ? S_OK : E_OUTOFMEMORY;
  }
};
inline HRESULT oneRange(Microsoft::WRL::ComPtr<EditRange> range, SAFEARRAY** out) {
  *out = nullptr;
  if (!range)
    return E_OUTOFMEMORY;
  auto array = SafeArrayCreateVector(VT_UNKNOWN, 0, 1);
  LONG index = 0;
  auto result =
      array ? SafeArrayPutElement(array, &index, static_cast<ITextRangeProvider*>(range.Get())) : E_OUTOFMEMORY;
  if (FAILED(result)) {
    if (array)
      SafeArrayDestroy(array);
    return result;
  }
  *out = array;
  return S_OK;
}
inline HRESULT Provider::GetSelection(SAFEARRAY** out) {
  if (!out)
    return E_POINTER;
  std::lock_guard guard(tree->lock);
  auto n = current();
  if (n && (n->role == Role::list || n->role == Role::tree || n->role == Role::table)) {
    auto selected = std::find_if(tree->nodes.begin(), tree->nodes.end(), [&](auto& item) {
      return item.parent == id && item.selected.value_or(false);
    });
    bool found = selected != tree->nodes.end();
    *out = SafeArrayCreateVector(VT_UNKNOWN, 0, found ? 1 : 0);
    if (!*out)
      return E_OUTOFMEMORY;
    if (found) {
      auto p = try_make_owned<Provider>(tree, selected->id, selected->generation);
      LONG index = 0;
      auto hr = p ? SafeArrayPutElement(*out, &index, static_cast<IRawElementProviderSimple*>(p.Get())) : E_OUTOFMEMORY;
      if (FAILED(hr)) {
        SafeArrayDestroy(*out);
        *out = nullptr;
        return hr;
      }
    }
    return S_OK;
  }
  if (!n || !n->edit)
    return UIA_E_ELEMENTNOTAVAILABLE;
  return oneRange(try_make_owned<EditRange>(this, n->revision, n->edit->first, n->edit->last), out);
}
inline HRESULT Provider::GetVisibleRanges(SAFEARRAY** out) {
  std::lock_guard guard(tree->lock);
  auto n = current();
  if (!n || !n->edit)
    return UIA_E_ELEMENTNOTAVAILABLE;
  if (tree->offscreen) {
    *out = SafeArrayCreateVector(VT_UNKNOWN, 0, 0);
    return *out ? S_OK : E_OUTOFMEMORY;
  }
  auto& x = n->edit->x;
  auto b = n->bounds;
  int a = int(x.size()), z = 0;
  for (int i = 1; i < int(x.size()); ++i)
    if ((n->edit->y.empty() ||
         (n->edit->y[i - 1] < b.top + b.height && n->edit->y[i - 1] + n->edit->lineHeight > b.top)) &&
        std::max(x[i - 1], x[i]) > b.left && std::min(x[i - 1], x[i]) < b.left + b.width) {
      a = std::min(a, i - 1);
      z = i;
    }
  return oneRange(try_make_owned<EditRange>(this, n->revision, std::min(a, z), z), out);
}
inline HRESULT Provider::RangeFromPoint(UiaPoint point, ITextRangeProvider** out) {
  std::lock_guard guard(tree->lock);
  auto n = current();
  if (!n || !n->edit)
    return UIA_E_ELEMENTNOTAVAILABLE;
  auto& x = n->edit->x;
  int closest = 0;
  constexpr double centerFactor = .5;
  auto distance = [&](int i) {
    auto& y = n->edit->y;
    return std::pair{y.empty() ? 0. : std::abs(y[i] + n->edit->lineHeight * centerFactor - point.y),
                     std::abs(x[i] - point.x)};
  };
  for (int i = 1; i < int(x.size()); ++i)
    if (distance(i) < distance(closest))
      closest = i;
  *out = try_make_owned<EditRange>(this, n->revision, closest, closest).Detach();
  return *out ? S_OK : E_OUTOFMEMORY;
}
inline HRESULT Provider::get_DocumentRange(ITextRangeProvider** out) {
  std::lock_guard guard(tree->lock);
  auto n = current();
  if (!n || !n->edit)
    return UIA_E_ELEMENTNOTAVAILABLE;
  *out = try_make_owned<EditRange>(this, n->revision, 0, int(n->edit->stops.size()) - 1).Detach();
  return *out ? S_OK : E_OUTOFMEMORY;
}
}  // namespace gpui::uia
