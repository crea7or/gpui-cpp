#pragma once

#include <gpui/desktop.h>
#include <gpui/frame.h>
#include <gpui/graphics.h>
#include <gpui/interaction.h>
#include <gpui/layout.h>
#include <gpui/text.h>
#include <gpui/windows_graphics.h>

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace gallery_example {
using namespace gpui;
inline constexpr int nextPageCommand = 3001, controlsCommand = 3002, fullscreenCommand = 3003;
inline constexpr int maxPreviewBytes = 16777216;
inline constexpr uint32_t jade = 0x20bd97;
inline constexpr uint32_t slateBlue = 0x233d60;
inline constexpr uint32_t deepNavy = 0x0a1425;
inline constexpr uint32_t mutedSlate = 0x304458;
inline constexpr uint32_t paleBlue = 0xe9f1fc;
inline constexpr std::array pages{"Responsive grid",
                                  "Tree and table",
                                  "Motion",
                                  "Drag and pinch",
                                  "Image studio",
                                  "Styled text",
                                  "Focus and menus",
                                  "Desktop",
                                  "Animation frames",
                                  "Path canvas",
                                  "Inspector",
                                  "Native window and color",
                                  "Grid and list placement",
                                  "Accessible controls",
                                  "Spring targets",
                                  "Five-track layout",
                                  "Image fitting",
                                  "Image cache",
                                  "Loading and fallback",
                                  "Editor views",
                                  "Opacity and shadows",
                                  "Type and alignment",
                                  "Paragraph wrapping",
                                  "Window options",
                                  "Custom titlebar"};
namespace control {
inline constexpr Id expand = 10;
inline constexpr Id reverse = 11;
inline constexpr Id play = 12;
inline constexpr Id pattern = 13;
inline constexpr Id menu = 14;
inline constexpr Id invoke = 15;
inline constexpr Id pointer = 16;
inline constexpr Id drag = 17;
inline constexpr Id notice = 18;
inline constexpr Id dismiss = 19;
inline constexpr Id value = 20;
inline constexpr Id notes = 21;
inline constexpr Id linear = 22;
inline constexpr Id fullscreen = 23;
inline constexpr Id decrease = 40;
inline constexpr Id quantity = 41;
inline constexpr Id increase = 42;
inline constexpr Id enabled = 43;
inline constexpr Id firstChoice = 44;
inline constexpr Id secondChoice = 45;
inline constexpr Id lastChoice = 46;
inline constexpr Id spring = 47;
inline constexpr Id images = 48;
inline constexpr Id reload = 49;
inline constexpr Id reset = 50;
inline constexpr Id fade = 51;
inline constexpr Id invert = 52;
inline constexpr Id scale = 53;
inline constexpr Id wrap = 54;
inline constexpr Id window = 55;
inline constexpr Id panel = 56;
inline constexpr Id floating = 57;
inline constexpr Id positioned = 58;
inline constexpr Id borderless = 59;
inline constexpr Id close = 60;
inline constexpr Id center = 61;
inline constexpr Id maximize = 62;
inline constexpr Id restore = 63;
inline constexpr Id heading = 64;
inline constexpr Id choices = 65;
inline constexpr Id firstTreeItem = 100;
}  // namespace control
namespace pageIndex {
enum Page : unsigned {
  responsive,
  tree,
  motion,
  gestures,
  images,
  styledText,
  menu,
  desktop,
  gif,
  path,
  inspector,
  native,
  placement,
  accessible,
  spring,
  tracks,
  fitting,
  cache,
  loading,
  editors,
  opacity,
  type,
  wrapping,
  windows,
  customTitle,
  count
};
}
static_assert(pageIndex::count == pages.size());
inline constexpr int previewSide = 96, patternSide = 128, patternPeriod = 16, quantityMax = 10;
inline constexpr float contentInset = 20, contentTop = 116, captionHeight = 47;
inline constexpr Id treeGroupCount = 80, treeGroupStride = 10;
inline constexpr int sampleWidth = 820, sampleHeight = 640;
inline constexpr int previewDelayMs = 250, previewStaggerMs = 260;
inline constexpr uint32_t navy = 0x112039, aqua = 0x087763, violet = 0x5748aa;
struct Gallery : View, std::enable_shared_from_this<Gallery> {
  App& app;
  DesktopWindow host;
  bool linearSpace = true;
  bool jump(std::string_view argument) {
    auto id = jump_action(argument);
    if (!id || (*id != nextPageCommand && *id != controlsCommand))
      return false;
    menu_selected(*id);
    return true;
  }
  void opened(DesktopWindow& w) override { host = w; }
  std::vector<MenuItem> menu() const override {
    return {{0,
             "&Gallery",
             true,
             false,
             {{nextPageCommand, "&Next page"},
              {controlsCommand, "&Window controls"},
              {fullscreenCommand, "Toggle &fullscreen"}}}};
  }
  void menu_selected(unsigned id) override {
    if (id == nextPageCommand)
      choose(page + 1);
    if (id == controlsCommand)
      choose(pageIndex::native);
    if (id == fullscreenCommand && host.valid())
      host.fullscreen(!host.snapshot().fullscreen);
  }
  Task load;
  std::string notice;
  std::string notification() const override { return notice; }
  void closed() override { load.cancel(); }
  unsigned page = 0;
  bool expanded = true, reverse = false, playing = true, popupOpen = false, diagonal = false, inspectMode = false;
  std::string value = "Hello, 世界", status;
  std::string notes = "First line\r\nEdit this paragraph. Try Enter and undo.";
  float scroll = 0, dragX = 0, dragY = 0, zoom = 1, pressure = 0;
  Tick elapsed{}, last{};
  Id selected = 0;
  VirtualList list;
  Gestures gestures;
  Keymap keys;
  Bitmap tile, icon, path;
  std::vector<ImageFrame> frames;
  std::vector<Desktop> displays = windows_displays();
  std::vector<std::string> fonts = windows_fonts();
  std::pair<float, float> cursor{};
  WindowOptions window;
  Host* session = nullptr;
  int quantity = 3;
  bool enabled = true, expandedText = false, inverted = false;
  float typeSize = 18;
  unsigned imageSet = 0;
  BackgroundExecutor previewWorkers{1};
  ResourceCache<Bitmap> previewCache;
  std::vector<Resource<Bitmap>> pending;
  void reload() {
    elapsed = last = Tick{};
    pending.clear();
    ImageAssets assets;
    assets.reader = [](std::string_view name, std::stop_token) {
      if (name == "missing")
        throw std::runtime_error("preview not found");
      std::string pixels = "P3\n2 2\n255\n";
      pixels +=
          name == "mint" ? "32 138 126 20 200 168 20 200 168 32 138 126" : "140 94 222 76 58 180 76 58 180 140 94 222";
      return std::vector<unsigned char>(pixels.begin(), pixels.end());
    };
    for (auto key : {"mint", "violet", "missing"}) {
      previewCache.invalidate(key);
      pending.push_back(assets.request(previewWorkers, previewCache, key));
    }
  }
  ImageCache previews{3 * previewSide * previewSide * 4};
  Spring motion;
  Tick began{};
  std::unique_ptr<TextSystem> shaper = windows_text();
  bool accessibility_action(Id id, AccessibleAction action, double argument) override {
    if (id == control::quantity && action == AccessibleAction::setRange) {
      quantity = std::clamp(int(argument), 0, quantityMax);
      return true;
    }
    if (id >= control::firstChoice && id <= control::lastChoice &&
        (action == AccessibleAction::select || action == AccessibleAction::clearSelection)) {
      selected = action == AccessibleAction::select ? id : 0;
      return true;
    }
    return false;
  }
  WindowControl hit_control(float x, float y) const override {
    if (page == pageIndex::customTitle && y >= contentTop && y < contentTop + captionHeight && x >= contentInset)
      return WindowControl::caption;
    return WindowControl::client;
  }
  explicit Gallery(App& owner) : app(owner) {
    keys.bindings = {{"gallery", {'K', true}, Stroke{'I', true}, 3}, {"gallery", {'J', true}, {}, 2}};
    rebuild();
    tile = pattern(patternSide, patternPeriod, jade, slateBlue);
    icon = rasterize_svg(
        R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="96" height="96"><path fill="#37e3ba" d="M48 6 L90 76 L6 76 Z"/><circle cx="48" cy="54" r="12" fill="#112039"/></svg>)svg",
        previewSide,
        previewSide);
    std::array<PathCommand, 4> shape{{{PathCommand::Op::move, {12, 70}},
                                      {PathCommand::Op::cubic, {84, 70}, {6, 2}, {90, 2}},
                                      {PathCommand::Op::quadratic, {12, 70}, {48, 92}},
                                      {PathCommand::Op::close}}};
    path = rasterize_path(shape, previewSide, previewSide, 0xe4a54b);
    // Two 1x1 frames with independent delays and a global two-colour palette.
    constexpr auto gif = std::to_array<unsigned char>(
        {'G', 'I', 'F', '8', '9', 'a', 1,  0, 1, 0, 128, 0, 0, 28, 196, 153, 107, 84, 216, 33, 249, 4,
         0,   60,  0,   0,   0,   44,  0,  0, 0, 0, 1,   0, 1, 0,  0,   2,   2,   68, 1,   0,  33,  249,
         4,   0,   30,  0,   0,   0,   44, 0, 0, 0, 0,   1, 0, 1,  0,   0,   2,   2,  76,  1,  0,   59});
    frames = decode_gif(gif);
  }
  std::string title() const override { return "GPUI   /   Windows gallery"; }
  std::pair<int, int> initial_size() const override { return {sampleWidth, sampleHeight}; }
  WindowOptions options() const override { return window; }
  bool accepts_files() const override { return true; }
  void files_received(std::vector<std::string> paths) override {
    if (paths.empty())
      return;
    requestImage(std::move(paths.front()), [](const std::string& path, std::stop_token) {
      std::ifstream stream(std::filesystem::path(std::u8string(path.begin(), path.end())),
                           std::ios::binary | std::ios::ate);
      auto size = stream.tellg();
      if (size <= 0 || size > maxPreviewBytes)
        throw std::invalid_argument("file size");
      std::vector<unsigned char> bytes(static_cast<size_t>(size));
      stream.seekg(0);
      if (!stream.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size())))
        throw std::runtime_error("read");
      return bytes;
    });
  }
  using Reader = std::function<std::vector<unsigned char>(const std::string&, std::stop_token)>;
  void requestImage(std::string source, Reader reader) {
    status = "Loading image...";
    struct Result {
      Bitmap bitmap;
      std::vector<ImageFrame> gif;
    };
    load.start(
        app,
        [path = std::move(source), read = std::move(reader)](std::stop_token stop) -> Result {
          try {
            auto bytes = read(path, stop);
            if (stop.stop_requested() || bytes.empty() || bytes.size() > maxPreviewBytes)
              return {};
            if (bytes[0] == 'G')
              return {{}, decode_gif(bytes)};
            return {decode_image(bytes, stop), {}};
          } catch (const std::exception&) {
            return {};
          }
        },
        [weak = weak_from_this()](Result result) {
          if (auto self = weak.lock()) {
            if (result.bitmap) {
              self->tile = std::move(result.bitmap);
              self->choose(pageIndex::images);
            } else if (!result.gif.empty()) {
              self->frames = std::move(result.gif);
              self->choose(pageIndex::gif);
            } else
              self->status = "Cannot load image. Use a PNG or GIF up to 16 MiB.";
          }
        });
  }
  void rebuild() {
    std::vector<Id> ids;
    for (Id i = 0; i < treeGroupCount; i++) {
      auto group = control::firstTreeItem + (reverse ? treeGroupCount - 1 - i : i) * treeGroupStride;
      ids.push_back(group);
      if (expanded)
        for (Id n = 1; n <= 4; n++)
          ids.push_back(group + n);
    }
    list.replace(std::move(ids), [](Id id) {
      return id % treeGroupStride ? 36.f : 48.f;
    });
  }
  void choose(unsigned index) {
    page = index % unsigned(pages.size());
    scroll = 0;
    popupOpen = false;
    status.clear();
    last = elapsed = began = Tick{};
    motion = {};
    if (page == pageIndex::loading)
      reload();
    playing = true;
    gestures.feed({Kind::cancel}, Tick{});
  }
  bool animating() const override {
    return playing && (page == pageIndex::motion || page == pageIndex::gif || page == pageIndex::spring ||
                       page == pageIndex::opacity ||
                       (page == pageIndex::loading && (elapsed < Tick(900) || std::any_of(
                                                                                  pending.begin(),
                                                                                  pending.end(),
                                                                                  [](auto& item) {
                                                                                    return !item.ready();
                                                                                  }))));
  }
  void tick(Tick now) override {
    if (last != Tick{} && now > last) {
      if (page == pageIndex::spring)
        motion.advance(std::min(now - last, Tick(50)));
      elapsed += now - last;
    }
    last = now;
  }
  bool key(unsigned k, bool ctrl, bool shift, bool alt, Tick time) override {
    auto action = keys.press("gallery", {k, ctrl, shift, alt}, time);
    if (!action)
      return false;
    if (*action == 2)
      choose(page + 1);
    if (*action == 3)
      inspectMode = !inspectMode;
    return true;
  }
  void event(const Event& e, Id id) override {
    if (e.kind == Kind::replace_text && id == control::value)
      value = e.text;
    if (e.kind == Kind::replace_text && id == control::notes)
      notes = e.text;
    if (e.kind == Kind::move)
      cursor = {e.x, e.y};
    if (e.kind == Kind::refresh) {
      displays = windows_displays();
      fonts = windows_fonts();
      status = "Desktop inventory refreshed";
    }
    if (e.kind == Kind::notification_clicked || e.kind == Kind::notification_closed) {
      notice.clear();
      status = e.kind == Kind::notification_clicked ? "Notification opened" : "Notification expired";
    }
    if (e.kind == Kind::scroll_to)
      scroll = e.y;
    if (e.kind == Kind::wheel)
      scroll -= e.y * 100;
    if (e.kind == Kind::cancel) {
      popupOpen = false;
      keys.reset();
    }
    if (page == pageIndex::gestures) {
      auto gesture =
          gestures.feed(e, std::chrono::duration_cast<Tick>(std::chrono::steady_clock::now().time_since_epoch()));
      if (gesture) {
        if (gesture->type == Gesture::Type::drag) {
          dragX += gesture->dx;
          dragY += gesture->dy;
          pressure = gesture->pressure;
        }
        if (gesture->type == Gesture::Type::pinch)
          zoom = std::clamp(zoom * gesture->scale, .5f, 2.f);
        if (gesture->type == Gesture::Type::drop)
          status = "Dropped";
        if (gesture->type == Gesture::Type::hold)
          status = "Long press";
        if (gesture->type == Gesture::Type::cancel) {
          dragX = dragY = pressure = 0;
        }
      }
    }
    if (e.kind != Kind::up && e.kind != Kind::activate)
      return;
    if (id >= control::decrease && id < control::firstTreeItem) {
      switch (id) {
        case control::decrease:
          quantity = std::max(0, quantity - 1);
          break;
        case control::quantity:
        case control::increase:
          quantity = std::min(quantityMax, quantity + 1);
          break;
        case control::enabled:
          enabled = !enabled;
          break;
        case control::firstChoice:
        case control::secondChoice:
        case control::lastChoice:
          selected = id;
          break;
        case control::spring:
          motion.target = 1 - motion.target;
          break;
        case control::images:
          imageSet = (imageSet + 1) % 4;
          break;
        case control::reload:
          reload();
          break;
        case control::reset:
          value.clear();
          notes.clear();
          break;
        case control::fade:
          began = elapsed;
          break;
        case control::invert:
          inverted = !inverted;
          break;
        case control::scale:
          typeSize = typeSize >= 30 ? 14 : typeSize + 2;
          break;
        case control::wrap:
          expandedText = !expandedText;
          break;
        case control::window:
        case control::panel:
        case control::floating:
        case control::positioned:
        case control::borderless:
          if (session) {
            auto child = std::make_shared<Gallery>(app);
            child->session = session;
            child->window.kind = id == control::panel      ? WindowKind::panel
                                 : id == control::floating ? WindowKind::floating
                                                           : WindowKind::normal;
            child->window.decorated = id != control::borderless;
            child->window.dragHeight = id == control::borderless ? 48 : 0;
            child->choose(id == control::borderless ? pageIndex::customTitle : pageIndex::windows);
            if (id == control::positioned && host.valid()) {
              auto area = host.snapshot().outer;
              child->window.origin = {{int(area.x) + 42, int(area.y) + 42}};
            }
            session->open(child);
          }
          break;
        case control::close:
          if (host.valid())
            host.close();
          break;
        case control::center:
          if (host.valid()) {
            auto work = primary_display().work;
            host.bounds({work.x + (work.w - 720) / 2, work.y + (work.h - 540) / 2, 720, 540});
          }
          break;
        case control::maximize:
          if (host.valid())
            host.show(Show::maximize);
          break;
        case control::restore:
          if (host.valid())
            host.show(Show::restore);
          break;
      }
      return;
    }
    if (id == control::linear)
      linearSpace = !linearSpace;
    if (id == control::fullscreen)
      menu_selected(fullscreenCommand);
    if (id == 1)
      choose(page ? page - 1 : unsigned(pages.size() - 1));
    else if (id == 2)
      choose(page + 1);
    else if (id == 3)
      inspectMode = !inspectMode;
    else if (id == control::expand) {
      expanded = !expanded;
      rebuild();
    } else if (id == control::reverse) {
      reverse = !reverse;
      rebuild();
    } else if (id == control::play) {
      playing = !playing;
      last = Tick{};
    } else if (id == control::pattern) {
      diagonal = !diagonal;
      tile = pattern(patternSide, patternPeriod, jade, slateBlue, diagonal);
    } else if (id == control::menu)
      popupOpen = !popupOpen;
    else if (id == control::invoke) {
      status = "Action invoked";
      popupOpen = false;
    } else if (id == control::pointer)
      status = "Pointer action";
    else if (id == control::notice)
      notice = notice == "Gallery notification" ? "Updated gallery notification" : "Gallery notification";
    else if (id == control::dismiss)
      notice.clear();
    else if (id >= control::firstTreeItem) {
      selected = id;
      status = "Selected row " + std::to_string(id);
    }
  }
  Scene render(float w, float h, Id focus) override {
    constexpr float controlStride = 50.f, previewStride = 90.f, listStride = 54.f;
    Scene s;
    auto add = [&](Id id, Rect r, std::string name, uint32_t color = navy, Role role = Role::button) -> Element& {
      Element n{id, r, std::move(name), id ? role : Role::label, color};
      if (id) {
        n.hoverColor = 0x295677;
        n.pressedColor = violet;
      }
      if (id && focus == id) {
        n.borderWidth = 2;
        n.borderColor = 0x86eecb;
      }
      s.add(std::move(n));
      return s.nodes.back();
    };
    auto image = [&](Rect r, Bitmap pixels) {
      auto& node = add(0, r, "");
      node.image = std::move(pixels);
      node.fillOpacity = 0;
    };
    auto width = std::max(1.f, w - 2 * contentInset);
    add(0, {0, 0, w, h}, "", deepNavy);
    add(0, {8, 12, width - 116, 35}, "GPUI     /     WINDOWS     /     " + std::to_string(page + 1), deepNavy)
        .foreground = 0x70dfc1;
    add(1, {w - 150, 11, 58, 35}, "Prev");
    auto& next = add(2, {w - 86, 11, 66, 35}, "Next", aqua);
    next.help = "Show the next example";
    next.accelerator = "Ctrl+J";
    auto& titleNode = add(0, {8, 56, width, 44}, pages.at(page), deepNavy);
    titleNode.fontSize = 26;
    titleNode.bold = true;
    float y = contentTop, bottom = std::max(120.f, h - 70);
    if (page == pageIndex::responsive) {
      Layout grid;
      grid.gap = 6;
      grid.query = [](float size) {
        return size < 400 ? Arrangement{Display::block} : Arrangement{Display::grid, std::vector<Track>(5)};
      };
      std::array names{"Header", "Index", "Content", "Ad", "Footer"};
      for (size_t i = 0; i < names.size(); ++i) {
        Layout child;
        child.span = i == 0 || i == 4 ? 5 : i == 2 ? 3 : 1;
        child.rowSpan = i == 2 || i == 3 ? 3 : 1;
        child.style.height = i == 2 ? std::max(80.f, bottom - y - static_cast<float>((width >= 400 ? 112 : 216))) : 46;
        child.stretch = true;
        child.element = Element{0, {}, names.at(i), Role::label, i == 2 ? aqua : i == 3 ? violet : navy};
        grid.children.push_back(std::move(child));
      }
      grid.compute(width);
      for (auto& c : grid.children) {
        auto r = c.bounds;
        r.x += contentInset;
        r.y += y;
        add(0, r, c.element->text, c.element->color);
      }
    } else if (page == pageIndex::tree) {
      add(control::expand, {contentInset, y, 134, 38}, expanded ? "Collapse all" : "Expand all", aqua);
      add(control::reverse, {164, y, 130, 38}, reverse ? "Ascending" : "Descending");
      y += 48;
      float viewport = std::max(0.f, bottom - y);
      list.scroll = scroll;
      list.constrain(viewport);
      scroll = list.scroll;
      s.vertical = ScrollInfo{scroll, viewport, list.rows.offsets.back()};
      auto [first, end] = list.overscan(viewport, 1);
      for (auto i = first; i < end; ++i) {
        auto id = list.keys[i];
        float pos = y + list.rows.offsets[i] - scroll;
        auto& row = add(id,
                        {contentInset, pos, width, id % treeGroupStride ? 33.f : 45.f},
                        id % treeGroupStride ? "       Item " + std::to_string(id % treeGroupStride) +
                                                   "             Group " + std::to_string(id / treeGroupStride)
                                             : "Group " + std::to_string(id / treeGroupStride),
                        id == selected         ? aqua
                        : id % treeGroupStride ? navy
                                               : violet,
                        Role::row);
        row.clip = Rect{contentInset, y, width, viewport};
      }
    } else if (page == pageIndex::motion) {
      add(control::play, {contentInset, y, 104, 36}, playing ? "Pause" : "Play", aqua);
      for (int i = 0; i < 5; ++i) {
        auto t = Tween{0, std::max(0.f, width - 166), Tick(1800), Ease(i), true}.sample(elapsed);
        add(0,
            {contentInset, y + 54 + static_cast<float>(i) * 51.f, 95, 40},
            std::array{"Linear", "Smooth", "Quint", "Bounce", "Spring"}.at(i));
        auto& ball = add(0, {130 + t, y + 54 + static_cast<float>(i) * 51.f, 40, 40}, "", i % 2 ? violet : aqua);
        ball.radius = 20;
        ball.shadowBlur = 6;
      }
      image({width - 52, y - 10, 58, 58}, transform(*icon, float(elapsed.count() % 3000) * .002094395f));
    } else if (page == pageIndex::gestures) {
      add(0, {contentInset, y, width, 42}, "Drag, pinch or hold. Pen pressure changes the border.");
      float side = previewSide * zoom;
      auto& box = add(control::drag,
                      {std::clamp(w / 2 - side / 2 + dragX, 0.f, std::max(0.f, w - side)),
                       std::clamp(y + 102 + dragY, y + 45, std::max(y + 45, bottom - side)),
                       side,
                       side},
                      "Move",
                      aqua);
      box.borderWidth = 1 + 8 * pressure;
      box.borderColor = 0x92fae2;
    } else if (page == pageIndex::path) {
      add(control::pattern, {contentInset, y, 160, 38}, "Change pattern", aqua);
      float side = std::min({width, std::max(1.f, bottom - y - 60), 290.f});
      auto& canvas = add(0, {contentInset, y + 56, side, side}, "", 0x162649);
      canvas.gradient = violet;
      canvas.shadowBlur = 10;
      image({contentInset, y + 56, side, side}, path);
      image({contentInset, y + 56, side, side}, tile);
      s.nodes.back().clip = Rect{contentInset, y + 56, side / 2, side};
      s.nodes.back().opacity = .65f;
      image({20 + side / 4, y + 56 + side / 4, side / 2, side / 2}, transform(*icon, .25f));
      if (width > side + 210) {
        add(0, {side + 40, y + 56, width - side - 20, 45}, "Cubic and quadratic path", violet);
        add(0, {side + 40, y + 111, width - side - 20, 45}, "Clipped pattern   65%", navy);
        add(0, {side + 40, y + 166, width - side - 20, 45}, "Rotated SVG", aqua);
      }
    } else if (page == pageIndex::images) {
      add(control::pattern, {contentInset, y, 160, 38}, "Change pattern", aqua);
      float side = std::max(1.f, std::min(174.f, (width - 24) / 3));
      for (unsigned i = 0; i < 3; ++i) {
        float left = 20 + static_cast<float>(i) * (side + 12);
        auto& bg = add(0, {left, y + 62, side, side}, "", 0x173150);
        bg.gradient = violet;
        bg.shadowBlur = 8;
        image({left + 4, y + 66, side - 8, side - 8}, i == 0 ? tile : i == 1 ? icon : path);
        s.nodes.back().opacity = i == 0 ? .8f : 1.f;
      }
      add(0, {contentInset, y + 78 + side, width, 44}, "Drop a PNG or GIF here, or use Ctrl+O.");
    } else if (page == pageIndex::styledText) {
      auto& field = add(control::value, {contentInset, y, width, 44}, value, navy, Role::edit);
      field.accessibleName = "Edit greeting";
      auto& text = add(0, {contentInset, y + 60, width, 118}, "Regular  Bold  Italic  Strike  Underline\n" + value);
      text.wrap = true;
      text.runs = {{9, 13, 22, true},
                   {15, 21, 20, false, true, false, false, "Georgia"},
                   {23, 29, 17, false, false, true},
                   {31, 40, 18, false, false, false, true}};
      add(0, {contentInset, y + 194, width, 58}, "مرحبا بالعالم   123", violet).rtl = true;
      auto& area = add(control::notes, {contentInset, y + 266, width, 104}, notes, navy, Role::edit);
      area.wrap = true;
      area.accessibleName = "Notes";
    } else if (page == pageIndex::menu || page == pageIndex::inspector) {
      auto r = Rect{contentInset, y, 140, 42};
      add(control::menu, r, "Open menu", aqua);
      add(control::pointer, {170, y, 144, 42}, "Pointer only").tabStop = false;
      add(3, {contentInset, y + 62, width, 44}, "Inspect hit target    Ctrl+K, Ctrl+I").accelerator = "Ctrl+K, Ctrl+I";
      if (popupOpen) {
        auto& entry = add(control::invoke, anchored(r, 205, 54, {0, 0, w, h}), "Choose action", violet);
        entry.parent = control::menu;
        entry.shadowBlur = 6;
      }
    } else if (page == pageIndex::desktop) {
      add(control::notice, {contentInset, y, 160, 36}, notice.empty() ? "Show notification" : "Replace", aqua);
      add(control::dismiss, {188, y, 100, 36}, "Dismiss");
      y += 44;
      float viewport = std::max(0.f, bottom - y),
            extent = 50 + 36.f * static_cast<float>((displays.size() + fonts.size()));
      scroll = std::clamp(scroll, 0.f, std::max(0.f, extent - viewport));
      s.vertical = ScrollInfo{scroll, viewport, extent};
      auto line = [&](float top, std::string name, uint32_t color) {
        if (top < bottom && top + 34 > y)
          add(0, {contentInset, top, width, 34}, std::move(name), color).clip = Rect{contentInset, y, width, viewport};
      };
      float pos = y - scroll;
      line(pos, windows_app_path(), navy);
      pos += 50;
      for (auto& d : displays) {
        line(pos, d.name + "    " + std::to_string(int(d.bounds.w)) + " x " + std::to_string(int(d.bounds.h)), aqua);
        pos += 36;
      }
      for (auto& name : fonts) {
        line(pos, name, navy);
        pos += 36;
      }
    } else if (page == pageIndex::accessible) {
      auto& heading = add(control::heading, {contentInset, y, width, 40}, "Order settings", navy, Role::heading);
      heading.tabStop = false;
      add(control::decrease, {contentInset, y + 52, 60, 44}, "-", violet).accessibleName = "Decrease quantity";
      auto& spin = add(control::quantity, {88, y + 52, width - 136, 44}, std::to_string(quantity), navy, Role::spinner);
      spin.accessibleName = "Quantity";
      spin.range = AccessibleRange{double(quantity), 0, quantityMax};
      add(control::increase, {width - 40, y + 52, 60, 44}, "+", violet).accessibleName = "Increase quantity";
      auto& sw = add(control::enabled,
                     {contentInset, y + 108, width, 44},
                     enabled ? "Notifications on" : "Notifications off",
                     enabled ? aqua : navy,
                     Role::toggleSwitch);
      sw.checked = enabled;
      auto& group = add(control::choices, {contentInset, y + 164, width, 160}, "", navy, Role::list);
      group.accessibleName = "Delivery";
      group.tabStop = false;
      for (unsigned i = 0; i < 3; ++i) {
        auto& row = add(control::firstChoice + i,
                        {28, y + 172 + controlStride * static_cast<float>(i), width - 16, 42},
                        std::array{"Standard", "Express", "Pickup"}.at(i),
                        selected == control::firstChoice + i ? aqua : violet,
                        Role::row);
        row.parent = control::choices;
        row.selected = selected == control::firstChoice + i;
      }
    } else if (page == pageIndex::spring) {
      add(control::spring, {contentInset, y, width, 52}, "Change spring target", aqua);
      add(0, {contentInset, y + 72, width, 112}, "", navy);
      auto x = 28 + (width - 100) * motion.position;
      add(0, {x, y + 86, 84, 84}, "", violet).radius = 42;
      add(0,
          {contentInset, y + 208, width, 52},
          (motion.target != 0) ? "Target   /   Right" : "Target   /   Left",
          navy);
      add(control::play, {contentInset, y + 276, width, 44}, playing ? "Pause" : "Play", aqua);
    } else if (page == pageIndex::tracks) {
      Layout grid;
      grid.display = Display::grid;
      grid.gap = 6;
      grid.minimumHeight = 350;
      grid.rowTemplate = GridTemplate{5};
      grid.columnTemplate = GridTemplate{5, GridMinimum::minContent};
      grid.children.resize(5);
      grid.align = Align::stretch;
      grid.children[0].span = grid.children[4].span = 5;
      grid.children[2].span = grid.children[2].rowSpan = grid.children[3].rowSpan = 3;
      grid.compute(width);
      for (size_t i = 0; i < 5; ++i) {
        auto r = grid.children[i].bounds;
        r.x += contentInset;
        r.y += y;
        add(0,
            r,
            std::array{"Header", "Contents", "Article", "Ad", "Footer"}.at(i),
            i == 2  ? aqua
            : i % 2 ? violet
                    : navy);
      }
    } else if (page == pageIndex::fitting) {
      for (int i = 0; i < 5; i++) {
        auto fit =
            std::array{ObjectFit::fill, ObjectFit::contain, ObjectFit::cover, ObjectFit::none, ObjectFit::scale_down}
                .at(i);
        auto cell = (width - 12) / 2;
        auto x = 20 + static_cast<float>((i % 2)) * (cell + 12), top = y + static_cast<float>((i / 2)) * 138;
        add(0, {x, top, cell, 32}, std::array{"Fill", "Contain", "Cover", "Original", "Scale down"}.at(i));
        image({x, top + 36, cell, 92}, fitted_image(*tile, unsigned(std::clamp(cell, 1.f, 1024.f)), 92, fit));
      }
    } else if (page == pageIndex::cache) {
      add(control::images, {contentInset, y, width, 46}, "Next images", aqua);
      for (unsigned i = 0; i < 3; i++) {
        auto key = (imageSet + i) % 4;
        auto bitmap = previews.get_or_insert(std::to_string(key), [&] {
          return pattern(previewSide, 6 + key * 3, 0x27c9a3 + key * 0x141000, 0x152b50, key % 2 == 1);
        });
        auto size = (width - 20) / 3;
        image({20 + static_cast<float>(i) * (size + 10), y + 62, size, size}, bitmap);
      }
      add(0,
          {contentInset, y + 80 + (width - 20) / 3, width, 42},
          "Resident bytes   " + std::to_string(previews.texture_bytes()));
    } else if (page == pageIndex::loading) {
      add(control::reload, {contentInset, y, width, 44}, "Reload previews", aqua);
      for (int i = 0; i < 3; i++) {
        float top = y + 60 + previewStride * static_cast<float>(i);
        bool ready = elapsed >= Tick(previewDelayMs + i * previewStaggerMs) && pending.at(i).ready();
        Bitmap loaded;
        if (ready)
          try {
            loaded = pending[i].result.get();
          } catch (const std::exception&) {}
        add(0,
            {contentInset, top, width, 80},
            !ready    ? "Loading..."
            : !loaded ? "Image unavailable"
                      : "Ready",
            loaded ? aqua : navy);
        if (loaded)
          image({28, top + 8, 64, 64}, loaded);
        else if (!ready)
          add(0,
              {28,
               top + 68,
               (width - 16) *
                   std::min(1.f, float(elapsed.count()) / static_cast<float>((previewDelayMs + i * previewStaggerMs))),
               4},
              "",
              violet);
      }
    } else if (page == pageIndex::editors) {
      add(0, {contentInset, y, width, 36}, "Single line");
      add(control::value, {contentInset, y + 40, width, 48}, value, mutedSlate, Role::edit).accessibleName = "Title";
      add(0, {contentInset, y + 100, width, 36}, "Multiline editor");
      auto& field = add(control::notes, {contentInset, y + 140, width, 150}, notes, mutedSlate, Role::edit);
      field.wrap = true;
      field.accessibleName = "Notes";
      add(control::reset, {contentInset, y + 302, width, 42}, "Reset both editors", violet);
    } else if (page == pageIndex::opacity) {
      add(0, {contentInset, y, width, 56}, "Background text", aqua);
      auto& panel = add(control::fade, {contentInset, y, width, 56}, "Click to fade", violet);
      panel.opacity = Tween{.15f, 1, Tick(1000), Ease::smooth, true}.sample(elapsed - began);
      for (int i = 0; i < 7; ++i) {
        auto size = (width - 36) / 3;
        auto& card = add(0,
                         {24 + static_cast<float>((i % 3)) * (size + 12),
                          y + 86 + previewStride * static_cast<float>(i / 3),
                          size,
                          64},
                         std::array{"2XS", "XS", "S", "M", "L", "XL", "2XL"}.at(i),
                         0x34517a);
        card.shadowBlur = float(2 + i * 3);
        card.radius = float(i * 3);
      }
    } else if (page == pageIndex::type) {
      add(control::invert, {contentInset, y, width / 2 - 5, 44}, "Invert", aqua);
      add(control::scale, {25 + width / 2, y, width / 2 - 5, 44}, "Scale", violet);
      for (int i = 0; i < 9; ++i) {
        auto& sample = add(0,
                           {contentInset, y + 56 + static_cast<float>(i) * 45, width, 40},
                           std::array{"Leading", "Centered", "Trailing"}.at(i % 3),
                           inverted ? paleBlue : navy);
        sample.foreground = inverted ? 0x101923 : paleBlue;
        sample.align = std::array{TextAlign::leading, TextAlign::center, TextAlign::trailing}.at(i % 3);
        sample.runs = {{0, sample.text.size(), typeSize, false, false, i >= 6, i >= 3 && i < 6}};
      }
    } else if (page == pageIndex::wrapping) {
      add(control::wrap, {contentInset, y, width, 44}, expandedText ? "Use narrow wrap" : "Use wide wrap", aqua);
      std::string paragraph =
          "    Each wrapped line keeps its own indentation. Change the "
          "available width to reflow the paragraph and compare the line "
          "breaks.";
      float limit = expandedText ? width - 24 : std::min(280.f, width - 24);
      auto lines = wrap_paragraph(*shaper, paragraph, limit, IndentAdjustment::extra, 2);
      float top = y + 56;
      for (auto line : lines) {
        add(0,
            {20 + line.indent, top, limit - line.indent + 20, line.height + 10},
            paragraph.substr(line.first, line.last - line.first));
        top += line.height + 12;
      }
      add(0, {contentInset, top, limit, 40}, paragraph, violet).ellipsis = true;
    } else if (page == pageIndex::windows) {
      for (int i = 0; i < 5; ++i)
        add(control::window + i,
            {contentInset, y + listStride * static_cast<float>(i), width, 46},
            std::array{
                "Open normal window", "Open panel", "Open floating window", "Open positioned window", "Custom titlebar"}
                .at(i),
            i % 2 ? aqua : navy);
      add(control::center, {contentInset, y + 270, width, 46}, "Center on primary monitor", violet);
      add(control::close, {contentInset, y + 324, width, 46}, "Close this window");
    } else if (page == pageIndex::customTitle) {
      auto& bar = add(0, {contentInset, y, width, captionHeight}, "Drag this header", violet);
      bar.shadowBlur = 12;
      add(control::maximize, {contentInset, y + 72, width, 48}, "Maximize");
      add(control::restore, {contentInset, y + 132, width, 48}, "Restore");
      add(control::close, {contentInset, y + 192, width, 48}, "Close", aqua);
    } else if (page == pageIndex::placement) {
      Layout grid;
      grid.display = Display::grid;
      grid.columns = 3;
      grid.tracks = {{0, 1, 180}, {0, 1, 300, .3f}, {0, 1}};
      grid.rowTracks = {{48, 0}, {48, 0}};
      grid.dense = true;
      grid.gap = 8;
      grid.children.resize(4);
      grid.children[0].gridColumn = 1;
      grid.children[0].gridRow = 0;
      grid.children[0].rowSpan = 2;
      grid.children[1].gridColumn = 2;
      grid.children[1].gridRow = 0;
      grid.children[3].stretch = true;
      for (auto& c : grid.children)
        c.style.height = 48;
      grid.children[0].stretch = true;
      grid.compute(std::max(0.f, width - 24));
      auto labels = std::to_array<const char*>({"Pinned", "Column 3", "Auto 1", "Auto 2"});
      for (size_t i = 0; i < 4; ++i) {
        auto r = grid.children[i].bounds;
        r.x += contentInset;
        r.y += y;
        add(0, r, labels.at(i), i == 0 ? aqua : i == 1 ? violet : navy);
      }
      add(0, {contentInset, y + 122, width - 24, 40}, "Deferred scroll to row 42", navy);
      ListViewport viewportList;
      viewportList.uniform(100, 40, 200);
      viewportList.pending = {{42, VirtualList::Align::center}};
      for (auto& item : viewportList.prepaint({contentInset, y + 174, width - 24, 200}).items) {
        auto r = item.bounds;
        r.h -= 4;
        add(0, r, "Row " + std::to_string(item.key), item.key == 42 ? aqua : navy);
      }
    } else if (page == pageIndex::native) {
      std::array<ColorStop, 3> stops{{{0, {.02f, .8f, .64f}}, {.5f, {.13f, .21f, .55f}}, {1, {1, .43f, .32f}}}};
      image({contentInset, y, width - 24, 100},
            linear_gradient(512, 64, stops, 0, linearSpace ? ColorSpace::linear : ColorSpace::srgb));
      auto& toggle =
          add(control::linear, {contentInset, y + 116, 176, 44}, linearSpace ? "Linear light" : "sRGB", aqua);
      toggle.checked = linearSpace;
      toggle.cursor = Cursor::hand;
      toggle.help = "Switch the gradient interpolation space";
      toggle.corners = Corners{20, 4, 20, 4};
      auto& full = add(control::fullscreen, {210, y + 116, 148, 44}, "Fullscreen", violet);
      full.borderStyle = BorderStyle::dashed;
      full.borderColor = 0xffffff;
      full.borderWidth = 2;
      auto info = windows_info();
      add(0, {contentInset, y + 180, width - 24, 42}, host.valid() ? host.gpu().name : "Offscreen rendering");
      add(0,
          {contentInset, y + 230, width - 24, 42},
          "Keyboard " + info.keyboard + "    /    " + WindowsFont("Segoe UI").family());
      add(0, {contentInset, y + 280, width - 24, 42}, "Use the Gallery menu to switch pages");
    } else if (page == pageIndex::gif) {
      add(control::play, {contentInset, y, 130, 40}, playing ? "Pause GIF" : "Play GIF", aqua);
      Tick period{};
      for (auto& frame : frames)
        period += frame.duration;
      auto time = period > Tick{} ? elapsed % period : Tick{};
      for (auto& frame : frames) {
        if (time < frame.duration) {
          image({contentInset, y + 65, std::min(width, 242.f), 242}, frame.image);
          break;
        }
        time -= frame.duration;
      }
    }
    if (page != pageIndex::tree && page != pageIndex::desktop && page != pageIndex::gestures) {
      float end = y;
      for (size_t i = 5; i < s.nodes.size(); ++i)
        end = std::max(end, s.nodes[i].bounds.y + s.nodes[i].bounds.h);
      if (end > bottom) {
        scroll = std::clamp(scroll, 0.f, end - bottom);
        s.vertical = ScrollInfo{scroll, bottom - y, end - y};
        for (size_t i = 5; i < s.nodes.size(); ++i) {
          auto& n = s.nodes[i];
          n.bounds.y -= scroll;
          auto clip = n.clip.value_or(Rect{0, y, w, bottom - y + scroll});
          float top = std::max(y, clip.y - scroll);
          n.clip = Rect{clip.x, top, clip.w, std::max(0.f, std::min(bottom, clip.y + clip.h - scroll) - top)};
        }
      } else
        scroll = 0;
    }
    std::string footer = status.empty() ? "Ctrl+J   Next example      /      Ctrl+K, Ctrl+I   Inspect" : status;
    if (inspectMode || page == pageIndex::inspector) {
      auto pick = inspect(s, cursor.first, cursor.second);
      footer = "Hit " + std::to_string(pick.hit) + "    Depth " + std::to_string(pick.path.size());
      if (pick.hit) {
        auto& edge = add(0, pick.bounds, "");
        edge.fillOpacity = 0;
        edge.borderWidth = 3;
        edge.borderColor = 0xffc77a;
      }
    }
    add(0, {contentInset, h - 54, width, 38}, footer);
    return s;
  }
};
}  // namespace gallery_example
