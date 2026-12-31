#pragma once

#include <gpui/layout.h>
#include <gpui/text.h>

#include <iostream>
#include <string_view>
#include <utility>

namespace task_example {
using namespace gpui;
namespace taskScene {
inline constexpr int headerGap = 12;
inline constexpr uint32_t buttonHover = 0x008176, buttonPressed = 0x00564e;
inline constexpr uint32_t background = 0x101923, inputFill = 0x304458;
inline constexpr uint32_t rowFill = 0x1c2c3c, rowHover = 0x315273;
inline constexpr int badgeThreshold = 170, badgeRight = 55, badgeTop = 7, badgeSize = 22;
inline constexpr auto rowCount = 10000;
inline constexpr auto rowCycle = 10;
inline constexpr auto tallRowHeight = 52.f;
inline constexpr auto rowHeight = 42.f;
inline constexpr auto inset = 16;
inline constexpr auto controlHeight = 36;
inline constexpr auto focusColor = 0x2064acu;
inline constexpr auto selectedColor = 0x006d65;
inline constexpr auto rowGap = 6;
inline constexpr auto wheelStep = 126.f;
}  // namespace taskScene
struct Model {
  int count = 0;
  Id selected = 0;
  int revision = 0;
};
struct Tasks : View {
  App& app;
  Entity<Model> model;
  std::string query;
  VirtualList list;
  float viewport = 0;
  Task refresh;
  Bitmap mark;
  bool isClosed = false;
  size_t fileCount = 0;
  bool accepts_files() const override { return true; }
  void files_received(std::vector<std::string> paths) override {
    if (isClosed)
      throw std::logic_error("files after close");
    fileCount = paths.size();
  }
  Tasks(App& a, Entity<Model> m) : app(a), model(m) { filter(); }
  void filter() {
    std::vector<Id> matches;
    matches.reserve(taskScene::rowCount);
    for (int i = 1; i <= taskScene::rowCount; i++)
      if (query.empty() || ("Task " + std::to_string(i)).find(query) != std::string::npos)
        matches.push_back(i + 2);
    list.scroll = 0;
    list.replace(std::move(matches), [](Id id) {
      return id % taskScene::rowCycle == 2 ? taskScene::tallRowHeight : taskScene::rowHeight;
    });
  }
  Scene render(float w, float h, Id focus) override {
    if (isClosed)
      throw std::logic_error("redraw after window close");
    Model state;
    model.read(app, [&](auto& m) {
      state = m;
    });
    Layout header;
    header.display = Display::block;
    header.padding = taskScene::inset;
    header.gap = taskScene::headerGap;
    auto add = [&](Id id, std::string name, Role role, uint32_t bg) {
      auto& child = header.children.emplace_back();
      child.style.height = taskScene::controlHeight;
      child.element = Element{id, {}, std::move(name), role, id && focus == id ? taskScene::focusColor : bg};
      if (role == Role::button) {
        child.element->hoverColor = taskScene::buttonHover;
        child.element->pressedColor = taskScene::buttonPressed;
      }
    };
    add(0,
        "GPUI   /   TASKS     " + std::to_string(list.keys.size()) + " results     F5 refresh   " +
            std::to_string(state.revision) + "    Ctrl+O  /  Files " + std::to_string(fileCount),
        Role::label,
        taskScene::background);
    add(1, "+   Counter     " + std::to_string(state.count), Role::button, taskScene::selectedColor);
    add(2, query, Role::edit, taskScene::inputFill);
    header.children.back().element->accessibleName = "Search tasks";
    Scene s = header.compose(w, h);
    float top = header.bounds.h;
    viewport = std::max(0.f, h - top);
    list.constrain(viewport);
    s.vertical = ScrollInfo{list.scroll, viewport, list.rows.offsets.back()};
    auto [begin, end] = list.visible(viewport);
    for (size_t i = begin; i < end; i++) {
      Id id = list.keys[i];
      auto& offsets = list.rows.offsets;
      s.add({id,
             {taskScene::inset,
              top + offsets[i] - list.scroll,
              std::max(1.f, w - taskScene::inset * 2),
              offsets[i + 1] - offsets[i] - taskScene::rowGap},
             "Task " + std::to_string(id - 2),
             Role::row,
             focus == id            ? taskScene::focusColor
             : state.selected == id ? taskScene::selectedColor
                                    : taskScene::rowFill,
             uiDefaults::cornerRadius,
             1,
             Rect{0, top, w, viewport}});
      s.nodes.back().hoverColor = taskScene::rowHover;
      s.nodes.back().pressedColor = taskScene::selectedColor;
      if (state.selected == id && mark && w > taskScene::badgeThreshold) {
        Element badge{0,
                      {w - taskScene::badgeRight,
                       top + offsets[i] - list.scroll + taskScene::badgeTop,
                       taskScene::badgeSize,
                       taskScene::badgeSize},
                      "",
                      Role::label,
                      0,
                      0,
                      1,
                      Rect{0, top, w, viewport}};
        badge.image = mark;
        badge.fillOpacity = 0;
        s.add(std::move(badge));
      }
    }
    return s;
  }
  void closed() override {
    isClosed = true;
    refresh.cancel();
  }
  void event(const Event& e, Id id) override {
    if (id == 2 && e.kind == Kind::replace_text) {
      query = e.text;
      filter();
    }
    if (e.kind == Kind::refresh)
      refresh.start_for(
          app,
          model,
          [](std::stop_token) {
            return 1;
          },
          [](Model& m, int n) {
            m.revision += n;
          });
    if (e.kind == Kind::wheel)
      list.scroll -= e.y * taskScene::wheelStep;
    if (e.kind == Kind::scroll_to)
      list.scroll = e.y;
    if (!list.keys.empty() && (e.kind == Kind::previous_row || e.kind == Kind::next_row || e.kind == Kind::first_row ||
                               e.kind == Kind::last_row)) {
      model.update(app, [&](Model& m) {
        auto pos = std::lower_bound(list.keys.begin(), list.keys.end(), m.selected);
        size_t i = pos == list.keys.end() || *pos != m.selected ? 0 : size_t(pos - list.keys.begin());
        if (e.kind == Kind::last_row)
          i = list.keys.size() - 1;
        else if (e.kind == Kind::first_row)
          i = 0;
        else if (e.kind == Kind::previous_row && i)
          i--;
        else if (e.kind == Kind::next_row && i + 1 < list.keys.size() && list.keys[i] == m.selected)
          i++;
        m.selected = list.keys[i];
        list.reveal(i, viewport);
      });
    }
    if (id == 2 && (e.kind == Kind::input || e.kind == Kind::backspace)) {
      if (e.kind == Kind::input)
        query += e.text;
      else if (!query.empty()) {
        auto pos = query.size() - 1;
        while (pos && is_utf8_continuation(query[pos]))
          --pos;
        query.resize(pos);
      }
      filter();
    }
    if ((e.kind == Kind::up || e.kind == Kind::activate) && id && id != 2)
      model.update(app, [&](Model& m) {
        if (id == 1)
          m.count++;
        else
          m.selected = id;
      });
  }
};

inline auto make_views(App& app, Entity<Model> model) {
  auto a = std::make_shared<Tasks>(app, model), b = std::make_shared<Tasks>(app, model);
  try {
    a->mark = b->mark = rasterize_svg(
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path fill="#78f3ce" d="M2 12 L5 9 L10 14 L19 5 L22 8 L10 20 Z"/></svg>)",
        2 * taskScene::badgeSize,
        2 * taskScene::badgeSize);
  } catch (const std::exception& error) {
    std::cerr << "SVG unavailable: " << error.what() << "\n";
  }
  return std::pair{a, b};
}
}  // namespace task_example
