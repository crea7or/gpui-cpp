#define NOMINMAX
#include <windows.h>

// The following Windows SDK headers depend on windows.h.
#include <compressapi.h>
#include <d2d1_3.h>
#include <d3d11.h>
#include <dwrite.h>
#include <gpui/desktop.h>
#include <gpui/image_frames.h>
#include <gpui/ui.h>
#include <gpui/windows_graphics.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <wincrypt.h>
#include <wrl/client.h>
#include <xmllite.h>

#include <cmath>
#include "../../cache_probe.h"
#include <clocale>
#include <cstring>
#include <locale>
#include <memory>
#include <sstream>
#include <unordered_set>
using Microsoft::WRL::ComPtr;
namespace gpui {
namespace decoderLimits {
inline constexpr auto rowsPerBatch = 64u;
inline constexpr auto svgBytes = 1048576;
inline constexpr auto maxPreviewSide = 1024u;
inline constexpr auto gifFrames = 512;
inline constexpr auto gifPixels = 16777216;
inline constexpr auto iconBytes = 32768;
inline constexpr auto pathCommands = 65536;
inline constexpr auto flatteningTolerance = 0.25f;
inline constexpr auto svgLabels = 1024;
inline constexpr auto maxFontSize = 4096;
inline constexpr auto textUnits = 1048576;

}  // namespace decoderLimits
namespace {
constexpr int maxRasterEdge = Image::maxEdge, maxRasterPixels = Image::maxPixels;
void require(HRESULT hr) {
  if (FAILED(hr))
    throw std::runtime_error("image HRESULT " + std::to_string(hr));
}
struct Apartment {
  Apartment(const Apartment&) = delete;
  Apartment& operator=(const Apartment&) = delete;
  Apartment(Apartment&&) = delete;
  Apartment& operator=(Apartment&&) = delete;
  HRESULT status = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  Apartment() {
    if (status != RPC_E_CHANGED_MODE)
      require(status);
  }
  ~Apartment() {
    if (SUCCEEDED(status))
      CoUninitialize();
  }
};
Bitmap read_pixels(
    ID3D11DeviceContext& context, ID3D11Texture2D* source, ID3D11Texture2D* staging, unsigned w, unsigned h) {
  context.CopyResource(staging, source);
  std::vector<unsigned char> data(size_t(w) * h * 4);
  D3D11_MAPPED_SUBRESOURCE mapped{};
  require(context.Map(staging, 0, D3D11_MAP_READ, 0, &mapped));
  for (unsigned y = 0; y < h; y++)
    std::memcpy(std::span(data).subspan(size_t(y) * 4 * w).data(),
                std::span(static_cast<const unsigned char*>(mapped.pData), size_t(h) * mapped.RowPitch)
                    .subspan(size_t(y) * mapped.RowPitch)
                    .data(),
                size_t(w) * 4);
  context.Unmap(staging, 0);
  return std::make_shared<Image>(w, h, std::move(data));
}
ComPtr<ID3D11Texture2D> staging_for(ID3D11Device& device, ID3D11Texture2D* source) {
  D3D11_TEXTURE2D_DESC desc{};
  source->GetDesc(&desc);
  desc.BindFlags = 0;
  desc.MiscFlags = 0;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> copy;
  require(device.CreateTexture2D(&desc, nullptr, &copy));
  return copy;
}
// What one drawing needs besides the device.
struct RasterSurface {
  unsigned width = 0, height = 0;
  ComPtr<ID2D1DeviceContext> context;
  ComPtr<ID3D11Texture2D> texture, staging;
};
// Software device for vector images. Creating one costs milliseconds, far more
// than drawing an icon.
struct RasterDevice {
  ComPtr<ID3D11Device> gpu;
  ComPtr<ID3D11DeviceContext> immediate;
  ComPtr<ID2D1Device> d2;
  RasterDevice() {
    require(D3D11CreateDevice(nullptr,
                              D3D_DRIVER_TYPE_WARP,
                              nullptr,
                              D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                              nullptr,
                              0,
                              D3D11_SDK_VERSION,
                              &gpu,
                              nullptr,
                              &immediate));
    ComPtr<IDXGIDevice> dxgi;
    require(gpu.As(&dxgi));
    require(D2D1CreateDevice(dxgi.Get(), nullptr, &d2));
  }
  ComPtr<ID2D1DeviceContext> context() const {
    ComPtr<ID2D1DeviceContext> result;
    require(d2->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &result));
    result->SetDpi(USER_DEFAULT_SCREEN_DPI, USER_DEFAULT_SCREEN_DPI);
    return result;
  }
  ComPtr<ID3D11Texture2D> target(ID2D1DeviceContext& context, unsigned w, unsigned h) const {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = w;
    desc.Height = h;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> texture;
    require(gpu->CreateTexture2D(&desc, nullptr, &texture));
    ComPtr<IDXGISurface> surface;
    require(texture.As(&surface));
    ComPtr<ID2D1Bitmap1> bitmap;
    auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET,
                                         D2D1::PixelFormat(desc.Format, D2D1_ALPHA_MODE_PREMULTIPLIED));
    require(context.CreateBitmapFromDxgiSurface(surface.Get(), &props, &bitmap));
    context.SetTarget(bitmap.Get());
    return texture;
  }
  // Icons usually share a size, so the last small surface is kept. A drawing
  // that fails does not return its surface.
  RasterSurface take(unsigned w, unsigned h) {
    const bool reuse = kept.context && kept.width == w && kept.height == h;
    if (auto* p = diagnostics::cacheProbe)
      p->surfaces.lookup(reuse);
    if (reuse)
      return std::exchange(kept, {});
    release();
    RasterSurface result{w, h, context(), {}, {}};
    result.texture = target(*result.context.Get(), w, h);
    result.staging = staging_for(*gpu.Get(), result.texture.Get());
    return result;
  }
  void keep(RasterSurface surface) {
    if (size_t(surface.width) * surface.height <= keptPixels)
      kept = std::move(surface);
  }
  // Drop references that the last copy and draw still hold.
  void release() {
    kept = {};
    immediate->ClearState();
    immediate->Flush();
  }
  size_t retained() const { return size_t(kept.width) * kept.height * 8; }
  bool idle_ready() const { return kept.context != nullptr; }

 private:
  static constexpr size_t keptPixels = 256 * 256;
  RasterSurface kept;
};
// Lends each device to one owner at a time, on any thread. Idle devices are
// kept for the life of the process: releasing them during static destruction
// or thread exit could wait on driver threads under the loader lock.
class RasterLease {
  struct Pool {
    std::mutex mutex;
    std::vector<std::unique_ptr<RasterDevice>> idle;
  };
  static constexpr size_t idleLimit = 2;
  static Pool& pool() {
    static auto& shared = *new Pool;
    return shared;
  }
  std::unique_ptr<RasterDevice> device;

 public:
  RasterLease() {
    {
      auto& shared = pool();
      std::lock_guard guard(shared.mutex);
      if (auto* p = diagnostics::cacheProbe)
        p->devices.lookup(!shared.idle.empty());
      if (!shared.idle.empty()) {
        device = std::move(shared.idle.back());
        shared.idle.pop_back();
      }
    }
    if (!device)
      device = std::make_unique<RasterDevice>();
  }
  RasterLease(const RasterLease&) = delete;
  RasterLease& operator=(const RasterLease&) = delete;
  RasterLease(RasterLease&&) = delete;
  RasterLease& operator=(RasterLease&&) = delete;
  ~RasterLease() {
    if (FAILED(device->gpu->GetDeviceRemovedReason()))
      return;
    if (!device->idle_ready())
      device->release();
    auto& shared = pool();
    std::lock_guard guard(shared.mutex);
    if (shared.idle.size() < idleLimit)
      shared.idle.push_back(std::move(device));
    if (auto* p = diagnostics::cacheProbe) {
      p->devices.retained(shared.idle.size());
      p->surfaces.retained(0);
      for (auto& idle : shared.idle)
        if (idle->idle_ready()) {
          ++p->surfaces.entries;
          p->surfaces.bytes += idle->retained();
        }
    }
  }
  RasterDevice* operator->() const { return device.get(); }
};
void dimensions(unsigned w, unsigned h) {
  if (!w || !h || w > maxRasterEdge || h > maxRasterEdge || size_t(w) * h > maxRasterPixels)
    throw std::invalid_argument("invalid image dimensions");
}
ComPtr<IStream> stream(const unsigned char* data, size_t size) {
  if (!size || size > ImageRequest::maxBytes)
    throw std::invalid_argument("empty or oversized image");
  ComPtr<IStream> input;
  input.Attach(SHCreateMemStream(data, UINT(size)));
  if (!input)
    throw std::bad_alloc();
  return input;
}
}  // namespace
Bitmap decode_png(std::span<const unsigned char> bytes) {
  return decode_png(bytes, {});
}
static Bitmap decode_wic(std::span<const unsigned char> bytes,
                         std::stop_token stop,
                         std::function<void(unsigned, unsigned)> progress,
                         bool pngOnly,
                         DecodeLimits limits) {
  if (bytes.size() > limits.bytes)
    throw std::length_error("compressed bytes");
  if (stop.stop_requested())
    return {};
  Apartment com;
  auto input = stream(bytes.data(), bytes.size());
  ComPtr<IWICImagingFactory> factory;
  require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)));
  ComPtr<IWICBitmapDecoder> decoder;
  GUID format = GUID_ContainerFormatPng;
  if (!pngOnly) {
    auto prefix = [&](std::initializer_list<unsigned char> p) {
      return bytes.size() >= p.size() && std::equal(p.begin(), p.end(), bytes.begin());
    };
    if (prefix({'R', 'I', 'F', 'F'}) && bytes.size() >= 12 && std::memcmp(bytes.data() + 8, "WEBP", 4) == 0)
      format = GUID_ContainerFormatWebp;
    else if (prefix({0xff, 0xd8}))
      format = GUID_ContainerFormatJpeg;
    else if (prefix({'B', 'M'}))
      format = GUID_ContainerFormatBmp;
    else if (prefix({'G', 'I', 'F'}))
      format = GUID_ContainerFormatGif;
    else if (prefix({0, 0, 1, 0}))
      format = GUID_ContainerFormatIco;
    else if (prefix({'M', 'M'}) || prefix({'I', 'I'}))
      format = GUID_ContainerFormatTiff;
  }
  require(factory->CreateDecoder(format, nullptr, &decoder));
  require(decoder->Initialize(input.Get(), WICDecodeMetadataCacheOnDemand));
  ComPtr<IWICBitmapFrameDecode> frame;
  require(decoder->GetFrame(0, &frame));
  UINT w{}, h{};
  require(frame->GetSize(&w, &h));
  dimensions(w, h);
  if (w > limits.dimension || h > limits.dimension || size_t(w) * h > limits.pixels)
    throw std::length_error("decoded pixels");
  ComPtr<IWICFormatConverter> converted;
  require(factory->CreateFormatConverter(&converted));
  require(converted->Initialize(
      frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
  std::vector<unsigned char> data(size_t(w) * h * 4);
  // Allow a worker to abandon a large decode without publishing partial pixels.
  for (UINT row = 0; row < h;) {
    if (stop.stop_requested())
      return {};
    auto rows = std::min(decoderLimits::rowsPerBatch, h - row);
    WICRect rect{0, INT(row), INT(w), INT(rows)};
    require(converted->CopyPixels(&rect, w * 4, rows * w * 4, std::span(data).subspan(size_t(row) * w * 4).data()));
    row += rows;
    if (progress)
      progress(row, h);
  }
  if (stop.stop_requested())
    return {};
  if (format == GUID_ContainerFormatJpeg || format == GUID_ContainerFormatTiff) {
    ComPtr<IWICMetadataQueryReader> reader;
    if (SUCCEEDED(frame->GetMetadataQueryReader(&reader))) {
      PROPVARIANT orientation{};
      auto key = format == GUID_ContainerFormatJpeg ? L"/app1/ifd/{ushort=274}" : L"/ifd/{ushort=274}";
      if (SUCCEEDED(reader->GetMetadataByName(key, &orientation))) {
        auto value = orientation.vt == VT_UI2 ? orientation.uiVal : 1;
        PropVariantClear(&orientation);
        if (value >= 2 && value <= 8) {
          std::vector<unsigned char> rotated(data.size());
          for (unsigned y = 0; y < h; y++)
            for (unsigned x = 0; x < w; x++) {
              auto u = (value == 2 || value == 3 || value == 7 || value == 8) ? w - 1 - x : x;
              auto v = (value == 3 || value == 4 || value == 6 || value == 7) ? h - 1 - y : y;
              auto dest = value >= 5 ? u * h + v : v * w + u;
              std::copy_n(
                  std::span(data).subspan(4 * (y * w + x)).data(), 4, std::span(rotated).subspan(4 * dest).data());
            }
          if (value >= 5)
            std::swap(w, h);
          data.swap(rotated);
        }
      }
    }
  }
  return std::make_shared<Image>(w, h, std::move(data));
}
Bitmap decode_png(std::span<const unsigned char> bytes,
                  std::stop_token stop,
                  std::function<void(unsigned, unsigned)> progress) {
  return decode_wic(bytes, stop, std::move(progress), true, {});
}
static std::vector<ImageFrame> gif_frames(std::span<const unsigned char>, bool);
Bitmap decode_platform_image(std::span<const unsigned char> bytes, std::stop_token stop, DecodeLimits limits) {
  if (bytes.size() >= 10 && !std::memcmp(bytes.data(), "GIF", 3)) {
    auto w = unsigned(bytes[6]) + (unsigned(bytes[7]) << 8), h = unsigned(bytes[8]) + (unsigned(bytes[9]) << 8);
    if (w > limits.dimension || h > limits.dimension || size_t(w) * h > limits.pixels)
      throw std::length_error("GIF canvas");
    auto frames = gif_frames(bytes, true);
    return stop.stop_requested() ? Bitmap{} : frames.at(0).image;
  }
  if (bytes.size() >= 30 && !std::memcmp(bytes.data(), "RIFF", 4) && !std::memcmp(bytes.data() + 8, "WEBPVP8X", 8)) {
    auto extent = [&](size_t p) {
      return 1u + bytes[p] + (unsigned(bytes[p + 1]) << 8) + (unsigned(bytes[p + 2]) << 16);
    };
    auto w = extent(24), h = extent(27);
    if (w > limits.dimension || h > limits.dimension || uint64_t(w) * h > limits.pixels)
      throw std::length_error("WebP canvas");
  }
  return decode_wic(bytes, stop, {}, false, limits);
}
AtlasTile SpriteAtlas::svg(std::string_view source, unsigned w, unsigned h) {
  if (source.size() > decoderLimits::svgBytes || !w || !h)
    throw std::invalid_argument("SVG size");
  auto limit = std::min(side, decoderLimits::maxPreviewSide);
  if (std::max(w, h) > limit) {
    double scale = double(limit) / std::max(w, h);
    w = std::max(1u, unsigned(std::round(w * scale)));
    h = std::max(1u, unsigned(std::round(h * scale)));
  }
  return insert(
      "svg:" + std::to_string(w) + ":" + std::to_string(h) + ":" + std::string(source), TextureKind::mask, [&] {
        return svg_mask(source, w, h);
      });
}
Bitmap svg_mask(std::string_view source, unsigned w, unsigned h, unsigned factor) {
  if (!factor || factor > 4 || w > maxRasterEdge / factor || h > maxRasterEdge / factor)
    throw std::invalid_argument("SVG scale");
  auto bitmap = rasterize_svg(source, w * factor, h * factor);
  std::vector<unsigned char> pixels(4 * w * h);
  for (unsigned y = 0; y < h; y++)
    for (unsigned x = 0; x < w; x++) {
      unsigned a = 0;
      for (unsigned j = 0; j < factor; j++)
        for (unsigned i = 0; i < factor; i++)
          a += bitmap->bgra[4 * ((y * factor + j) * bitmap->width + x * factor + i) + 3];
      std::fill_n(
          std::span(pixels).subspan(4 * (y * w + x)).data(), 4, static_cast<unsigned char>(a / (factor * factor)));
    }
  return std::make_shared<Image>(w, h, std::move(pixels));
}
std::vector<ImageFrame> decode_gif(std::span<const unsigned char> bytes) {
  return gif_frames(bytes, false);
}
static std::vector<ImageFrame> gif_frames(std::span<const unsigned char> bytes, bool firstOnly) {
  Apartment com;
  auto input = stream(bytes.data(), bytes.size());
  ComPtr<IWICImagingFactory> factory;
  require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)));
  ComPtr<IWICBitmapDecoder> decoder;
  require(factory->CreateDecoder(GUID_ContainerFormatGif, nullptr, &decoder));
  require(decoder->Initialize(input.Get(), WICDecodeMetadataCacheOnDemand));
  auto number = [](IWICMetadataQueryReader* reader, LPCWSTR key, UINT fallback = 0) -> UINT {
    PROPVARIANT value{};
    if (FAILED(reader->GetMetadataByName(key, &value)))
      return fallback;
    UINT result = value.vt == VT_UI2 ? value.uiVal : value.vt == VT_UI1 ? value.bVal : fallback;
    PropVariantClear(&value);
    return result;
  };
  ComPtr<IWICMetadataQueryReader> info;
  require(decoder->GetMetadataQueryReader(&info));
  auto w = number(info.Get(), L"/logscrdesc/Width"), h = number(info.Get(), L"/logscrdesc/Height");
  dimensions(w, h);
  UINT count = 0;
  require(decoder->GetFrameCount(&count));
  if (firstOnly && count)
    count = 1;
  if (!count || count > decoderLimits::gifFrames || size_t(w) * h * count > decoderLimits::gifPixels)
    throw std::invalid_argument("GIF frame budget");
  std::vector<unsigned char> canvas(size_t(w) * h * 4);
  std::vector<ImageFrame> frames;
  for (UINT i = 0; i < count; ++i) {
    ComPtr<IWICBitmapFrameDecode> frame;
    require(decoder->GetFrame(i, &frame));
    ComPtr<IWICMetadataQueryReader> meta;
    require(frame->GetMetadataQueryReader(&meta));
    auto left = number(meta.Get(), L"/imgdesc/Left"), top = number(meta.Get(), L"/imgdesc/Top");
    auto delay = number(meta.Get(), L"/grctlext/Delay", 10), disposal = number(meta.Get(), L"/grctlext/Disposal");
    UINT fw{}, fh{};
    require(frame->GetSize(&fw, &fh));
    if (!fw || !fh || left >= w || top >= h || fw > w - left || fh > h - top)
      throw std::invalid_argument("GIF rectangle");
    ComPtr<IWICBitmapSource> source;
    require(WICConvertBitmapSource(GUID_WICPixelFormat32bppPBGRA, frame.Get(), &source));
    std::vector<unsigned char> data(size_t(fw) * fh * 4);
    require(source->CopyPixels(nullptr, fw * 4, UINT(data.size()), data.data()));
    auto composed = canvas;
    for (UINT y = 0; y < fh; ++y)
      for (UINT x = 0; x < fw; ++x) {
        auto dest = 4 * ((top + y) * w + left + x), src = 4 * (y * fw + x);
        if (data[src + 3])
          std::copy_n(std::span(data).subspan(src).data(), 4, std::span(composed).subspan(dest).data());
        if (disposal == 2)
          std::fill_n(std::span(canvas).subspan(dest).data(), 4, static_cast<unsigned char>(0));
      }
    if (disposal != 2 && disposal != 3)
      canvas = composed;
    frames.push_back({std::make_shared<Image>(w, h, std::move(composed)), Tick(std::max(1u, delay) * 10)});
  }
  return frames;
}
// Worker-owned surfaces outlive no draw calls. Only immutable pixels escape.
template <class Draw>
static Bitmap rasterize(unsigned w, unsigned h, Draw draw) {
  dimensions(w, h);
  RasterLease raster;
  auto surface = raster->take(w, h);
  auto& context = surface.context;
  context->BeginDraw();
  context->Clear(D2D1::ColorF(0u, 0.f));
  draw(context);
  require(context->EndDraw());
  auto result = read_pixels(*raster->immediate.Get(), surface.texture.Get(), surface.staging.Get(), w, h);
  raster->keep(std::move(surface));
  return result;
}
// A single raw MSZIP block supports compact gzip icons up to 32 KiB.
static std::string svg_icon(std::string_view gzip) {
  if (gzip.size() < 18 || gzip.size() > decoderLimits::iconBytes || gzip[2] != 8 || gzip[3] != 0)
    throw std::invalid_argument("gzip icon header");
  uint32_t n{}, crc{};
  std::memcpy(&n, gzip.data() + gzip.size() - 4, 4);
  std::memcpy(&crc, gzip.data() + gzip.size() - 8, 4);
  if (!n || n > decoderLimits::iconBytes)
    throw std::length_error("gzip icon size");
  std::string data = "CK" + std::string(gzip.substr(10, gzip.size() - 18)), xml(n, 0);
  DECOMPRESSOR_HANDLE handle = nullptr;
  SIZE_T got = 0;
  if (!CreateDecompressor(COMPRESS_ALGORITHM_MSZIP | COMPRESS_RAW, nullptr, &handle))
    throw std::runtime_error("MSZIP unavailable");
  auto ok = Decompress(handle, data.data(), data.size(), xml.data(), n, &got);
  CloseDecompressor(handle);
  if (!ok || got != n)
    throw std::invalid_argument("gzip icon payload");
  uint32_t sum = ~0u;
  for (unsigned char c : xml) {
    sum ^= c;
    for (int i = 0; i < 8; ++i)
      sum = (sum >> 1) ^ ((sum & 1) ? 0xedb88320u : 0);
  }
  if (~sum != crc)
    throw std::invalid_argument("gzip icon checksum");
  return xml;
}
namespace {
class SvgReader {
  ComPtr<IStream> xml;
  ComPtr<IXmlReader> reader;

 public:
  explicit SvgReader(std::string_view source)
      : xml(stream(reinterpret_cast<const unsigned char*>(source.data()), source.size())) {
    require(CreateXmlReader(__uuidof(IXmlReader), reinterpret_cast<void**>(reader.GetAddressOf()), nullptr));
    require(reader->SetProperty(XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit));
    require(reader->SetInput(xml.Get()));
  }
  IXmlReader* operator->() const { return reader.Get(); }
};
}  // namespace
// Direct2D uses the SVG 1.1 spelling. Resolve only same-document references
// to leaf geometry. This excludes external resources and recursive use trees.
static std::string local_uses(std::string_view source) {
  if (source.size() > decoderLimits::svgBytes || source.find("<!") != source.npos || source.find('\0') != source.npos)
    throw std::invalid_argument("invalid SVG reference");
  SvgReader reader(source);
  std::unordered_set<std::wstring> shapes, ids;
  std::vector<std::wstring> refs;
  XmlNodeType kind{};
  HRESULT result{};
  while ((result = reader->Read(&kind)) == S_OK) {
    if (kind != XmlNodeType_Element)
      continue;
    const wchar_t* name = nullptr;
    require(reader->GetLocalName(&name, nullptr));
    std::wstring tag(name);
    if (reader->MoveToFirstAttribute() != S_OK)
      continue;
    do {
      const wchar_t* value = nullptr;
      require(reader->GetLocalName(&name, nullptr));
      std::wstring attr(name);
      require(reader->GetValue(&value, nullptr));
      if (attr == L"href") {
        if (tag != L"use" || value[0] != L'#' || !value[1] || refs.size() >= 1024)
          throw std::invalid_argument("unsupported SVG reference");
        refs.emplace_back(value + 1);
      } else if (attr == L"id") {
        if (!ids.emplace(value).second)
          throw std::invalid_argument("duplicate SVG id");
        if (tag == L"path" || tag == L"rect" || tag == L"circle" || tag == L"ellipse" || tag == L"line" ||
            tag == L"polygon" || tag == L"polyline")
          shapes.emplace(value);
      }
    } while (reader->MoveToNextAttribute() == S_OK);
    require(reader->MoveToElement());
  }
  require(result);
  for (auto& ref : refs)
    if (!shapes.contains(ref))
      throw std::invalid_argument("unresolved SVG reference");
  std::string out;
  size_t start = 0;
  for (size_t i = source.find("href"); i != source.npos; i = source.find("href", i + 4)) {
    if (i && std::string_view(" \r\n\t").find(source[i - 1]) != source.npos) {
      auto eq = source.find_first_not_of(" \r\n\t", i + 4);
      if (eq != source.npos && source[eq] == '=') {
        out.append(source.substr(start, i - start));
        out += "xlink:";
        start = i;
      }
    }
  }
  out.append(source.substr(start));
  if (start && out.find("xmlns:xlink") == out.npos)
    out.insert(out.find("<svg") + 4, " xmlns:xlink=\"http://www.w3.org/1999/xlink\"");
  return out;
}
static Bitmap decode_svg(std::string_view source, unsigned w, unsigned h) {
  std::string icon;
  if (source.starts_with("\x1f\x8b")) {
    icon = svg_icon(source);
    source = icon;
  }
  // A standalone embedded raster can be decoded without resolving any file or
  // network references.
  if (source.size() <= decoderLimits::svgBytes && source.find("<svg") != source.npos &&
      source.find("<!") == source.npos && source.find("<image ") != source.npos) {
    constexpr std::string_view dataPrefix = "href=\"data:image/", encodingMarker = ";base64,";
    auto at = source.find(dataPrefix);
    auto root = source.find("<svg"), img = source.find("<image "), close = source.find("/>", img);
    if (root < img && source.find('<', root + 1) == img && close != source.npos &&
        source.find('<', img + 1) == source.find("</svg>", close) && source.find("</svg>", close) != source.npos &&
        at > img && at < close && source.find("href") == at && source.find("href", at + 4) == source.npos) {
      auto end = source.find('"', at + 6), sep = source.find(encodingMarker, at);
      if (end != source.npos && sep < end && sep + encodingMarker.size() < end) {
        auto format = source.substr(at + dataPrefix.size(), sep - at - dataPrefix.size());
        if (format == "png" || format == "gif" || format == "jpeg") {
          auto payload = source.substr(sep + encodingMarker.size(), end - sep - encodingMarker.size());
          DWORD length = DWORD(payload.size());
          std::vector<unsigned char> decoded(length);
          if (!CryptStringToBinaryA(payload.data(),
                                    DWORD(payload.size()),
                                    CRYPT_STRING_BASE64 | CRYPT_STRING_STRICT,
                                    decoded.data(),
                                    &length,
                                    nullptr,
                                    nullptr))
            throw std::invalid_argument("invalid inline image");
          decoded.resize(length);
          if ((format == "png" && (length < 8 || memcmp(decoded.data(), "\x89PNG", 4))) ||
              (format == "gif" && (length < 6 || memcmp(decoded.data(), "GIF", 3))) ||
              (format == "jpeg" && (length < 2 || decoded[0] != 255 || decoded[1] != 216)))
            throw std::invalid_argument("inline image type");
          auto frame = decode_image(decoded);
          return fitted_image(*frame, w, h, ObjectFit::fill);
        }
      }
    }
  }
  if (source.size() > decoderLimits::svgBytes || source.find("<svg") == source.npos ||
      source.find("<!DOCTYPE") != source.npos || source.find('\0') != source.npos)
    throw std::invalid_argument("expected standalone SVG icon");
  if (source.find("<text") != source.npos)
    return ParsedSvg(source).render(w, h);
  std::string normalized;
  if (source.find("href") != source.npos) {
    normalized = local_uses(source);
    source = normalized;
  }
  return rasterize(w, h, [&](const ComPtr<ID2D1DeviceContext>& context) {
    auto input = stream(reinterpret_cast<const unsigned char*>(source.data()), source.size());
    ComPtr<ID2D1DeviceContext5> svg;
    require(context.As(&svg));
    ComPtr<ID2D1SvgDocument> doc;
    require(svg->CreateSvgDocument(input.Get(), D2D1::SizeF(float(w), float(h)), &doc));
    svg->DrawSvgDocument(doc.Get());
  });
}
Bitmap rasterize_svg(std::string_view source, unsigned w, unsigned h) {
  // Keep the former worst-case payload, but share it across the active
  // working set. Many small icons can coexist with a few larger ones.
  constexpr size_t sourceLimit = 16384, side = 128, budget = 8 * (sourceLimit + side * side * 4);
  if (w > side || h > side || source.size() > sourceLimit || source.find("<text") != source.npos ||
      source.starts_with("\x1f\x8b"))
    return decode_svg(source, w, h);
  struct Icon {
    std::string xml;
    unsigned width, height;
    std::vector<unsigned char> bgra;
    uint64_t used;
    size_t bytes() const { return xml.size() + bgra.size(); }
  };
  static thread_local std::list<Icon> icons;
  static thread_local uint64_t access = 0;
  static thread_local size_t bytes = 0;
  auto found = std::find_if(icons.begin(), icons.end(), [&](const auto& icon) {
    return icon.width == w && icon.height == h && icon.xml == source;
  });
  const bool hit = found != icons.end();
  Bitmap pixels;
  if (hit) {
    icons.splice(icons.begin(), icons, found);
    icons.front().used = ++access;
    pixels = std::make_shared<Image>(w, h, icons.front().bgra);
  } else {
    pixels = decode_svg(source, w, h);
    icons.push_front({std::string(source), w, h, pixels->bgra, ++access});
    bytes += icons.front().bytes();
  }
  while (bytes > budget || icons.size() > uiDefaults::layoutCacheCapacity ||
         access - icons.back().used > 2 * icons.size()) {
    bytes -= icons.back().bytes();
    icons.pop_back();
  }
  if (auto* p = diagnostics::cacheProbe) {
    p->icons.lookup(hit);
    p->icons.retained(icons.size(), bytes);
  }
  return pixels;
}
Bitmap rasterize_path(std::span<const PathCommand> commands, unsigned w, unsigned h, uint32_t rgb, float stroke) {
  PathStyle style;
  style.stroke = stroke;
  return rasterize_path(commands, w, h, rgb, style);
}
static ComPtr<ID2D1PathGeometry> build_path(ID2D1Factory* factory,
                                            std::span<const PathCommand> commands,
                                            const PathStyle& style,
                                            ComPtr<ID2D1StrokeStyle>& pen) {
  auto stroke = style.stroke;
  if (commands.empty() || commands.size() > decoderLimits::pathCommands || !std::isfinite(stroke) || stroke < 0)
    throw std::invalid_argument("invalid path size or stroke");
  ComPtr<ID2D1PathGeometry> path;
  require(factory->CreatePathGeometry(&path));
  ComPtr<ID2D1GeometrySink> sink;
  require(path->Open(&sink));
  sink->SetFillMode(style.winding ? D2D1_FILL_MODE_WINDING : D2D1_FILL_MODE_ALTERNATE);
  auto point = [&](PathPoint raw) {
    auto p = style.transform.apply({raw.x, raw.y});
    if (!std::isfinite(p.x) || !std::isfinite(p.y))
      throw std::invalid_argument("non-finite coordinate");
    return D2D1::Point2F(p.x, p.y);
  };
  using Op = PathCommand::Op;
  bool open = false, segment = false;
  auto finish = [&](bool close) {
    if (!segment || (!close && (stroke == 0)))
      throw std::invalid_argument("empty or unclosed contour");
    sink->EndFigure(close ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
    open = segment = false;
  };
  for (auto& c : commands) {
    if (c.op == Op::move) {
      if (open)
        finish(false);
      sink->BeginFigure(point(c.end), D2D1_FIGURE_BEGIN_FILLED);
      open = true;
      continue;
    }
    if (!open)
      throw std::invalid_argument("expected initial move");
    if (c.op == Op::close) {
      finish(true);
      continue;
    }
    if (c.op == Op::line)
      sink->AddLine(point(c.end));
    else if (c.op == Op::quadratic)
      sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(point(c.control1), point(c.end)));
    else if (c.op == Op::cubic)
      sink->AddBezier(D2D1::BezierSegment(point(c.control1), point(c.control2), point(c.end)));
    else
      throw std::invalid_argument("unknown path command");
    segment = true;
  }
  if (open)
    finish(false);
  require(sink->Close());
  if ((stroke != 0)) {
    for (float dash : style.dashes)
      if (!(dash > 0) || !std::isfinite(dash))
        throw std::invalid_argument("invalid dash length");
    auto cap = style.cap == LineCap::round    ? D2D1_CAP_STYLE_ROUND
               : style.cap == LineCap::square ? D2D1_CAP_STYLE_SQUARE
                                              : D2D1_CAP_STYLE_FLAT;
    auto join = style.join == LineJoin::round   ? D2D1_LINE_JOIN_ROUND
                : style.join == LineJoin::bevel ? D2D1_LINE_JOIN_BEVEL
                                                : D2D1_LINE_JOIN_MITER;
    auto props = D2D1::StrokeStyleProperties(
        cap, cap, cap, join, 10, style.dashes.empty() ? D2D1_DASH_STYLE_SOLID : D2D1_DASH_STYLE_CUSTOM);

    require(factory->CreateStrokeStyle(
        props, style.dashes.empty() ? nullptr : style.dashes.data(), UINT32(style.dashes.size()), &pen));
  }
  return path;
}
std::vector<std::vector<PathPoint>> path_contours(std::span<const PathCommand> commands, const PathStyle& style) {
  struct Sink final : ID2D1SimplifiedGeometrySink {
    std::vector<std::vector<PathPoint>> paths;
    HRESULT status = S_OK;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) noexcept override {
      if (!out)
        return E_POINTER;
      *out = nullptr;
      if (id != __uuidof(IUnknown) && id != __uuidof(ID2D1SimplifiedGeometrySink))
        return E_NOINTERFACE;
      *out = this;
      AddRef();
      return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() noexcept override { return 2; }
    ULONG STDMETHODCALLTYPE Release() noexcept override { return 1; }
    void STDMETHODCALLTYPE SetFillMode(D2D1_FILL_MODE) noexcept override {}
    void STDMETHODCALLTYPE SetSegmentFlags(D2D1_PATH_SEGMENT) noexcept override {}
    void STDMETHODCALLTYPE BeginFigure(D2D1_POINT_2F p, D2D1_FIGURE_BEGIN) noexcept override {
      try {
        paths.push_back({{p.x, p.y}});
      } catch (...) {
        status = E_OUTOFMEMORY;
      }
    }
    void STDMETHODCALLTYPE AddLines(const D2D1_POINT_2F* p, UINT32 count) noexcept override {
      if (FAILED(status))
        return;
      try {
        for (auto point : std::span(p, count))
          paths.back().push_back({point.x, point.y});
      } catch (...) {
        status = E_OUTOFMEMORY;
      }
    }
    void STDMETHODCALLTYPE AddBeziers(const D2D1_BEZIER_SEGMENT*, UINT32 count) noexcept override {
      if (count)
        status = E_UNEXPECTED;
    }
    void STDMETHODCALLTYPE EndFigure(D2D1_FIGURE_END end) noexcept override {
      if (FAILED(status))
        return;
      if (end != D2D1_FIGURE_END_CLOSED)
        return;
      try {
        paths.back().push_back(paths.back().front());
      } catch (...) {
        status = E_OUTOFMEMORY;
      }
    }
    HRESULT STDMETHODCALLTYPE Close() noexcept override { return status; }
  } sink;
  ComPtr<ID2D1Factory> factory;
  require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()));
  ComPtr<ID2D1StrokeStyle> pen;
  auto path = build_path(factory.Get(), commands, style, pen);
  if (pen) {
    ComPtr<ID2D1PathGeometry> outline;
    require(factory->CreatePathGeometry(&outline));
    ComPtr<ID2D1GeometrySink> output;
    require(outline->Open(&output));
    require(path->Widen(style.stroke, pen.Get(), nullptr, decoderLimits::flatteningTolerance, output.Get()));
    require(output->Close());
    path = outline;
  }
  require(
      path->Simplify(D2D1_GEOMETRY_SIMPLIFICATION_OPTION_LINES, nullptr, decoderLimits::flatteningTolerance, &sink));
  require(sink.Close());
  return std::move(sink.paths);
}
Bitmap rasterize_path(
    std::span<const PathCommand> commands, unsigned w, unsigned h, uint32_t rgb, const PathStyle& style) {
  return rasterize(w, h, [&](const ComPtr<ID2D1DeviceContext>& context) {
    ComPtr<ID2D1Factory> factory;
    context->GetFactory(&factory);
    ComPtr<ID2D1StrokeStyle> pen;
    auto path = build_path(factory.Get(), commands, style, pen);
    auto stroke = style.stroke;
    ComPtr<ID2D1SolidColorBrush> brush;
    require(context->CreateSolidColorBrush(D2D1::ColorF(rgb), &brush));
    if ((stroke != 0)) {
      context->DrawGeometry(path.Get(), brush.Get(), stroke, pen.Get());
    } else
      context->FillGeometry(path.Get(), brush.Get());
  });
}
}  // namespace gpui

namespace gpui {
uint64_t image_id(const Image& image) {
  uint64_t hash = 14695981039346656037ull;
  auto mix = [&](unsigned value) {
    hash = (hash ^ value) * 1099511628211ull;
  };
  mix(image.width);
  mix(image.height);
  for (auto byte : image.bgra)
    mix(byte);
  return hash;
}
struct NativeTexture::Impl {
  ComPtr<ID3D11Texture2D> texture;
};
NativeTexture::NativeTexture(ID3D11Texture2D* texture) : impl(std::make_shared<Impl>()) {
  if (!texture)
    throw std::invalid_argument("null D3D11 texture");
  D3D11_TEXTURE2D_DESC desc{};
  texture->GetDesc(&desc);
  dimensions(desc.Width, desc.Height);
  if (desc.SampleDesc.Count != 1 || desc.ArraySize != 1 || desc.MipLevels != 1 ||
      desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM)
    throw std::invalid_argument("expected single BGRA texture");
  impl->texture = texture;
}
ID3D11Texture2D* NativeTexture::get() const {
  return impl->texture.Get();
}
NativeTexture NativeTexture::shared(ID3D11Device* device, void* handle) {
  if (!device || !handle)
    throw std::invalid_argument("missing shared texture");
  ComPtr<ID3D11Texture2D> texture;
  require(device->OpenSharedResource(handle, IID_PPV_ARGS(&texture)));
  return NativeTexture(texture.Get());
}
NativeTexture NativeTexture::upload(ID3D11Device* device, const Image& image) {
  if (!device)
    throw std::invalid_argument("null device");
  D3D11_TEXTURE2D_DESC d{};
  d.Width = image.width;
  d.Height = image.height;
  d.SampleDesc.Count = d.ArraySize = d.MipLevels = 1;
  d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  D3D11_SUBRESOURCE_DATA data{image.bgra.data(), 4 * image.width, 0};
  ComPtr<ID3D11Texture2D> texture;
  require(device->CreateTexture2D(&d, &data, &texture));
  return NativeTexture(texture.Get());
}
Bitmap NativeTexture::snapshot() const {
  ComPtr<ID3D11Device> device;
  get()->GetDevice(&device);
  ComPtr<ID3D11DeviceContext> ctx;
  device->GetImmediateContext(&ctx);
  D3D11_TEXTURE2D_DESC desc{};
  get()->GetDesc(&desc);
  auto copy = staging_for(*device.Get(), get());
  return read_pixels(*ctx.Get(), get(), copy.Get(), desc.Width, desc.Height);
}
Bitmap sprite(const SpriteAtlas& atlas, const AtlasTile& tile, uint32_t ink, uint32_t background) {
  auto image = atlas.extract(tile);
  if (tile.kind == TextureKind::color)
    return image;
  auto pixels = image->bgra;
  for (size_t i = 0; i < pixels.size(); i += 4) {
    bool lcd = tile.kind == TextureKind::subpixel;
    for (unsigned j = 0; j < 3; ++j) {
      unsigned alpha = pixels[i + (lcd ? j : 3)];
      unsigned tint = (ink >> (8 * j)) & 255;
      unsigned base = lcd ? (background >> (8 * j)) & 255 : 0;
      pixels[i + j] = static_cast<unsigned char>((tint * alpha + base * (255 - alpha) + 127) / 255);
    }
    if (lcd)
      pixels[i + 3] = 255;
  }
  return std::make_shared<Image>(tile.width, tile.height, std::move(pixels));
}
void SpriteBatch::paint(Scene& scene, const SpriteAtlas& atlas) const {
  paint_at(scene, atlas, {});
}
void SpriteBatch::paint_at(Scene& scene, const SpriteAtlas& atlas, Tick now) const {
  Scene staged;
  for (auto& item : items) {
    Element e{item.animation, item.bounds, "", Role::label};
    e.image = sprite(atlas, item.tile, item.ink, item.background);
    if (auto it = animations.find(item.animation); item.animation && it != animations.end()) {
      auto& motion = it->second;
      float progress = motion.progress.sample(now - motion.start);
      auto lerp = [&](float a, float b) {
        return std::lerp(a, b, progress);
      };
      auto a = motion.from, b = motion.to;
      Matrix matrix{lerp(a.a, b.a), lerp(a.b, b.b), lerp(a.c, b.c), lerp(a.d, b.d), lerp(a.x, b.x), lerp(a.y, b.y)};
      auto rect = e.bounds;
      auto p = matrix.apply({rect.x, rect.y});
      if (matrix.b == 0 && matrix.c == 0 && matrix.a >= 0 && matrix.d >= 0) {
        e.bounds = {p.x, p.y, rect.w * matrix.a, rect.h * matrix.d};
      } else {
        auto inv = matrix.inverse();
        float left = p.x, right = p.x, top = p.y, bottom = p.y;
        for (auto corner : {Point{rect.x + rect.w, rect.y},
                            Point{rect.x, rect.y + rect.h},
                            Point{rect.x + rect.w, rect.y + rect.h}}) {
          auto q = matrix.apply(corner);
          left = std::min(left, q.x);
          right = std::max(right, q.x);
          top = std::min(top, q.y);
          bottom = std::max(bottom, q.y);
        }
        if (!(right - left > 0 && bottom - top > 0 && right - left <= maxRasterEdge && bottom - top <= maxRasterEdge))
          throw std::invalid_argument("sprite transform");
        unsigned w = unsigned(std::ceil(right - left)), h = unsigned(std::ceil(bottom - top));
        dimensions(w, h);
        std::vector<unsigned char> pixels(4 * w * h);
        for (unsigned y = 0; y < h; ++y)
          for (unsigned x = 0; x < w; ++x) {
            auto q = inv.apply({left + static_cast<float>(x) + .5f, top + static_cast<float>(y) + .5f});
            if (!rect.contains(q.x, q.y))
              continue;
            auto ix =
                std::min(e.image->width - 1, unsigned((q.x - rect.x) / rect.w * static_cast<float>(e.image->width)));
            auto iy =
                std::min(e.image->height - 1, unsigned((q.y - rect.y) / rect.h * static_cast<float>(e.image->height)));
            std::copy_n(std::span(e.image->bgra).subspan(4 * (iy * e.image->width + ix)).data(),
                        4,
                        std::span(pixels).subspan(4 * (y * w + x)).data());
          }
        e.image = std::make_shared<Image>(w, h, std::move(pixels));
        e.bounds = {left, top, float(w), float(h)};
      }
    }
    e.radius = 0;
    e.fillOpacity = 0;
    staged.add(std::move(e));
  }
  scene.nodes.insert(scene.nodes.end(), staged.nodes.begin(), staged.nodes.end());
}
}  // namespace gpui

namespace gpui {
namespace {
// SVG numbers use a point whatever locale the application selects.
float svg_number(const wchar_t* text, wchar_t** end) {
  static const std::unique_ptr<std::remove_pointer_t<_locale_t>, decltype(&_free_locale)> classic(
      _create_locale(LC_ALL, "C"), _free_locale);
  if (!classic)
    throw std::bad_alloc();
  return _wcstof_l(text, end, classic.get());
}
}  // namespace
struct ParsedSvg::Impl {
  Apartment apartment;
  DWORD owner = GetCurrentThreadId();
  // Declared first, so the device is returned after its last user is gone.
  RasterLease raster;
  ComPtr<ID2D1DeviceContext5> context;
  ComPtr<ID2D1SvgDocument> document;
  Rect viewBox{};
  Size natural{};
  void check() const {
    if (GetCurrentThreadId() != owner)
      throw std::logic_error("SVG thread");
  }
};
ParsedSvg::ParsedSvg(std::string_view source, FontResolver resolve) : impl(std::make_shared<Impl>()) {
  if (source.size() > decoderLimits::svgBytes || source.find("<svg") == source.npos ||
      source.find("<!DOCTYPE") != source.npos || source.find('\0') != source.npos)
    throw std::invalid_argument("expected standalone SVG icon");
  std::string normalized;
  if (source.find("href") != source.npos) {
    normalized = local_uses(source);
    source = normalized;
  }
  auto& state = *impl;
  std::vector<std::wstring> fills;
  {
    SvgReader reader(source);
    auto attr = [&](const wchar_t* name, std::wstring fallback) {
      auto hr = reader->MoveToAttributeByName(name, nullptr);
      require(hr);
      if (hr == S_FALSE)
        return fallback;
      const wchar_t* v = nullptr;
      require(reader->GetValue(&v, nullptr));
      std::wstring text(v);
      require(reader->MoveToElement());
      return text;
    };
    auto number = [&](const wchar_t* name, float fallback) {
      auto value = attr(name, L"");
      if (value.empty())
        return fallback;
      wchar_t* end = nullptr;
      auto n = svg_number(value.c_str(), &end);
      if (!std::isfinite(n) || end == value.c_str() || (*end && std::wstring_view(end) != L"px"))
        throw std::invalid_argument("SVG text length");
      return n;
    };
    XmlNodeType kind{};
    HRESULT status{};
    bool inside = false;
    while ((status = reader->Read(&kind)) == S_OK) {
      const wchar_t* key = nullptr;
      if (kind == XmlNodeType_Element || kind == XmlNodeType_EndElement) {
        require(reader->GetLocalName(&key, nullptr));
        std::wstring tag(key);
        if (kind == XmlNodeType_EndElement) {
          if (tag == L"text")
            inside = false;
          continue;
        }
        if (tag == L"svg") {
          auto box = attr(L"viewBox", L"");
          std::replace(box.begin(), box.end(), L',', L' ');
          std::wistringstream input(box);
          input.imbue(std::locale::classic());
          auto& r = state.viewBox;
          if (!(input >> r.x >> r.y >> r.w >> r.h) || !(r.w > 0 && r.h > 0))
            r = {};
          auto dimension = [&](const wchar_t* key, float fallback) {
            auto text = attr(key, L"");
            wchar_t* suffix = nullptr;
            auto value = svg_number(text.c_str(), &suffix);
            if (!(value > 0 && std::isfinite(value)) || (*suffix && std::wstring_view(suffix) != L"px"))
              return fallback;
            return value;
          };
          state.natural = {dimension(L"width", r.w), dimension(L"height", r.h)};
        }
        if (tag != L"text" || reader->IsEmptyElement())
          continue;
        if (labels.size() >= decoderLimits::svgLabels)
          throw std::length_error("SVG label count");
        FontRequest font{attr(L"font-family", L"Segoe UI"),
                         attr(L"font-weight", L"normal"),
                         attr(L"font-style", L"normal"),
                         number(L"font-size", 16)};
        if (!(font.size > 0 && font.size <= decoderLimits::maxFontSize))
          throw std::invalid_argument("SVG font size");
        auto face = resolve ? resolve(font) : nullptr;
        if (!face) {
          auto family = font.family.substr(0, font.family.find(L','));
          int length =
              WideCharToMultiByte(CP_UTF8, 0, family.c_str(), int(family.size()), nullptr, 0, nullptr, nullptr);
          std::string name(length, 0);
          WideCharToMultiByte(CP_UTF8, 0, family.c_str(), int(family.size()), name.data(), length, nullptr, nullptr);
          auto weight = font.weight == L"bold" ? 700u : unsigned(std::wcstoul(font.weight.c_str(), nullptr, 10));
          try {
            face = std::make_shared<WindowsFont>(
                name, weight ? weight : 400, font.style == L"italic" || font.style == L"oblique");
          } catch (const std::invalid_argument&) {
            face = std::make_shared<WindowsFont>("Segoe UI");
          }
        }
        fills.push_back(attr(L"fill", L"black"));
        auto x = number(L"x", 0), y = number(L"y", font.size);
        labels.push_back({L"", face, {x, y - face->metrics(font.size).ascent, 0, 0}, font.size, 0, true});
        inside = true;
      } else if (inside && (kind == XmlNodeType_Text || kind == XmlNodeType_CDATA)) {
        const wchar_t* value = nullptr;
        require(reader->GetValue(&value, nullptr));
        labels.back().value += value;
      }
    }
    require(status);
  }
  require(state.raster->context().As(&state.context));
  auto input = stream(reinterpret_cast<const unsigned char*>(source.data()), source.size());
  require(state.context->CreateSvgDocument(input.Get(), D2D1::SizeF(1, 1), &state.document));
  if (fills.empty())
    return;
  // Direct2D reads every color syntax it accepts for shapes. Its document has
  // no text elements, so parse each fill on a detached one.
  ComPtr<ID2D1SvgDocument> scratch;
  require(state.context->CreateSvgDocument(nullptr, D2D1::SizeF(1, 1), &scratch));
  ComPtr<ID2D1SvgElement> root, shape;
  scratch->GetRoot(&root);
  require(root ? S_OK : E_UNEXPECTED);
  require(root->CreateChild(L"rect", &shape));
  std::vector<Text> visible;
  for (size_t i = 0; i < fills.size(); ++i) {
    auto& label = labels[i];
    ComPtr<ID2D1SvgPaint> paint;
    // Unknown colors and paint servers keep the default black.
    if (SUCCEEDED(shape->SetAttributeValue(L"fill", D2D1_SVG_ATTRIBUTE_STRING_TYPE_SVG, fills[i].c_str())) &&
        SUCCEEDED(shape->GetAttributeValue(L"fill", IID_PPV_ARGS(&paint))) && paint) {
      if (paint->GetPaintType() == D2D1_SVG_PAINT_TYPE_NONE)
        continue;
      if (paint->GetPaintType() == D2D1_SVG_PAINT_TYPE_COLOR) {
        D2D1_COLOR_F color{};
        paint->GetColor(&color);
        auto channel = [](float v) {
          return uint32_t(std::lround(std::clamp(v, 0.f, 1.f) * 255));
        };
        label.color = channel(color.r) << 16 | channel(color.g) << 8 | channel(color.b);
      }
    }
    visible.push_back(std::move(label));
  }
  labels = std::move(visible);
}
Size ParsedSvg::intrinsic_size() const {
  return impl->natural;
}
void ParsedSvg::fill(std::wstring_view id, uint32_t color) {
  impl->check();
  ComPtr<ID2D1SvgElement> node;
  require(impl->document->FindElementById(std::wstring(id).c_str(), &node));
  if (!node)
    throw std::out_of_range("unknown SVG element");
  ComPtr<ID2D1SvgPaint> paint;
  auto tint = D2D1::ColorF(color);
  require(impl->document->CreatePaint(D2D1_SVG_PAINT_TYPE_COLOR, &tint, nullptr, &paint));
  require(node->SetAttributeValue(L"fill", paint.Get()));
}
Bitmap ParsedSvg::render(unsigned w, unsigned h, float opacity) const {
  impl->check();
  dimensions(w, h);
  if (!(opacity >= 0 && opacity <= 1))
    throw std::invalid_argument("SVG opacity");
  auto& ctx = impl->context;
  require(impl->document->SetViewportSize(D2D1::SizeF(float(w), float(h))));
  struct Label {
    ComPtr<IDWriteTextLayout> layout;
    ComPtr<ID2D1SolidColorBrush> brush;
    D2D1_POINT_2F origin{};
  };
  std::vector<Label> overlays;
  if (!labels.empty()) {
    ComPtr<IDWriteFactory> factory;
    require(DWriteCreateFactory(
        DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(factory.GetAddressOf())));
    for (auto text : labels) {
      if (text.fromMarkup) {
        auto box = impl->viewBox;
        if (box.w > 0 && box.h > 0) {
          float factor = std::min(static_cast<float>(w) / box.w, static_cast<float>(h) / box.h);
          text.bounds.x = (text.bounds.x - box.x) * factor + (static_cast<float>(w) - factor * box.w) / 2;
          text.bounds.y = (text.bounds.y - box.y) * factor + (static_cast<float>(h) - factor * box.h) / 2;
          text.size *= factor;
        }
        text.bounds.w = float(w);
        text.bounds.h = float(h);
      }
      if (!text.face || text.value.size() > decoderLimits::textUnits)
        throw std::invalid_argument("SVG label");
      auto family = text.face->family();
      int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, family.c_str(), -1, nullptr, 0);
      if (n <= 0)
        throw std::invalid_argument("font name");
      std::wstring name(n, 0);
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, family.c_str(), -1, name.data(), n);
      const auto info = text.face->info();
      ComPtr<IDWriteTextFormat> format;
      require(factory->CreateTextFormat(name.c_str(),
                                        static_cast<IDWriteFontCollection*>(text.face->native_collection()),
                                        DWRITE_FONT_WEIGHT(info.weight),
                                        info.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
                                        DWRITE_FONT_STRETCH_NORMAL,
                                        text.size,
                                        L"en-US",
                                        &format));
      Label label;
      require(factory->CreateTextLayout(
          text.value.data(), UINT32(text.value.size()), format.Get(), text.bounds.w, text.bounds.h, &label.layout));
      require(ctx->CreateSolidColorBrush(D2D1::ColorF(text.color), &label.brush));
      label.origin = {text.bounds.x, text.bounds.y};
      overlays.push_back(std::move(label));
    }
  }
  auto texture = impl->raster->target(*ctx.Get(), w, h);
  ctx->BeginDraw();
  ctx->Clear(D2D1::ColorF(0u, 0.f));
  ctx->DrawSvgDocument(impl->document.Get());
  for (auto& label : overlays)
    ctx->DrawTextLayout(label.origin, label.layout.Get(), label.brush.Get());
  auto hr = ctx->EndDraw();
  ctx->SetTarget(nullptr);
  require(hr);
  auto image = NativeTexture(texture.Get()).snapshot();
  if (opacity == 1)
    return image;
  auto pixels = image->bgra;
  for (auto& v : pixels)
    v = static_cast<unsigned char>(std::round(static_cast<float>(v) * opacity));
  return std::make_shared<Image>(w, h, std::move(pixels));
}
}  // namespace gpui

namespace gpui {}  // namespace gpui
namespace gpui {
AtlasTile SpriteAtlas::svg_with(std::string key,
                                unsigned w,
                                unsigned h,
                                const std::function<Bitmap(unsigned, unsigned)>& make) {
  if (!w || !h || w > side || h > side)
    throw std::invalid_argument("SVG tile bounds");
  return insert("custom-svg:" + std::to_string(w) + ":" + std::to_string(h) + ":" + key, TextureKind::mask, [&] {
    auto result = make(w, h);
    if (!result || result->width != w || result->height != h)
      throw std::invalid_argument("SVG tile size mismatch");
    return result;
  });
}
AtlasTile SpriteAtlas::path(
    std::string key, std::span<const PathCommand> commands, unsigned w, unsigned h, float strokeWidth) {
  if (!w || !h || w > side || h > side)
    throw std::invalid_argument("path tile bounds");
  return insert("path:" + std::to_string(w) + ":" + std::to_string(h) + ":" +
                    std::to_string(std::bit_cast<uint32_t>(strokeWidth)) + ":" + key,
                TextureKind::path,
                [&] {
                  return rasterize_path(commands, w, h, 0xffffff, strokeWidth);
                });
}
}  // namespace gpui

namespace gpui {
bool ImageDecoder::supports_webp() const {
  if (extensions.contains("image/webp"))
    return true;
  Apartment apartment;
  ComPtr<IWICImagingFactory> factory;
  require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)));
  ComPtr<IWICBitmapDecoder> decoder;
  auto hr = factory->CreateDecoder(GUID_ContainerFormatWebp, nullptr, &decoder);
  if (hr == WINCODEC_ERR_COMPONENTNOTFOUND)
    return false;
  require(hr);
  return true;
}
}  // namespace gpui

namespace gpui {
std::vector<unsigned char> png_bytes(const Image& image) {
  Apartment apartment;
  ComPtr<IWICImagingFactory> factory;
  require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)));
  ComPtr<IStream> output;
  require(CreateStreamOnHGlobal(nullptr, TRUE, &output));
  ComPtr<IWICBitmapEncoder> encoder;
  require(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder));
  require(encoder->Initialize(output.Get(), WICBitmapEncoderNoCache));
  ComPtr<IWICBitmapFrameEncode> frame;
  require(encoder->CreateNewFrame(&frame, nullptr));
  require(frame->Initialize(nullptr));
  require(frame->SetSize(image.width, image.height));
  auto fmt = GUID_WICPixelFormat32bppBGRA;
  require(frame->SetPixelFormat(&fmt));
  if (fmt != GUID_WICPixelFormat32bppBGRA)
    throw std::runtime_error("PNG format");
  auto straight = image.bgra;
  for (size_t i = 0; i < straight.size(); i += 4) {
    unsigned a = straight[i + 3];
    if (a && a < 255)
      for (int c = 0; c < 3; ++c)
        straight[i + c] = static_cast<BYTE>(std::min(255u, (straight[i + c] * 255u + a / 2) / a));
  }
  require(frame->WritePixels(image.height, 4 * image.width, UINT(straight.size()), straight.data()));
  require(frame->Commit());
  require(encoder->Commit());
  STATSTG stats{};
  require(output->Stat(&stats, STATFLAG_NONAME));
  if (stats.cbSize.QuadPart > 32 * 1024 * 1024)
    throw std::length_error("PNG output");
  std::vector<unsigned char> result(size_t(stats.cbSize.QuadPart));
  require(output->Seek({}, STREAM_SEEK_SET, nullptr));
  ULONG n = 0;
  require(output->Read(result.data(), ULONG(result.size()), &n));
  if (n != result.size())
    throw std::runtime_error("short PNG");
  return result;
}
}  // namespace gpui
