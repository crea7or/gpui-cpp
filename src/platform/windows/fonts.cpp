#include <array>
#define NOMINMAX
#include <windows.h>

// The following Windows SDK headers depend on windows.h.
#include <dwrite_3.h>
#include <gpui/desktop.h>
#include "../../cache_probe.h"
#include <wrl/client.h>

#include <cmath>
#include <cstring>
using Microsoft::WRL::ComPtr;
namespace gpui {
namespace fontLimits {
inline constexpr auto maxSize = 4096;
inline constexpr auto probePixels = 16;
inline constexpr auto lastScalar = 0x10ffff;
inline constexpr auto firstSurrogate = 0xd800;
inline constexpr auto lastSurrogate = 0xdfff;
inline constexpr auto familyUnits = 1024;
inline constexpr auto maxWeight = 999;
inline constexpr auto fontBytes = 67108864;
}  // namespace fontLimits
namespace {
void checked(HRESULT hr) {
  if (FAILED(hr))
    throw std::runtime_error("DirectWrite font HRESULT " + std::to_string(hr));
}
void check_size(float size) {
  if (!(size > 0 && size <= fontLimits::maxSize))
    throw std::invalid_argument("font size");
}
}  // namespace
std::string generic_font(GenericFont family) {
  switch (family) {
    case GenericFont::sans:
      return "Segoe UI";
    case GenericFont::serif:
      return "Times New Roman";
    case GenericFont::monospace:
      return "Consolas";
    case GenericFont::emoji:
      return "Segoe UI Emoji";
  }
  throw std::invalid_argument("generic font");
}
std::string fallback_family(char32_t point, std::span<const std::string> choices) {
  for (auto& name : choices) {
    try {
      if (WindowsFont(name).glyph(point, fontLimits::probePixels, false).index)
        return name;
    } catch (const std::invalid_argument&) {
      if (point > fontLimits::lastScalar || (point >= fontLimits::firstSurrogate && point <= fontLimits::lastSurrogate))
        throw;
    }
  }
  return {};
}
void prewarm_fonts(std::span<const std::string> families, float size) {
  static thread_local FontCatalog warm;
  const auto before = warm.size();
  warm.prewarm(families, size);
  if (auto* p = diagnostics::cacheProbe) {
    const auto added = warm.size() - before;
    p->prewarm.misses += added;
    p->prewarm.hits += families.size() - added;
    p->prewarm.retained(warm.size());
  }
}
struct WindowsFont::State {
  State(const State&) = delete;
  State& operator=(const State&) = delete;
  State(State&&) = delete;
  State& operator=(State&&) = delete;
  ComPtr<IDWriteFactory> factory;
  ComPtr<IDWriteInMemoryFontFileLoader> loader;
  ComPtr<IDWriteFontCollection1> collection;
  ComPtr<IDWriteFontFace> face;
  std::function<void(char32_t)> report;
  std::vector<std::weak_ptr<std::function<void(char32_t)>>> observers;
  State() {
    checked(DWriteCreateFactory(
        DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(factory.GetAddressOf())));
  }
  ~State() {
    face.Reset();
    collection.Reset();
    if (loader)
      factory->UnregisterFontFileLoader(loader.Get());
  }
};
WindowsFont::WindowsFont(std::string_view family, unsigned weight, bool italic) : state(std::make_shared<State>()) {
  if (family.empty() || family.size() > fontLimits::familyUnits || family.find(char(0)) != family.npos || weight < 1 ||
      weight > fontLimits::maxWeight)
    throw std::invalid_argument("font descriptor");
  int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, family.data(), int(family.size()), nullptr, 0);
  if (!length)
    throw std::invalid_argument("font family");
  std::wstring name(length, 0);
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, family.data(), int(family.size()), name.data(), length);
  ComPtr<IDWriteFontCollection> fonts;
  checked(state->factory->GetSystemFontCollection(&fonts));
  UINT32 index{};
  BOOL found{};
  checked(fonts->FindFamilyName(name.c_str(), &index, &found));
  if (!found) {
    ComPtr<IDWriteFactory6> newer;
    ComPtr<IDWriteFontCollection2> typographic;
    if (SUCCEEDED(state->factory.As(&newer)) &&
        SUCCEEDED(newer->GetSystemFontCollection(FALSE, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, &typographic))) {
      fonts = typographic;
      checked(fonts->FindFamilyName(name.c_str(), &index, &found));
    }
  }
  if (!found)
    throw std::invalid_argument("unknown font family");
  ComPtr<IDWriteFontFamily> group;
  checked(fonts->GetFontFamily(index, &group));
  ComPtr<IDWriteFont> font;
  checked(group->GetFirstMatchingFont(DWRITE_FONT_WEIGHT(weight),
                                      DWRITE_FONT_STRETCH_NORMAL,
                                      italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
                                      &font));
  checked(font->CreateFontFace(&state->face));
}
std::vector<std::string> WindowsFont::families(bool typographic) {
  State s;
  ComPtr<IDWriteFontCollection> fonts;
  ComPtr<IDWriteFactory6> modern;
  ComPtr<IDWriteFontCollection2> collection;
  if (typographic && SUCCEEDED(s.factory.As(&modern)) &&
      SUCCEEDED(modern->GetSystemFontCollection(FALSE, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, &collection)))
    fonts = collection;
  else
    checked(s.factory->GetSystemFontCollection(&fonts));
  std::vector<std::string> list;
  for (UINT32 i = 0; i < fonts->GetFontFamilyCount(); ++i) {
    ComPtr<IDWriteFontFamily> group;
    checked(fonts->GetFontFamily(i, &group));
    ComPtr<IDWriteLocalizedStrings> names;
    checked(group->GetFamilyNames(&names));
    UINT32 index = 0, length{};
    BOOL found{};
    checked(names->FindLocaleName(L"en-us", &index, &found));
    if (!found)
      index = 0;
    checked(names->GetStringLength(index, &length));
    std::wstring name(length + 1, 0);
    checked(names->GetString(index, name.data(), length + 1));
    int n = WideCharToMultiByte(CP_UTF8, 0, name.data(), int(length), nullptr, 0, nullptr, nullptr);
    if (n) {
      std::string value(n, 0);
      WideCharToMultiByte(CP_UTF8, 0, name.data(), int(length), value.data(), n, nullptr, nullptr);
      list.push_back(std::move(value));
    }
  }
  return list;
}
unsigned WindowsFont::face_index() const {
  return state->face->GetIndex();
}
WindowsFont::WindowsFont(std::span<const unsigned char> bytes, unsigned faceIndex) : state(std::make_shared<State>()) {
  if (bytes.empty() || bytes.size() > fontLimits::fontBytes)
    throw std::invalid_argument("font data");
  ComPtr<IDWriteFactory5> factory;
  checked(state->factory.As(&factory));
  checked(factory->CreateInMemoryFontFileLoader(&state->loader));
  checked(factory->RegisterFontFileLoader(state->loader.Get()));
  ComPtr<IDWriteFontFile> file;
  checked(state->loader->CreateInMemoryFontFileReference(
      factory.Get(), bytes.data(), UINT32(bytes.size()), nullptr, &file));
  BOOL supported{};
  DWRITE_FONT_FILE_TYPE type{};
  DWRITE_FONT_FACE_TYPE face{};
  UINT32 count{};
  checked(file->Analyze(&supported, &type, &face, &count));
  if (!supported || faceIndex >= count)
    throw std::invalid_argument("unsupported font");
  ComPtr<IDWriteFontSetBuilder1> builder;
  checked(factory->CreateFontSetBuilder(&builder));
  checked(builder->AddFontFile(file.Get()));
  ComPtr<IDWriteFontSet> set;
  checked(builder->CreateFontSet(&set));
  checked(factory->CreateFontCollectionFromFontSet(set.Get(), &state->collection));
  std::array files = {file.Get()};
  checked(state->factory->CreateFontFace(face, 1, files.data(), faceIndex, DWRITE_FONT_SIMULATIONS_NONE, &state->face));
}
void* WindowsFont::native_collection() const {
  return static_cast<IDWriteFontCollection*>(state->collection.Get());
}
std::string WindowsFont::family() const {
  ComPtr<IDWriteFontFace3> face;
  checked(state->face.As(&face));
  ComPtr<IDWriteLocalizedStrings> names;
  checked(face->GetFamilyNames(&names));
  UINT32 index = 0, n = 0;
  BOOL found{};
  checked(names->FindLocaleName(L"en-us", &index, &found));
  if (!found)
    index = 0;
  checked(names->GetStringLength(index, &n));
  std::wstring name(n + 1, 0);
  checked(names->GetString(index, name.data(), n + 1));
  int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, name.data(), int(n), nullptr, 0, nullptr, nullptr);
  if (!size)
    throw std::runtime_error("font family name");
  std::string result(size, 0);
  WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, name.data(), int(n), result.data(), size, nullptr, nullptr);
  return result;
}
FontFaceInfo FontFaceInfo::from_font_data(std::span<const unsigned char> bytes, unsigned face) {
  return WindowsFont(bytes, face).info();
}
bool WindowsFont::is_color_glyph(uint16_t glyph) const {
  ComPtr<IDWriteFontFace4> face;
  if (FAILED(state->face.As(&face)))
    return false;
  DWRITE_GLYPH_IMAGE_FORMATS formats{};
  if (FAILED(face->GetGlyphImageFormats(glyph, 1, UINT32_MAX, &formats)))
    return false;
  return (formats & (DWRITE_GLYPH_IMAGE_FORMATS_COLR | DWRITE_GLYPH_IMAGE_FORMATS_SVG | DWRITE_GLYPH_IMAGE_FORMATS_PNG |
                     DWRITE_GLYPH_IMAGE_FORMATS_JPEG | DWRITE_GLYPH_IMAGE_FORMATS_TIFF |
                     DWRITE_GLYPH_IMAGE_FORMATS_PREMULTIPLIED_B8G8R8A8)) != 0;
}
FontFaceInfo WindowsFont::info() const {
  ComPtr<IDWriteFontFace3> face;
  checked(state->face.As(&face));
  ComPtr<IDWriteFontFace4> formats;
  unsigned mask = SUCCEEDED(face.As(&formats)) ? unsigned(formats->GetGlyphImageFormats()) : 0;
  const unsigned bitmaps = DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_JPEG |
                           DWRITE_GLYPH_IMAGE_FORMATS_TIFF | DWRITE_GLYPH_IMAGE_FORMATS_PREMULTIPLIED_B8G8R8A8;
  return {family(),
          unsigned(face->GetWeight()),
          face->GetStyle() != DWRITE_FONT_STYLE_NORMAL,
          bool(face->IsMonospacedFont()),
          bool(face->IsColorFont()),
          bool(mask & bitmaps),
          bool(mask & DWRITE_GLYPH_IMAGE_FORMATS_COLR)};
}
FontId FontCatalog::add_font(std::span<const unsigned char> bytes, unsigned index) {
  WindowsFont face(bytes, index);
  auto info = face.info();
  auto key = std::tuple{info.family, info.weight, info.italic};
  FontId id{faces.size()};
  faces.push_back(std::move(face));
  try {
    observe_face();
    descriptors.insert_or_assign(std::move(key), id);
  } catch (...) {
    if (subscriptions.size() == faces.size())
      subscriptions.pop_back();
    faces.pop_back();
    throw;
  }
  return id;
}
std::vector<FontId> FontCatalog::add_fonts(std::span<const std::vector<unsigned char>> fonts) {
  // A malformed face must leave the catalog and previous IDs intact.
  auto staged = *this;
  std::vector<FontId> ids;
  for (auto& bytes : fonts)
    ids.push_back(staged.add_font(bytes));
  *this = std::move(staged);
  return ids;
}
FontId FontCatalog::resolve(std::string family, unsigned weight, bool italic) {
  auto descriptor = std::tuple{family, weight, italic};
  if (auto i = descriptors.find(descriptor); i != descriptors.end())
    return i->second;
  FontId id{faces.size()};
  faces.emplace_back(family, weight, italic);
  try {
    observe_face();
    descriptors.emplace(std::move(descriptor), id);
  } catch (...) {
    if (subscriptions.size() == faces.size())
      subscriptions.pop_back();
    faces.pop_back();
    throw;
  }
  return id;
}
std::optional<FontId> FontCatalog::fallback(char32_t point,
                                            std::span<const std::string> choices,
                                            FallbackClass spacing) {
  if (point > fontLimits::lastScalar || (point >= fontLimits::firstSurrogate && point <= fontLimits::lastSurrogate))
    throw std::invalid_argument("invalid scalar");
  for (auto& name : choices) {
    FontId id{};
    try {
      id = resolve(name);
    } catch (const std::invalid_argument&) {
      continue;
    }
    auto font = get(id);
    if (spacing != FallbackClass::any && font.info().monospaced != (spacing == FallbackClass::monospace))
      continue;
    if (font.glyph(point, fontLimits::probePixels, false).index)
      return id;
  }
  return {};
}
std::optional<FontId> FontCatalog::fallback_font(FontId base, char32_t point, std::span<const FontId> excluded) {
  auto baseInfo = get(base).info();
  auto accepts = [&](FontId id) {
    if (id == base || std::find(excluded.begin(), excluded.end(), id) != excluded.end())
      return false;
    return get(id).glyph(point, fontLimits::probePixels, false).index != 0;
  };
  const auto loaded = faces.size();
  for (size_t i = 0; i < loaded; ++i)
    if (accepts(FontId{i}))
      return FontId{i};
  for (auto family : {"Segoe UI", "Segoe UI Symbol", "Segoe UI Emoji", "Arial"}) {
    FontId id{};
    try {
      id = resolve(family, baseInfo.weight, baseInfo.italic);
    } catch (const std::invalid_argument&) {
      continue;
    }
    if (id.index >= loaded && accepts(id))
      return id;
  }
  return {};
}
void FontCatalog::prewarm(std::span<const std::string> families, float size) {
  check_size(size);
  for (auto& name : families)
    get(resolve(name)).glyph(U'M', size);
}
std::vector<unsigned char> WindowsFont::data() const {
  UINT32 count = 0;
  checked(state->face->GetFiles(&count, nullptr));
  if (count != 1)
    throw std::runtime_error("expected single font resource");
  ComPtr<IDWriteFontFile> file;
  checked(state->face->GetFiles(&count, file.GetAddressOf()));
  ComPtr<IDWriteFontFileLoader> loader;
  checked(file->GetLoader(&loader));
  const void* key = nullptr;
  UINT32 length = 0;
  checked(file->GetReferenceKey(&key, &length));
  ComPtr<IDWriteFontFileStream> stream;
  checked(loader->CreateStreamFromKey(key, length, &stream));
  UINT64 size = 0;
  checked(stream->GetFileSize(&size));
  if (size > fontLimits::fontBytes)
    throw std::length_error("font size");
  std::vector<unsigned char> result(static_cast<size_t>(size));
  const void* fragment = nullptr;
  void* context = nullptr;
  checked(stream->ReadFileFragment(&fragment, 0, size, &context));
  std::memcpy(result.data(), fragment, result.size());
  stream->ReleaseFileFragment(context);
  return result;
}
std::shared_ptr<std::function<void(char32_t)>> WindowsFont::observe_missing(std::function<void(char32_t)> cb) const {
  auto token = std::make_shared<std::function<void(char32_t)>>(std::move(cb));
  std::erase_if(state->observers, [](auto& p) {
    return p.expired();
  });
  state->observers.push_back(token);
  return token;
}
bool WindowsFont::color_glyph(char32_t point, unsigned pixels) const {
  auto index = glyph(point, float(pixels), false).index;
  if (!index)
    return false;
  ComPtr<IDWriteFontFace4> face;
  if (FAILED(state->face.As(&face)))
    return false;
  DWRITE_GLYPH_IMAGE_FORMATS mask{};
  checked(face->GetGlyphImageFormats(index, pixels, pixels, &mask));
  if ((mask & (DWRITE_GLYPH_IMAGE_FORMATS_COLR | DWRITE_GLYPH_IMAGE_FORMATS_SVG | DWRITE_GLYPH_IMAGE_FORMATS_PNG |
               DWRITE_GLYPH_IMAGE_FORMATS_JPEG | DWRITE_GLYPH_IMAGE_FORMATS_TIFF |
               DWRITE_GLYPH_IMAGE_FORMATS_PREMULTIPLIED_B8G8R8A8)) != 0)
    return true;
  // COLR layers are outlines. Some DirectWrite versions expose them only
  // through color run translation for the actual glyph.
  ComPtr<IDWriteFactory2> factory;
  if (FAILED(state->factory.As(&factory)))
    return false;
  DWRITE_GLYPH_RUN run{};
  run.fontFace = face.Get();
  run.fontEmSize = float(pixels);
  run.glyphCount = 1;
  run.glyphIndices = &index;
  ComPtr<IDWriteColorGlyphRunEnumerator> layers;
  auto hr = factory->TranslateColorGlyphRun(0, 0, &run, nullptr, DWRITE_MEASURING_MODE_NATURAL, nullptr, 0, &layers);
  if (hr == DWRITE_E_NOCOLOR)
    return false;
  checked(hr);
  BOOL more = FALSE;
  checked(layers->MoveNext(&more));
  return more != FALSE;
}
void WindowsFont::missing(std::function<void(char32_t)> f) const {
  state->report = std::move(f);
}
FontMetrics WindowsFont::metrics(float size) const {
  check_size(size);
  DWRITE_FONT_METRICS1 m{};
  ComPtr<IDWriteFontFace1> extended;
  checked(state->face.As(&extended));
  extended->GetMetrics(&m);
  float scale = size / static_cast<float>(m.designUnitsPerEm);
  return {static_cast<float>(m.ascent) * scale,
          static_cast<float>(m.descent) * scale,
          static_cast<float>(m.lineGap) * scale,
          static_cast<float>(m.underlinePosition) * scale,
          static_cast<float>(m.underlineThickness) * scale,
          static_cast<float>(m.capHeight) * scale,
          static_cast<float>(m.xHeight) * scale,
          m.designUnitsPerEm,
          {m.glyphBoxLeft * scale,
           -m.glyphBoxTop * scale,
           (m.glyphBoxRight - m.glyphBoxLeft) * scale,
           (m.glyphBoxTop - m.glyphBoxBottom) * scale}};
}
Glyph WindowsFont::glyph(char32_t code, float size, bool raster) const {
  check_size(size);
  if (code > fontLimits::lastScalar || (code >= fontLimits::firstSurrogate && code <= fontLimits::lastSurrogate))
    throw std::invalid_argument("scalar");
  auto keep = state;
  Glyph result{};
  UINT32 cp = code;
  checked(keep->face->GetGlyphIndices(&cp, 1, &result.index));
  if (!result.index) {
    auto listeners = keep->observers;
    if (auto callback = keep->report)
      callback(code);
    for (auto& weak : listeners)
      if (auto cb = weak.lock())
        (*cb)(code);
  }
  DWRITE_GLYPH_METRICS m{};
  DWRITE_FONT_METRICS font{};
  keep->face->GetMetrics(&font);
  checked(keep->face->GetDesignGlyphMetrics(&result.index, 1, &m, FALSE));
  float scale = size / static_cast<float>(font.designUnitsPerEm);
  result.advance = scale * static_cast<float>(m.advanceWidth);
  result.ink = {
      static_cast<float>(m.leftSideBearing) * scale,
      static_cast<float>((m.topSideBearing - m.verticalOriginY)) * scale,
      (float(m.advanceWidth) - static_cast<float>(m.leftSideBearing) - static_cast<float>(m.rightSideBearing)) * scale,
      (float(m.advanceHeight) - static_cast<float>(m.topSideBearing) - static_cast<float>(m.bottomSideBearing)) *
          scale};
  if (!raster)
    return result;
  DWRITE_GLYPH_RUN run{keep->face.Get(), size, 1, &result.index, &result.advance, nullptr, FALSE, 0};
  ComPtr<IDWriteGlyphRunAnalysis> analysis;
  checked(keep->factory->CreateGlyphRunAnalysis(
      &run, 1, nullptr, DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL, 0, 0, &analysis));
  RECT rect{};
  checked(analysis->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &rect));
  unsigned width = unsigned(rect.right - rect.left), height = unsigned(rect.bottom - rect.top);
  if (!width || !height)
    return result;
  if (width > Image::maxEdge || height > Image::maxEdge || size_t(width) * height > Image::maxPixels)
    throw std::length_error("glyph image");
  std::vector<unsigned char> rgb(width * height * 3), bgra(width * height * 4);
  checked(analysis->CreateAlphaTexture(DWRITE_TEXTURE_CLEARTYPE_3x1, &rect, rgb.data(), UINT32(rgb.size())));
  for (size_t i = 0; i < size_t(width) * height; ++i) {
    auto coverage = static_cast<unsigned char>((rgb[i * 3] + rgb[i * 3 + 1] + rgb[i * 3 + 2] + 1) / 3);
    std::fill_n(std::span(bgra).subspan(i * 4).data(), 4, coverage);
  }
  result.ink = {float(rect.left), float(rect.top), float(width), float(height)};
  result.coverage = std::make_shared<Image>(width, height, std::move(bgra));
  return result;
}
}  // namespace gpui
