#pragma once
#include "unicode.h"
#include <dwrite.h>
#include <wrl/client.h>
#include <vector>
namespace gpui::win_fonts {
// The caller chooses the factory, collection model and error domain.
template <class Check>
std::wstring localized(IDWriteLocalizedStrings& names, Check check) {
  UINT32 index = 0, length = 0;
  BOOL found = FALSE;
  check(names.FindLocaleName(L"en-us", &index, &found));
  if (!found)
    index = 0;
  check(names.GetStringLength(index, &length));
  if (length > INT_MAX)
    throw std::length_error("font family name");
  std::wstring name(size_t(length) + 1, 0);
  check(names.GetString(index, name.data(), length + 1));
  name.resize(length);
  return name;
}
template <class Check>
std::vector<std::string> families(IDWriteFontCollection& fonts, Check check, win_unicode::Policy policy) {
  std::vector<std::string> result;
  const auto count = fonts.GetFontFamilyCount();
  result.reserve(count);
  for (UINT32 i = 0; i < count; ++i) {
    Microsoft::WRL::ComPtr<IDWriteFontFamily> family;
    check(fonts.GetFontFamily(i, &family));
    Microsoft::WRL::ComPtr<IDWriteLocalizedStrings> names;
    check(family->GetFamilyNames(&names));
    auto name = win_unicode::encode(localized(*names.Get(), check), policy);
    if (!name.empty() || policy == win_unicode::Policy::strict)
      result.push_back(std::move(name));
  }
  return result;
}
}  // namespace gpui::win_fonts
