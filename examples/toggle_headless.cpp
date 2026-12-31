#include <array>
#include <span>
#define NOMINMAX
#include <gpui/ui.h>
#include <windows.h>

#include <future>
#include <iostream>
namespace {
using namespace gpui;
namespace todoLayout {
inline constexpr auto listTop = 72;
inline constexpr auto rowStride = 44;
inline constexpr auto inset = 12;
inline constexpr auto wheelStep = 88;
}  // namespace todoLayout
using Items = std::vector<std::string>;
struct Todos : View {
  Items items;
  float offset = 0;
  std::string title() const override { return "GPUI   /   Console tasks"; }
  Scene render(float w, float h, Id) override {
    Scene s;
    float viewport = std::max(0.f, h - todoLayout::listTop), height = float(items.size()) * todoLayout::rowStride;
    offset = std::clamp(offset, 0.f, std::max(0.f, height - viewport));
    s.vertical = ScrollInfo{offset, viewport, height};
    s.add({0,
           {todoLayout::inset, todoLayout::inset, w - 2 * todoLayout::inset, todoLayout::rowStride},
           "Tasks    /    " + std::to_string(items.size()),
           Role::label,
           0x086755});
    for (auto i = size_t(offset / todoLayout::rowStride);
         i < items.size() && float(i) * todoLayout::rowStride < offset + viewport;
         ++i) {
      s.add({0,
             {todoLayout::inset,
              todoLayout::listTop + float(i) * todoLayout::rowStride - offset,
              w - 2 * todoLayout::inset,
              40},
             items[i],
             Role::label,
             0x182a42});
      s.nodes.back().clip = Rect{0, todoLayout::listTop, w, viewport};
    }
    return s;
  }
  void event(const Event& e, Id) override {
    if (e.kind == Kind::scroll_to)
      offset = e.y;
    if (e.kind == Kind::wheel)
      offset -= e.y * todoLayout::wheelStep;
  }
};
BOOL CALLBACK collect(HWND h, LPARAM out) {
  std::array<wchar_t, 48> name{};
  GetClassNameW(h, name.data(), int(name.size()));
  if (std::wstring_view(name.data()) != L"GPUI.Host")
    return TRUE;
  *reinterpret_cast<HWND*>(out) = h;
  return FALSE;
}
// The console owns the durable model. The UI receives copies via its queue.
struct Session {
  Session() = default;
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;
  Session(Session&&) = delete;
  Session& operator=(Session&&) = delete;
  Items items;
  std::weak_ptr<Queue> queue;
  std::weak_ptr<Todos> target;
  std::jthread thread;
  std::exception_ptr failure;
  void stop() {
    if (auto q = queue.lock())
      q->post({}, [] {
        HWND host = nullptr;
        EnumThreadWindows(GetCurrentThreadId(), collect, reinterpret_cast<LPARAM>(&host));
        if (host)
          PostMessageW(host, WM_CLOSE, 0, 0);
      });
    if (thread.joinable())
      thread.join();
    if (auto exception = std::exchange(failure, {}))
      std::rethrow_exception(exception);
  }
  ~Session() {
    try {
      stop();
    } catch (...) {}
  }
  void open(bool hidden) {
    if (!target.expired())
      return;
    stop();
    std::promise<void> ready;
    auto future = ready.get_future();
    thread = std::jthread([this, hidden, initial = items, signal = std::move(ready)]() mutable {
      try {
        App app;
        auto view = std::make_shared<Todos>();
        view->items = initial;
        app.defer([&] {
          queue = app.token();
          target = view;
          signal.set_value();
        });
        if (windows(false, hidden)->run(app, {view}, hidden ? Mode::warp : Mode::automatic))
          throw std::runtime_error("host failed");
      } catch (...) {
        failure = std::current_exception();
        try {
          signal.set_exception(failure);
        } catch (const std::future_error&) {}
      }
    });
    future.get();
  }
  void create(std::string message) {
    items.push_back(message);
    if (auto q = queue.lock())
      q->post({}, [weak = target, text = std::move(message)] {
        if (auto live = weak.lock())
          live->items.push_back(text);
      });
  }
  void verify() {
    auto request = std::make_shared<std::promise<Items>>();
    auto result = request->get_future();
    auto q = queue.lock();
    if (!q)
      throw std::runtime_error("missing UI queue");
    q->post({}, [weak = target, request] {
      if (auto live = weak.lock())
        request->set_value(live->items);
    });
    request.reset();
    q.reset();
    if (result.get() != items)
      throw std::runtime_error("lost task");
  }
};
}  // namespace
int main(int argc, char** argv) try {
  const std::span<char* const> arguments(argv, static_cast<size_t>(argc));
  Session state;
  if (argc == 2 && std::string_view(arguments[1]) == "--check") {
    state.create("before");
    state.open(true);
    state.verify();
    state.create("during");
    state.verify();
    state.stop();
    if (!state.target.expired())
      throw std::runtime_error("stale window");
    state.create("after");
    state.open(true);
    state.verify();
    state.stop();
    std::cout << "Two sessions retained all three tasks\n";
    return 0;
  }
  if (argc != 1)
    return 2;
  std::cout << "Commands: create <message> | ls | open | close | quit\n";
  for (std::string line; std::getline(std::cin, line);) {
    if (line == "quit")
      break;
    if (line == "open")
      state.open(false);
    else if (line == "close")
      state.stop();
    else if (line == "ls") {
      for (auto& item : state.items)
        std::cout << item << "\n";
    } else if (line.starts_with("create "))
      state.create(line.substr(7));
    else
      std::cout << "Unknown command\n";
  }
  state.stop();
  return 0;
} catch (const std::exception& error) {
  std::cerr << error.what() << "\n";
  return 1;
}
