#pragma once
#include "../../platform/windows/graphics_support.h"

// Windows SDK types must be defined before these headers.
#include <d2d1.h>
#include <wincodec.h>
#include "../../platform/windows/text_runs.h"
#include <d3d11_1.h>
#include "flat_ps.h"
#include "batch_ps.h"
#include "batch_vs.h"
#include <d3d11sdklayers.h>
#include <dxgi1_4.h>
#include <gpui/d3d11_renderer.h>
#include <gpui/graphics.h>
#include <gpui/frame.h>
#include <bit>
#include <iostream>
#include <limits>
#include <list>
#include <unordered_map>
#include "../../timing.h"
#include "../../cache_probe.h"
namespace gpui::win_graphics {
std::span<const unsigned char> vs_code();
std::span<const unsigned char> ps_code();
inline void unpack(uint32_t rgb, std::span<float, 4> out) {
  for (unsigned i = 0; i < 3; ++i) {
    const auto shift = (2 - i) * uiDefaults::byteBits;
    out[i] = float((rgb >> shift) & uiDefaults::channelMax) / uiDefaults::channelMax;
  }
}
struct Quad {
  Rect bounds;
  std::array<float, 4> color;
  float width, height, radius, opacity;
  Rect tile;
  std::array<float, 4> border, bottom;
  Corners corners{};
  float borderStyle = 0;
  std::array<float, 3> padding{};
  Edges widths{};
};
static_assert(sizeof(Quad) == 144 && offsetof(Quad, widths) == 128 && offsetof(Quad, tile) == 48 &&
              offsetof(Quad, border) == 64);
inline void validateShader(std::span<const unsigned char> code) {
  constexpr size_t headerBytes = 32, lengthOffset = 24;
  constexpr std::string_view signature = "DXBC";
  if (code.size() < headerBytes || memcmp(code.data(), signature.data(), signature.size()) != 0)
    throw std::runtime_error("missing or invalid embedded DXBC shader");
  uint32_t length{};
  memcpy(&length, code.data() + lengthOffset, sizeof length);
  if (length != code.size())
    throw std::runtime_error("truncated embedded DXBC shader");
}
// Keep the constant-buffer layout synchronized with batch.hlsl.
struct BatchItem {
  Rect bounds;
  std::array<float, 4> color;
  Rect tile;
  float radius, opacity;
  unsigned page, padding;
};
static_assert(sizeof(BatchItem) == 64 && offsetof(BatchItem, tile) == 32 && offsetof(BatchItem, radius) == 48);
inline constexpr unsigned batchSize = 128;
struct Batch {
  float width, height, padding[2];
  std::array<BatchItem, batchSize> items;
};
static_assert(offsetof(Batch, items) == 16);
struct Device {
  ComPtr<ID3D11VertexShader> batchVertex;
  ComPtr<ID3D11PixelShader> batchPixel;
  ComPtr<ID3D11Buffer> instances;
  DXGI_ADAPTER_DESC adapterInfo{};
  ComPtr<ID3D11RasterizerState> raster;
  ComPtr<ID3D11InfoQueue> messages;
  ComPtr<ID3D11VertexShader> vs;
  ComPtr<ID3D11PixelShader> ps, flat;
  ComPtr<ID3D11DeviceContext1> clearContext;
  ComPtr<ID3D11BlendState> blend;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11Device> gpu;
  ComPtr<ID3D11DeviceContext> ctx;
  ComPtr<ID2D1Factory> d2;
  ComPtr<IDWriteFactory> dw;
  ComPtr<IDWriteTextFormat> font;
  ComPtr<IDXGIFactory2> factory;
  ComPtr<IDXGIAdapter3> memory;
  // The budget changes while other programs need graphics memory.
  std::optional<diagnostics::VideoMemory> video_memory() const {
    if (const auto& replaced = diagnostics::video_memory())
      return replaced;
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    if (!memory || FAILED(memory->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)) || !info.Budget)
      return {};
    return diagnostics::VideoMemory{info.Budget, info.CurrentUsage};
  }
  bool software = false;
  unsigned hardwareAttempts = 0;
  explicit Device(Mode mode,
                  bool rejectHardware = false,
                  bool debug = false,
                  bool rejectWarp = false,
                  bool rejectFeatures = false,
                  bool replayFirst = false) {
    validateShader(vs_code());
    validateShader(ps_code());
    D3D_FEATURE_LEVEL level{};
    auto create = [&](IDXGIAdapter* adapter) {
      software = !adapter;
      if (rejectHardware && !software) {
        std::cerr << "hardware rejected: DXGI_ERROR_UNSUPPORTED\n";
        return HRESULT(DXGI_ERROR_UNSUPPORTED);
      }
      if (rejectWarp && software)
        return HRESULT(E_FAIL);
      auto hr = D3D11CreateDevice(adapter,
                                  adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_WARP,
                                  nullptr,
                                  D3D11_CREATE_DEVICE_BGRA_SUPPORT | (debug ? D3D11_CREATE_DEVICE_DEBUG : 0),
                                  nullptr,
                                  0,
                                  D3D11_SDK_VERSION,
                                  gpu.ReleaseAndGetAddressOf(),
                                  &level,
                                  ctx.ReleaseAndGetAddressOf());
      if (SUCCEEDED(hr)) {
        UINT flags = 0;
        constexpr UINT required = D3D11_FORMAT_SUPPORT_RENDER_TARGET | D3D11_FORMAT_SUPPORT_TEXTURE2D |
                                  D3D11_FORMAT_SUPPORT_SHADER_LOAD | D3D11_FORMAT_SUPPORT_BLENDABLE;
        hr = gpu->CheckFormatSupport(DXGI_FORMAT_B8G8R8A8_UNORM, &flags);
        if (!software && (rejectFeatures || (replayFirst && hardwareAttempts == 1)))
          flags = 0;
        if (SUCCEEDED(hr) && (level < D3D_FEATURE_LEVEL_10_0 || (flags & required) != required))
          hr = DXGI_ERROR_UNSUPPORTED;
      }
      std::cerr << (software ? "WARP" : "hardware") << " hr=" << std::hex << hr << " level=" << level << std::dec
                << "\n";
      return hr;
    };
    HRESULT hw = DXGI_ERROR_NOT_FOUND;
    if (mode != Mode::warp) {
      ComPtr<IDXGIFactory1> adapters;
      check(CreateDXGIFactory1(IID_PPV_ARGS(&adapters)));
      for (UINT index = 0;; index++) {
        ComPtr<IDXGIAdapter1> candidate;
        HRESULT result = adapters->EnumAdapters1(index, &candidate);
        if (result == DXGI_ERROR_NOT_FOUND)
          break;
        check(result);
        DXGI_ADAPTER_DESC1 info{};
        check(candidate->GetDesc1(&info));
        if (info.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
          continue;
        // On a hybrid host let the real second adapter handle the retry.
        // Only replay the first adapter on single-adapter test machines.
        bool replaySingle = false;
        if (replayFirst && !hardwareAttempts) {
          replaySingle = true;
          for (UINT next = index + 1;; ++next) {
            ComPtr<IDXGIAdapter1> other;
            HRESULT hr = adapters->EnumAdapters1(next, &other);
            if (hr == DXGI_ERROR_NOT_FOUND)
              break;
            check(hr);
            DXGI_ADAPTER_DESC1 desc{};
            check(other->GetDesc1(&desc));
            if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
              replaySingle = false;
              break;
            }
          }
          std::cerr << "adapter retry=" << (replaySingle ? "single-device replay" : "distinct device") << "\n";
        }
        for (;;) {
          ++hardwareAttempts;
          std::cerr << "candidate=" << index << " attempt=" << hardwareAttempts << " vendor=" << std::hex
                    << info.VendorId << " device=" << info.DeviceId << " luid=" << info.AdapterLuid.HighPart << ":"
                    << info.AdapterLuid.LowPart << std::dec << "\n";
          hw = create(candidate.Get());
          if (SUCCEEDED(hw))
            break;
          ctx.Reset();
          gpu.Reset();
          if (!replaySingle || hardwareAttempts != 1)
            break;
        }
        if (SUCCEEDED(hw))
          break;
      }
    }
    if (FAILED(hw)) {
      if (mode == Mode::hardware)
        check(hw);
      auto warp = create(nullptr);
      if (FAILED(warp)) {
        std::ostringstream log;
        if (mode == Mode::automatic)
          log << "hardware HRESULT 0x" << std::hex << hw << ", ";
        log << "WARP HRESULT 0x" << std::hex << warp;
        throw GraphicsError(warp, log.str());
      }
    }
    if (debug)
      check(gpu.As(&messages));
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    rd.ScissorEnable = TRUE;
    check(gpu->CreateRasterizerState(&rd, &raster));
    check(gpu->CreateVertexShader(vs_code().data(), vs_code().size(), nullptr, &vs));
    check(gpu->CreatePixelShader(ps_code().data(), ps_code().size(), nullptr, &ps));
    if (software) {
      check(gpu->CreatePixelShader(std::data(flat_ps), sizeof flat_ps, nullptr, &flat));
      D3D11_FEATURE_DATA_D3D11_OPTIONS options{};
      if (SUCCEEDED(gpu->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof options)) &&
          options.ClearView)
        check(ctx.As(&clearContext));
    }
    D3D11_BUFFER_DESC buffer{};
    buffer.ByteWidth = sizeof(Quad);
    buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    buffer.Usage = D3D11_USAGE_DYNAMIC;
    buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    check(gpu->CreateBuffer(&buffer, nullptr, &constants));
    if (!software) {
      check(gpu->CreateVertexShader(std::data(batch_vs), sizeof batch_vs, nullptr, &batchVertex));
      check(gpu->CreatePixelShader(std::data(batch_ps), sizeof batch_ps, nullptr, &batchPixel));
      buffer.ByteWidth = sizeof(Batch);
      check(gpu->CreateBuffer(&buffer, nullptr, &instances));
    }
    D3D11_BLEND_DESC bd{};
    auto& b = bd.RenderTarget[0];
    b.BlendEnable = TRUE;
    b.SrcBlend = b.SrcBlendAlpha = D3D11_BLEND_ONE;
    b.DestBlend = b.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    b.BlendOp = b.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    b.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    check(gpu->CreateBlendState(&bd, &blend));
    ComPtr<IDXGIDevice> dx;
    check(gpu.As(&dx));
    ComPtr<IDXGIAdapter> adapter;
    check(dx->GetAdapter(&adapter));
    DXGI_ADAPTER_DESC description{};
    check(adapter->GetDesc(&description));
    adapterInfo = description;
    if (FAILED(adapter.As(&memory)))
      memory.Reset();  // Requires Windows 10.
    if (auto run = diagnostics::startup()) {
      run->localMemoryKiB = {};
      ComPtr<IDXGIAdapter3> usage;
      if (!software && SUCCEEDED(adapter.As(&usage))) {
        run->localMemoryKiB = [usage]() -> std::optional<size_t> {
          DXGI_QUERY_VIDEO_MEMORY_INFO info{};
          if (FAILED(usage->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)))
            return {};
          return size_t(info.CurrentUsage / hostMetrics::bytesPerKiB);
        };
      }
    }
    LARGE_INTEGER version{};
    if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &version)))
      std::cerr << "driver=" << HIWORD(version.HighPart) << "." << LOWORD(version.HighPart) << "."
                << HIWORD(version.LowPart) << "." << LOWORD(version.LowPart) << "\n";
    std::cerr << "adapter vendor=" << std::hex << description.VendorId << " device=" << description.DeviceId
              << " luid=" << description.AdapterLuid.HighPart << ":" << description.AdapterLuid.LowPart << std::dec
              << "\n";
    check(adapter->GetParent(IID_PPV_ARGS(&factory)));
    check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2.GetAddressOf()));
    dw = writeFactory();
    font = defaultFormat(*dw.Get());
    font->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    font->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
  }
};
inline void validateCapture(Device& d) {
  if (d.messages) {
    auto count = d.messages->GetNumStoredMessages();
    bool errors = false;
    for (UINT64 i = 0; i < count; i++) {
      SIZE_T length = 0;
      check(d.messages->GetMessage(i, nullptr, &length));
      if (length < sizeof(D3D11_MESSAGE))
        throw std::runtime_error("invalid D3D message length");
      // The driver appends the description after the aligned message.
      std::vector<D3D11_MESSAGE> storage(1 + (length - 1) / sizeof(D3D11_MESSAGE));
      auto message = storage.data();
      check(d.messages->GetMessage(i, message, &length));
      if (message->Severity <= D3D11_MESSAGE_SEVERITY_WARNING) {
        std::cerr << message->pDescription << "\n";
        errors = true;
      }
    }
    if (errors)
      throw std::runtime_error("D3D11 validation");
    std::cout << "D3D11 debug layer clean\n";
  }
}
constexpr unsigned textureLimit(D3D_FEATURE_LEVEL level) {
  // FL 10.x supports at most 8192 texels along either axis.
  return level < D3D_FEATURE_LEVEL_11_0 ? 8192u : D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION;
}
// Images may take half of the graphics memory that nothing else uses. Without
// a known budget, allow a moderate amount.
constexpr size_t spriteLimit(std::optional<diagnostics::VideoMemory> memory, size_t sprites) {
  constexpr size_t unknownBudget = 512 * 1024 * 1024;
  if (!memory)
    return unknownBudget;
  const auto others = memory->used - std::min<uint64_t>(memory->used, sprites);
  return size_t(std::max<uint64_t>(reserveBytes, (memory->budget - std::min(memory->budget, others)) / 2));
}
static_assert(spriteLimit(diagnostics::VideoMemory{1000000000, 300000000}, 100000000) == 400000000 &&
              spriteLimit(diagnostics::VideoMemory{1000, 2000}, 0) == reserveBytes);
static_assert(textureLimit(D3D_FEATURE_LEVEL_10_0) == 8192 && textureLimit(D3D_FEATURE_LEVEL_10_1) == 8192 &&
              textureLimit(D3D_FEATURE_LEVEL_11_0) == 16384);
struct Target : Renderer {
  Device& d;
  ComPtr<IDXGISwapChain1> swap;
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> rt;
  ComPtr<ID3D11Texture2D> readback;
  // Pack complete DirectWrite runs, keeping contextual shaping and fallback.
  // Keep short pages for sparse windows and scrolling lists. Tiles use texel
  // coordinates, so pages can vary in height without changing the shader.
  static constexpr unsigned extent = 1024;
  static constexpr unsigned initialHeight = 128;
  struct Page {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    unsigned height = initialHeight;
    unsigned left = 0, top = 0, shelf = 0;
    uint64_t used = 0, generation = 0;
    // Area of the labels on this page, and of those drawn in the used frame.
    size_t filled = 0, drawn = 0;
    bool place(unsigned w, unsigned h) {
      if (left + w > extent) {
        top += shelf + 2;
        left = shelf = 0;
      }
      return top + h <= height;
    }
  };
  std::vector<Page> pages;
  size_t current = 0;
  uint64_t frame = 0;
  // Different labels drawn in the current frame.
  size_t drawnLabels = 0;
  ID3D11Texture2D* atlas() const { return pages.empty() ? nullptr : pages.front().texture.Get(); }
  struct Sprite {
    Bitmap image;
    uint64_t used;
    ComPtr<ID3D11ShaderResourceView> texture;
  };
  // Ordered by last use. Each entry keeps its image alive, so the index can
  // use the image address as a key.
  std::list<Sprite> sprites;
  std::unordered_map<const Image*, std::list<Sprite>::iterator> spriteIndex;
  size_t spriteBytes = 0;
  void forgetOldestSprite() {
    const auto& image = sprites.front().image;
    spriteBytes -= image->bgra.size();
    spriteIndex.erase(image.get());
    sprites.pop_front();
  }
  struct Usage {
    size_t count = 0, bytes = 0;
  };
  // Images that the current frame has not drawn.
  Usage idleSprites() const {
    Usage idle{sprites.size(), spriteBytes};
    for (auto it = sprites.rbegin(); it != sprites.rend() && it->used == frame; ++it) {
      --idle.count;
      idle.bytes -= it->image->bgra.size();
    }
    return idle;
  }
  ID3D11ShaderResourceView* sprite(const Bitmap& bitmap, Rect& tile) {
    tile = {0, 0, -float(bitmap->width), float(bitmap->height)};
    auto* stats = diagnostics::recording();
    if (auto found = spriteIndex.find(bitmap.get()); found != spriteIndex.end()) {
      auto entry = found->second;
      entry->used = frame;
      sprites.splice(sprites.end(), sprites, entry);
      if (stats)
        ++stats->spriteHits;
      return entry->texture.Get();
    }
    const auto bytes = bitmap->bgra.size();
    if (spriteBytes + bytes > reserveBytes) {
      const auto limit = spriteLimit(d.video_memory(), spriteBytes);
      while (!sprites.empty() && spriteBytes + bytes > limit)
        forgetOldestSprite();
    }
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = bitmap->width;
    desc.Height = bitmap->height;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    D3D11_SUBRESOURCE_DATA source{bitmap->bgra.data(), bitmap->width * 4, 0};
    ComPtr<ID3D11Texture2D> image;
    check(d.gpu->CreateTexture2D(&desc, &source, &image));
    if (auto timing = diagnostics::recording())
      ++timing->textureAllocations;
    if (stats)
      ++stats->spriteUploads;
    Sprite next{bitmap, frame, {}};
    check(d.gpu->CreateShaderResourceView(image.Get(), nullptr, &next.texture));
    std::list<Sprite> added;
    added.push_back(std::move(next));
    spriteIndex.emplace(bitmap.get(), added.begin());
    sprites.splice(sprites.end(), added);
    spriteBytes += bytes;
    return sprites.back().texture.Get();
  }
  ComPtr<IWICImagingFactory> imaging;
  struct Upload {
    ComPtr<IWICBitmap> bitmap;
    ComPtr<ID3D11Texture2D> image;
    ComPtr<ID2D1RenderTarget> canvas;
    ComPtr<ID2D1SolidColorBrush> brush;
    unsigned width = 0, height = 0;
  } upload;
  struct Label {
    std::string text;
    float width = 0, height = 0, scale = 1;
    Rect tile;
    uint32_t foreground = 0;
    float fontSize = 0;
    bool bold = false, underline = false;
    std::vector<TextRun> runs;
    bool wrap = false, rtl = false;
    bool ellipsis = false;
    TextAlign align = TextAlign::leading;
    LabelStyle appearance{};
    size_t page = 0;
    bool origin = false;
    ComPtr<IDWriteTextLayout> layout{};
    uint64_t used = 0;
    size_t footprint() const { return size_t(tile.w + 2) * size_t(tile.h + 2); }
    bool matches(const Element& n, float factor, bool checkColor = true) const {
      return text == n.text && width == n.bounds.w && height == n.bounds.h && scale == factor &&
             fontSize == n.fontSize && bold == n.bold && underline == n.underline && runs == n.runs && wrap == n.wrap &&
             rtl == n.rtl && align == n.align && ellipsis == n.ellipsis && appearance == n.labelStyle &&
             origin == n.textAtOrigin && (!checkColor || foreground == n.foreground.value_or(defaultTextColor));
    }
  };
  // Atlas labels need exact ID lookup and page eviction, never key order.
  std::unordered_multimap<Id, Label> labels;
  // Runs larger than a page own a texture. It holds either the whole run or
  // the part that was visible when it was drawn.
  struct Area {
    unsigned left = 0, top = 0, right = 0, bottom = 0;
    size_t bytes() const { return size_t(right - left) * (bottom - top) * 4; }
    bool contains(const Area& a) const {
      return left <= a.left && top <= a.top && right >= a.right && bottom >= a.bottom;
    }
    Rect tile() const {
      // Loads left of or above the area fall outside the texture and are zero.
      return {-float(left), -float(top), float(right), float(bottom)};
    }
  };
  struct LargeLabel {
    Label key;
    unsigned width = 0, height = 0;
    Area area;
    ComPtr<ID3D11ShaderResourceView> view;
    uint64_t used = 0;
  };
  std::map<Id, LargeLabel> large;
  size_t largeBytes = 0;
  // A page index remains valid through growth. Recycling a page invalidates
  // its coordinates, so check its generation before using a preloaded tile.
  struct Prepared {
    const Element* node;
    D3D11_RECT clip;
    Rect tile;
    size_t page;
    uint64_t generation;
  };
  std::vector<Prepared> prepared;
  void forgetLarge(std::map<Id, LargeLabel>::iterator it) {
    largeBytes -= it->second.area.bytes();
    large.erase(it);
  }
  // Every label drawn in this frame stays cached. Overlapping labels could
  // still grow without bound, so a limit based on the surface size applies.
  size_t surfaceBytes() const { return size_t(width) * height * 4; }
  // Hidden content kept for reuse, such as the rows that just scrolled away or
  // the previous tab. One full surface is enough to return to it.
  size_t hiddenBytes() const { return std::max(reserveBytes, surfaceBytes()); }
  size_t largeLabelLimit() const { return hiddenBytes() + 2 * surfaceBytes(); }
  size_t liveLargeBytes() const {
    size_t total = 0;
    for (const auto& [id, entry] : large)
      if (entry.used == frame)
        total += entry.area.bytes();
    return total;
  }
  void forgetOldestLarge() {
    forgetLarge(std::min_element(large.begin(), large.end(), [](const auto& a, const auto& b) {
      return a.second.used < b.second.used;
    }));
  }
  // The budgets cover only what the current frame does not show. Entries are
  // evicted oldest first, so idle ones always go before live ones.
  void trimCaches() {
    for (auto idle = idleSprites(); idle.count > reserveSprites || idle.bytes > hiddenBytes(); --idle.count) {
      idle.bytes -= sprites.front().image->bgra.size();
      forgetOldestSprite();
    }
    trimPages();
    if (largeBytes <= hiddenBytes())
      return;
    const auto live = liveLargeBytes();
    while (largeBytes - live > hiddenBytes())
      forgetOldestLarge();
  }
  void resetAtlas() {
    spriteIndex.clear();
    sprites.clear();
    spriteBytes = 0;
    labels.clear();
    large.clear();
    largeBytes = 0;
    std::vector<Prepared>().swap(prepared);
    upload = {};
    pages.clear();
    current = 0;
  }
  // The visible part of a run in its own pixels. The clip lies within the
  // target, so this is always a valid surface size.
  static Area visible(const Element& n, float scale, const D3D11_RECT& clip, unsigned width, unsigned height) {
    auto crop = [](LONG first, LONG last, float origin, unsigned size) {
      auto pixel = [&](float center) {
        return unsigned(std::clamp(std::floor(center - origin), 0.f, float(size)));
      };
      return std::pair{pixel(float(first) + .5f), pixel(float(last) + .5f)};
    };
    auto [x0, x1] = crop(clip.left, clip.right, n.bounds.x * scale, width);
    auto [y0, y1] = crop(clip.top, clip.bottom, n.bounds.y * scale, height);
    if (x0 >= x1 || y0 >= y1)
      return {};
    return {x0, y0, x1, y1};
  }
  Page makePage(unsigned h) {
    Page next;
    while (next.height < h)
      next.height *= 2;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = extent;
    desc.Height = next.height;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    check(d.gpu->CreateTexture2D(&desc, nullptr, &next.texture));
    if (auto timing = diagnostics::recording())
      ++timing->textureAllocations;
    check(d.gpu->CreateShaderResourceView(next.texture.Get(), nullptr, &next.view));
    return next;
  }
  size_t hiddenPages() const {
    constexpr size_t pageBytes = size_t(extent) * extent * 4;
    return std::max(reservePages, (surfaceBytes() + pageBytes - 1) / pageBytes);
  }
  // Labels that fill the surface once take at most four times their area when
  // packed. Only overlapping labels can need more.
  size_t pageLimit() const {
    constexpr size_t pageArea = size_t(extent) * extent;
    return hiddenPages() + 4 * ((size_t(width) + extent) * (size_t(height) + extent) / pageArea + 1);
  }
  size_t labelLimit() const { return std::max(reserveLabels, 2 * drawnLabels); }
  // The share of a page's labels that this frame has drawn so far.
  double usage(const Page& page) const {
    if (page.used != frame)
      return 0;
    return page.filled ? double(page.drawn) / double(page.filled) : 1;
  }
  bool mostlyHidden(const Page& page) const { return usage(page) < .5; }
  size_t leastUsedPage() const {
    size_t result = 0;
    for (size_t i = 1; i < pages.size(); ++i)
      if (std::pair(usage(pages[i]), pages[i].used) < std::pair(usage(pages[result]), pages[result].used))
        result = i;
    return result;
  }
  ID3D11ShaderResourceView* use(Label& label) {
    auto& page = pages[label.page];
    if (std::exchange(page.used, frame) != frame)
      page.drawn = 0;
    if (std::exchange(label.used, frame) != frame) {
      page.drawn += label.footprint();
      ++drawnLabels;
    }
    return page.view.Get();
  }
  Page& addPage(unsigned h) {
    pages.push_back(makePage(h));
    current = pages.size() - 1;
    return pages.back();
  }
  Page& recycle(size_t index, unsigned h) {
    auto& page = pages[index];
    const auto generation = page.generation + 1;
    if (page.height < h)
      page = makePage(h);
    page.generation = generation;
    page.left = page.top = page.shelf = 0;
    page.filled = page.drawn = 0;
    current = index;
    std::erase_if(labels, [&](const auto& item) {
      return item.second.page == index;
    });
    return page;
  }
  void removePage(size_t index) {
    const auto last = pages.size() - 1;
    std::erase_if(labels, [&](const auto& item) {
      return item.second.page == index;
    });
    if (index != last) {
      for (auto& [id, label] : labels)
        if (label.page == last)
          label.page = index;
      pages[index] = std::move(pages[last]);
    }
    pages.pop_back();
    if (current == last)
      current = index;
    current = std::min(current, pages.size() - 1);
  }
  // Give back pages above the reserve once their labels are hidden. Labels that
  // are still drawn from a mostly hidden page move to another one in the next
  // frame. Move one page at a time to spread that work.
  void trimPages() {
    for (bool moved = false; pages.size() > hiddenPages();) {
      const auto index = leastUsedPage();
      const bool idle = pages[index].used != frame;
      if (!idle && (moved || !mostlyHidden(pages[index])))
        return;
      moved = moved || !idle;
      removePage(index);
    }
  }
  // Prefer a page that the last two frames left unused. Otherwise grow as long
  // as the frame needs the other pages. Each frame marks its cached labels
  // before it adds new ones, so a page that is mostly hidden can be reused.
  // Draws and copies share an immediate context, so earlier draws consume their
  // tiles before the storage is reused.
  Page& reserve(unsigned w, unsigned h) {
    const bool room = labels.size() < labelLimit();
    if (!pages.empty() && room && pages[current].place(w, h))
      return pages[current];
    auto oldest = std::min_element(pages.begin(), pages.end(), [](const Page& a, const Page& b) {
      return a.used < b.used;
    });
    const bool live = oldest != pages.end() && oldest->used + 1 >= frame;
    if (!pages.empty() && !live)
      return recycle(size_t(oldest - pages.begin()), h);
    if (pages.empty() || (room && pages.size() < hiddenPages())) {
      // Preserve recent rows for reverse scrolling as the working set grows.
      const auto pageHeight = pages.empty() ? initialHeight : std::min(extent, pages.back().height * 2);
      return addPage(std::max(h, pageHeight));
    }
    // Expand short pages before adding more. Keep the page index and texel
    // positions valid for every cached run.
    if (room) {
      for (size_t i = 0; i < pages.size(); ++i) {
        auto& page = pages[i];
        if (page.height == extent)
          continue;
        if (!page.place(w, h)) {
          if (page.top + h > extent)
            continue;
          auto next = makePage(extent);
          d.ctx->CopySubresourceRegion(next.texture.Get(), 0, 0, 0, 0, page.texture.Get(), 0, nullptr);
          page.texture = std::move(next.texture);
          page.view = std::move(next.view);
          page.height = extent;
        }
        current = i;
        return page;
      }
    }
    const auto least = leastUsedPage();
    if (room && !mostlyHidden(pages[least]) && pages.size() < pageLimit())
      return addPage(extent);
    return recycle(least, h);
  }
  void trim() override {
    readback.Reset();
    resetAtlas();
  }
  static Id labelKey(const Element& n) {
    constexpr size_t sharedLabelLimit = 4096;
    return n.text.size() <= sharedLabelLimit ? Id(std::hash<std::string>{}(n.text)) : n.id;
  }
  ID3D11ShaderResourceView* cachedLabel(const Element& n,
                                        float scale,
                                        Rect& tile,
                                        Id hash,
                                        ComPtr<IDWriteTextLayout>* layout = nullptr,
                                        size_t* index = nullptr) {
    // A lookup for a layout to reuse repeats an earlier one.
    auto* stats = layout ? nullptr : diagnostics::recording();
    if (stats)
      ++stats->labelLookups;
    auto [firstLabel, lastLabel] = labels.equal_range(hash);
    for (auto it = firstLabel; it != lastLabel; ++it) {
      if (!it->second.matches(n, scale, false))
        continue;
      if (it->second.foreground != n.foreground.value_or(defaultTextColor)) {
        if (layout && it->second.layout)
          *layout = it->second.layout;
        continue;
      }
      if (index)
        *index = it->second.page;
      if (stats)
        ++stats->labelHits;
      tile = it->second.tile;
      return use(it->second);
    }
    return nullptr;
  }
  ID3D11ShaderResourceView* label(
      const Element& n, float scale, const D3D11_RECT& clip, Rect& tile, size_t* index = nullptr) {
    const float insetForText = n.textAtOrigin ? 0.f : float(hostMetrics::labelInset);
    if (!n.paintText || n.text.empty() || n.bounds.w <= insetForText)
      return nullptr;
    const auto w = n.bounds.w, h = n.bounds.h;
    const auto hash = labelKey(n);
    ComPtr<IDWriteTextLayout> layout;
    if (auto hit = cachedLabel(n, scale, tile, hash, &layout, index))
      return hit;
    if (auto it = large.find(n.id); it != large.end()) {
      auto& entry = it->second;
      if (entry.key.matches(n, scale)) {
        auto area = visible(n, scale, clip, entry.width, entry.height);
        if (!area.bytes())
          return nullptr;
        if (entry.area.contains(area)) {
          if (auto* p = diagnostics::cacheProbe)
            p->wide.lookup(true);
          entry.used = frame;
          tile = entry.area.tile();
          return entry.view.Get();
        }
      }
      forgetLarge(it);
    }
    // Cache under the requested text, which may differ from the drawn text.
    Label key{n.text,
              w,
              h,
              scale,
              {},
              n.foreground.value_or(defaultTextColor),
              n.fontSize,
              n.bold,
              n.underline,
              n.runs,
              n.wrap,
              n.rtl,
              n.ellipsis,
              n.align,
              n.labelStyle};
    key.origin = n.textAtOrigin;
    auto shown = repaired(n.text);
    const auto& appearance = n.labelStyle;
    if (appearance.maxLines || (n.ellipsis && appearance.truncateFrom != TruncateFrom::end)) {
      auto shaper = windows_text();
      const float room = w - insetForText;
      shown = appearance.maxLines ? clamp_text(*shaper, shown, room, appearance.maxLines, n.fontSize)
                                  : truncate_text(*shaper, shown, room, appearance.truncateFrom, n.fontSize);
    }
    auto runs = n.runs;
    if (shown != n.text) {
      if (runs.size() == 1 && !runs.front().first && runs.front().last == n.text.size())
        runs.front().last = shown.size();
      else
        runs.clear();
    }
    if (shown.empty())
      return nullptr;
    DWRITE_TEXT_RANGE range{};
    const bool reuse = layout != nullptr;
    if (auto* p = diagnostics::cacheProbe)
      p->layouts.lookup(reuse);
    if (!reuse) {
      auto t = display(shown);
      check(d.dw->CreateTextLayout(t.data(), UINT32(t.size()), d.font.Get(), w - insetForText, h, &layout));
      if (auto timing = diagnostics::recording())
        ++timing->textLayouts;
      range = {0, UINT32(t.size())};
      if (n.fontSize != uiDefaults::fontSize)
        check(layout->SetFontSize(n.fontSize, range));
      if (appearance.lineHeight) {
        float spacing = *appearance.lineHeight;
        check(layout->SetLineSpacing(
            DWRITE_LINE_SPACING_METHOD_UNIFORM, spacing, std::min(spacing, (spacing + n.fontSize * .6f) * .5f)));
      }
      if (n.bold)
        check(layout->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, range));
      if (n.textAtOrigin) {
        check(layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR));
        check(layout->SetWordWrapping(n.wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP));
      } else if (n.wrap)
        check(layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP));
      if (n.align != TextAlign::leading) {
        check(layout->SetTextAlignment(n.align == TextAlign::center     ? DWRITE_TEXT_ALIGNMENT_CENTER
                                       : n.align == TextAlign::trailing ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                                                        : DWRITE_TEXT_ALIGNMENT_JUSTIFIED));
      }
      if (n.ellipsis) {
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        ComPtr<IDWriteInlineObject> sign;
        check(d.dw->CreateEllipsisTrimmingSign(layout.Get(), &sign));
        check(layout->SetTrimming(&trim, sign.Get()));
      }
      if (n.rtl)
        check(layout->SetReadingDirection(DWRITE_READING_DIRECTION_RIGHT_TO_LEFT));
      // The text is valid here, so a run that splits a character is an error.
      apply_runs(*d.dw.Get(), layout.Get(), shown, runs);
    }
    DWRITE_TEXT_METRICS metrics{};
    check(layout->GetMetrics(&metrics));
    DWRITE_LINE_METRICS line{};
    bool rule = n.underline && metrics.lineCount == 1;
    if (rule) {
      UINT32 lines{};
      check(layout->GetLineMetrics(&line, 1, &lines));
    } else if (n.underline && !reuse)
      check(layout->SetUnderline(TRUE, range));
    auto tw = UINT(std::ceil(
        std::min(w, metrics.left + metrics.widthIncludingTrailingWhitespace + hostMetrics::textOverhang) * scale));
    auto th = UINT(std::ceil(h * scale));
    if (!tw || !th)
      return nullptr;
    bool oversized = tw > extent || th > extent;
    Area area{0, 0, tw, th};
    if (oversized) {
      // Draw the whole run when it is modest, so scrolling reuses it. Text can
      // be far larger than any texture. Then only draw the visible share.
      auto needed = visible(n, scale, clip, tw, th);
      if (!needed.bytes())
        return nullptr;
      const auto limit = textureLimit(d.gpu->GetFeatureLevel());
      if (tw > limit || th > limit || area.bytes() > reserveBytes / 4 ||
          liveLargeBytes() + area.bytes() > hiddenBytes())
        area = needed;
    }
    const unsigned fullWidth = tw, fullHeight = th;
    const unsigned cropX = area.left, cropY = area.top;
    tw = area.right - area.left;
    th = area.bottom - area.top;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    // Rasterize consecutive runs into one growable surface. Only the requested
    // subrectangle is copied. An oversized run keeps its own surface.
    Upload transient;
    auto& scratch = oversized ? transient : upload;
    if (auto* p = diagnostics::cacheProbe; p && !oversized)
      p->upload.lookup(scratch.width >= tw && scratch.height >= th);
    if (scratch.width < tw || scratch.height < th) {
      Upload next;
      auto capacity = [oversized](unsigned need, unsigned prior) {
        return oversized ? need : std::max(prior, std::bit_ceil(need));
      };
      desc.Width = next.width = capacity(tw, scratch.width);
      desc.Height = next.height = capacity(th, scratch.height);
      if (!oversized && !imaging) {
        const auto hr =
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&imaging));
        if (hr != CO_E_NOTINITIALIZED)
          check(hr);
      }
      if (!oversized && imaging) {
        check(imaging->CreateBitmap(
            next.width, next.height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &next.bitmap));
        auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                                  D2D1::PixelFormat(desc.Format, D2D1_ALPHA_MODE_PREMULTIPLIED),
                                                  USER_DEFAULT_SCREEN_DPI * scale,
                                                  USER_DEFAULT_SCREEN_DPI * scale);
        check(d.d2->CreateWicBitmapRenderTarget(next.bitmap.Get(), &props, &next.canvas));
      } else {
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        check(d.gpu->CreateTexture2D(&desc, nullptr, &next.image));
        if (auto timing = diagnostics::recording())
          ++timing->textureAllocations;
        ComPtr<IDXGISurface> surface;
        check(next.image.As(&surface));
        auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                                  D2D1::PixelFormat(desc.Format, D2D1_ALPHA_MODE_PREMULTIPLIED),
                                                  USER_DEFAULT_SCREEN_DPI * scale,
                                                  USER_DEFAULT_SCREEN_DPI * scale);
        check(d.d2->CreateDxgiSurfaceRenderTarget(surface.Get(), &props, &next.canvas));
      }
      check(next.canvas->CreateSolidColorBrush(D2D1::ColorF(defaultTextColor), &next.brush));
      scratch = std::move(next);
    }
    auto& canvas = scratch.canvas;
    auto& brush = scratch.brush;
    auto& image = scratch.image;
    brush->SetColor(D2D1::ColorF(n.foreground.value_or(defaultTextColor)));
    canvas->SetDpi(USER_DEFAULT_SCREEN_DPI * scale, USER_DEFAULT_SCREEN_DPI * scale);
    if (std::any_of(runs.begin(), runs.end(), [](const auto& r) {
          return r.color.has_value();
        }))
      apply_runs(*d.dw.Get(), layout.Get(), shown, runs, canvas.Get());
    canvas->BeginDraw();
    canvas->Clear(D2D1::ColorF(0u, 0.f));
    if (oversized)
      canvas->SetTransform(D2D1::Matrix3x2F::Translation(-float(cropX) / scale, -float(cropY) / scale));
    if (appearance.background) {
      brush->SetColor(D2D1::ColorF(*appearance.background));
      float start = insetForText + metrics.left;
      canvas->FillRectangle(D2D1::RectF(start, metrics.top, start + metrics.width, metrics.top + metrics.height),
                            brush.Get());
      brush->SetColor(D2D1::ColorF(n.foreground.value_or(defaultTextColor)));
    }
    canvas->DrawTextLayout(D2D1::Point2F(insetForText, 0), layout.Get(), brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    if (rule) {
      // Keep the label underline on whole device pixels. Fractional
      // DirectWrite decoration coverage varies between D3D drivers.
      auto ruleX = std::round((insetForText + metrics.left) * scale);
      auto ruleY = std::round((metrics.top + line.baseline + n.fontSize / hostMetrics::underlineOffsetDivisor) * scale);
      auto right = std::min(float(cropX + tw), std::round((insetForText + metrics.left + metrics.width) * scale));
      float stroke = appearance.underlineWidth
                         ? *appearance.underlineWidth * scale
                         : std::max(1.f, std::round(n.fontSize * scale / hostMetrics::underlineThicknessDivisor));
      auto bottom = std::min(float(cropY + th), ruleY + stroke);
      if (appearance.underlineColor)
        brush->SetColor(D2D1::ColorF(*appearance.underlineColor));
      if (appearance.wavy && stroke > 0) {
        float step = std::max(2.f, stroke * 2);
        int first = static_cast<int>(std::max(0.f, std::floor((float(cropX) - ruleX) / step)));
        for (int j = first; ruleX + float(j) * step < right; ++j) {
          float start = ruleX + float(j) * step;
          float sign = (j % 2) ? 1.f : -1.f;
          canvas->DrawLine(D2D1::Point2F(start / scale, (ruleY + sign * stroke) / scale),
                           D2D1::Point2F(std::min(start + step, right) / scale, (ruleY - sign * stroke) / scale),
                           brush.Get(),
                           stroke / scale);
        }
      } else if (ruleX < right && ruleY < bottom)
        canvas->FillRectangle(D2D1::RectF(ruleX / scale, ruleY / scale, right / scale, bottom / scale), brush.Get());
    }
    check(canvas->EndDraw());
    if (oversized) {
      ComPtr<ID3D11ShaderResourceView> view;
      check(d.gpu->CreateShaderResourceView(image.Get(), nullptr, &view));
      tile = area.tile();
      while (!large.empty() && largeBytes + area.bytes() > largeLabelLimit())
        forgetOldestLarge();
      largeBytes += area.bytes();
      if (auto* p = diagnostics::cacheProbe)
        p->wide.lookup(false);
      auto& entry = large[n.id];
      entry = {std::move(key), fullWidth, fullHeight, area, std::move(view), frame};
      return entry.view.Get();
    }
    auto& page = reserve(tw, th);
    if (scratch.bitmap) {
      WICRect source{0, 0, static_cast<INT>(tw), static_cast<INT>(th)};
      ComPtr<IWICBitmapLock> lock;
      check(scratch.bitmap->Lock(&source, WICBitmapLockRead, &lock));
      UINT stride = 0, bytes = 0;
      BYTE* pixels = nullptr;
      check(lock->GetStride(&stride));
      check(lock->GetDataPointer(&bytes, &pixels));
      if (!pixels || stride < tw * 4 || bytes < size_t(th - 1) * stride + tw * 4)
        throw std::runtime_error("invalid text bitmap");
      D3D11_BOX target{page.left, page.top, 0, page.left + tw, page.top + th, 1};
      d.ctx->UpdateSubresource(page.texture.Get(), 0, &target, pixels, stride, 0);
    } else {
      D3D11_BOX region{0, 0, 0, tw, th, 1};
      d.ctx->CopySubresourceRegion(page.texture.Get(), 0, page.left, page.top, 0, image.Get(), 0, &region);
    }
    if (auto probe = diagnostics::stress()) {
      ++probe->uploads;
      if (std::exchange(probe->removeAfterUpload, false)) {
        ++probe->injected;
        check(DXGI_ERROR_DEVICE_REMOVED);
      }
    }
    tile = {float(page.left), float(page.top), float(tw), float(th)};
    page.left += tw + 2;
    page.shelf = std::max(th, page.shelf);
    key.tile = tile;
    page.filled += key.footprint();
    key.page = current;
    constexpr size_t layoutLimit = 64;
    if (labels.size() < layoutLimit && n.text.size() <= 256 &&
        std::none_of(n.runs.begin(), n.runs.end(), [](const auto& run) {
          return run.color || run.object || run.face;
        }))
      key.layout = layout;
    if (index)
      *index = current;
    return use(labels.emplace(hash, std::move(key))->second);
  }
  // Whether anything drawn in this logical rectangle can reach the clip. One
  // extra pixel covers antialiased edges.
  static bool reaches(Rect r, float scale, const D3D11_RECT& clip) {
    return r.x * scale - 1 < float(clip.right) && r.y * scale - 1 < float(clip.bottom) &&
           (r.x + r.w) * scale + 1 > float(clip.left) && (r.y + r.h) * scale + 1 > float(clip.top);
  }
  static bool shadowReaches(const Element& n, float scale, const D3D11_RECT& clip) {
    auto cast = [&](float dx, float dy, float grow) {
      return reaches(
          {n.bounds.x + dx - grow, n.bounds.y + dy - grow, n.bounds.w + 2 * grow, n.bounds.h + 2 * grow}, scale, clip);
    };
    if (n.shadowBlur > 0 && cast(0, 0, n.shadowBlur * 1.5f))
      return true;
    return std::any_of(n.shadows.begin(), n.shadows.end(), [&](auto& layer) {
      return !layer.inner && cast(layer.offset.x, layer.offset.y, std::max(.01f, layer.blur) + layer.spread);
    });
  }
  unsigned width = 0, height = 0;
  explicit Target(Device& device) : d(device) {}
  bool injectRemoval = false;
  bool rejectPresent = false;
  bool software() const { return d.software; }
  bool presentationFailed = false;
  ID3D11Texture2D* capture = nullptr;
  void checkPresentation(HRESULT hr) {
    presentationFailed = FAILED(hr);
    check(hr);
  }
  void detach() {
    d.ctx->OMSetRenderTargets(0, nullptr, nullptr);
    resetAtlas();
    readback.Reset();
    rt.Reset();
    texture.Reset();
    swap.Reset();
    width = height = 0;
  }
  // Commit a fully allocated offscreen surface without dropping this
  // device's atlas or sprites. Allocation failure leaves the old target intact.
  void adoptSurface(Target& fresh) noexcept {
    readback.Reset();
    texture = std::move(fresh.texture);
    rt = std::move(fresh.rt);
    width = fresh.width;
    height = fresh.height;
  }
  void resize(HWND hwnd, unsigned w, unsigned h) {
    if (!w || !h || (rt && width == w && height == h))
      return;
    d.ctx->OMSetRenderTargets(0, nullptr, nullptr);
    // The atlas, upload surface and sprites have no swapchain references.
    // Text hits already require identical layout metrics and scale.
    readback.Reset();
    rt.Reset();
    texture.Reset();
    width = w;
    height = h;
    if (hwnd) {
      if (!swap) {
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = w;
        desc.Height = h;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        checkPresentation(d.factory->CreateSwapChainForHwnd(d.gpu.Get(), hwnd, &desc, nullptr, nullptr, &swap));
      } else
        check(swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0));
      check(swap->GetBuffer(0, IID_PPV_ARGS(&texture)));
    } else {
      D3D11_TEXTURE2D_DESC desc{};
      desc.Width = w;
      desc.Height = h;
      desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
      desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
      desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
      check(d.gpu->CreateTexture2D(&desc, nullptr, &texture));
    }
    check(d.gpu->CreateRenderTargetView(texture.Get(), nullptr, &rt));
  }
  void draw(const Scene& scene, float scale) override {
    draw_with_clear(scene, scale, {16.f / 255, 25.f / 255, 35.f / 255, 1.f});
  }
  void draw_with_clear(const Scene& scene, float scale, const std::array<float, 4>& clear) {
    using Timer = diagnostics::Timings::Clock;
    auto timings = diagnostics::recording();
    auto begin = timings ? Timer::now() : Timer::time_point{};
    auto c = d.ctx.Get();
    D3D11_VIEWPORT viewport{0, 0, float(width), float(height), 0, 1};
    c->ClearRenderTargetView(rt.Get(), clear.data());
    c->OMSetRenderTargets(1, rt.GetAddressOf(), nullptr);
    c->RSSetViewports(1, &viewport);
    c->RSSetState(d.raster.Get());
    c->OMSetBlendState(d.blend.Get(), nullptr, ~0u);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    c->VSSetShader(d.vs.Get(), nullptr, 0);
    c->PSSetShader(d.ps.Get(), nullptr, 0);
    c->VSSetConstantBuffers(0, 1, d.constants.GetAddressOf());
    c->PSSetConstantBuffers(0, 1, d.constants.GetAddressOf());
    // A failed frame skips the trim below, so catch up before counting anew.
    trimCaches();
    ++frame;
    drawnLabels = 0;
    auto clipFor = [&](const Element& n) {
      D3D11_RECT clip{0, 0, LONG(width), LONG(height)};
      if (n.clip) {
        auto b = *n.clip;
        // Clamp first. A distant edge does not fit in an integer.
        auto pixel = [&](float v, unsigned limit) {
          return LONG(std::lround(std::clamp(v * scale, 0.f, float(limit))));
        };
        clip = {pixel(b.x, width), pixel(b.y, height), pixel(b.x + b.w, width), pixel(b.y + b.h, height)};
      }
      return clip;
    };
    prepared.clear();
    const auto queued = timings ? Timer::now() : Timer::time_point{};
    // Mark every cached label first. Adding a missing one can then tell which
    // pages this frame still needs.
    constexpr auto missing = std::numeric_limits<size_t>::max();
    bool complete = true;
    for (const auto& node : scene.nodes) {
      if (!node.visible || node.image || !node.paintText || node.text.empty() || node.bounds.w <= 0 ||
          node.bounds.h <= 0)
        continue;
      // The text of a large element may still fit on a page.
      const bool wide = node.bounds.w * scale > float(extent) || node.bounds.h * scale > float(extent);
      if (wide && large.contains(node.id))
        continue;
      const auto clip = clipFor(node);
      if (clip.left >= clip.right || clip.top >= clip.bottom || !reaches(node.bounds, scale, clip))
        continue;
      Rect tile{};
      size_t index = missing;
      if (cachedLabel(node, scale, tile, labelKey(node), nullptr, &index))
        prepared.push_back({&node, clip, tile, index, pages[index].generation});
      else if (!wide) {
        prepared.push_back({&node, clip, tile, missing, 0});
        complete = false;
      }
    }
    if (!complete)
      for (auto& entry : prepared) {
        if (entry.page != missing)
          continue;
        label(*entry.node, scale, entry.clip, entry.tile, &entry.page);
        if (entry.page != missing)
          entry.generation = pages[entry.page].generation;
      }
    if (timings)
      timings->assets += Timer::now() - queued;
    auto uploadQuad = [&](const Quad& quad) {
      D3D11_MAPPED_SUBRESOURCE map{};
      check(c->Map(d.constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map));
      std::memcpy(map.pData, &quad, sizeof quad);
      c->Unmap(d.constants.Get(), 0);
    };
    // Queue only cache hits. A miss may recycle an atlas page, so flush
    // before any operation that can overwrite a queued tile.
    Batch batch{float(width), float(height), {}, {}};
    unsigned count = 0;
    D3D11_RECT batchClip{};
    // Consecutive frames of changing labels often straddle two pages.
    std::array<ID3D11ShaderResourceView*, 2> views{};
    auto flush = [&] {
      if (!count)
        return;
      D3D11_MAPPED_SUBRESOURCE mapped{};
      check(c->Map(d.instances.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped));
      std::memcpy(mapped.pData, &batch, offsetof(Batch, items) + count * sizeof(BatchItem));
      c->Unmap(d.instances.Get(), 0);
      c->RSSetScissorRects(1, &batchClip);
      c->VSSetConstantBuffers(0, 1, d.instances.GetAddressOf());
      c->VSSetShader(d.batchVertex.Get(), nullptr, 0);
      c->PSSetShader(d.batchPixel.Get(), nullptr, 0);
      c->PSSetShaderResources(0, 2, views.data());
      c->DrawInstanced(4, count, 0, 0);
      if (timings)
        ++timings->drawCalls;
      count = 0;
      views = {};
      c->PSSetShaderResources(0, 2, views.data());
      c->VSSetConstantBuffers(0, 1, d.constants.GetAddressOf());
      c->VSSetShader(d.vs.Get(), nullptr, 0);
      c->PSSetShader(d.ps.Get(), nullptr, 0);
    };
    size_t cursor = 0;
    for (auto& n : scene.nodes) {
      const Prepared* ready = cursor < prepared.size() && prepared[cursor].node == &n ? &prepared[cursor++] : nullptr;
      if (ready && (ready->page >= pages.size() || pages[ready->page].generation != ready->generation))
        ready = nullptr;
      if (ready && timings)
        ++timings->preparedHits;
      if (!n.visible)
        continue;
      auto [x, y, w, h] = n.bounds;
      if (w <= 0 || h <= 0)
        continue;
      const auto clip = ready ? ready->clip : clipFor(n);
      if (clip.left >= clip.right || clip.top >= clip.bottom)
        continue;
      if (n.image && (!n.text.empty() || n.role == Role::edit))
        throw std::invalid_argument("use separate image and text elements");
      const bool inside = ready || reaches(n.bounds, scale, clip);
      if (!inside && !shadowReaches(n, scale, clip))
        continue;
      if (d.instances && inside && !n.image && !n.borderWidths && !n.corners && !n.gradient && n.borderWidth == 0 &&
          n.shadowBlur == 0 && n.shadows.empty() && n.role != Role::edit) {
        Rect tile = ready ? ready->tile : Rect{};
        const bool text = n.paintText && !n.text.empty();
        auto* view = ready ? pages[ready->page].view.Get() : text ? cachedLabel(n, scale, tile, labelKey(n)) : nullptr;
        if (!text || view) {
          const bool thirdPage = view && views[1] && view != views[0] && view != views[1];
          if (count && (count == batchSize || thirdPage || !EqualRect(&clip, &batchClip)))
            flush();
          batchClip = clip;
          const unsigned slot = view && views[0] && view != views[0] ? 1u : 0u;
          if (view)
            views[slot] = view;
          auto& item = batch.items[count++];
          item = {{x * scale, y * scale, w * scale, h * scale},
                  {},
                  tile,
                  scale * std::min(n.radius, std::min(w, h) / 2),
                  n.opacity,
                  slot,
                  0};
          unpack(n.color, item.color);
          item.color[3] = std::clamp(n.fillOpacity, 0.f, 1.f);
          continue;
        }
      }
      flush();
      c->RSSetScissorRects(1, &clip);
      auto rgb = n.color;
      Quad q{{x * scale, y * scale, w * scale, h * scale},
             {},
             float(width),
             float(height),
             scale * std::min(n.radius, std::min(w, h) / 2),
             n.opacity,
             {},
             {},
             {}};
      unpack(rgb, q.color);
      unpack(n.borderColor, q.border);
      q.border[3] = std::max(0.f, n.borderWidth * scale);
      if (n.borderWidths) {
        auto edges = *n.borderWidths;
        q.widths = {edges.top * scale, edges.right * scale, edges.bottom * scale, edges.left * scale};
      } else {
        float b = q.border[3];
        q.widths = {b, b, b, b};
      }
      q.borderStyle = float(n.borderStyle);
      q.corners = {q.radius, q.radius, q.radius, q.radius};
      if (n.corners) {
        auto corner = [&](float r) {
          return scale * std::clamp(r, 0.f, std::min(w, h) / 2);
        };
        auto& v = *n.corners;
        q.corners = {corner(v.topLeft), corner(v.topRight), corner(v.bottomRight), corner(v.bottomLeft)};
      }
      unpack(n.gradient.value_or(rgb), q.bottom);
      q.color[3] = q.bottom[3] = std::clamp(n.fillOpacity, 0.f, 1.f);
      ID3D11ShaderResourceView* unbound = nullptr;
      c->PSSetShaderResources(0, 1, &unbound);
      for (const auto& layer : n.shadows) {
        if (layer.inner)
          continue;
        auto shadow = q;
        float blur = std::max(.01f, layer.blur * scale);
        float grow = blur + layer.spread * scale;
        shadow.bounds = {q.bounds.x + layer.offset.x * scale - grow,
                         q.bounds.y + layer.offset.y * scale - grow,
                         q.bounds.w + 2 * grow,
                         q.bounds.h + 2 * grow};
        if (shadow.bounds.w <= 0 || shadow.bounds.h <= 0)
          continue;
        shadow.radius = std::max(0.f, q.radius + grow);
        shadow.border[3] = -blur;
        unpack(layer.color, shadow.color);
        shadow.opacity *= layer.opacity;
        c->PSSetShader(d.ps.Get(), nullptr, 0);
        uploadQuad(shadow);
        c->Draw(4, 0);
        if (timings)
          ++timings->drawCalls;
      }
      if (n.shadowBlur > 0) {
        // Legacy shadow color is black.
        auto shadow = q;
        float blur = n.shadowBlur * scale;
        shadow.bounds = {q.bounds.x - blur,
                         q.bounds.y - blur * hostMetrics::shadowOffset,
                         q.bounds.w + 2 * blur,
                         q.bounds.h + 2 * blur};
        shadow.radius += blur;
        shadow.border[3] = -blur;
        unpack(0, shadow.color);
        shadow.opacity *= hostMetrics::shadowOpacity;
        c->PSSetShader(d.ps.Get(), nullptr, 0);
        uploadQuad(shadow);
        c->Draw(4, 0);
        if (timings)
          ++timings->drawCalls;
      }
      if (!inside)
        continue;
      auto prepare = timings ? Timer::now() : Timer::time_point{};
      ID3D11ShaderResourceView* srv = nullptr;
      if (ready) {
        srv = pages[ready->page].view.Get();
        q.tile = ready->tile;
      } else
        srv = n.image ? sprite(n.image, q.tile) : label(n, scale, clip, q.tile);
      if (n.role == Role::edit && n.text.empty() && (!n.placeholder.empty() || !n.accessibleName.empty())) {
        auto placeholder = n;
        placeholder.text = n.placeholder.empty() ? n.accessibleName : n.placeholder;
        srv = label(placeholder, scale, clip, q.tile);
      }
      if (timings)
        timings->assets += Timer::now() - prepare;
      if (d.flat) {
        auto aligned = [](float x) {
          return std::trunc(x) == x;
        };
        bool simple = !n.image && !n.borderWidths && !n.corners && !n.gradient && q.radius == 0 && !q.border[3] &&
                      aligned(q.bounds.x) && aligned(q.bounds.y) && aligned(q.bounds.w) && aligned(q.bounds.h);
        // WARP can clear the opaque background without running a pixel
        // shader. Restrict the remaining draw to the glyph tile. Inner shadows
        // are drawn afterwards and need the full clip.
        const bool inset = std::any_of(n.shadows.begin(), n.shadows.end(), [](const auto& layer) {
          return layer.inner;
        });
        if (simple && !inset && d.clearContext && q.opacity == 1 && q.color[3] == 1) {
          auto clampPixel = [](float v, LONG lo, LONG hi) {
            return LONG(std::clamp(v, float(lo), float(hi)));
          };
          auto b = q.bounds;
          D3D11_RECT area{clampPixel(b.x, clip.left, clip.right),
                          clampPixel(b.y, clip.top, clip.bottom),
                          clampPixel(b.x + b.w, clip.left, clip.right),
                          clampPixel(b.y + b.h, clip.top, clip.bottom)};
          if (area.left >= area.right || area.top >= area.bottom)
            continue;
          d.clearContext->ClearView(rt.Get(), q.color.data(), &area, 1);
          if (!srv)
            continue;
          area.right = clampPixel(b.x + q.tile.w, area.left, area.right);
          area.bottom = clampPixel(b.y + q.tile.h, area.top, area.bottom);
          if (area.left >= area.right || area.top >= area.bottom)
            continue;
          c->RSSetScissorRects(1, &area);
        }
        c->PSSetShader(simple ? d.flat.Get() : d.ps.Get(), nullptr, 0);
      }
      uploadQuad(q);
      c->PSSetShaderResources(0, 1, &srv);
      c->Draw(4, 0);
      if (timings)
        ++timings->drawCalls;
      for (const auto& layer : n.shadows) {
        if (!layer.inner)
          continue;
        auto shadow = q;
        shadow.borderStyle = -1;
        shadow.tile = {
            layer.offset.x * scale, layer.offset.y * scale, std::max(.01f, layer.blur * scale), layer.spread * scale};
        unpack(layer.color, shadow.color);
        shadow.opacity *= layer.opacity;
        c->PSSetShader(d.ps.Get(), nullptr, 0);
        uploadQuad(shadow);
        c->Draw(4, 0);
        if (timings)
          ++timings->drawCalls;
      }
    }
    flush();
    ID3D11ShaderResourceView* empty = nullptr;
    c->PSSetShaderResources(0, 1, &empty);
    c->OMSetRenderTargets(0, nullptr, nullptr);
    if (capture)
      c->CopyResource(capture, texture.Get());
    trimCaches();
    if (auto* p = diagnostics::cacheProbe) {
      p->atlas.retained(labels.size());
      for (auto& page : pages)
        p->atlas.bytes += size_t(extent) * page.height * 4;
      p->wide.retained(large.size(), largeBytes);
      p->images.retained(sprites.size(), spriteBytes);
      p->upload.retained(size_t(upload.width != 0), size_t(upload.width) * upload.height * 4);
      p->layouts.retained(std::count_if(labels.begin(), labels.end(), [](auto& item) {
        return item.second.layout != nullptr;
      }));
      p->prepared.retained(prepared.size(), prepared.capacity() * sizeof(Prepared));
    }
    if (auto probe = diagnostics::stress()) {
      ++probe->frames;
      probe->labels = std::max(probe->labels, labels.size());
      probe->spriteBytes = std::max(probe->spriteBytes, spriteBytes);
      probe->uploadBytes = std::max(probe->uploadBytes, size_t(upload.width) * upload.height * 4);
      const auto idle = idleSprites();
      if (labels.size() > labelLimit() || idle.count > reserveSprites || idle.bytes > hiddenBytes() ||
          pages.size() > pageLimit() || probe->uploadBytes > reserveBytes)
        throw std::runtime_error("renderer cache bound exceeded");
    }
    if (std::exchange(injectRemoval, false))
      check(DXGI_ERROR_DEVICE_REMOVED);
    if (swap) {
      if (std::exchange(rejectPresent, false))
        checkPresentation(DXGI_ERROR_UNSUPPORTED);
      auto submit = timings ? Timer::now() : Timer::time_point{};
      const auto result = swap->Present(1, 0);
      checkPresentation(result);
      if (auto startup = diagnostics::startup(); startup && result == S_OK && startup->first == Timer::time_point{}) {
        startup->first = Timer::now();
        startup->warp = d.software;
      }
      if (timings) {
        if (result == S_OK)
          ++timings->successful;
        timings->draw += submit - begin;
        timings->present += Timer::now() - submit;
      }
    }
  }
};
// Delegate composition, caret, selection, clipboard and undo to the Win32
// text service while an edit element is focused.

}  // namespace gpui::win_graphics
