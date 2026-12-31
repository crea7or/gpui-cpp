#pragma once
#include <gpui/ui.h>
#include <windows.h>

// The following Windows SDK headers depend on windows.h.
#include <UIAutomation.h>
#include <wrl/client.h>

#include <atomic>
#include <cmath>
#include <deque>
#include <memory>
#include <utility>

namespace gpui::uia {
// Adopt the initial COM reference without an extra AddRef.
template <class T, class... Args>
Microsoft::WRL::ComPtr<T> make_owned(Args&&... args) {
  auto object = std::make_unique<T>(std::forward<Args>(args)...);
  Microsoft::WRL::ComPtr<T> result;
  result.Attach(object.release());
  return result;
}

template <class T, class... Args>
Microsoft::WRL::ComPtr<T> try_make_owned(Args&&... args) {
  try {
    return make_owned<T>(std::forward<Args>(args)...);
  } catch (const std::bad_alloc&) {
    return {};
  }
}

namespace scrollMetrics {
inline constexpr auto lineStep = 42.f;
inline constexpr auto fullPercent = 100;
}  // namespace scrollMetrics
constexpr UINT dispatch = WM_APP + 77;
constexpr UINT syncEdit = WM_APP + 78;
inline int control_type(Role role) {
  switch (role) {
    case Role::label:
      return UIA_TextControlTypeId;
    case Role::button:
      return UIA_ButtonControlTypeId;
    case Role::row:
      return UIA_ListItemControlTypeId;
    case Role::edit:
      return UIA_EditControlTypeId;
    case Role::link:
      return UIA_HyperlinkControlTypeId;
    case Role::checkBox:
      return UIA_CheckBoxControlTypeId;
    case Role::radio:
      return UIA_RadioButtonControlTypeId;
    case Role::tab:
      return UIA_TabItemControlTypeId;
    case Role::menuItem:
      return UIA_MenuItemControlTypeId;
    case Role::treeItem:
      return UIA_TreeItemControlTypeId;
    case Role::list:
      return UIA_ListControlTypeId;
    case Role::tree:
      return UIA_TreeControlTypeId;
    case Role::group:
      return UIA_GroupControlTypeId;
    case Role::heading:
      return UIA_TextControlTypeId;
    case Role::image:
      return UIA_ImageControlTypeId;
    case Role::table:
      return UIA_TableControlTypeId;
    case Role::cell:
      return UIA_DataItemControlTypeId;
    case Role::application:
      return UIA_PaneControlTypeId;
    case Role::toggleSwitch:
      return UIA_CheckBoxControlTypeId;
    case Role::spinner:
      return UIA_SpinnerControlTypeId;
    case Role::slider:
      return UIA_SliderControlTypeId;
    case Role::progress:
      return UIA_ProgressBarControlTypeId;
  }
  return UIA_CustomControlTypeId;
}
inline bool invokable(Role role) {
  return role == Role::toggleSwitch || role == Role::button || role == Role::row || role == Role::link ||
         role == Role::menuItem || role == Role::checkBox || role == Role::radio || role == Role::tab ||
         role == Role::treeItem || role == Role::cell;
}
struct EditSnapshot {
  std::vector<int> stops{0};
  std::vector<double> x;
  std::vector<double> y;
  double lineHeight = 0;
  int first = 0, last = 0;
};
struct Node {
  Id id = 0;
  unsigned generation = 0;
  Role role = Role::label;
  std::wstring name, value;
  UiaRect bounds{};
  bool focused = false;
  unsigned revision = 0;
  std::shared_ptr<EditSnapshot> edit = {};
  Id parent = 0;
  std::wstring help = {}, accelerator = {};
  std::wstring automationId = {};
  bool disabled = false;
  int position = 0, setSize = 0;
  int level = 0;
  Element::Orientation orientation = Element::Orientation::unspecified;
  std::wstring ariaProperties = {};
  std::optional<bool> checked = {};
  std::optional<bool> selected = {};
  std::optional<AccessibleRange> range = {};
};
struct Action {
  Id id;
  unsigned generation;
  bool invoke;
  std::optional<std::wstring> value;
  std::optional<float> scroll = {};
  unsigned revision = 0;
  std::optional<std::pair<int, int>> selection = {};
  std::optional<AccessibleAction> command = {};
  double argument = 0;
};
// Only published screen geometry and owned strings cross the COM boundary.
struct Tree {
  std::mutex lock;
  HWND hwnd = nullptr;
  std::vector<Node> nodes;
  bool offscreen = false;
  std::deque<Action> actions;
  unsigned serial = 0;
  std::optional<ScrollInfo> vertical;
  const Node* find(Id id, unsigned generation) const {
    for (auto& n : nodes)
      if (n.id == id && n.generation == generation)
        return &n;
    return nullptr;
  }
  void close() {
    std::lock_guard guard(lock);
    hwnd = nullptr;
    nodes.clear();
    actions.clear();
  }
  std::optional<Action> pop() {
    std::lock_guard guard(lock);
    while (!actions.empty()) {
      auto item = std::move(actions.front());
      actions.pop_front();
      auto node = find(item.id, item.generation);
      if (node && item.command == AccessibleAction::setRange &&
          (!node->range || node->range->readOnly || item.argument < node->range->minimum ||
           item.argument > node->range->maximum))
        continue;
      if (node && (!item.selection || node->revision == item.revision))
        return item;
    }
    return {};
  }
  struct Change {
    Id id;
    unsigned generation;
    PROPERTYID property;
    std::wstring before, after;
  };
  struct Changes {
    bool structure = false, visibility = false;
    std::vector<std::pair<Id, unsigned>> selections;
    struct ToggleChange {
      Id id;
      unsigned generation;
      bool checked;
    };
    struct ValueChange {
      Id id;
      unsigned generation;
      double before, after;
    };
    std::vector<ValueChange> ranges;
    std::vector<ToggleChange> toggles, selected;
    std::vector<Change> properties;
  };
  Changes publish(HWND handle, std::vector<Node> next, std::optional<ScrollInfo> scroll = {}, bool hidden = false) {
    std::lock_guard guard(lock);
    Changes changes;
    changes.visibility = offscreen != hidden;
    offscreen = hidden;
    changes.structure = nodes.size() != next.size();
    hwnd = handle;
    vertical = scroll;
    detail::IdIndex known;
    known.reserve(nodes.size());
    for (size_t i = 0; i < nodes.size(); ++i)
      known.add(nodes[i].id, i);
    known.sort();
    for (auto& n : next)
      if (n.id) {
        auto position = known.find(n.id);
        auto old = std::find_if(
            nodes.begin() + ptrdiff_t(position.value_or(nodes.size())), nodes.end(), [&](const Node& previous) {
              return previous.id == n.id && previous.role == n.role &&
                     previous.checked.has_value() == n.checked.has_value() &&
                     previous.range.has_value() == n.range.has_value() &&
                     previous.selected.has_value() == n.selected.has_value();
            });
        n.generation = old == nodes.end() || old->parent != n.parent ? ++serial : old->generation;
        n.revision = old == nodes.end() ? 1 : old->revision + (old->value != n.value);
        if (old == nodes.end() || old->parent != n.parent || size_t(old - nodes.begin()) != size_t(&n - next.data()))
          changes.structure = true;
        if (old == nodes.end())
          continue;
        if (n.checked != old->checked && n.checked)
          changes.toggles.push_back({n.id, n.generation, *n.checked});
        if (n.selected && n.selected != old->selected)
          changes.selected.push_back({n.id, n.generation, *n.selected});
        if (n.range && n.range->value != old->range->value)
          changes.ranges.push_back({n.id, n.generation, old->range->value, n.range->value});
        if (old->help != n.help)
          changes.properties.push_back({n.id, n.generation, UIA_HelpTextPropertyId, old->help, n.help});
        if (old->accelerator != n.accelerator)
          changes.properties.push_back(
              {n.id, n.generation, UIA_AcceleratorKeyPropertyId, old->accelerator, n.accelerator});
        if (n.edit && old->edit && (n.edit->first != old->edit->first || n.edit->last != old->edit->last))
          changes.selections.emplace_back(n.id, n.generation);
        if (old->name != n.name)
          changes.properties.push_back({n.id, n.generation, UIA_NamePropertyId, old->name, n.name});
        if (n.role == Role::edit && old->value != n.value)
          changes.properties.push_back({n.id, n.generation, UIA_ValueValuePropertyId, old->value, n.value});
      }
    nodes = std::move(next);
    return changes;
  }
};
class Provider final : public IRawElementProviderSimple,
                       public IRawElementProviderFragment,
                       public IRawElementProviderFragmentRoot,
                       public IInvokeProvider,
                       public IToggleProvider,
                       public IScrollProvider,
                       public IValueProvider,
                       public IRangeValueProvider,
                       public ISelectionProvider,
                       public ISelectionItemProvider,
                       public ITextProvider {
  friend class EditRange;
  std::atomic<ULONG> refs{1};
  std::shared_ptr<Tree> tree;
  Id id;
  unsigned generation;
  const Node* current() const { return tree->find(id, generation); }
  HRESULT queue(bool invoke, LPCWSTR value = nullptr, std::optional<float> scroll = {}) {
    try {
      std::lock_guard guard(tree->lock);
      auto n = current();
      if (!n)
        return UIA_E_ELEMENTNOTAVAILABLE;
      if ((!id && !scroll) || (value && n->role != Role::edit) || (invoke && !invokable(n->role)))
        return UIA_E_INVALIDOPERATION;
      tree->actions.push_back(
          {id, generation, invoke, value ? std::optional<std::wstring>(value) : std::nullopt, scroll});
      if (!PostMessageW(tree->hwnd, dispatch, 0, 0)) {
        tree->actions.pop_back();
        return E_FAIL;
      }
      return S_OK;
    } catch (...) {
      return E_OUTOFMEMORY;
    }
  }
  HRESULT child(const Node* node, IRawElementProviderFragment** out) {
    *out = nullptr;
    if (!node)
      return S_OK;
    *out = try_make_owned<Provider>(tree, node->id, node->generation).Detach();
    return *out ? S_OK : E_OUTOFMEMORY;
  }

 public:
  Provider(std::shared_ptr<Tree> state, Id key = 0, unsigned version = 0)
      : tree(std::move(state)), id(key), generation(version) {}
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
    if (iid == IID_IUnknown || iid == __uuidof(IRawElementProviderSimple))
      *out = static_cast<IRawElementProviderSimple*>(this);
    else if (iid == __uuidof(IRawElementProviderFragment))
      *out = static_cast<IRawElementProviderFragment*>(this);
    else if (!id && iid == __uuidof(IRawElementProviderFragmentRoot))
      *out = static_cast<IRawElementProviderFragmentRoot*>(this);
    else if (!id && iid == __uuidof(IScrollProvider))
      *out = static_cast<IScrollProvider*>(this);
    else if (id && iid == __uuidof(IInvokeProvider))
      *out = static_cast<IInvokeProvider*>(this);
    else if (id && iid == __uuidof(IToggleProvider))
      *out = static_cast<IToggleProvider*>(this);
    else if (id && iid == __uuidof(IValueProvider))
      *out = static_cast<IValueProvider*>(this);
    else if (id && iid == __uuidof(IRangeValueProvider))
      *out = static_cast<IRangeValueProvider*>(this);
    else if (id && iid == __uuidof(ISelectionItemProvider))
      *out = static_cast<ISelectionItemProvider*>(this);
    else if (id && iid == __uuidof(ISelectionProvider))
      *out = static_cast<ISelectionProvider*>(this);
    else if (id && iid == __uuidof(ITextProvider))
      *out = static_cast<ITextProvider*>(this);
    else
      return E_NOINTERFACE;
    AddRef();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* result) override {
    *result = ProviderOptions_ServerSideProvider;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** result) override {
    *result = nullptr;
    HWND h{};
    {
      std::lock_guard guard(tree->lock);
      if (!current())
        return UIA_E_ELEMENTNOTAVAILABLE;
      h = tree->hwnd;
    }
    return id ? S_OK : UiaHostProviderFromHwnd(h, result);
  }
  HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID pattern, IUnknown** out) override {
    *out = nullptr;
    std::lock_guard guard(tree->lock);
    auto n = current();
    if (!n)
      return UIA_E_ELEMENTNOTAVAILABLE;
    if (!id && tree->vertical && pattern == UIA_ScrollPatternId)
      *out = static_cast<IScrollProvider*>(this);
    if (id && pattern == UIA_InvokePatternId && invokable(n->role))
      *out = static_cast<IInvokeProvider*>(this);
    if (id && pattern == UIA_ValuePatternId && n->role == Role::edit)
      *out = static_cast<IValueProvider*>(this);
    if (id && pattern == UIA_TextPatternId && n->edit)
      *out = static_cast<ITextProvider*>(this);
    if (id && n->range && pattern == UIA_RangeValuePatternId)
      *out = static_cast<IRangeValueProvider*>(this);
    if (id && n->selected && pattern == UIA_SelectionItemPatternId)
      *out = static_cast<ISelectionItemProvider*>(this);
    if (id && pattern == UIA_SelectionPatternId &&
        (n->role == Role::list || n->role == Role::tree || n->role == Role::table))
      *out = static_cast<ISelectionProvider*>(this);
    if (id && pattern == UIA_TogglePatternId && n->checked)
      *out = static_cast<IToggleProvider*>(this);
    if (*out)
      AddRef();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID prop, VARIANT* out) override {
    VariantInit(out);
    std::lock_guard guard(tree->lock);
    auto n = current();
    if (!n)
      return UIA_E_ELEMENTNOTAVAILABLE;
    switch (prop) {
      case UIA_IsOffscreenPropertyId:
        out->vt = VT_BOOL;
        out->boolVal = tree->offscreen ? VARIANT_TRUE : VARIANT_FALSE;
        break;
      case UIA_ToggleToggleStatePropertyId:
        if (n->checked) {
          out->vt = VT_I4;
          out->lVal = *n->checked ? ToggleState_On : ToggleState_Off;
        }
        break;
      case UIA_ControlTypePropertyId:
        out->vt = VT_I4;
        out->lVal = !id ? UIA_WindowControlTypeId : n->checked ? UIA_CheckBoxControlTypeId : control_type(n->role);
        break;
      case UIA_LevelPropertyId:
        if (n->level > 0) {
          out->vt = VT_I4;
          out->lVal = n->level;
        }
        break;
      case UIA_OrientationPropertyId:
        if (n->orientation != Element::Orientation::unspecified) {
          out->vt = VT_I4;
          out->lVal = n->orientation == Element::Orientation::horizontal ? OrientationType_Horizontal
                                                                         : OrientationType_Vertical;
        }
        break;
      case UIA_AriaPropertiesPropertyId:
        if (!n->ariaProperties.empty()) {
          out->vt = VT_BSTR;
          out->bstrVal = SysAllocString(n->ariaProperties.c_str());
          if (!out->bstrVal)
            return E_OUTOFMEMORY;
        }
        break;
      case UIA_AutomationIdPropertyId:
        out->vt = VT_BSTR;
        out->bstrVal = SysAllocString(n->automationId.c_str());
        if (!out->bstrVal)
          return E_OUTOFMEMORY;
        break;
      case UIA_PositionInSetPropertyId:
      case UIA_SizeOfSetPropertyId: {
        auto v = prop == UIA_PositionInSetPropertyId ? n->position : n->setSize;
        if (v > 0) {
          out->vt = VT_I4;
          out->lVal = v;
        }
        break;
      }
      case UIA_HelpTextPropertyId:
      case UIA_AcceleratorKeyPropertyId:
      case UIA_NamePropertyId:
        out->vt = VT_BSTR;
        out->bstrVal = SysAllocString((prop == UIA_NamePropertyId       ? n->name
                                       : prop == UIA_HelpTextPropertyId ? n->help
                                                                        : n->accelerator)
                                          .c_str());
        if (!out->bstrVal)
          return E_OUTOFMEMORY;
        break;
      case UIA_HasKeyboardFocusPropertyId:
      case UIA_IsKeyboardFocusablePropertyId:
      case UIA_IsControlElementPropertyId:
      case UIA_IsContentElementPropertyId:
      case UIA_IsEnabledPropertyId:
        out->vt = VT_BOOL;
        out->boolVal =
            (prop == UIA_HasKeyboardFocusPropertyId && !n->focused) || (prop == UIA_IsEnabledPropertyId && n->disabled)
                ? VARIANT_FALSE
                : VARIANT_TRUE;
        break;
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection direction, IRawElementProviderFragment** out) override {
    *out = nullptr;
    std::lock_guard guard(tree->lock);
    auto n = current();
    if (!n)
      return UIA_E_ELEMENTNOTAVAILABLE;
    auto& items = tree->nodes;
    const Node* match = nullptr;
    for (auto& candidate : items) {
      if (direction == NavigateDirection_Parent && id && candidate.id == n->parent)
        return child(&candidate, out);
      if (!candidate.id)
        continue;
      if (candidate.parent == id) {
        if (direction == NavigateDirection_FirstChild)
          return child(&candidate, out);
        if (direction == NavigateDirection_LastChild)
          match = &candidate;
      }
      if (id && candidate.parent == n->parent) {
        if (direction == NavigateDirection_PreviousSibling && &candidate < n)
          match = &candidate;
        if (direction == NavigateDirection_NextSibling && &candidate > n)
          return child(&candidate, out);
      }
    }
    if (match)
      return child(match, out);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** result) override {
    *result = nullptr;
    std::lock_guard guard(tree->lock);
    if (!current())
      return UIA_E_ELEMENTNOTAVAILABLE;
    if (!id)
      return S_OK;
    std::array<int, 2> values = {UiaAppendRuntimeId, int(generation)};
    auto array = SafeArrayCreateVector(VT_I4, 0, 2);
    if (!array)
      return E_OUTOFMEMORY;
    for (LONG i = 0; i < 2; ++i)
      if (FAILED(SafeArrayPutElement(array, &i, &values.at(i)))) {
        SafeArrayDestroy(array);
        return E_FAIL;
      }
    *result = array;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* out) override {
    std::lock_guard guard(tree->lock);
    auto n = current();
    if (!n)
      return UIA_E_ELEMENTNOTAVAILABLE;
    *out = tree->offscreen ? UiaRect{} : n->bounds;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** out) override {
    *out = nullptr;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetFocus() override { return queue(false); }
  HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** out) override {
    std::lock_guard guard(tree->lock);
    *out = nullptr;
    if (!current())
      return UIA_E_ELEMENTNOTAVAILABLE;
    *out = try_make_owned<Provider>(tree).Detach();
    return *out ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** out) override {
    *out = nullptr;
    std::lock_guard guard(tree->lock);
    if (!current())
      return UIA_E_ELEMENTNOTAVAILABLE;
    if (tree->offscreen)
      return S_OK;
    for (auto it = tree->nodes.rbegin(); it != tree->nodes.rend(); ++it) {
      auto b = it->bounds;
      if (x >= b.left && y >= b.top && x < b.left + b.width && y < b.top + b.height)
        return child(&*it, out);
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment** out) override {
    *out = nullptr;
    std::lock_guard guard(tree->lock);
    if (!current())
      return UIA_E_ELEMENTNOTAVAILABLE;
    for (auto& n : tree->nodes)
      if (n.focused)
        return child(&n, out);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Invoke() override { return queue(true); }
  HRESULT STDMETHODCALLTYPE Toggle() override {
    ToggleState value{};
    auto hr = get_ToggleState(&value);
    return FAILED(hr) ? hr : queue(true);
  }
  HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState* value) override {
    if (!value)
      return E_POINTER;
    std::lock_guard guard(tree->lock);
    auto n = current();
    if (!n)
      return UIA_E_ELEMENTNOTAVAILABLE;
    if (!n->checked)
      return UIA_E_INVALIDOPERATION;
    *value = *n->checked ? ToggleState_On : ToggleState_Off;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Scroll(ScrollAmount horizontal, ScrollAmount vertical) override {
    if (horizontal != ScrollAmount_NoAmount)
      return UIA_E_INVALIDOPERATION;
    float offset{};
    {
      std::lock_guard guard(tree->lock);
      if (!current())
        return UIA_E_ELEMENTNOTAVAILABLE;
      if (!tree->vertical || (tree->vertical->limit() == 0))
        return UIA_E_INVALIDOPERATION;
      auto v = *tree->vertical;
      float step = std::min(scrollMetrics::lineStep, v.viewport);
      switch (vertical) {
        case ScrollAmount_NoAmount:
          return S_OK;
        case ScrollAmount_SmallIncrement:
          offset = step;
          break;
        case ScrollAmount_SmallDecrement:
          offset = -step;
          break;
        case ScrollAmount_LargeIncrement:
          offset = v.viewport;
          break;
        case ScrollAmount_LargeDecrement:
          offset = -v.viewport;
          break;
        default:
          return E_INVALIDARG;
      }
      offset = std::clamp(v.position + offset, 0.f, v.limit());
    }
    return queue(false, nullptr, offset);
  }
  HRESULT STDMETHODCALLTYPE SetScrollPercent(double horizontal, double vertical) override {
    if (horizontal != -1)
      return UIA_E_INVALIDOPERATION;
    if (vertical == -1)
      return S_OK;
    if (!std::isfinite(vertical) || vertical < 0 || vertical > scrollMetrics::fullPercent)
      return E_INVALIDARG;
    float offset{};
    {
      std::lock_guard guard(tree->lock);
      if (!current())
        return UIA_E_ELEMENTNOTAVAILABLE;
      if (!tree->vertical || (tree->vertical->limit() == 0))
        return UIA_E_INVALIDOPERATION;
      offset = float(tree->vertical->limit() * vertical / scrollMetrics::fullPercent);
    }
    return queue(false, nullptr, offset);
  }
  HRESULT STDMETHODCALLTYPE get_HorizontallyScrollable(BOOL* out) override {
    *out = FALSE;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_HorizontalScrollPercent(double* out) override {
    *out = -1;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_HorizontalViewSize(double* out) override {
    *out = scrollMetrics::fullPercent;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_VerticallyScrollable(BOOL* out) override {
    std::lock_guard guard(tree->lock);
    if (!current())
      return UIA_E_ELEMENTNOTAVAILABLE;
    *out = tree->vertical && tree->vertical->limit() > 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_VerticalScrollPercent(double* out) override {
    std::lock_guard guard(tree->lock);
    if (!current())
      return UIA_E_ELEMENTNOTAVAILABLE;
    auto v = tree->vertical.value_or(ScrollInfo{});
    *out = (v.limit() != 0) ? 100.0 * v.position / v.limit() : -1;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_VerticalViewSize(double* out) override {
    std::lock_guard guard(tree->lock);
    if (!current())
      return UIA_E_ELEMENTNOTAVAILABLE;
    auto v = tree->vertical.value_or(ScrollInfo{});
    *out = (v.limit() != 0) ? double(scrollMetrics::fullPercent) * v.viewport / v.extent : scrollMetrics::fullPercent;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR value) override { return value ? queue(false, value) : E_INVALIDARG; }
  HRESULT STDMETHODCALLTYPE get_Value(BSTR* out) override {
    *out = nullptr;
    std::lock_guard guard(tree->lock);
    auto n = current();
    if (!n)
      return UIA_E_ELEMENTNOTAVAILABLE;
    *out = SysAllocString(n->value.c_str());
    return *out ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT range_value(double* out, double AccessibleRange::* field) {
    if (!out)
      return E_POINTER;
    std::lock_guard guard(tree->lock);
    auto n = current();
    if (!n)
      return UIA_E_ELEMENTNOTAVAILABLE;
    if (!n->range)
      return UIA_E_INVALIDOPERATION;
    *out = (*n->range).*field;
    return S_OK;
  }
  HRESULT change(AccessibleAction cmd, double argument = 0) {
    try {
      std::lock_guard guard(tree->lock);
      auto n = current();
      if (!n)
        return UIA_E_ELEMENTNOTAVAILABLE;
      if (cmd == AccessibleAction::setRange) {
        if (!n->range || n->range->readOnly)
          return UIA_E_INVALIDOPERATION;
        if (!std::isfinite(argument) || argument < n->range->minimum || argument > n->range->maximum)
          return E_INVALIDARG;
      } else if (!n->selected)
        return UIA_E_INVALIDOPERATION;
      Action action{id, generation, false, {}};
      action.command = cmd;
      action.argument = argument;
      tree->actions.push_back(action);
      if (!PostMessageW(tree->hwnd, dispatch, 0, 0)) {
        tree->actions.pop_back();
        return E_FAIL;
      }
      return S_OK;
    } catch (...) {
      return E_OUTOFMEMORY;
    }
  }
  HRESULT STDMETHODCALLTYPE get_Value(double* out) override { return range_value(out, &AccessibleRange::value); }
  HRESULT STDMETHODCALLTYPE get_Minimum(double* out) override { return range_value(out, &AccessibleRange::minimum); }
  HRESULT STDMETHODCALLTYPE get_Maximum(double* out) override { return range_value(out, &AccessibleRange::maximum); }
  HRESULT STDMETHODCALLTYPE get_SmallChange(double* out) override { return range_value(out, &AccessibleRange::step); }
  HRESULT STDMETHODCALLTYPE get_LargeChange(double* out) override {
    return range_value(out, &AccessibleRange::largeStep);
  }
  HRESULT STDMETHODCALLTYPE SetValue(double v) override { return change(AccessibleAction::setRange, v); }
  HRESULT STDMETHODCALLTYPE Select() override { return change(AccessibleAction::select, 1); }
  HRESULT STDMETHODCALLTYPE AddToSelection() override { return Select(); }
  HRESULT STDMETHODCALLTYPE RemoveFromSelection() override { return change(AccessibleAction::clearSelection); }
  HRESULT STDMETHODCALLTYPE get_IsSelected(BOOL* out) override {
    if (!out)
      return E_POINTER;
    std::lock_guard guard(tree->lock);
    auto n = current();
    if (!n)
      return UIA_E_ELEMENTNOTAVAILABLE;
    if (!n->selected)
      return UIA_E_INVALIDOPERATION;
    *out = *n->selected;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_SelectionContainer(IRawElementProviderSimple** out) override {
    if (!out)
      return E_POINTER;
    *out = nullptr;
    std::lock_guard guard(tree->lock);
    auto n = current();
    if (!n)
      return UIA_E_ELEMENTNOTAVAILABLE;
    for (auto& parent : tree->nodes)
      if (n->parent == parent.id && parent.id) {
        *out = try_make_owned<Provider>(tree, parent.id, parent.generation).Detach();
        return *out ? S_OK : E_OUTOFMEMORY;
      }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_CanSelectMultiple(BOOL* out) override {
    if (!out)
      return E_POINTER;
    *out = FALSE;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_IsSelectionRequired(BOOL* out) override {
    if (!out)
      return E_POINTER;
    *out = FALSE;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* out) override {
    if (!out)
      return E_POINTER;
    std::lock_guard guard(tree->lock);
    auto n = current();
    if (!n)
      return UIA_E_ELEMENTNOTAVAILABLE;
    *out = n->range && n->range->readOnly;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY**) override;
  HRESULT STDMETHODCALLTYPE GetVisibleRanges(SAFEARRAY**) override;
  HRESULT STDMETHODCALLTYPE RangeFromPoint(UiaPoint, ITextRangeProvider**) override;
  HRESULT STDMETHODCALLTYPE get_DocumentRange(ITextRangeProvider**) override;
  HRESULT STDMETHODCALLTYPE RangeFromChild(IRawElementProviderSimple*, ITextRangeProvider** out) override {
    *out = nullptr;
    return E_INVALIDARG;
  }
  HRESULT STDMETHODCALLTYPE get_SupportedTextSelection(SupportedTextSelection* out) override {
    *out = SupportedTextSelection_Single;
    return S_OK;
  }
};
}  // namespace gpui::uia
#include "edit_range.h"
