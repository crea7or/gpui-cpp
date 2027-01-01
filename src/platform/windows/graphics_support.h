#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

// DirectWrite requires Windows SDK types.
#include <dwrite_3.h>
#include <wrl/client.h>
#include <gpui/text.h>
#include <gpui/desktop.h>
#include <sstream>
namespace gpui {
namespace hostMetrics {
inline constexpr auto bytesPerKiB = 1024;
inline constexpr auto maxFontWeight = 999;
inline constexpr auto textOverhang = 18;
inline constexpr auto underlineOffsetDivisor = 10;
inline constexpr auto underlineThicknessDivisor = 16;
inline constexpr auto shadowOffset = .6f, shadowOpacity = .45f;
inline constexpr auto editLineHeight = 19;
inline constexpr auto utf8ScalarBytes = 4;
inline constexpr auto dropInset = 16;
inline constexpr auto labelInset = 12;
inline constexpr auto firstPrintable = 32;
inline constexpr auto candidateLists = 32;
inline constexpr auto editorHorizontalPadding = 12;
inline constexpr auto editorVerticalPadding = 8;
inline constexpr auto editorLeft = 6;
inline constexpr auto tooltipMaxWidth = 320;
inline constexpr auto pathCapacity = 32768;
inline constexpr auto timerPeriodMs = 16;
inline constexpr auto scrollRange = 1e9;
inline constexpr auto scrollStep = 42;
inline constexpr auto textExtent = 1000000.f;
inline constexpr auto menuCommandLimit = 0x6000;
inline constexpr auto maxCaptureEdge = 16384;
}  // namespace hostMetrics
inline constexpr uint32_t defaultTextColor = 0xf3f7fb;
inline constexpr uint32_t probeBackground = 0x226688;
// Render caches always keep what the current frame draws. These are the least
// amounts of hidden content they keep for reuse. Larger windows keep more.
inline constexpr size_t reserveBytes = 16 * 1024 * 1024;
inline constexpr size_t reservePages = 8, reserveLabels = 8192, reserveSprites = 128;
inline constexpr float unboundedTextHeight = 1e7f;
inline constexpr unsigned maxScalar = 0x10ffff, highStart = 0xd800, lowStart = 0xdc00, lowEnd = 0xdfff,
                          supplementaryStart = 0x10000;
inline constexpr unsigned payloadBits = 10, payloadMask = (1u << payloadBits) - 1;
inline constexpr LPARAM keyRepeatMask = static_cast<LPARAM>(KF_REPEAT) << 16;
inline constexpr int keyDownMask = 0x8000;
namespace win_graphics {
using Microsoft::WRL::ComPtr;
struct GraphicsError : std::runtime_error {
  HRESULT code;
  GraphicsError(HRESULT value, const std::string& info) : std::runtime_error(info), code(value) {}
};
inline void check(HRESULT hr) {
  if (FAILED(hr)) {
    std::ostringstream s;
    s << "graphics HRESULT 0x" << std::hex << hr;
    throw GraphicsError(hr, s.str());
  }
}
// Most text is ASCII, where every byte is one UTF-16 unit.
inline std::string utf8(std::wstring_view data) {
  if (data.size() > INT_MAX)
    throw std::length_error("text too long");
  int length = int(data.size());
  int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, data.data(), length, nullptr, 0, nullptr, nullptr);
  if (!size && length)
    throw std::invalid_argument("incomplete UTF-16");
  std::string output(size, 0);
  if (size)
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, data.data(), length, output.data(), size, nullptr, nullptr);
  return output;
}
inline bool ascii(std::string_view text) {
  return std::ranges::all_of(text, [](char c) {
    return static_cast<unsigned char>(c) < 0x80;
  });
}
inline std::wstring wide(const std::string& t) {
  if (t.size() > INT_MAX)
    throw std::length_error("text too long");
  if (ascii(t))
    return {t.begin(), t.end()};
  int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, t.data(), int(t.size()), nullptr, 0);
  if (!n && !t.empty())
    throw std::invalid_argument("invalid UTF-8");
  std::wstring s(n, 0);
  if (n)
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, t.data(), int(t.size()), s.data(), n);
  return s;
}
// Text for display only. Windows replaces each malformed sequence with U+FFFD,
// so a damaged file name cannot end the session. Shaping stays strict, because
// its byte offsets refer to the original string.
inline std::wstring display(const std::string& t) {
  if (t.size() > INT_MAX)
    throw std::length_error("text too long");
  if (ascii(t))
    return {t.begin(), t.end()};
  int n = MultiByteToWideChar(CP_UTF8, 0, t.data(), int(t.size()), nullptr, 0);
  std::wstring s(n, 0);
  if (n)
    MultiByteToWideChar(CP_UTF8, 0, t.data(), int(t.size()), s.data(), n);
  return s;
}
inline std::string repaired(const std::string& t) {
  if (t.size() > INT_MAX || ascii(t) ||
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, t.data(), int(t.size()), nullptr, 0))
    return t;
  auto text = display(t);
  int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
  std::string result(n, 0);
  WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), result.data(), n, nullptr, nullptr);
  return result;
}
inline ComPtr<IDWriteFactory> writeFactory() {
  ComPtr<IUnknown> object;
  check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), object.GetAddressOf()));
  ComPtr<IDWriteFactory> factory;
  check(object.As(&factory));
  return factory;
}
inline ComPtr<IDWriteTextFormat> defaultFormat(IDWriteFactory& factory) {
  ComPtr<IDWriteTextFormat> font;
  check(factory.CreateTextFormat(L"Segoe UI",
                                 nullptr,
                                 DWRITE_FONT_WEIGHT_NORMAL,
                                 DWRITE_FONT_STYLE_NORMAL,
                                 DWRITE_FONT_STRETCH_NORMAL,
                                 uiDefaults::fontSize,
                                 L"en-US",
                                 &font));
  return font;
}
std::vector<bool> graphemes(std::wstring_view input);
void check_exhaustion();
}  // namespace win_graphics
}  // namespace gpui
