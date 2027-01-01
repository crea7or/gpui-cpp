#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
namespace gpui::win_unicode {
enum class Policy { strict, replace };
inline bool ascii(std::string_view text) {
  return std::ranges::all_of(text, [](char c) {
    return static_cast<unsigned char>(c) < 0x80;
  });
}
inline std::wstring decode(std::string_view text, Policy policy) {
  if (text.size() > INT_MAX)
    throw std::length_error("text too long");
  if (ascii(text))
    return {text.begin(), text.end()};
  const DWORD flags = policy == Policy::strict ? MB_ERR_INVALID_CHARS : 0;
  auto convert = [&](wchar_t* out, int count) {
    return MultiByteToWideChar(CP_UTF8, flags, text.data(), int(text.size()), out, count);
  };
  const int n = convert(nullptr, 0);
  if (!n)
    throw std::invalid_argument("invalid UTF-8");
  std::wstring result(n, 0);
  if (convert(result.data(), n) != n)
    throw std::runtime_error("UTF-8 conversion");
  return result;
}
inline std::wstring wide(std::string_view text) {
  return decode(text, Policy::strict);
}
inline std::wstring display(std::string_view text) {
  return decode(text, Policy::replace);
}
inline std::string encode(std::wstring_view text, Policy policy) {
  if (text.empty())
    return {};
  if (text.size() > INT_MAX)
    throw std::length_error("text too long");
  const DWORD flags = policy == Policy::strict ? WC_ERR_INVALID_CHARS : 0;
  auto convert = [&](char* out, int count) {
    return WideCharToMultiByte(CP_UTF8, flags, text.data(), int(text.size()), out, count, nullptr, nullptr);
  };
  const int n = convert(nullptr, 0);
  if (!n)
    throw std::invalid_argument("incomplete UTF-16");
  std::string result(n, 0);
  if (convert(result.data(), n) != n)
    throw std::runtime_error("UTF-16 conversion");
  return result;
}
inline std::string utf8(std::wstring_view text) {
  return encode(text, Policy::strict);
}
// Text from other programs can contain half a surrogate pair.
inline std::string shown(std::wstring_view text) {
  return encode(text, Policy::replace);
}
// Windows allows file names that UTF-8 cannot represent. A replacement
// character would name another file, so such a name has no path.
inline std::optional<std::string> path(std::wstring_view name) {
  try {
    return utf8(name);
  } catch (const std::invalid_argument&) {
    return {};
  }
}
inline std::string repaired(const std::string& t) {
  if (t.size() > INT_MAX || ascii(t) ||
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, t.data(), int(t.size()), nullptr, 0))
    return t;
  return utf8(display(t));
}
}  // namespace gpui::win_unicode
