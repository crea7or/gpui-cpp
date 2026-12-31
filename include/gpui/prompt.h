#pragma once
#include <gpui/elements.h>

#include <future>

namespace gpui {
enum class PromptLevel { info, warning, critical };

// A view returns an action index, or no selection if it closes first.
class PromptHandle {
 public:
  using Choice = std::optional<size_t>;
  using Reply = std::function<void(Choice)>;
  struct Renderable {
    std::shared_ptr<View> view;
    std::future<Choice> response;
  };

 private:
  struct Answer {
    std::promise<Choice> promise;
    bool finished = false;
    void resolve(Choice choice) {
      if (!std::exchange(finished, true))
        promise.set_value(choice);
    }
    ~Answer() { resolve({}); }
  };

 public:
  template <class Factory>
  static Renderable with_view(Factory factory) {
    auto state = std::make_shared<Answer>();
    auto result = state->promise.get_future();
    Reply reply = [state](Choice selection) {
      state->resolve(selection);
    };
    std::shared_ptr<View> view = std::invoke(std::move(factory), std::move(reply));
    if (!view)
      throw std::invalid_argument("missing prompt view");
    return {std::move(view), std::move(result)};
  }
};

class FallbackPrompt final : public View {
  PromptLevel level;
  std::string message, detail;
  std::vector<PromptButton> buttons;
  std::shared_ptr<PromptHandle::Reply> reply;

 public:
  FallbackPrompt(PromptLevel severity,
                 std::string label,
                 std::string description,
                 std::vector<PromptButton> actions,
                 PromptHandle::Reply callback)
      : level(severity),
        message(std::move(label)),
        detail(std::move(description)),
        buttons(std::move(actions)),
        reply(std::make_shared<PromptHandle::Reply>(std::move(callback))) {
    if (buttons.empty() || !*reply)
      throw std::invalid_argument("empty prompt");
  }
  std::string title() const override { return message; }
  Scene render(float width, float height, Id focus) override {
    Scene scene;
    float row = std::min(40.f, std::max(0.f, height) / 3);
    float top = std::max(0.f, height - row);
    Element label{1, {0, 0, width, row}, message, Role::label};
    label.bold = true;
    label.color = level == PromptLevel::critical ? 0x772222 : level == PromptLevel::warning ? 0x704700 : 0x24456e;
    label.foreground = 0xffffff;
    scene.add(std::move(label));
    if (!detail.empty()) {
      Element body{2, {0, row, width, top - row}, detail, Role::label};
      body.wrap = true;
      scene.add(std::move(body));
    }
    float cell = width / static_cast<float>(buttons.size());
    for (size_t i = 0; i < buttons.size(); ++i) {
      Element button{i + 3, {cell * static_cast<float>(i), top, cell, row}, std::string(buttons[i].label())};
      button.accessibleName = button.text;
      button.color = button.id == focus ? 0x2857a4 : 0x333e50;
      button.foreground = 0xffffff;
      button.on_click([weak = std::weak_ptr<PromptHandle::Reply>(reply), i](const Event&) {
        if (auto answer = weak.lock())
          (*answer)(i);
      });
      scene.add(std::move(button));
    }
    return scene;
  }
  void event(const Event& event, Id) override {
    if (event.kind != Kind::key_down || event.repeat || event.code != 27)
      return;
    for (size_t i = 0; i < buttons.size(); ++i)
      if (buttons[i].is_cancel()) {
        (*reply)(i);
        return;
      }
    (*reply)({});
  }
  void closed() override { (*reply)({}); }
  // Release the reply when the view disappears, even if a scene snapshot
  // outlives the window. The shared state owns cancellation.
  ~FallbackPrompt() override = default;
};

inline PromptHandle::Renderable fallback_prompt_renderer(PromptLevel level,
                                                         std::string message,
                                                         std::string detail,
                                                         std::vector<PromptButton> actions) {
  return PromptHandle::with_view([&](PromptHandle::Reply reply) {
    return std::make_shared<FallbackPrompt>(
        level, std::move(message), std::move(detail), std::move(actions), std::move(reply));
  });
}
}  // namespace gpui
