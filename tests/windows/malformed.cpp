// Reads clipboard data that other programs can write but UTF-8 cannot represent.
// Uses a private window station, so the user's clipboard stays untouched.
#define NOMINMAX
#include <windows.h>

#include <gpui/application.h>
#include <gpui/windows_application.h>
#include <shlobj.h>

#include <cstring>
#include <iostream>
using namespace gpui;
namespace {
void expect(bool ok, const char* message) {
  if (!ok)
    throw std::runtime_error(message);
}
HGLOBAL block(const void* data, size_t bytes) {
  auto memory = GlobalAlloc(GHND, bytes);
  expect(memory != nullptr, "clipboard memory");
  std::memcpy(GlobalLock(memory), data, bytes);
  GlobalUnlock(memory);
  return memory;
}
HGLOBAL text(std::wstring_view value) {
  std::wstring data(value);
  return block(data.c_str(), (data.size() + 1) * sizeof(wchar_t));
}
HGLOBAL files(std::initializer_list<std::wstring_view> names) {
  std::wstring list;
  for (auto name : names)
    list.append(name).push_back(L'\0');
  list.push_back(L'\0');
  DROPFILES header{};
  header.pFiles = sizeof header;
  header.fWide = TRUE;
  std::vector<char> data(sizeof header + list.size() * sizeof(wchar_t));
  std::memcpy(data.data(), &header, sizeof header);
  std::memcpy(std::span(data).subspan(sizeof header).data(), list.data(), list.size() * sizeof(wchar_t));
  return block(data.data(), data.size());
}
struct Owner {
  HWND hwnd = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
  Owner() { expect(hwnd != nullptr, "clipboard owner"); }
  Owner(const Owner&) = delete;
  Owner& operator=(const Owner&) = delete;
  Owner(Owner&&) = delete;
  Owner& operator=(Owner&&) = delete;
  ~Owner() { DestroyWindow(hwnd); }
  void put(std::initializer_list<std::pair<UINT, HGLOBAL>> formats) const {
    expect(OpenClipboard(hwnd) != FALSE, "open private clipboard");
    EmptyClipboard();
    bool stored = true;
    for (auto [format, memory] : formats)
      stored = SetClipboardData(format, memory) && stored;
    CloseClipboard();
    expect(stored, "store private clipboard");
  }
};
}  // namespace
int main() try {
  auto station = CreateWindowStationW(nullptr, 0, WINSTA_ALL_ACCESS, nullptr);
  expect(station && station != GetProcessWindowStation() && SetProcessWindowStation(station), "private station");
  auto desktop = CreateDesktopW(L"malformed", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  expect(desktop && SetThreadDesktop(desktop), "private desktop");
  App app;
  auto& windowsApp = WindowsApplication::get(app);
  Owner owner;
  owner.put({{CF_UNICODETEXT, text(L"he\xd83dllo")}});
  expect(windowsApp.read_from_clipboard().text == "he\xef\xbf\xbdllo", "half an emoji becomes a replacement character");
  const auto item = app.read_clipboard();
  expect(item && item->native().text == "he\xef\xbf\xbdllo", "portable clipboard read");
  owner.put({{CF_UNICODETEXT, text(L"hello")}, {CF_HDROP, files({L"C:\\a\xd800.txt", L"C:\\例.txt"})}});
  const auto mixed = windowsApp.read_from_clipboard();
  expect(mixed.text == "hello", "text survives an unusual file name");
  expect(mixed.paths == std::vector<std::string>{"C:\\\xe4\xbe\x8b.txt"}, "only representable paths are returned");
  return 0;
} catch (const std::exception& e) {
  std::cerr << e.what() << "\n";
  return 1;
}
