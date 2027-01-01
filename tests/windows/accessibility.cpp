#include <array>
#include <span>
#define NOMINMAX
#include <wrl/client.h>
#include <wtsapi32.h>

#include <iostream>

#include "../../src/platform/windows/accessibility.h"
using namespace gpui;
constexpr int pollAttempts = 100;
constexpr DWORD pollIntervalMs = 10;
using Microsoft::WRL::ComPtr;
#define CHECK(x) ((x) ? void() : throw std::runtime_error(#x))
struct Sample : View {
  int activated = 0;
  float position = 0;
  bool selected = false;
  std::string value;
  Scene render(float, float, Id) override {
    Scene s;
    s.add({1, {10, 10, 200, 40}, "Increment"});
    s.add({2, {10, 60, 200, 40}, value, Role::edit});
    s.nodes.back().accessibleName = "Filter";
    s.vertical = ScrollInfo{position, 40, 400000};
    Id row = Id(position / 40) + 1;
    s.add({row + 2, {10, 110, 200, 40}, "Task " + std::to_string(row), Role::row});
    return s;
  }
  void event(const Event& e, Id id) override {
    if (id == 1 && e.kind == Kind::activate)
      ++activated;
    if (id == 2 && e.kind == Kind::replace_text)
      value = e.text;
    if (e.kind == Kind::scroll_to)
      position = e.y;
    if (id == 10002 && e.kind == Kind::activate)
      selected = true;
  }
};
static BOOL CALLBACK findHost(HWND h, LPARAM data) {
  std::array<wchar_t, 64> name{};
  GetClassNameW(h, name.data(), static_cast<int>(name.size()));
  if (std::wstring_view(name.data()) != L"GPUI.Host")
    return TRUE;
  *reinterpret_cast<HWND*>(data) = h;
  return FALSE;
}
void stale(HWND hwnd) {
  {
    // Elements keep their identity when they move among their siblings.
    uia::Tree snapshot;
    auto item = [](Id id, Role role = Role::button) {
      uia::Node node{};
      node.id = id;
      node.role = role;
      return node;
    };
    snapshot.publish(hwnd, {item(0, Role::label), item(9), item(2), item(5)});
    auto generation = [&](Id id) {
      for (auto& node : snapshot.nodes)
        if (node.id == id)
          return node.generation;
      return 0u;
    };
    auto nine = generation(9), two = generation(2), five = generation(5);
    CHECK(nine && two && five && nine != two && two != five);
    CHECK(!snapshot.publish(hwnd, {item(0, Role::label), item(9), item(2), item(5)}).structure);
    CHECK(snapshot.publish(hwnd, {item(0, Role::label), item(5), item(9), item(2)}).structure);
    CHECK(generation(9) == nine && generation(2) == two && generation(5) == five);
    // Another role or parent makes a different element.
    auto child = item(2);
    child.parent = 9;
    CHECK(snapshot.publish(hwnd, {item(0, Role::label), item(5, Role::edit), item(9), child}).structure);
    CHECK(generation(9) == nine && generation(2) != two && generation(5) != five);
  }
  {
    auto snapshot = std::make_shared<uia::Tree>();
    uia::Node root{}, spin{}, list{}, row{};
    spin.id = 1;
    spin.role = Role::spinner;
    spin.range = AccessibleRange{2, 0, 10};
    list.id = 2;
    list.role = Role::list;
    row.id = 3;
    row.parent = 2;
    row.role = Role::row;
    row.selected = true;
    snapshot->publish(hwnd, {root, spin, list, row});
    auto provider = [&](size_t i) {
      ComPtr<uia::Provider> p;
      p = uia::make_owned<uia::Provider>(snapshot, snapshot->nodes[i].id, snapshot->nodes[i].generation);
      return p;
    };
    auto p = provider(1);
    double current = 0;
    CHECK(p->get_Value(&current) == S_OK && current == 2);
    CHECK(p->SetValue(11.0) == E_INVALIDARG && p->SetValue(7.0) == S_OK);
    auto item = snapshot->pop();
    CHECK(item && item->command == AccessibleAction::setRange && item->argument == 7);
    SAFEARRAY* selection = nullptr;
    CHECK(provider(2)->GetSelection(&selection) == S_OK && selection && selection->rgsabound[0].cElements == 1);
    SafeArrayDestroy(selection);
    auto child = provider(3);
    CHECK(child->RemoveFromSelection() == S_OK && snapshot->pop()->command == AccessibleAction::clearSelection);
    CHECK(child->Select() == S_OK);
    spin.range->value = 4;
    row.selected = false;
    auto changes = snapshot->publish(hwnd, {root, spin, list, row});
    CHECK(changes.ranges.size() == 1 && changes.ranges.front().before == 2 && changes.ranges.front().after == 4);
    CHECK(changes.selected.size() == 1 && !changes.selected.front().checked);
    CHECK(p->SetValue(9.0) == S_OK);
    spin.range->readOnly = true;
    snapshot->publish(hwnd, {root, spin});
    CHECK(!snapshot->pop() && child->Select() == HRESULT(UIA_E_ELEMENTNOTAVAILABLE));
    CHECK(provider(1)->SetValue(2.0) == HRESULT(UIA_E_INVALIDOPERATION));
  }

  CHECK(uia::control_type(Role::treeItem) == UIA_TreeItemControlTypeId);
  CHECK(uia::control_type(Role::radio) == UIA_RadioButtonControlTypeId);
  CHECK(uia::control_type(Role::link) == UIA_HyperlinkControlTypeId);
  CHECK(uia::control_type(Role::cell) == UIA_DataItemControlTypeId);
  CHECK(!uia::invokable(Role::group) && uia::invokable(Role::tab));
  auto tree = std::make_shared<uia::Tree>();
  uia::Node window{}, row{7, 0, Role::row, L"Task 5", {}, {10, 20, 100, 30}, true};
  CHECK(tree->publish(hwnd, {window, row}).structure);
  ComPtr<uia::Provider> root;
  root = uia::make_owned<uia::Provider>(tree);
  ComPtr<IRawElementProviderFragment> element;
  CHECK(SUCCEEDED(root->ElementProviderFromPoint(11, 25, &element)) && element);
  ComPtr<IInvokeProvider> invoke;
  CHECK(SUCCEEDED(element.As(&invoke)));
  CHECK(SUCCEEDED(invoke->Invoke()));
  ComPtr<IRawElementProviderFragment> focused;
  CHECK(SUCCEEDED(root->GetFocus(&focused)) && focused);
  CHECK(tree->publish(hwnd, {window}).structure);
  SAFEARRAY* runtime = nullptr;
  CHECK(focused->GetRuntimeId(&runtime) == HRESULT(UIA_E_ELEMENTNOTAVAILABLE) && !runtime);
  focused.Reset();
  CHECK(SUCCEEDED(root->GetFocus(&focused)) && !focused);
  tree->publish(hwnd, {window, row});
  CHECK(!tree->pop());
  CHECK(invoke->Invoke() == HRESULT(UIA_E_ELEMENTNOTAVAILABLE));
  uia::Node edit{3, 0, Role::edit, L"Filter", L"old"};
  tree->publish(hwnd, {window, edit});
  edit.value = L"日本語";
  auto changed = tree->publish(hwnd, {window, edit});
  CHECK(!changed.structure && changed.properties.size() == 1 &&
        changed.properties[0].property == UIA_ValueValuePropertyId && changed.properties[0].before == L"old" &&
        changed.properties[0].after == L"日本語");
  CHECK(tree->publish(hwnd, {window, edit}).properties.empty());
  edit.edit = std::make_shared<uia::EditSnapshot>();
  edit.value = L"🚀a";
  edit.edit->stops = {0, 2, 3};
  edit.edit->x = {10, 30, 40};
  edit.bounds = {10, 10, 100, 24};
  tree->publish(hwnd, {window, edit});
  ComPtr<uia::Provider> field;
  field = uia::make_owned<uia::Provider>(tree, edit.id, tree->nodes.back().generation);
  ComPtr<ITextRangeProvider> range;
  CHECK(SUCCEEDED(field->get_DocumentRange(&range)));
  BSTR clipped = nullptr;
  CHECK(SUCCEEDED(range->GetText(1, &clipped)) && SysStringLen(clipped) == 0);
  SysFreeString(clipped);
  CHECK(SUCCEEDED(range->ExpandToEnclosingUnit(TextUnit_Character)));
  CHECK(SUCCEEDED(range->GetText(-1, &clipped)) && std::wstring_view(clipped) == L"🚀");
  SysFreeString(clipped);
  SAFEARRAY* boxes = nullptr;
  CHECK(SUCCEEDED(range->GetBoundingRectangles(&boxes)) && boxes);
  LONG index = 2;
  double width = 0;
  CHECK(SUCCEEDED(SafeArrayGetElement(boxes, &index, &width)) && width == 20);
  SafeArrayDestroy(boxes);
  CHECK(SUCCEEDED(range->Select()));
  // A missing result pointer is an error, not a crash.
  CHECK(field->get_Value(static_cast<BSTR*>(nullptr)) == E_POINTER && field->get_DocumentRange(nullptr) == E_POINTER);
  CHECK(field->GetPropertyValue(UIA_NamePropertyId, nullptr) == E_POINTER && field->Navigate({}, nullptr) == E_POINTER);
  CHECK(root->get_VerticalScrollPercent(nullptr) == E_POINTER && root->GetFocus(nullptr) == E_POINTER);
  CHECK(root->get_BoundingRectangle(nullptr) == E_POINTER && root->get_HorizontalViewSize(nullptr) == E_POINTER);
  CHECK(range->GetText(-1, nullptr) == E_POINTER && range->Clone(nullptr) == E_POINTER);
  CHECK(range->Move(TextUnit_Character, 1, nullptr) == E_POINTER && range->GetChildren(nullptr) == E_POINTER);
  edit.value = L"🚀b";
  tree->publish(hwnd, {window, edit});
  CHECK(!tree->pop() && range->Select() == HRESULT(UIA_E_ELEMENTNOTAVAILABLE));
  edit.value = L"🚀a";
  tree->publish(hwnd, {window, edit});
  CHECK(range->GetText(-1, &clipped) == HRESULT(UIA_E_ELEMENTNOTAVAILABLE) && !clipped);
  edit.edit = std::make_shared<uia::EditSnapshot>();
  edit.value = L"ab\r\ncd";
  edit.edit->stops = {0, 1, 2, 4, 5, 6};
  edit.edit->x = {10, 20, 30, 10, 20, 30};
  edit.edit->y = {10, 10, 10, 30, 30, 30};
  edit.edit->lineHeight = 20;
  edit.bounds = {10, 10, 100, 40};
  tree->publish(hwnd, {window, edit});
  range.Reset();
  CHECK(SUCCEEDED(field->get_DocumentRange(&range)));
  // The CRLF pair is one navigation stop and two UTF-16 code units.
  ComPtr<ITextRangeProvider> copy;
  CHECK(range->Clone(&copy) == S_OK && copy);
  BOOL same = FALSE;
  CHECK(range->Compare(copy.Get(), &same) == S_OK && same);
  int distance = 0;
  constexpr auto start = TextPatternRangeEndpoint_Start;
  constexpr auto end = TextPatternRangeEndpoint_End;
  CHECK(copy->CompareEndpoints(end, range.Get(), start, &distance) == S_OK && distance == 5);
  int moved = 0;
  CHECK(copy->MoveEndpointByUnit(start, TextUnit_Character, 2, &moved) == S_OK && moved == 2);
  CHECK(copy->ExpandToEnclosingUnit(TextUnit_Character) == S_OK);
  auto expectText = [&](ITextRangeProvider* selected, std::wstring_view expected) {
    BSTR value = nullptr;
    CHECK(selected->GetText(-1, &value) == S_OK && value);
    std::wstring actual(value, SysStringLen(value));
    SysFreeString(value);
    CHECK(actual == expected);
  };
  expectText(copy.Get(), L"\r\n");
  CHECK(range->Compare(copy.Get(), &same) == S_OK && !same);
  CHECK(copy->Move(TextUnit_Character, 20, &moved) == S_OK && moved == 2);
  expectText(copy.Get(), L"d");
  CHECK(copy->Move(TextUnit_Character, -20, &moved) == S_OK && moved == -4);
  expectText(copy.Get(), L"a");
  CHECK(copy->MoveEndpointByRange(end, range.Get(), end) == S_OK);
  expectText(copy.Get(), L"ab\r\ncd");
  auto find = [&](const wchar_t* query, BOOL backward, BOOL insensitive) {
    BSTR needle = SysAllocString(query);
    CHECK(needle);
    ComPtr<ITextRangeProvider> found;
    auto status = range->FindText(needle, backward, insensitive, &found);
    SysFreeString(needle);
    CHECK(status == S_OK);
    return found;
  };
  CHECK(!find(L"CD", FALSE, FALSE));
  auto match = find(L"CD", TRUE, TRUE);
  CHECK(match);
  expectText(match.Get(), L"cd");
  CHECK(!find(L"\r", FALSE, FALSE));
  CHECK(!find(L"\n", TRUE, FALSE));
  CHECK(range->GetText(-2, &clipped) == E_INVALIDARG && !clipped);
  boxes = nullptr;
  CHECK(SUCCEEDED(range->GetBoundingRectangles(&boxes)) && boxes);
  LONG upper = 0;
  CHECK(SUCCEEDED(SafeArrayGetUBound(boxes, 1, &upper)) && upper == 7);
  SafeArrayDestroy(boxes);
  range.Reset();
  CHECK(SUCCEEDED(field->RangeFromPoint({20, 40}, &range)));
  CHECK(SUCCEEDED(range->ExpandToEnclosingUnit(TextUnit_Line)));
  CHECK(SUCCEEDED(range->GetText(-1, &clipped)) && std::wstring_view(clipped) == L"cd");
  SysFreeString(clipped);
  tree->close();
  UiaRect rect{1, 2, 3, 4};
  CHECK(root->get_BoundingRectangle(&rect) == HRESULT(UIA_E_ELEMENTNOTAVAILABLE));
  CHECK(!rect.left && !rect.top && !rect.width && !rect.height);
  double percent = 7;
  CHECK(root->get_VerticalScrollPercent(&percent) == HRESULT(UIA_E_ELEMENTNOTAVAILABLE) && !percent);
  CHECK(root->Scroll(ScrollAmount_NoAmount, ScrollAmount_SmallIncrement) == HRESULT(UIA_E_ELEMENTNOTAVAILABLE));
}
void client(HWND hwnd, bool visible) {
  ComPtr<IUIAutomation> automation;
  CHECK(SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation))));
  ComPtr<IUIAutomationElement> root, button, edit;
  CHECK(SUCCEEDED(automation->ElementFromHandle(hwnd, &root)) && root);
  ComPtr<IUIAutomationTreeWalker> walker;
  CHECK(SUCCEEDED(automation->get_RawViewWalker(&walker)));
  CHECK(SUCCEEDED(walker->GetFirstChildElement(root.Get(), &button)) && button);
  // A standard Win32 title bar may precede the client fragments.
  for (unsigned i = 0; button && i < 16; ++i) {
    BSTR name = nullptr;
    CHECK(SUCCEEDED(button->get_CurrentName(&name)));
    bool expected = name && std::wstring_view(name) == L"Increment";
    SysFreeString(name);
    if (expected)
      break;
    ComPtr<IUIAutomationElement> next;
    CHECK(SUCCEEDED(walker->GetNextSiblingElement(button.Get(), &next)));
    button = std::move(next);
  }
  CHECK(button);
  BOOL offscreen = FALSE;
  CHECK(SUCCEEDED(button->get_CurrentIsOffscreen(&offscreen)) && bool(offscreen) == !visible);
  RECT rect{};
  CHECK(SUCCEEDED(button->get_CurrentBoundingRectangle(&rect)) &&
        (visible ? rect.right > rect.left : IsRectEmpty(&rect)));
  CHECK(SUCCEEDED(walker->GetNextSiblingElement(button.Get(), &edit)) && edit);
  auto role = [](IUIAutomationElement* item, CONTROLTYPEID expected) {
    CONTROLTYPEID type = 0;
    CHECK(SUCCEEDED(item->get_CurrentControlType(&type)) && type == expected);
    BOOL focusable = FALSE;
    CHECK(SUCCEEDED(item->get_CurrentIsKeyboardFocusable(&focusable)) && focusable);
  };
  auto verifyFocus = [visible](IUIAutomationElement* item) {
    if (!visible)
      return;
    for (int i = 0; i < pollAttempts; ++i) {
      BOOL focused = FALSE;
      if (SUCCEEDED(item->get_CurrentHasKeyboardFocus(&focused)) && focused)
        return;
      Sleep(pollIntervalMs);
    }
    throw std::runtime_error("UIA focus missing");
  };
  role(button.Get(), UIA_ButtonControlTypeId);
  role(edit.Get(), UIA_EditControlTypeId);
  BSTR label = nullptr;
  CHECK(SUCCEEDED(edit->get_CurrentName(&label)));
  bool named = label && std::wstring_view(label) == L"Filter";
  SysFreeString(label);
  CHECK(named);
  ComPtr<IUIAutomationInvokePattern> invoke;
  CHECK(SUCCEEDED(button->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invoke))) && invoke);
  CHECK(SUCCEEDED(invoke->Invoke()));
  verifyFocus(button.Get());
  ComPtr<IUIAutomationScrollPattern> scroll;
  CHECK(SUCCEEDED(root->GetCurrentPatternAs(UIA_ScrollPatternId, IID_PPV_ARGS(&scroll))) && scroll);
  CHECK(SUCCEEDED(scroll->SetScrollPercent(-1, 100)));
  bool reached = false;
  ComPtr<IUIAutomationInvokePattern> removed;
  for (int i = 0; i < pollAttempts && !reached; ++i) {
    ComPtr<IUIAutomationElement> row;
    CHECK(SUCCEEDED(walker->GetNextSiblingElement(edit.Get(), &row)) && row);
    BSTR name = nullptr;
    if (SUCCEEDED(row->get_CurrentName(&name)) && name && std::wstring_view(name) == L"Task 10000") {
      ComPtr<IUIAutomationInvokePattern> action;
      CHECK(SUCCEEDED(row->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&action))) && action);
      CHECK(SUCCEEDED(action->Invoke()));
      role(row.Get(), UIA_ListItemControlTypeId);
      verifyFocus(row.Get());
      removed = action;
      reached = true;
    }
    SysFreeString(name);
    if (!reached)
      Sleep(pollIntervalMs);
  }
  if (!reached) {
    double percent = 0;
    scroll->get_CurrentVerticalScrollPercent(&percent);
    std::cerr << "Last reported scroll percent " << percent << "\n";
  }
  CHECK(reached);
  CHECK(SUCCEEDED(scroll->SetScrollPercent(-1, 0)));
  bool returned = false;
  for (int i = 0; i < pollAttempts && !returned; ++i) {
    double percent = -1;
    CHECK(SUCCEEDED(scroll->get_CurrentVerticalScrollPercent(&percent)));
    returned = percent == 0;
    if (!returned)
      Sleep(pollIntervalMs);
  }
  CHECK(returned);
  CHECK(removed->Invoke() == HRESULT(UIA_E_ELEMENTNOTAVAILABLE));
  ComPtr<IUIAutomationValuePattern> value;
  CHECK(SUCCEEDED(edit->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&value))) && value);
  auto text = SysAllocString(L"日本語");
  CHECK(text);
  auto hr = value->SetValue(text);
  SysFreeString(text);
  CHECK(SUCCEEDED(hr));
  verifyFocus(edit.Get());
  for (int i = 0; i < pollAttempts; ++i) {
    BSTR result = nullptr;
    CHECK(SUCCEEDED(value->get_CurrentValue(&result)));
    bool updated = result && std::wstring_view(result) == L"日本語";
    SysFreeString(result);
    if (updated) {
      ComPtr<IUIAutomationTextPattern> pattern;
      CHECK(SUCCEEDED(edit->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&pattern))) && pattern);
      ComPtr<IUIAutomationTextRange> document;
      CHECK(SUCCEEDED(pattern->get_DocumentRange(&document)) && document);
      BSTR content = nullptr;
      CHECK(SUCCEEDED(document->GetText(-1, &content)));
      auto correct = content && std::wstring_view(content) == L"日本語";
      SysFreeString(content);
      CHECK(correct);
      int moved = 0;
      CHECK(SUCCEEDED(document->MoveEndpointByUnit(TextPatternRangeEndpoint_Start, TextUnit_Character, 1, &moved)) &&
            moved == 1);
      CHECK(SUCCEEDED(document->Select()));
      SAFEARRAY* boxes = nullptr;
      CHECK(SUCCEEDED(document->GetBoundingRectangles(&boxes)) && boxes);
      LONG last = -1;
      CHECK(SUCCEEDED(SafeArrayGetUBound(boxes, 1, &last)) && last == (visible ? 3 : -1));
      SafeArrayDestroy(boxes);
      ComPtr<IUIAutomationTextRangeArray> selection;
      CHECK(SUCCEEDED(pattern->GetSelection(&selection)) && selection);
      ComPtr<IUIAutomationTextRange> range;
      CHECK(SUCCEEDED(selection->GetElement(0, &range)) && range);
      content = nullptr;
      CHECK(SUCCEEDED(range->GetText(-1, &content)));
      correct = content && std::wstring_view(content) == L"本語";
      SysFreeString(content);
      if (correct && visible) {
        // Inspect only our own UI thread. UIA's logical focus can still
        // point at the edit while the parent receives keyboard messages.
        auto native = FindWindowExW(hwnd, nullptr, L"Edit", nullptr);
        CHECK(native);
        GUITHREADINFO info{};
        info.cbSize = sizeof(info);
        CHECK(GetGUIThreadInfo(GetWindowThreadProcessId(hwnd, nullptr), &info));
        CHECK(info.hwndFocus == native);
        SendMessageW(native, WM_CHAR, 'X', 1);
        std::array<wchar_t, 16> buffer{};
        CHECK(GetWindowTextW(native, buffer.data(), static_cast<int>(buffer.size())) == 2 &&
              std::wstring_view(buffer.data()) == L"日X");
        CHECK(SendMessageW(native, EM_UNDO, 0, 0));
        CHECK(GetWindowTextW(native, buffer.data(), static_cast<int>(buffer.size())) == 3 &&
              std::wstring_view(buffer.data()) == L"日本語");
        // Restore the original selection and verify the session and power
        // transitions independently without changing the desktop session.
        SendMessageW(native, EM_SETSEL, 1, 3);
        auto checkPaused = [&] {
          BOOL paused = FALSE;
          CHECK(SUCCEEDED(edit->get_CurrentIsOffscreen(&paused)) && paused);
          BOOL hasFocus = TRUE;
          CHECK(SUCCEEDED(edit->get_CurrentHasKeyboardFocus(&hasFocus)) && !hasFocus);
          ComPtr<IUIAutomationTextRangeArray> shown;
          CHECK(SUCCEEDED(pattern->GetVisibleRanges(&shown)) && shown);
          int length = -1;
          CHECK(SUCCEEDED(shown->get_Length(&length)) && length == 0);
        };
        SendMessageW(hwnd, WM_WTSSESSION_CHANGE, WTS_REMOTE_DISCONNECT, 0);
        checkPaused();
        SendMessageW(hwnd, WM_WTSSESSION_CHANGE, WTS_SESSION_LOCK, 0);
        SendMessageW(hwnd, WM_POWERBROADCAST, PBT_APMSUSPEND, 0);
        SendMessageW(hwnd, WM_WTSSESSION_CHANGE, WTS_REMOTE_CONNECT, 0);
        checkPaused();
        SendMessageW(hwnd, WM_POWERBROADCAST, PBT_APMRESUMEAUTOMATIC, 0);
        checkPaused();
        SendMessageW(hwnd, WM_WTSSESSION_CHANGE, WTS_SESSION_UNLOCK, 0);
        BOOL paused = TRUE;
        for (int j = 0; j < pollAttempts && paused; ++j) {
          Sleep(pollIntervalMs);
          CHECK(SUCCEEDED(edit->get_CurrentIsOffscreen(&paused)));
        }
        CHECK(!paused && SendMessageW(native, EM_GETSEL, 0, 0) == MAKELONG(1, 3));
        CHECK(GetWindowTextW(native, buffer.data(), static_cast<int>(buffer.size())) == 3 &&
              std::wstring_view(buffer.data()) == L"日本語");
        CHECK(ShowWindowAsync(hwnd, SW_HIDE));
        BOOL hidden = FALSE;
        for (int j = 0; j < pollAttempts && !hidden; ++j) {
          Sleep(pollIntervalMs);
          CHECK(SUCCEEDED(edit->get_CurrentIsOffscreen(&hidden)));
        }
        CHECK(hidden);
        CHECK(ShowWindowAsync(hwnd, SW_SHOWNOACTIVATE));
        for (int j = 0; j < pollAttempts && hidden; ++j) {
          Sleep(pollIntervalMs);
          CHECK(SUCCEEDED(edit->get_CurrentIsOffscreen(&hidden)));
        }
        CHECK(!hidden);
      }
      if (correct)
        return;
      Sleep(pollIntervalMs);
    }
    Sleep(pollIntervalMs);
  }
  throw std::runtime_error("stale UIA edit value");
}
int main(int argc, char** argv) {
  const std::span args(argv, static_cast<size_t>(argc));
  bool visible = argc > 1 && std::string_view(args[1]) == "--visible";
  App app;
  auto view = std::make_shared<Sample>();
  std::jthread worker;
  bool passed = false;
  app.defer([&] {
    HWND h = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), findHost, reinterpret_cast<LPARAM>(&h));
    CHECK(h);
    stale(h);
    worker = std::jthread([&, h] {
      auto hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
      try {
        CHECK(SUCCEEDED(hr));
        client(h, visible);
        passed = true;
      } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
      }
      if (SUCCEEDED(hr))
        CoUninitialize();
      PostMessageW(h, WM_CLOSE, 0, 0);
    });
  });
  auto result = windows(false, !visible)->run(app, {view}, Mode::warp);
  worker.join();
  std::cout << "scroll=" << view->position << " UIA invokes=" << view->activated
            << " UTF-8 bytes=" << view->value.size() << "\n";
  return result || !passed || !view->selected || view->activated != 1 || view->value != "日本語";
}
