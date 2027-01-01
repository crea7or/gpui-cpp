// Regressions for display text and for the label, shaping and SVG caches.
#include <array>
#define NOMINMAX
#include <gpui/d3d11_renderer.h>
#include <gpui/graphics.h>
#include <gpui/host_services.h>
#include <gpui/text_frames.h>
#include <gpui/shaped_line.h>
#include <gpui/text.h>
#include <gpui/ui.h>
#include <gpui/windows_graphics.h>
#include <windows.h>

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

#include "../../src/timing.h"
#include "../../src/platform/windows/unicode.h"
using namespace gpui;
namespace {
void require(bool ok, const std::string& message) {
  if (!ok)
    throw std::runtime_error(message);
}
Element text(Id id, Rect bounds, std::string value) {
  Element e{id, bounds, std::move(value), Role::button, 0x226688, 0};
  return e;
}
std::vector<unsigned char> bytes(const BgraImage& image) {
  auto data = image.as_bytes();
  return {data.begin(), data.end()};
}
struct Recorder {
  diagnostics::Timings timings;
  Recorder() { diagnostics::recording() = &timings; }
  Recorder(const Recorder&) = delete;
  Recorder& operator=(const Recorder&) = delete;
  Recorder(Recorder&&) = delete;
  Recorder& operator=(Recorder&&) = delete;
  ~Recorder() { diagnostics::recording() = nullptr; }
  unsigned take() { return std::exchange(timings.textLayouts, 0u); }
};
void conversion() {
  using namespace gpui::win_unicode;
  const std::string text("a\0b\xf0\x9f\x98\x80", 7);
  require(utf8(wide(text)) == text && wide(text).size() == 5, "embedded null and surrogate pair");
  require(wide("").empty() && utf8(L"").empty(), "empty text");
  bool rejected = false;
  try {
    (void)wide("\xff");
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  require(rejected && display("\xff") == L"\ufffd" && repaired("\xff") == "\xef\xbf\xbd", "invalid byte policy");
  rejected = false;
  try {
    (void)utf8(std::wstring(1, wchar_t(0xd800)));
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  require(rejected, "unpaired surrogate");
  auto names = windows_fonts();
  auto legacy = WindowsFont::families(false);
  std::sort(legacy.begin(), legacy.end());
  require(!names.empty() && legacy == names, "legacy family names and sort order");
}
void retention() {
  // Exercise the normal policy without substituting tiny test capacities.
  ImageCache cache;
  auto pixel = [] {
    return std::make_shared<Image>(1, 1, std::vector<unsigned char>{4, 8, 16, 255});
  };
  auto held = cache.get_or_insert("held", pixel);
  for (size_t i = 0; i < ImageCache::maxEntries * 2; ++i)
    cache.get_or_insert(std::to_string(i), pixel);
  require(cache.len() == ImageCache::maxEntries && !cache.contains("held") && held->bgra.at(0) == 4,
          "bounded keys and independent ownership");
  const auto peak = cache.len();
  for (size_t i = 0; i < 4 * peak; ++i)
    cache.get_or_insert("hot", pixel);
  require(cache.len() == 1 && cache.texture_bytes() == 4, "shed inactive keys");
  auto big = [] {
    return std::make_shared<Image>(512, 512, std::vector<unsigned char>(512 * 512 * 4, 255));
  };
  for (unsigned i = 0; i < 100; ++i)
    cache.get_or_insert(std::to_string(i), big);
  require(cache.texture_bytes() <= Image::maxBytes && cache.len() > 1 && !cache.contains("0"), "default image budget");
  cache.remove("99");
  cache.clear();
  require(cache.get_or_insert("new", pixel)->width == 1 && cache.texture_bytes() == 4, "account after removal");
  auto all = ImageCache::retain_all();
  for (size_t i = 0; i <= peak; ++i)
    all->get_or_insert(std::to_string(i), pixel);
  require(all->len() > peak && all->contains("0"), "explicit retention");
  RasterCache<int, int> raster;
  int loads = 0;
  auto read = [&](int id) {
    return raster.get(id, [&] {
      ++loads;
      return id;
    });
  };
  for (int i = 0; i < int(uiDefaults::layoutCacheCapacity); ++i)
    read(i);
  for (int i = -1; i >= -64; --i)
    read(i);
  auto before = loads;
  for (int i = -1; i >= -64; --i)
    require(read(i) == i, "descending key value");
  require(loads == before, "descending keys reuse");
  NoopTextSystem system;
  LayoutCache layout(system);
  std::vector<LayoutCache::Value> heldLines;
  for (int i = 0; i < 10000; ++i)
    heldLines.push_back(layout.layout_line(std::to_string(i)));
  require(layout.size() < heldLines.size() && heldLines.front()->original_text() == "0", "external layout ownership");
  heldLines.clear();
  for (int i = 0; i < 10000; ++i)
    layout.layout_line("hot");
  require(layout.size() <= uiDefaults::layoutCacheCapacity, "release pinned layouts");
  FontMeasurements fonts;
  auto face = fonts.resolve("Segoe UI");
  for (int i = 0; i < 1000; ++i)
    fonts.measure(face, 10.f + float(i) / 64);
  require(fonts.metrics.size() <= uiDefaults::layoutCacheCapacity && fonts.measure(face, 14).ascent > 0,
          "zoom keeps font and bounds metrics");
}
void labels() {
  constexpr unsigned width = 1600, height = 1000;
  D3D11HeadlessRenderer renderer(Mode::warp);
  Recorder recorder;
  auto draw = [&](const Scene& scene) {
    return bytes(renderer.render_scene_to_image(scene, width, height));
  };
  auto cached = [&](const Scene& scene, unsigned expected, const std::string& name) {
    recorder.take();
    auto first = draw(scene);
    require(recorder.take() == expected, name + ": first frame");
    require(draw(scene) == first, name + ": cached pixels");
    require(!recorder.take(), name + ": cached frame");
    return first;
  };
  std::string words;
  for (int i = 0; i < 30; ++i)
    words += "several words ";
  Scene scene;
  auto clamped = text(1, {0, 0, 300, 60}, words);
  clamped.labelStyle.maxLines = 1;
  scene.add(clamped);
  auto start = text(2, {0, 70, 300, 30}, words);
  start.ellipsis = true;
  start.labelStyle.truncateFrom = TruncateFrom::start;
  scene.add(start);
  scene.add(text(3, {0, 110, 1500, 30}, words));  // Wider than an atlas page.
  cached(scene, 3, "truncated and wide labels");
  scene.nodes[0].labelStyle.maxLines = 2;
  scene.nodes[1].text += "!";
  scene.nodes[2].foreground = 0xff0000;
  cached(scene, 3, "changed labels");

  // A wide label keeps its texture while it scrolls and is clipped.
  Scene moved;
  moved.add(text(3, {-400, 110, 1500, 30}, words));
  moved.nodes[0].foreground = 0xff0000;
  recorder.take();
  auto shifted = draw(moved);
  require(!recorder.take(), "wide label survives scrolling");
  D3D11HeadlessRenderer fresh(Mode::warp);
  require(bytes(fresh.render_scene_to_image(moved, width, height)) == shifted, "scrolled wide label pixels");

  // Too large to draw whole: the visible part is cached until it is exceeded.
  std::string page;
  for (int i = 0; i < 3000; ++i)
    page += "long document text ";
  Scene document;
  document.add(text(5, {0, 0, 1500, 60000}, page));
  document.nodes[0].wrap = true;
  cached(document, 1, "document");
  document.nodes[0].bounds.y = -500;
  auto lower = cached(document, 1, "scrolled document");
  require(bytes(fresh.render_scene_to_image(document, width, height)) == lower, "scrolled document pixels");

  // Keep a fixed heading and revisit recently scrolled rows in reverse.
  D3D11HeadlessRenderer list(Mode::warp);
  auto row = [&](int i) {
    Scene visible;
    visible.add(text(1, {0, 0, 160, 40}, "Heading"));
    visible.add(text(Id(2 + i), {0, 40, 160, 40}, "Visible label number " + std::to_string(i)));
    return bytes(list.render_scene_to_image(visible, 160, 80));
  };
  recorder.take();
  auto firstRow = row(0);
  for (int i = 1; i < 96; ++i)
    row(i);
  require(recorder.take() == 97, "one layout per new row and heading");
  for (int i = 94; i > 0; --i)
    row(i);
  require(row(0) == firstRow, "reverse scroll pixels");
  require(!recorder.take(), "reverse scroll reuses recent labels");

  // Full-width runs with two pixels of shelf spacing fill the eight initial
  // pages after 1 + 1 + 3 + 5 * 7 runs. Leave the first run unobscured so
  // the second draw verifies its pixels survived expansion of the first page.
  D3D11HeadlessRenderer expanding(Mode::warp);
  Scene full;
  for (int i = 0; i < 41; ++i)
    full.add(text(Id(i + 1), {0, i ? 128.f : 0.f, 1024, 128}, std::to_string(i) + words));
  auto expanded = bytes(expanding.render_scene_to_image(full, 1024, 256));
  require(recorder.take() == 41, "fill all initial atlas pages");
  require(bytes(expanding.render_scene_to_image(full, 1024, 256)) == expanded, "live atlas growth preserves pixels");
  require(!recorder.take(), "live atlas growth preserves cached layouts");

  // More text than one page holds, all of it visible.
  Scene dense;
  for (int i = 0; i < 640; ++i)
    dense.add(text(
        Id(100 + i), {float(i % 8) * 200, float(i / 8) * 12, 190, 40}, "Visible label number " + std::to_string(i)));
  auto pixels = cached(dense, 640, "dense labels");
  require(bytes(fresh.render_scene_to_image(dense, width, height)) == pixels, "dense label pixels");
  // Churn through far more labels than all pages hold, then return.
  for (int frame = 0; frame < 60; ++frame) {
    Scene churn;
    for (int i = 0; i < 150; ++i)
      churn.add(text(
          Id(1000 + i), {0, float(i) * 6, 900, 60}, std::to_string(frame) + " churning label " + std::to_string(i)));
    draw(churn);
  }
  recorder.take();
  require(draw(dense) == pixels, "labels after recycled pages");
  require(!draw(dense).empty(), "dense labels after churn");
}
void readback_reuse() {
  D3D11Session session(Mode::warp);
  auto renderer = session.create_renderer(37, 19);
  Recorder recorder;
  Scene scene;
  scene.add({1, {0, 0, 37, 19}, "", Role::label, 0xff0000, 0});
  auto redPixels = renderer->render_to_image(scene);
  require(redPixels.size() == 37 * 19 * 4 && redPixels[2] == 255 && recorder.timings.textureAllocations == 1,
          "initial staging");
  scene.nodes.front().color = 0x0000ff;
  auto bluePixels = renderer->render_to_image(scene);
  require(bluePixels[0] == 255 && bluePixels[2] == 0 && redPixels[2] == 255 && recorder.timings.textureAllocations == 1,
          "reuse staging while retaining independent snapshots");
  renderer->resize(19, 37);
  auto resized = renderer->render_to_image(scene);
  require(resized[0] == 255 && resized[19 * 19 * 4] != 255 && recorder.timings.textureAllocations == 2,
          "recreate staging for swapped dimensions");
  session.recover_renderer(*renderer);
  require(renderer->render_to_image(scene) == resized && recorder.timings.textureAllocations == 3,
          "recreate staging on device recovery");
}
void lifetimes() {
  D3D11Session session(Mode::warp);
  auto renderer = session.create_renderer(100, 40);
  Recorder stats;
  Scene scene;
  scene.add(text(1, {0, 0, 60, 32}, "label"));
  Element e{2, {64, 0, 32, 32}, "", Role::label, 0, 0};
  e.image = std::make_shared<Image>(1, 1, std::vector<unsigned char>{7, 9, 11, 255});
  scene.add(e);
  auto initial = renderer->render_to_image(scene);
  require(stats.take() == 1 && stats.timings.spriteUploads == 1 && stats.timings.preparedHits == 1 &&
              stats.timings.labelLookups == 1,
          "one lookup per visible label");
  renderer->resize(107, 42);
  auto next = renderer->render_to_image(scene);
  require(next.size() == 107 * 42 * 4 && next[70 * 4] == 7 && !stats.take() && stats.timings.spriteUploads == 1,
          "preserve labels and images across surface resize");
  try {
    renderer->resize(0, 42);
    throw std::runtime_error("invalid size accepted");
  } catch (const std::invalid_argument&) {}
  require(renderer->render_to_image(scene) == next, "old target after invalid resize");
  renderer->resize(100, 40);
  require(renderer->render_to_image(scene) == initial && !stats.take(), "same-device reuse");
  std::vector<unsigned char> buffer;
  buffer.reserve(100 * 40 * 4 + 8);
  auto storage = buffer.data();
  renderer->render_into(scene, buffer);
  require(buffer == initial && buffer.data() == storage, "caller buffer and padded rows");
  auto count = stats.timings.textureAllocations;
  Renderer& surface = *renderer;
  surface.trim();
  surface.trim();
  require(renderer->render_to_image(scene) == initial && stats.take() == 1 && stats.timings.spriteUploads == 2 &&
              stats.timings.textureAllocations > count,
          "public trim releases cache and readback");
  // One toolbar image is shared across every frame while other images rotate.
  for (int i = 0; i < 135; ++i) {
    scene.nodes[0].image = std::make_shared<Image>(1, 1, std::vector<unsigned char>{1, 2, 3, 255});
    scene.nodes[0].text.clear();
    renderer->draw(scene, 1);
  }
  require(stats.timings.spriteUploads == 137, "eviction keeps active toolbar image");
  Scene huge;
  huge.add(text(7, {0, 0, 2304, 2048}, std::string(500, 'W')));
  renderer->resize(2304, 2048);
  stats.take();
  renderer->draw(huge, 1);
  require(stats.take() == 1, "label above the idle budget");
  renderer->draw(huge, 1);
  require(!stats.take(), "visible label above the idle budget stays cached");
  renderer->draw({}, 1);
  renderer->draw(huge, 1);
  require(!stats.take(), "one hidden surface of text is kept");
  auto other = huge;
  for (Id id : {8, 9}) {
    other.nodes[0].id = id;
    renderer->draw(other, 1);
  }
  renderer->draw(huge, 1);
  require(stats.take() == 3, "older hidden text is released");
}
// Content that stays on screen is never laid out or uploaded again, whatever
// it needs. Only content that left the screen counts against the budgets.
void visible_content() {
  constexpr unsigned width = 2600, height = 1800;
  D3D11Session session(Mode::warp);
  auto renderer = session.create_renderer(width, height);
  Recorder recorder;
  auto draw = [&](const Scene& scene) {
    return renderer->render_to_image(scene);
  };
  auto steady = [&](const Scene& scene, const std::string& name) {
    auto first = draw(scene);
    recorder.take();
    recorder.timings.spriteUploads = 0;
    for (int i = 0; i < 3; ++i)
      require(draw(scene) == first, name + ": pixels");
    require(!recorder.take() && !recorder.timings.spriteUploads, name + ": unchanged frame repeats work");
  };
  auto rows = [](float w, unsigned count, size_t letters, Id first = 1) {
    Scene scene;
    for (unsigned i = 0; i < count; ++i)
      scene.add(text(first + i, {0, float(i) * 20, w, 20}, std::to_string(i) + " " + std::string(letters, 'm')));
    return scene;
  };
  auto lines = rows(float(width), height / 20, 600);  // 18.7 MB of pixels.
  steady(lines, "full window of long lines");
  // Some of these fit whole. The others keep only their visible part.
  steady(rows(7000, height / 20, 600), "lines wider than the window");

  draw(lines);
  draw({});
  recorder.take();
  draw(lines);
  require(!recorder.take(), "one hidden window of lines is kept");
  draw(rows(float(width), height / 20, 600, 1000));
  draw(rows(float(width), height / 20, 600, 2000));
  recorder.take();
  draw(lines);
  require(recorder.take() == height / 20, "older hidden lines are released");

  auto images = [](unsigned count, unsigned w, unsigned h) {
    Scene scene;
    for (unsigned i = 0; i < count; ++i) {
      Element e{Id(i + 1), {float(i % 50) * 20, float(i / 50) * 20, 16, 16}};
      e.image = std::make_shared<Image>(
          w, h, std::vector<unsigned char>(size_t(w) * h * 4, static_cast<unsigned char>(i + 1)));
      scene.add(e);
    }
    return scene;
  };
  auto icons = images(300, 1, 1);
  steady(icons, "more images than the idle limit");
  draw({});
  recorder.timings.spriteUploads = 0;
  draw(icons);
  require(recorder.timings.spriteUploads == 300 - 128, "hidden images return to the idle limit");
  steady(images(3, 1500, 1000), "more image data than the idle budget");
  // Replacing every image must not accumulate the earlier ones.
  for (int i = 0; i < 4; ++i)
    draw(images(200, 1, 1));
  recorder.timings.spriteUploads = 0;
  draw(icons);
  require(recorder.timings.spriteUploads == 300, "replaced images are evicted oldest first");

  // Images give way while graphics memory is scarce, and recover afterwards.
  constexpr uint64_t megabyte = 1024 * 1024;
  auto photos = images(5, 1500, 1000);
  auto expected = draw(photos);
  {
    gpui::detail::ScopeExit restore{[] {
      diagnostics::video_memory().reset();
    }};
    diagnostics::video_memory() = diagnostics::VideoMemory{60 * megabyte, 50 * megabyte};
    draw(icons);
    for (int i = 0; i < 2; ++i) {
      recorder.timings.spriteUploads = 0;
      require(draw(photos) == expected, "images above the memory budget");
      require(recorder.timings.spriteUploads > 0, "scarce graphics memory limits the cache");
    }
  }
  steady(photos, "images after memory pressure");
}
// The label atlas follows the labels on screen instead of a fixed page count.
void adaptive() {
  D3D11Session session(Mode::warp);
  Recorder recorder;
  const std::string filler(300, 'm');
  auto grid = [&](unsigned width, unsigned height, unsigned columns, int firstRow = 0) {
    Scene scene;
    const auto cell = float(width) / float(columns);
    for (int row = 0; row < int(height / 20); ++row)
      for (unsigned column = 0; column < columns; ++column)
        scene.add(text(Id(row) * columns + column + 1,
                       {float(column) * cell, float(row) * 20, cell - 4, 20},
                       std::to_string(row + firstRow) + ":" + std::to_string(column) + " " + filler));
    return scene;
  };
  // These need 10 and 15 pages. The first also wastes half of each shelf.
  for (auto [width, height, columns] : {std::array{2880u, 1800u, 5u}, std::array{3840u, 2160u, 6u}}) {
    auto renderer = session.create_renderer(width, height);
    auto scene = grid(width, height, columns);
    const auto count = unsigned(scene.nodes.size());
    recorder.take();
    auto first = renderer->render_to_image(scene);
    require(recorder.take() == count, "each label is laid out once in the first dense frame");
    for (int i = 0; i < 3; ++i)
      require(renderer->render_to_image(scene) == first, "dense label pixels");
    require(!recorder.take(), "unchanged dense frame repeats work");

    // Scrolling lays out the new rows and little else.
    constexpr int scrolled = 60;
    for (int row = 1; row <= scrolled; ++row)
      renderer->draw(grid(width, height, columns, row), 1);
    require(recorder.take() <= scrolled * columns * 2, "dense scrolling repeats little work");
    auto last = grid(width, height, columns, scrolled);
    require(renderer->render_to_image(last) == session.create_renderer(width, height)->render_to_image(last),
            "scrolled dense pixels");
  }
  // Fixed headings share pages with text that changes in every frame. Reuse
  // those pages, so the atlas does not grow while the content does not.
  auto renderer = session.create_renderer(2880, 1800);
  auto changing = [&](int step) {
    auto scene = grid(2880, 1800, 5, step * 1000);
    for (size_t i = 0; i < scene.nodes.size(); i += 20)
      scene.nodes[i].text = "heading " + std::to_string(i) + filler;
    renderer->draw(scene, 1);
  };
  for (int step = 0; step < 12; ++step)
    changing(step);
  recorder.timings.textureAllocations = 0;
  for (int step = 12; step < 30; ++step)
    changing(step);
  const auto allocated = recorder.timings.textureAllocations;
  require(allocated <= 18 * 12, "changing text does not grow the atlas");

  // More labels than the reserve, all visible.
  Scene many;
  for (int i = 0; i < 10000; ++i)
    many.add(text(Id(i + 1), {float(i % 100) * 28, float(i / 100) * 16, 27, 15}, std::to_string(i)));
  recorder.take();
  renderer->draw(many, 1);
  require(recorder.take() == 10000, "each of many labels is laid out once");
  renderer->draw(many, 1);
  require(!recorder.take(), "many visible labels stay cached");
}
void culling() {
  D3D11HeadlessRenderer renderer(Mode::warp);
  Recorder recorder;
  Scene scene;
  for (int i = 0; i < 1000; ++i)
    scene.add(text(Id(i + 1), {10, float(i) * 30 - 6000, 180, 28}, "Row " + std::to_string(i)));
  renderer.render_scene_to_image(scene, 200, 300);
  auto drawn = recorder.take();
  require(drawn >= 10 && drawn <= 13, "only visible labels are shaped");

  // A shadow can be visible when its element is not.
  auto shadow = [&](float x) {
    Scene s;
    Element e{1, {x, 60, 40, 40}, "", Role::button, 0xffffff, 0};
    BoxShadow cast;
    cast.blur = 30;
    cast.color = 0xff0000;
    e.shadows.push_back(cast);
    s.add(e);
    return bytes(renderer.render_scene_to_image(s, 200, 160));
  };
  auto blank = bytes(renderer.render_scene_to_image({}, 200, 160));
  require(shadow(-50) != blank, "shadow of an offscreen element");
  require(shadow(-500) == blank, "distant element");
}
void utf8() {
  D3D11HeadlessRenderer renderer(Mode::warp);
  auto draw = [&](std::string value, std::vector<TextRun> runs = {}, size_t lines = 0) {
    Scene s;
    s.add(text(1, {0, 0, 200, 60}, std::move(value)));
    s.nodes[0].runs = std::move(runs);
    s.nodes[0].labelStyle.maxLines = lines;
    return bytes(renderer.render_scene_to_image(s, 220, 80));
  };
  const std::string replacement = "\xef\xbf\xbd";
  require(draw("bad \xff name") == draw("bad " + replacement + " name"), "replacement character");
  require(draw("bad \xff name", {}, 1) == draw("bad " + replacement + " name", {}, 1),
          "replacement character with a line limit");
  TextRun run;
  run.first = 6;
  run.last = 10;
  run.bold = true;
  draw("bad \xff name", {run});
  // Damaged text is repaired, but a run that splits a character is an error.
  run.first = 0;
  run.last = 1;
  bool rejected = false;
  try {
    draw("\xc3\xa9t\xc3\xa9", {run});
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  require(rejected, "run inside a character");
  for (auto value : {"\xc3", "\xf0\x9f\x98", "\xed\xa0\x80", "\xc0\x80"})
    draw(value);
}
void shaping() {
  // Fill both generations. A hit in the older one must not overfill the
  // current one. The next miss should evict that old key on rotation.
  auto checkBudget = [](int capacity, size_t length) {
    auto cache = windows_text();
    auto request = [&](int key) {
      auto text = std::to_string(key);
      text.resize(length, 'a');
      return cache->shape(text, 1000, false);
    };
    auto pinned = request(0);
    for (int i = 1; i < 2 * capacity; ++i)
      request(i);
    require(&request(0)->stops() == &pinned->stops(), "older layout hit");
    request(2 * capacity);
    require(&request(0)->stops() != &pinned->stops(), "bounded layout promotion");
  };
  checkBudget(2048, 8);
  checkBudget(512, 1024);
  auto system = windows_text();
  const std::string sample = "a🚀b several words to wrap";
  auto a = system->shape(sample, 60, true), b = system->shape(sample, 60, true);
  require(&a->stops() == &b->stops(), "equal requests share a layout");
  require(a->bounds() == b->bounds() && a->original_text() == sample && a->lines().size() == b->lines().size(),
          "shared layout");
  auto differs = [&](const TextLayout& other) {
    return &other.stops() != &a->stops();
  };
  auto wide = system->shape(sample, 600, true);
  auto single = system->shape(sample, 60, false);
  auto larger = system->shape(sample, 60, true, 24);
  auto mirrored = system->shape(sample, 60, true, uiDefaults::fontSize, true);
  require(differs(*wide) && differs(*single) && differs(*larger) && differs(*mirrored),
          "every parameter is part of the key");
  require(wide->lines().size() < a->lines().size() && single->lines().size() == 1 && larger->bounds().h > a->bounds().h,
          "distinct layouts");
  // Caret stops: plain ASCII, every UTF-8 length, joined marks and CR LF.
  auto stops = [&](const std::string& text) {
    return system->shape(text, 1000, false)->stops();
  };
  using Stops = std::vector<size_t>;
  require(stops("a b\n") == Stops{0, 1, 2, 3, 4}, "ASCII stops");
  require(stops("a\r\nb") == Stops{0, 1, 3, 4}, "CR LF stays together");
  require(stops("a\xc3\xa9\xe2\x82\xac\xf0\x9f\x9a\x80z") == Stops{0, 1, 3, 6, 10, 11}, "stops of each UTF-8 length");
  require(stops("e\xcc\x81x") == Stops{0, 3, 4}, "combining mark");
  // Held layouts stay valid after eviction and after the system is gone.
  auto bounds = a->bounds();
  for (int i = 0; i < 10000; ++i)
    system->shape("line " + std::to_string(i), 1000, false);
  auto again = system->shape(sample, 60, true);
  require(differs(*again) && again->bounds() == bounds, "evicted layout");
  system.reset();
  require(a->bounds() == bounds && a->caret(0).h > 0, "layout outlives system");
  // Equal layouts used on several threads at once.
  auto shared = std::shared_ptr<TextSystem>(windows_text());
  std::atomic<int> failures = 0;
  {
    std::vector<std::jthread> workers;
    for (int t = 0; t < 4; ++t)
      workers.emplace_back([&] {
        for (int i = 0; i < 400; ++i) {
          auto line = shared->shape(sample + std::to_string(i % 40), 60, true);
          if (line->hit(line->caret(5).x, 1) > line->stops().back() || line->selection(0, 5).empty())
            ++failures;
        }
      });
  }
  require(!failures, "concurrent shaping");
}
void vectors() {
  const std::string icon =
      "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 8 8'>"
      "<rect x='2' y='2' width='4' height='4' fill='#ff0000'/></svg>";
  auto pixel = [](const Bitmap& image, unsigned x, unsigned y) {
    auto at = 4 * (size_t(y) * image->width + x);
    return std::array<int, 4>{image->bgra[at], image->bgra[at + 1], image->bgra[at + 2], image->bgra[at + 3]};
  };
  auto expected = rasterize_svg(icon, 32, 32);
  require(pixel(expected, 16, 16) == std::array{0, 0, 255, 255} && pixel(expected, 1, 1) == std::array{0, 0, 0, 0},
          "icon pixels");
  // A failed draw must not affect the next user of a pooled device.
  for (int i = 0; i < 3; ++i) {
    bool rejected = false;
    try {
      rasterize_svg("<svg><rect", 32, 32);
    } catch (const std::exception&) {
      rejected = true;
    }
    require(rejected, "malformed SVG");
    require(rasterize_svg(icon, 32, 32)->bgra == expected->bgra, "icon after a failure");
  }
  require(
      pixel(rasterize_svg(icon, 200, 100), 100, 50)[3] == 255 && rasterize_svg(icon, 32, 32)->bgra == expected->bgra,
      "changing sizes");
  // The surface kept for the next icon must start empty.
  const std::string corner =
      "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 8 8'>"
      "<rect width='1' height='1' fill='#0000ff'/></svg>";
  for (int i = 0; i < 2; ++i) {
    auto other = rasterize_svg(corner, 32, 32);
    require(pixel(other, 1, 1) == std::array{255, 0, 0, 255} && pixel(other, 16, 16) == std::array{0, 0, 0, 0},
            "no trace of the previous icon");
    require(rasterize_svg(icon, 32, 32)->bgra == expected->bgra, "icon after another icon");
  }
  // Several documents alive at once, and use from several threads.
  ParsedSvg first(icon), second(icon);
  require(first.render(32, 32)->bgra == second.render(32, 32)->bgra, "live documents");
  std::atomic<int> failures = 0;
  {
    std::vector<std::jthread> workers;
    for (int t = 0; t < 4; ++t)
      workers.emplace_back([&] {
        for (int i = 0; i < 25; ++i)
          if (rasterize_svg(icon, 32, 32)->bgra != expected->bgra)
            ++failures;
      });
  }
  require(!failures, "concurrent icons");
  // Creating a device for each of these takes several seconds.
  auto begin = std::chrono::steady_clock::now();
  for (int i = 0; i < 500; ++i)
    rasterize_svg(icon, 32, 32);
  auto spent = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin);
  std::cout << "500 icons in " << spent.count() << " ms\n";
}
// Rows of the image that hold a pixel accepted by the predicate.
template <class F>
unsigned inked_rows(const std::vector<unsigned char>& image, unsigned width, F accept) {
  unsigned rows = 0;
  const auto stride = size_t(width) * 4;
  for (size_t at = 0; at < image.size(); at += stride)
    for (size_t x = 0; x < stride; x += 4)
      if (accept(std::span(image).subspan(at + x, 4))) {
        ++rows;
        break;
      }
  return rows;
}
void highlights() {
  D3D11HeadlessRenderer renderer(Mode::warp);
  const std::string value = "HHHH";
  auto height = [&](std::optional<float> size, bool highlighted) {
    StyledText styled;
    styled.text = value;
    Highlight bold{{0, value.size()}, true, {}, {}, {}, size};
    if (highlighted)
      styled.with_highlights(std::span(&bold, 1));
    auto e = styled.element(1, {0, 0, 300, 80});
    e.fontSize = 40;
    e.radius = 0;
    e.color = 0xffffff;
    e.foreground = 0;
    Scene s;
    s.add(e);
    return inked_rows(bytes(renderer.render_scene_to_image(s, 300, 80)), 300, [](auto pixel) {
      return pixel[1] < 128;
    });
  };
  const auto plain = height({}, false);
  require(plain > 20, "large letters");
  require(height({}, true) == height(40.f, true), "highlighted letters keep their size");
  require(height(16.f, true) < plain / 2, "an explicit highlight size");
  auto system = windows_text();
  Highlight bold{{0, 1}, true, {}, {}, {}, {}};
  auto runs = combine_highlights(value, std::span(&bold, 1));
  auto styled = system->shape_styled({value, 500, false, 40, false, runs});
  require(styled->bounds().h == system->shape(value, 500, false, 40)->bounds().h, "measured size");
}
void insets() {
  D3D11HeadlessRenderer renderer(Mode::warp);
  auto draw = [&](std::string value, bool inner, float radius = 0) {
    auto e = text(1, {10, 10, 160, 60}, std::move(value));
    e.color = 0x4080c0;
    e.radius = radius;
    if (inner) {
      BoxShadow shadow;
      shadow.blur = 12;
      shadow.opacity = .8f;
      e.shadows.push_back(shadow.inset());
    }
    Scene s;
    s.add(e);
    return bytes(renderer.render_scene_to_image(s, 180, 80));
  };
  auto level = [](const std::vector<unsigned char>& image, size_t x, size_t y) {
    return int(image.at(4 * (y * 180 + x) + 1));
  };
  for (auto value : {"", "Text"}) {
    auto plain = draw(value, false), shaded = draw(value, true);
    // The fill is fully opaque, so only the shadow can darken an edge.
    for (auto [x, y] : {std::pair<size_t, size_t>{90, 10}, {90, 69}, {10, 40}, {169, 40}})
      require(level(plain, x, y) == 128 && level(shaded, x, y) < 110, "inner shadow on every edge");
    require(level(shaded, 90, 66) == level(draw(value, true, 1), 90, 66), "square and rounded elements agree");
  }
}
void clips() {
  D3D11HeadlessRenderer renderer(Mode::warp);
  auto draw = [&](std::optional<Rect> clip) {
    auto e = text(1, {10, 10, 100, 40}, "Clip");
    e.clip = clip;
    Scene s;
    s.add(e);
    return bytes(renderer.render_scene_to_image(s, 120, 60));
  };
  const auto whole = draw({});
  for (float extent : {1e6f, 3e9f, 1e20f}) {
    require(draw(Rect{0, 0, extent, extent}) == whole, "distant clip corner");
    require(draw(Rect{-extent, -extent, 2 * extent, 2 * extent}) == whole, "clip around the origin");
    require(draw(Rect{extent, extent, extent, extent}) == draw(Rect{0, 0, 0, 0}), "clip outside the surface");
  }
  require(draw(Rect{0, 0, 60, 60}) != whole, "an ordinary clip still applies");
}
void svg_text() {
  auto draw = [](const std::string& attributes) {
    ParsedSvg svg(
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 200 50'><text x='4' y='36' font-size='32' "
        "font-family='Segoe UI' " +
        attributes + ">Hill</text></svg>");
    return svg.render(200, 50)->bgra;
  };
  auto ink = [](const std::vector<unsigned char>& image) {
    size_t sum = 0;
    for (size_t i = 3; i < image.size(); i += 4)
      sum += image[i];
    return sum;
  };
  const auto plain = draw("");
  require(ink(plain) > 0, "SVG letters");
  require(ink(draw("font-weight='bold'")) > ink(plain) * 6 / 5, "bold SVG text");
  require(draw("font-weight='700'") == draw("font-weight='bold'"), "numeric weight");
  require(draw("font-style='italic'") != plain, "italic SVG text");
  // The strongest pixel of the letters shows the fill color.
  auto color = [&](const std::string& fill) {
    auto image = draw("fill='" + fill + "'");
    std::array<int, 4> result{};
    for (size_t i = 0; i < image.size(); i += 4)
      if (image[i + 3] > result[3])
        result = {image[i + 2], image[i + 1], image[i], image[i + 3]};
    require(result[3] == 255, fill + ": solid letters");
    return std::array{result[0], result[1], result[2]};
  };
  using Rgb = std::array<int, 3>;
  for (auto [fill, expected] : {std::pair<std::string, Rgb>{"#f00", {255, 0, 0}},
                                {"#12ab34", {18, 171, 52}},
                                {"green", {0, 128, 0}},
                                {"rgb(255,0,0)", {255, 0, 0}},
                                {"white", {255, 255, 255}},
                                {"red", {255, 0, 0}},
                                {"blue", {0, 0, 255}},
                                {"nonsense", {0, 0, 0}}})
    require(color(fill) == expected, "SVG text color " + fill);
  require(!ink(draw("fill='none'")), "unpainted text");
  // A supplied face chooses the weight.
  ParsedSvg overlay("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 200 50'></svg>");
  auto face = [&](unsigned weight) {
    overlay.labels = {{L"Hill", std::make_shared<WindowsFont>("Segoe UI", weight), {4, 0, 190, 50}, 32, 0}};
    return ink(overlay.render(200, 50)->bgra);
  };
  require(face(700) > face(400) * 6 / 5, "bold supplied face");
}
}  // namespace
int main(int argc, char** argv) try {
  auto arguments = std::span(argv, size_t(argc));
  const std::string_view section = argc > 1 ? arguments[1] : "";
  for (auto [name, run] : {std::pair{"labels", labels},
                           {"conversion", conversion},
                           {"retention", retention},
                           {"lifetimes", lifetimes},
                           {"visible", visible_content},
                           {"adaptive", adaptive},
                           {"readback", readback_reuse},
                           {"culling", culling},
                           {"utf8", utf8},
                           {"shaping", shaping},
                           {"vectors", vectors},
                           {"highlights", highlights},
                           {"insets", insets},
                           {"clips", clips},
                           {"svgtext", svg_text}})
    if (section == name) {
      run();
      std::cout << name << " passed\n";
      return 0;
    }
  throw std::invalid_argument("unknown section");
} catch (const std::exception& e) {
  std::cerr << e.what() << "\n";
  return 1;
}
