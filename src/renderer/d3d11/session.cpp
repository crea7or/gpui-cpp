#include "device.h"
#include <gpui/capture.h>
#include <fstream>
#include "quad_ps.h"
#include "quad_vs.h"
namespace gpui {
namespace win_graphics {
std::span<const unsigned char> vs_code() {
  return quad_vs;
}
std::span<const unsigned char> ps_code() {
  return quad_ps;
}
}  // namespace win_graphics
using namespace win_graphics;
static std::vector<unsigned char> read_bgra(Device& device, Target& target, unsigned width, unsigned height);
#ifdef GPUI_Q01
// Keep two independent renderer instances alive across the same 930 draws
// as the upstream headless context. Neither side waits for a swapchain.
std::function<std::vector<unsigned char>()> comparison_window(View& view) {
  using diagnostics::comparisonHeight;
  using diagnostics::comparisonWidth;
  struct Session {
    Device device{Mode::hardware};
    Target target{device};
    Frame frame;
    Session() { target.resize(nullptr, comparisonWidth, comparisonHeight); }
  };
  return [s = std::make_shared<Session>(), &view] {
    s->frame.present(view, s->target, {comparisonWidth, comparisonHeight, 1, {}, {}});
    return read_bgra(s->device, s->target, comparisonWidth, comparisonHeight);
  };
}
#endif
struct NativeCapture::State {
  struct Apartment {
    HRESULT status = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Apartment() {
      if (status != RPC_E_CHANGED_MODE)
        check(status);
    }
    ~Apartment() {
      if (SUCCEEDED(status))
        CoUninitialize();
    }
  } apartment;
  const std::thread::id owner = std::this_thread::get_id();
  Device device;
  Frame frame;
  std::unique_ptr<Target> target;
  ComPtr<ID3D11Texture2D> staging;
  unsigned width = 0, height = 0;
  explicit State(Mode mode) : device(mode) {}
  void require_owner() const {
    if (owner != std::this_thread::get_id())
      throw std::logic_error("capture thread affinity");
  }
};
static void check_capture_size(unsigned w, unsigned h) {
  if (!w || !h || w > hostMetrics::maxCaptureEdge || h > hostMetrics::maxCaptureEdge || size_t(w) * h > SIZE_MAX / 4)
    throw std::invalid_argument("capture dimensions");
}
NativeCapture::NativeCapture(unsigned w, unsigned h, Mode mode) {
  check_capture_size(w, h);
  state = std::make_unique<State>(mode);
  resize(w, h);
}
NativeCapture::~NativeCapture() = default;
Frame& NativeCapture::frame() & {
  state->require_owner();
  return state->frame;
}
void NativeCapture::resize(unsigned w, unsigned h) {
  state->require_owner();
  check_capture_size(w, h);
  if (w == state->width && h == state->height)
    return;
  auto target = std::make_unique<Target>(state->device);
  target->resize(nullptr, w, h);
  D3D11_TEXTURE2D_DESC desc{};
  target->texture->GetDesc(&desc);
  desc.BindFlags = 0;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  check(state->device.gpu->CreateTexture2D(&desc, nullptr, &staging));
  if (state->target)
    state->target->adoptSurface(*target);
  else
    state->target = std::move(target);
  state->target->capture = staging.Get();
  state->staging = std::move(staging);
  state->width = w;
  state->height = h;
}
void NativeCapture::draw(View& view, std::vector<unsigned char>& rgba, float scale) {
  state->require_owner();
  const auto width = state->width, height = state->height;
  if (!(scale > 0 && std::isfinite(scale) && std::isfinite(width / scale) && std::isfinite(height / scale)))
    throw std::invalid_argument("capture scale");
  rgba.reserve(size_t(width) * height * 4);
  if (!state->frame.present(view, *state->target, {width / scale, height / scale, scale, {}, {}}))
    throw std::runtime_error("frame not presented");
  auto& ctx = state->device.ctx;
  D3D11_MAPPED_SUBRESOURCE map{};
  check(ctx->Map(state->staging.Get(), 0, D3D11_MAP_READ, 0, &map));
  detail::ScopeExit unmap{[&] {
    ctx->Unmap(state->staging.Get(), 0);
  }};
  if (map.RowPitch < size_t(width) * 4)
    throw std::runtime_error("invalid capture pitch");
  rgba.resize(size_t(width) * height * 4);
  for (size_t y = 0; y < height; ++y) {
    auto src = static_cast<const unsigned char*>(map.pData) + y * map.RowPitch;
    auto dest = rgba.data() + y * width * 4;
    // Packed loads avoid four independent byte writes per pixel and allow
    // vectorization even when the mapped row has padding.
    for (size_t x = 0; x < width; ++x) {
      uint32_t pixel;
      std::memcpy(&pixel, src + x * 4, sizeof pixel);
      pixel = (pixel & 0xff00ff00u) | ((pixel & 255u) << 16) | ((pixel >> 16) & 255u);
      std::memcpy(dest + x * 4, &pixel, sizeof pixel);
    }
  }
}
std::vector<unsigned char> render_bgra(const Scene& scene, unsigned width, unsigned height, float scale, Mode mode) {
  if (!width || !height || width > hostMetrics::maxCaptureEdge || height > hostMetrics::maxCaptureEdge ||
      !std::isfinite(scale) || scale <= 0)
    throw std::invalid_argument("invalid capture dimensions");
  std::array<wchar_t, 2> flag{};
  bool debug = GetEnvironmentVariableW(L"GPUI_VALIDATE_CAPTURE", flag.data(), 2) == 1 && flag[0] == L'1';
  Device device(mode, false, debug);
  Target target(device);
  target.resize(nullptr, width, height);
  target.draw(scene, scale);
  return read_bgra(device, target, width, height);
}
static void copy_bgra(
    Device& device, Target& target, unsigned width, unsigned height, std::vector<unsigned char>& data) {
  // Reuse up to a UHD capture, without pinning oversized staging surfaces.
  constexpr size_t stagingBudget = 32 * 1024 * 1024;
  ComPtr<ID3D11Texture2D> temporary;
  auto& read = size_t(width) * height <= stagingBudget / 4 ? target.readback : temporary;
  if (auto* p = diagnostics::cacheProbe) {
    p->staging.lookup(read != nullptr);
    p->staging.retained(size_t(&read == &target.readback), &read == &target.readback ? size_t(width) * height * 4 : 0);
  }
  if (!read) {
    D3D11_TEXTURE2D_DESC desc{};
    target.texture->GetDesc(&desc);
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.Usage = D3D11_USAGE_STAGING;
    check(device.gpu->CreateTexture2D(&desc, nullptr, &read));
    if (auto* timing = diagnostics::recording())
      ++timing->textureAllocations;
  }
  device.ctx->CopyResource(read.Get(), target.texture.Get());
  const size_t rowBytes = size_t(width) * 4;
  data.reserve(rowBytes * height);
  {
    D3D11_MAPPED_SUBRESOURCE map{};
    check(device.ctx->Map(read.Get(), 0, D3D11_MAP_READ, 0, &map));
    detail::ScopeExit unmap{[&] {
      device.ctx->Unmap(read.Get(), 0);
    }};
    if (map.RowPitch < rowBytes)
      throw std::runtime_error("invalid readback pitch");
    data.clear();
    auto pixels = std::span(static_cast<const unsigned char*>(map.pData), size_t(height) * map.RowPitch);
    if (map.RowPitch == rowBytes)
      data.insert(data.end(), pixels.begin(), pixels.end());
    else
      for (unsigned y = 0; y < height; ++y) {
        auto row = pixels.subspan(size_t(y) * map.RowPitch, rowBytes);
        data.insert(data.end(), row.begin(), row.end());
      }
  }
  validateCapture(device);
}
static std::vector<unsigned char> read_bgra(Device& device, Target& target, unsigned width, unsigned height) {
  std::vector<unsigned char> data;
  copy_bgra(device, target, width, height, data);
  return data;
}
struct D3D11Session::State {
  Mode mode;
  std::thread::id owner = std::this_thread::get_id();
  std::shared_ptr<Device> device;
  explicit State(Mode m) : mode(m), device(std::make_shared<Device>(m, false, false)) {}
  void require_owner() const {
    if (owner != std::this_thread::get_id())
      throw std::logic_error("D3D11 thread affinity");
  }
};
struct D3D11Renderer::Data {
  D3D11Session session;
  struct Queries {
    ComPtr<ID3D11Query> clock, start, end, pipeline;
    explicit Queries(ID3D11Device& gpu) {
      auto create = [&](D3D11_QUERY type, ComPtr<ID3D11Query>& result) {
        D3D11_QUERY_DESC desc{type, 0};
        check(gpu.CreateQuery(&desc, result.GetAddressOf()));
      };
      create(D3D11_QUERY_TIMESTAMP_DISJOINT, clock);
      create(D3D11_QUERY_TIMESTAMP, start);
      create(D3D11_QUERY_TIMESTAMP, end);
      create(D3D11_QUERY_PIPELINE_STATISTICS, pipeline);
    }
    void begin(ID3D11DeviceContext& ctx) {
      ctx.Begin(clock.Get());
      ctx.Begin(pipeline.Get());
      ctx.End(start.Get());
    }
    void finish(ID3D11DeviceContext& ctx) {
      ctx.End(end.Get());
      ctx.End(pipeline.Get());
      ctx.End(clock.Get());
    }
  };
  bool collecting = false;
  std::deque<Queries> pending, available;
  GpuStats stats;
  void discard() {
    pending.clear();
    available.clear();
    stats = {};
  }
  void drain(bool wait) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    auto read = [&](const ComPtr<ID3D11Query>& query, auto& value) {
      for (;;) {
        HRESULT hr = device->ctx->GetData(query.Get(), &value, sizeof(value), D3D11_ASYNC_GETDATA_DONOTFLUSH);
        if (hr == S_OK)
          return true;
        check(hr);
        if (!wait)
          return false;
        if (std::chrono::steady_clock::now() >= until)
          throw std::runtime_error("GPU query timeout");
        std::this_thread::yield();
      }
    };
    while (!pending.empty()) {
      const auto& frame = pending.front();
      D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock{};
      D3D11_QUERY_DATA_PIPELINE_STATISTICS pipeline{};
      UINT64 first{}, last{};
      if (!read(frame.clock, clock) || !read(frame.start, first) || !read(frame.end, last) ||
          !read(frame.pipeline, pipeline))
        return;
      if (!clock.Disjoint && clock.Frequency && last >= first) {
        double ns = double(last - first) * 1e9 / double(clock.Frequency);
        if (ns < double(INT64_MAX))
          stats.frame_times.emplace_back(static_cast<int64_t>(ns));
      }
      stats.vertex_shader_invocations.push_back(pipeline.VSInvocations);
      stats.fragment_shader_invocations.push_back(pipeline.PSInvocations);
      available.push_back(std::move(pending.front()));
      pending.pop_front();
    }
  }
  // Keep the old device alive until the last sibling has rebuilt its target.
  std::shared_ptr<Device> device;
  std::unique_ptr<Target> target;
  unsigned width = 0, height = 0;
  std::unique_ptr<SpriteAtlas> sprites;
  explicit Data(const D3D11Session& s) : session(s) {}
  void replace(std::shared_ptr<Device> next, unsigned w, unsigned h) {
    auto fresh = std::make_unique<Target>(*next);
    fresh->resize(nullptr, w, h);
    if (device == next && target)
      target->adoptSurface(*fresh);
    else {
      discard();
      target = std::move(fresh);
    }
    device = std::move(next);
    width = w;
    height = h;
  }
};
D3D11Session::D3D11Session(Mode mode) : state(std::make_shared<State>(mode)) {}
bool D3D11Session::device_removed() const {
  state->require_owner();
  return FAILED(state->device->gpu->GetDeviceRemovedReason());
}
std::function<bool()> D3D11Session::device_monitor(std::function<void(const D3D11Session&)> recovered) const {
  return [session = *this, callback = std::move(recovered)] {
    if (!session.device_removed())
      return false;
    auto next = std::make_shared<Device>(session.state->mode, false, false);
    session.state->device = std::move(next);
    if (callback)
      callback(session);
    return true;
  };
}
void D3D11Renderer::mark_drawable() {
  resize(data->width, data->height);
}
GpuSpecs D3D11Session::gpu_specs() const {
  state->require_owner();
  auto& info = state->device->adapterInfo;
  return {win_graphics::utf8(std::data(info.Description)),
          info.VendorId,
          info.DeviceId,
          state->device->software,
          info.DedicatedVideoMemory};
}
std::unique_ptr<D3D11Renderer> D3D11Session::create_renderer(unsigned width, unsigned height) const {
  state->require_owner();
  auto result = std::unique_ptr<D3D11Renderer>(new D3D11Renderer(*this));
  result->resize(width, height);
  return result;
}
void D3D11Session::recover_renderer(D3D11Renderer& renderer) {
  state->require_owner();
  auto& data = *renderer.data;
  if (!same_session(data.session))
    throw std::invalid_argument("foreign renderer");
  auto next = std::make_shared<Device>(state->mode, false, false);
  data.replace(next, data.width, data.height);
  state->device = std::move(next);
}
D3D11Renderer::D3D11Renderer(const D3D11Session& s) : data(std::make_unique<Data>(s)) {}
D3D11Renderer::~D3D11Renderer() = default;
GpuSpecs D3D11Renderer::gpu_specs() const {
  return data->session.gpu_specs();
}
SpriteAtlas& D3D11Renderer::sprite_atlas() {
  data->session.state->require_owner();
  if (!data->sprites)
    data->sprites = std::make_unique<SpriteAtlas>();
  return *data->sprites;
}
void D3D11Renderer::trim() {
  data->session.state->require_owner();
  if (data->target)
    data->target->trim();
}
void D3D11Renderer::resize(unsigned width, unsigned height) {
  auto& s = *data->session.state;
  s.require_owner();
  if (!width || !height || width > hostMetrics::maxCaptureEdge || height > hostMetrics::maxCaptureEdge)
    throw std::invalid_argument("invalid target size");
  if (width != data->width || height != data->height || data->device != s.device)
    data->replace(s.device, width, height);
}
void D3D11Renderer::draw(const Scene& scene, float scale) {
  if (!(std::isfinite(scale) && scale > 0))
    throw std::invalid_argument("invalid scale");
  resize(data->width, data->height);
  data->target->draw(scene, scale);
}
void D3D11Renderer::enable_gpu_stats(bool enabled) {
  data->session.state->require_owner();
  if (!enabled)
    data->discard();
  data->collecting = enabled;
}
GpuStats D3D11Renderer::take_gpu_stats() {
  data->session.state->require_owner();
  if (!data->collecting)
    throw std::logic_error("GPU statistics disabled");
  if (data->device != data->session.state->device)
    throw std::logic_error("GPU device changed");
  data->drain(true);
  check(data->device->gpu->GetDeviceRemovedReason());
  return std::exchange(data->stats, {});
}
void D3D11Renderer::render_scene(const Scene& scene, unsigned width, unsigned height) {
  resize(width, height);
  auto& ctx = *data->device->ctx.Get();
  if (!data->collecting) {
    data->target->draw_with_clear(scene, 1, {0, 0, 0, 1});
  } else {
    // Submitted work is flushed below. Limit outstanding driver queries.
    data->drain(data->pending.size() >= 64);
    if (data->available.empty())
      data->pending.emplace_back(*data->device->gpu.Get());
    else {
      data->pending.push_back(std::move(data->available.front()));
      data->available.pop_front();
    }
    auto& frame = data->pending.back();
    frame.begin(ctx);
    try {
      data->target->draw_with_clear(scene, 1, {0, 0, 0, 1});
    } catch (...) {
      frame.finish(ctx);
      data->pending.pop_back();
      throw;
    }
    frame.finish(ctx);
  }
  ctx.Flush();
}
BgraImage D3D11Renderer::render_scene_to_image(const Scene& scene, unsigned width, unsigned height) {
  resize(width, height);
  data->target->draw_with_clear(scene, 1, {0, 0, 0, 1});
  return BgraImage::from_bgra(width, height, read_bgra(*data->device, *data->target, width, height));
}
void D3D11Renderer::render_into(const Scene& scene, std::vector<unsigned char>& bgra, float scale) {
  draw(scene, scale);
  copy_bgra(*data->device, *data->target, data->width, data->height, bgra);
}
std::vector<unsigned char> D3D11Renderer::render_to_image(const Scene& scene, float scale) {
  draw(scene, scale);
  return read_bgra(*data->device, *data->target, data->width, data->height);
}

void render_check(Mode mode, const char* reference) {
  if (mode == Mode::hardware && !reference) {
    Device ordered(Mode::automatic, false, false, false, false, true);
    if (ordered.hardwareAttempts < 2 || ordered.software)
      throw std::runtime_error("premature software fallback");
  }
  if (mode == Mode::automatic)
    check_exhaustion();
  // In the automatic-mode diagnostic, deterministically force the failure
  // before D3D11CreateDevice, then render using the actual WARP device.
  Device d(mode, mode == Mode::automatic, reference != nullptr);
  if (mode == Mode::automatic && !d.software)
    throw std::runtime_error("fallback failed");
  Target t(d);
  if (reference) {
    constexpr unsigned width = 256, height = 128;
    std::vector<unsigned char> expected(width * height * 4);
    std::ifstream input(reference, std::ios::binary);
    if (!input.read(reinterpret_cast<char*>(expected.data()), static_cast<std::streamsize>(expected.size())) ||
        input.peek() != EOF)
      throw std::runtime_error("bad BGRA reference");
    struct ProbeWindow {
      ProbeWindow() = default;
      ProbeWindow(const ProbeWindow&) = delete;
      ProbeWindow& operator=(const ProbeWindow&) = delete;
      ProbeWindow(ProbeWindow&&) = delete;
      ProbeWindow& operator=(ProbeWindow&&) = delete;
      HWND handle = CreateWindowExW(0,
                                    L"STATIC",
                                    L"GPUI capture",
                                    WS_POPUP,
                                    0,
                                    0,
                                    width,
                                    height,
                                    nullptr,
                                    nullptr,
                                    GetModuleHandleW(nullptr),
                                    nullptr);
      ~ProbeWindow() {
        if (handle)
          DestroyWindow(handle);
      }
    } probe;
    if (!probe.handle)
      throw std::runtime_error("capture window");
    std::vector<unsigned char> textFrame;
    for (HWND hwnd : {HWND{}, probe.handle}) {
      t.resize(hwnd, width, height);
      Scene scene;
      scene.add({1, {8, 8, 64, 40}, "", Role::button, probeBackground, 0});
      scene.add({2, {48, 24, 48, 32}, "", Role::label, 0xbb5533, 0, 128.f / 255, Rect{48, 24, 32, 24}});
      D3D11_TEXTURE2D_DESC desc{};
      t.texture->GetDesc(&desc);
      desc.BindFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      desc.Usage = D3D11_USAGE_STAGING;
      ComPtr<ID3D11Texture2D> read;
      check(d.gpu->CreateTexture2D(&desc, nullptr, &read));
      t.capture = read.Get();
      t.draw(scene, 2);
      t.capture = nullptr;
      D3D11_MAPPED_SUBRESOURCE map{};
      check(d.ctx->Map(read.Get(), 0, D3D11_MAP_READ, 0, &map));
      int worst = 0;
      unsigned bad = 0;
      for (unsigned y = 0; y < height; y++) {
        auto row = std::span(static_cast<const unsigned char*>(map.pData), size_t(height) * map.RowPitch)
                       .subspan(size_t(y) * map.RowPitch, map.RowPitch);
        for (unsigned x = 0; x < width * 4; x++) {
          int delta = std::abs(int(row[x]) - int(expected[y * width * 4 + x]));
          worst = std::max(worst, delta);
          if (delta > 1)
            bad++;
        }
      }
      d.ctx->Unmap(read.Get(), 0);
      std::cout << (hwnd ? "swapchain " : "offscreen ") << "GPUI BGRA max channel error " << worst
                << " outside one level " << bad << "\n";
      if (bad)
        throw std::runtime_error("GPUI overlap difference");
      scene.add({3, {8, 8, 64, 40}, "Test", Role::label, probeBackground, 0});
      scene.nodes.back().fillOpacity = 0;
      t.capture = read.Get();
      t.draw(scene, 2);
      t.capture = nullptr;
      std::vector<unsigned char> captured(width * height * 4);
      check(d.ctx->Map(read.Get(), 0, D3D11_MAP_READ, 0, &map));
      for (unsigned y = 0; y < height; ++y)
        std::memcpy(std::span(captured).subspan(y * width * 4).data(),
                    std::span(static_cast<const unsigned char*>(map.pData), size_t(height) * map.RowPitch)
                        .subspan(size_t(y) * map.RowPitch)
                        .data(),
                    width * 4);
      d.ctx->Unmap(read.Get(), 0);
      if (!hwnd)
        textFrame = std::move(captured);
      else if (textFrame != captured)
        throw std::runtime_error("swapchain text differs from offscreen");
      else
        std::cout << "Offscreen and swapchain text frames identical\n";
      t.detach();
    }
  }
  std::vector<unsigned> originalPixels;
  for (float scale : {1.f, 1.25f, 1.5f, 2.f, 1.f}) {
    auto width = UINT(128 * scale);
    t.resize(nullptr, width, UINT(64 * scale));
    Scene s;
    s.add({1, {8, 8, 112, 40}, "Test", Role::button, probeBackground});
    t.draw(s, scale);
    D3D11_TEXTURE2D_DESC desc{};
    t.texture->GetDesc(&desc);
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.Usage = D3D11_USAGE_STAGING;
    ComPtr<ID3D11Texture2D> read;
    check(d.gpu->CreateTexture2D(&desc, nullptr, &read));
    d.ctx->CopyResource(read.Get(), t.texture.Get());
    D3D11_MAPPED_SUBRESOURCE map{};
    check(d.ctx->Map(read.Get(), 0, D3D11_MAP_READ, 0, &map));
    auto pixel = [&](unsigned x, unsigned y) {
      auto pixels = std::span(static_cast<const unsigned char*>(map.pData), size_t(desc.Height) * map.RowPitch);
      unsigned value{};
      std::memcpy(&value,
                  pixels.subspan(size_t(y) * map.RowPitch + size_t(x) * sizeof(value), sizeof(value)).data(),
                  sizeof(value));
      return value & 0xffffff;
    };
    bool ok = pixel(0, 0) == 0x101923 && pixel(UINT(100 * scale), UINT(24 * scale)) == probeBackground;
    unsigned glyph = 0;
    for (unsigned y = UINT(12 * scale); y < UINT(44 * scale); y++)
      for (unsigned x = UINT(20 * scale); x < UINT(70 * scale); x++)
        if ((pixel(x, y) & 255) > 180)
          glyph++;
    // Returning to 1x reuses the retained atlas tile. The scratch upload
    // still contains the 2x glyphs, so compare the entire 1x frame instead.
    const bool reused = reference && scale == 1.f && !originalPixels.empty();
    if (reference && scale == 1.f) {
      for (UINT y = 0; y < desc.Height; ++y)
        for (UINT x = 0; x < desc.Width; ++x) {
          if (reused)
            ok = ok && originalPixels[size_t(y) * desc.Width + x] == pixel(x, y);
          else
            originalPixels.push_back(pixel(x, y));
        }
    }
    d.ctx->Unmap(read.Get(), 0);
    if (!ok || !glyph)
      throw std::runtime_error("readback mismatch");
    if (reference && !reused) {
      // Validate atlas placement against the independently rasterized upload.
      // Use the opaque interior to exclude rounded corners and edge AA.
      D3D11_TEXTURE2D_DESC uploadDesc{};
      D3D11_MAPPED_SUBRESOURCE raster{};
      std::vector<unsigned char> data;
      if (t.upload.bitmap) {
        uploadDesc.Width = t.upload.width;
        uploadDesc.Height = t.upload.height;
        raster.RowPitch = uploadDesc.Width * 4;
        data.resize(size_t(raster.RowPitch) * uploadDesc.Height);
        check(t.upload.bitmap->CopyPixels(nullptr, raster.RowPitch, UINT(data.size()), data.data()));
      } else {
        t.upload.image->GetDesc(&uploadDesc);
        uploadDesc.BindFlags = 0;
        uploadDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        uploadDesc.Usage = D3D11_USAGE_STAGING;
        ComPtr<ID3D11Texture2D> source;
        check(d.gpu->CreateTexture2D(&uploadDesc, nullptr, &source));
        d.ctx->CopyResource(source.Get(), t.upload.image.Get());
        check(d.ctx->Map(source.Get(), 0, D3D11_MAP_READ, 0, &raster));
        data.resize(size_t(raster.RowPitch) * uploadDesc.Height);
        std::memcpy(data.data(), raster.pData, data.size());
        d.ctx->Unmap(source.Get(), 0);
      }
      check(d.ctx->Map(read.Get(), 0, D3D11_MAP_READ, 0, &map));
      unsigned checked = 0, bad = 0;
      for (UINT y = 0; y < uploadDesc.Height; ++y)
        for (UINT x = 0; x < uploadDesc.Width; ++x) {
          auto raw = std::span(data).subspan(size_t(y) * raster.RowPitch + size_t(x) * 4, 4);
          if (!raw[3])
            continue;
          ++checked;
          auto rgb = pixel(x + UINT(8 * scale), y + UINT(8 * scale));
          for (int channel = 0; channel < 3; ++channel) {
            int background = static_cast<int>((probeBackground >> (8 * channel)) & 255);
            int expected = raw[channel] + (background * (255 - raw[3]) + 127) / 255;
            int actual = static_cast<int>((rgb >> (8 * channel)) & 255);
            if (std::abs(expected - actual) > 1)
              ++bad;
          }
        }
      d.ctx->Unmap(read.Get(), 0);
      std::cout << "DirectWrite ink pixels=" << checked << " misplaced channels=" << bad << "\n";
      if (!checked || bad)
        throw std::runtime_error("atlas glyph placement");
    }
    std::cout << "width=" << width << " glyph pixels=" << glyph << "\n";
  }
  // Simulate an exhausted page and force another upload of the same size. The
  // page is live, so the run goes to a second page.
  ComPtr<ID3D11Texture2D> previousAtlas = t.atlas();
  auto previousUpload = t.upload.canvas;
  auto pageOf = [&](std::string_view text) -> std::optional<size_t> {
    for (const auto& entry : t.labels)
      if (entry.second.text == text)
        return entry.second.page;
    return {};
  };
  D3D11_TEXTURE2D_DESC pageDesc{};
  if (previousAtlas)
    previousAtlas->GetDesc(&pageDesc);
  if (pageDesc.Width != Target::extent || pageDesc.Height != Target::initialHeight)
    throw std::runtime_error("initial atlas dimensions");
  t.pages.front().top = Target::extent;
  Scene fresh;
  fresh.add({2, {8, 8, 112, 40}, "Next", Role::button, probeBackground});
  t.draw(fresh, 1);
  if (!previousAtlas || !previousUpload || t.atlas() != previousAtlas.Get() ||
      t.upload.canvas.Get() != previousUpload.Get() || t.pages.size() != 2 || !pageOf("Test") || pageOf("Next") != 1)
    throw std::runtime_error("atlas rollover");
  // Label 1 has been idle for two frames. Its page is recycled, not a third.
  t.draw(fresh, 1);
  t.pages.back().top = Target::extent;
  Scene idle;
  idle.add({4, {8, 8, 112, 40}, "Idle", Role::button, probeBackground});
  t.draw(idle, 1);
  if (t.pages.size() != 2 || pageOf("Test") || !pageOf("Next") || pageOf("Idle") != 0 ||
      t.atlas() != previousAtlas.Get())
    throw std::runtime_error("atlas recycling");
  Scene tall;
  tall.add({3, {0, 0, 112, 1200}, "Tall", Role::button, probeBackground});
  t.draw(tall, 1);
  if (!t.large.contains(3) || pageOf("Tall") || t.atlas() != previousAtlas.Get() || !pageOf("Next"))
    throw std::runtime_error("large run disturbed retained tiles");
  // Page 2 is idle and too short for this normal (non-oversized) tile.
  Scene medium;
  medium.add({5, {0, 0, 112, 300}, "Medium", Role::button, probeBackground});
  t.draw(medium, 1);
  t.pages.at(1).texture->GetDesc(&pageDesc);
  if (t.pages.size() != 2 || pageOf("Next") || !pageOf("Idle") || pageOf("Medium") != 1 || pageDesc.Height != 512 ||
      t.atlas() != previousAtlas.Get())
    throw std::runtime_error("tall tile on recycled atlas page");
  // Simulate a dense frame that fills every page, including the short ones.
  t.trim();
  // The short ones expand before the atlas grows past its reserve.
  const auto fill = [&t](size_t count) {
    for (size_t i = 0; i < count; ++i) {
      auto& page = t.reserve(Target::extent, Target::initialHeight);
      page.used = t.frame;
      page.top = page.height;
    }
  };
  constexpr size_t shortPages = 3;
  fill(reservePages + shortPages);
  if (t.pages.size() != reservePages || std::any_of(t.pages.begin(), t.pages.end(), [](const auto& p) {
        return p.height != Target::extent;
      }))
    throw std::runtime_error("dense atlas capacity");
  fill(2);
  if (t.pages.size() != reservePages + 2)
    throw std::runtime_error("atlas growth for a dense frame");
  // A page whose labels are mostly hidden is reused instead.
  t.pages[1].filled = 3;
  t.pages[1].drawn = 1;
  fill(1);
  if (t.pages.size() != reservePages + 2 || t.current != 1)
    throw std::runtime_error("mostly hidden atlas page");
  // Overlapping labels cannot grow the atlas without bound.
  t.pages[1].filled = 0;
  fill(2 * t.pageLimit());
  if (t.pages.size() != t.pageLimit())
    throw std::runtime_error("atlas bound");
  t.draw(medium, 1);
  if (t.pages.size() != reservePages || !pageOf("Medium"))
    throw std::runtime_error("atlas returns to its reserve");
  t.trim();
  validateCapture(d);
}
}  // namespace gpui
