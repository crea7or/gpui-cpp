// Regressions for application shutdown, executors, timers and the caches and
// data structures behind layout, lists and key matching.
#include "../../src/core/caught.h"
#include <gpui/application.h>
#include <gpui/frame_policy.h>
#include <gpui/layout_cache.h>
#include <gpui/elements.h>
#include <gpui/frame.h>
#include <gpui/graphics.h>
#include <gpui/host_services.h>
#include <gpui/text_frames.h>
#include <gpui/scene_cache.h>
#include <gpui/shaped_line.h>
#include <gpui/styled.h>
#include <gpui/text.h>
#include <gpui/interaction.h>
#include <gpui/key_dispatch.h>
#include <gpui/layout.h>

#if defined(_WIN32) && defined(__clang__)
#if __has_feature(address_sanitizer)
#include <sanitizer/asan_interface.h>
#endif
#endif
#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <iostream>
#include <optional>
#include <semaphore>
#include <source_location>
#include <string>
#include <thread>
using namespace gpui;
using namespace std::chrono_literals;
namespace {
using Clock = std::chrono::steady_clock;
constexpr auto patience = 10s;
void require(bool ok, const std::string& message) {
  if (!ok)
    throw std::runtime_error(message);
}
// Records the thread that destroys the last copy.
struct Owner {
  std::shared_ptr<std::thread::id> destroyedOn;
  explicit Owner(std::shared_ptr<std::thread::id> out) : destroyedOn(std::move(out)) {}
  Owner(const Owner&) = delete;
  Owner& operator=(const Owner&) = delete;
  Owner(Owner&&) = delete;
  Owner& operator=(Owner&&) = delete;
  ~Owner() { *destroyedOn = std::this_thread::get_id(); }
};
void shutdown() {
  const auto ui = std::this_thread::get_id();
  // A worker is inside the waker, and so holds the queue, when the app dies.
  auto app = std::make_unique<App>();
  auto queued = std::make_shared<std::thread::id>();
  auto idle = std::make_shared<std::thread::id>();
  app->defer([item = std::make_shared<Owner>(queued)] {}, Tick(5));
  app->when_idle([item = std::make_shared<Owner>(idle)] {});
  std::binary_semaphore entered(0), leave(0);
  app->set_waker([&] {
    entered.release();
    leave.acquire();
  });
  Dispatcher dispatcher(*app);
  std::jthread worker([&] {
    dispatcher.post([] {});
  });
  entered.acquire();
  app.reset();
  require(*queued == ui && *idle == ui, "queued work dies on the UI thread");
  leave.release();
  worker.join();
  require(!dispatcher.post([] {}) && !dispatcher.when_idle([] {}), "closed application refuses work");

  // Values destroyed during shutdown may still post.
  auto closing = std::make_unique<App>();
  struct Reposts {
    App& app;
    explicit Reposts(App& a) : app(a) {}
    Reposts(const Reposts&) = delete;
    Reposts& operator=(const Reposts&) = delete;
    Reposts(Reposts&&) = delete;
    Reposts& operator=(Reposts&&) = delete;
    ~Reposts() {
      app.defer([] {});
      app.when_idle([] {});
    }
  };
  closing->defer([item = std::make_shared<Reposts>(*closing)] {});
  closing.reset();

  for (int i = 0; i < 300; ++i) {
    auto racing = std::make_unique<App>();
    auto where = std::make_shared<std::thread::id>();
    racing->defer([item = std::make_shared<Owner>(where)] {});
    std::atomic<bool> started = false;
    std::jthread poster([&started, target = Dispatcher(*racing)] {
      started = true;
      while (target.post([] {}))
        ;
    });
    while (!started)
      std::this_thread::yield();
    racing.reset();
    require(*where == ui, "shutdown race");
  }
}
void executors() {
  auto expectWorkerRelease = [](auto executor, const std::string& name) {
    auto finished = std::make_shared<std::promise<void>>();
    auto done = finished->get_future();
    std::binary_semaphore release(0);
    // Dropping the future leaves the job as the only owner of the executor.
    (void)executor->submit([executor, finished, &release]() mutable {
      release.acquire();
      executor.reset();
      finished->set_value();
    });
    executor.reset();
    release.release();
    require(done.wait_for(patience) == std::future_status::ready, name);
  };
  for (int i = 0; i < 20; ++i) {
    expectWorkerRelease(std::make_shared<BackgroundExecutor>(1), "one worker");
    expectWorkerRelease(std::make_shared<BackgroundExecutor>(4), "workers");
    expectWorkerRelease(std::make_shared<DedicatedExecutor>(), "dedicated");
  }
  // Jobs accepted before a worker releases the pool still run.
  auto pool = std::make_shared<BackgroundExecutor>(1);
  std::binary_semaphore release(0);
  auto keep = pool->submit([pool, &release]() mutable {
    release.acquire();
    pool.reset();
  });
  auto later = pool->submit([] {
    return 7;
  });
  pool.reset();
  release.release();
  require(later.get() == 7, "accepted work is drained");
  keep.get();
}
void timers() {
  std::vector<std::future<void>> sharedTimers;
  for (int i = 0; i < 12; ++i) {
    BackgroundExecutor ephemeral(1);
    sharedTimers.push_back(ephemeral.timer(30ms));
  }
  for (auto& timer : sharedTimers) {
    require(timer.wait_for(patience) == std::future_status::ready, "shared timer");
    timer.get();  // A broken promise is also ready.
  }
  auto begin = Clock::now();
  std::future<void> outlives;
  {
    BackgroundExecutor pool(1);
    { auto dropped = pool.timer(Tick(60000)); }
    outlives = pool.timer(Tick(40));
    auto slow = pool.timer(Tick(60000));
    auto fast = pool.timer(Tick(20));
    require(fast.wait_for(patience) == std::future_status::ready, "a later, earlier-due timer fires first");
    require(Clock::now() - begin >= 20ms, "timer is not early");
    require(slow.wait_for(0ms) == std::future_status::timeout, "pending timer");
    std::vector<std::future<void>> many;
    for (int i = 0; i < 2000; ++i)
      many.push_back(pool.timer(Tick(i % 7)));
    for (auto& timer : many)
      require(timer.wait_for(patience) == std::future_status::ready, "timers");
    pool.timer(Tick::max());
  }
  require(outlives.wait_for(patience) == std::future_status::ready, "a timer outlives its executor");
  require(Clock::now() - begin < 30s, "dropping a timer does not wait");
}
void tasks() {
  const auto ui = std::this_thread::get_id();
  App app;
  auto release = std::make_shared<std::promise<void>>();
  std::shared_future<void> gate = release->get_future();
  auto exited = std::make_shared<std::atomic<int>>(0);
  auto where = std::make_shared<std::thread::id>();
  int completed = 0;
  auto launch = [&](Task& task, std::shared_ptr<Owner> captured) {
    auto started = std::make_shared<std::promise<void>>();
    auto running = started->get_future();
    task.start(
        app,
        [gate, exited, started](std::stop_token) {
          started->set_value();
          gate.wait();
          ++*exited;
          return 1;
        },
        [&completed, captured = std::move(captured)](int) {
          ++completed;
        });
    running.wait();
  };
  // The work is blocked until the end, so any join here would hang.
  {
    Task dropped;
    launch(dropped, std::make_shared<Owner>(where));
  }
  require(*where == ui, "a completion dies on the UI thread");
  Task replaced;
  launch(replaced, nullptr);
  launch(replaced, nullptr);
  Task moved;
  launch(moved, nullptr);
  moved = std::move(replaced);
  moved.cancel();
  release->set_value();
  moved.wait();
  for (auto stop = Clock::now() + patience; *exited < 4 && Clock::now() < stop;)
    std::this_thread::sleep_for(1ms);
  require(*exited == 4, "abandoned work finishes");
  while (app.pump())
    ;
  require(!completed, "abandoned work is not delivered");

  // A completion may restart its own task, and errors still arrive.
  Task chain;
  chain.start(
      app,
      [](std::stop_token) {
        return 1;
      },
      [&](int value) {
        completed += value;
        chain.start(
            app,
            [](std::stop_token) {
              return 10;
            },
            [&](int next) {
              completed += next;
            });
      });
  chain.wait();
  app.pump();
  chain.wait();
  app.pump();
  require(completed == 11, "restarted from its completion");
  chain.start(
      app,
      [](std::stop_token) -> int {
        throw std::runtime_error("work");
      },
      [&](int) {
        completed = -1;
      });
  chain.wait();
  bool caught = false;
  try {
    app.pump();
  } catch (const std::runtime_error&) {
    caught = true;
  }
  require(caught && completed == 11, "worker error");
  int borrowed = 0;
  auto borrow = [&](std::stop_token token) {
    while (!token.stop_requested())
      std::this_thread::yield();
    return ++borrowed;
  };
  auto unexpected = [&](int) {
    completed = -1;
  };
  {
    Task joining(Task::Shutdown::join);
    joining.start(app, borrow, unexpected);
    joining.start(app, borrow, unexpected);
    require(borrowed == 1, "replacement joined the first worker");
  }
  require(borrowed == 2, "destruction joined the worker");
  chain.start(app, borrow, unexpected);
  chain.cancel_and_wait();
  app.pump();
  require(borrowed == 3 && completed == 11, "explicit cancellation joined");
}
void layouts() {
  // Check redistribution on both sides of the inline scratch limits.
  for (size_t n : {8u, 9u, 128u, 129u}) {
    std::vector<Style> items(n, Style{1, 10, 1});
    items.front().maxWidth = 1;
    auto slots = layout(float(2 * n - 1), Flow::row, items);
    require(slots.size() == n && slots.front().w == 1 && slots.back().w == 2 && slots.back().x == float(2 * n - 3),
            "flex redistribution");
  }
  {
    Layout row;
    row.display = Display::row;
    row.wrap = true;
    row.fixedHeight = 60.0f;
    row.alignContent = Align::spaceBetween;
    row.children.resize(19);
    for (auto& child : row.children)
      child.style = {10, 10, 1};
    row.compute(90);
    require(row.children[8].bounds.x == 80 && row.children[9].bounds.y == 25 && row.children.back().bounds.y == 50 &&
                row.children.back().bounds.w == 90,
            "wide wrapped lines followed by an inline line");
  }
  struct Counted {
    std::shared_ptr<int> copies;
    explicit Counted(std::shared_ptr<int> n) : copies(std::move(n)) {}
    Counted(const Counted& other) : copies(other.copies) { ++*copies; }
    Counted(Counted&&) noexcept = default;
    Counted& operator=(const Counted&) = delete;
    Counted& operator=(Counted&&) = delete;
    ~Counted() = default;
    Metrics operator()(float) const { return {10, 8}; }
  };
  auto copies = std::make_shared<int>(0);
  auto leaf = [&](Id id) {
    Layout node;
    node.element.emplace(Element{id, {}, "", Role::label});
    node.measure = Counted(copies);
    return node;
  };
  Layout root = leaf(1);
  constexpr int depth = 60;
  for (int i = 0; i < depth; ++i) {
    Layout parent;
    parent.display = Display::column;
    auto overlay = leaf(Id(1000 + i)), hidden = leaf(Id(2000 + i)), pinned = leaf(Id(3000 + i));
    overlay.absolute = Rect{3, 4, 20, 6};
    hidden.hidden = true;
    pinned.positioned = true;
    pinned.offsets.right = 2.f;
    pinned.offsets.bottom = 1.f;
    pinned.explicitWidth = true;
    pinned.style.width = 5;
    parent.children.push_back(std::move(overlay));
    parent.children.push_back(leaf(Id(4000 + i)));
    parent.children.push_back(std::move(hidden));
    parent.children.push_back(std::move(root));
    parent.children.push_back(std::move(pinned));
    if (i % 3 == 0) {
      parent.viewportHeight = 40.f;
      parent.scrollbarWidth = 1;
      parent.scrollTop = 1e6f;
    }
    root = std::move(parent);
  }
  *copies = 0;
  root.compute(500);
  require(!*copies, "layout copies no subtree");
  auto& c = root.children;
  require(c[0].bounds == Rect{3, 4, 20, 6}, "absolute child");
  require(c[1].bounds.y == 0 && c[1].bounds.h == 10 && c[3].bounds.y == 10, "flow skips overlays and hidden children");
  require(c[2].bounds == Rect{}, "hidden child");
  require(c[4].bounds.x == 493 && c[4].bounds.w == 5 && c[4].bounds.y == root.bounds.h - 1 - c[4].bounds.h,
          "pinned child");
  Layout scroll;
  scroll.display = Display::column;
  scroll.viewportHeight = 25.f;
  scroll.scrollbarWidth = 4;
  scroll.scrollTop = 100;
  scroll.padding = 2;
  for (Id id = 1; id <= 5; ++id)
    scroll.children.push_back(leaf(id));
  for (int repeat = 0; repeat < 2; ++repeat) {
    scroll.compute(100);
    require(scroll.contentHeight == 54 && scroll.bounds.h == 25 && scroll.scrollTop == 29 &&
                scroll.viewportHeight == 25.f && !scroll.paddingEdges && scroll.children[0].bounds.w == 92 &&
                scroll.children[4].bounds.y == 42,
            "scroll container");
  }
}
void shared_control_ids() {
  for (bool labelFirst : {true, false}) {
    Window w;
    Scene scene;
    Element root{1, {0, 0, 60, 60}, "root", Role::group};
    root.keyContext = "root";
    Element label{2, {0, 0, 60, 60}, "decoration", Role::label};
    label.tabStop = false;
    Element button{2, {5, 5, 30, 30}, "save", Role::button};
    button.parent = 1;
    button.control = WindowControl::caption;
    button.tabIndex = 7;
    button.clip = Rect{5, 5, 20, 20};
    int clicks = 0, drops = 0, hovered = 0, wrong = 0;
    button.on_click([&](const Event&) {
      ++clicks;
    });
    button.on_hover([&](bool inside) {
      hovered += inside ? 1 : -1;
    });
    button.on(Kind::drop, Phase::target, [&](Id, Phase, const Event&) {
      ++drops;
      return false;
    });
    button.on_action(44, [] {
      return true;
    });
    button.on_a11y_action([](AccessibleAction action, double) {
      return action == AccessibleAction::invoke;
    });
    label.on_click([&](const Event&) {
      ++wrong;
    });
    label.on_hover([&](bool) {
      ++wrong;
    });
    scene.add(root);
    scene.add(labelFirst ? label : button);
    scene.add(labelFirst ? button : label);
    w.commit(std::move(scene));
    auto handle = w.handle(2);
    w.set_key_context(2, "button");
    w.set_tooltip(2, "save file");
    w.set_cursor_style(Cursor::hand, 2);
    const auto& control = w.scene.nodes[labelFirst ? 2 : 1];
    require(
        control.help == "save file" && control.cursor == Cursor::hand && w.cursor_style_at({10, 10}) == Cursor::hand,
        "control owns tooltip and cursor");
    require(w.scene.hit_control(10, 10) == WindowControl::caption && w.scene.hit(28, 28) == 1,
            "control owns caption within its clip");
    require(handle.tab_index(w) == 7 && handle.tab_stop(w) && w.scene.ancestor(1, 2), "control owns focus path");
    require(inspect(w.scene, 10, 10).path == std::vector<Id>{1, 2}, "inspector follows interactive ancestors");
    w.dispatch({Kind::move, 10, 10});
    require(hovered == 1 && !wrong, "hover enters only the control");
    w.dispatch({Kind::down, 10, 10});
    w.dispatch({Kind::up, 10, 10});
    require(clicks == 1 && handle.is_focused(w) && !wrong, "click reaches control");
    require(w.context_stack() == std::vector<std::string>{"root", "button"} && w.dispatch_action(44),
            "action and keyboard context follow interactive ancestors");
    w.enable_accessibility(true);
    require(w.on_a11y_action(2, AccessibleAction::invoke, 0), "accessibility targets control");
    w.dispatch({Kind::drop, 10, 10});
    w.dispatch({Kind::leave});
    require(drops == 1 && !hovered && !wrong, "drop and hover exit skip label");
    button.ariaDisabled = true;
    Scene disabled;
    disabled.add(root);
    disabled.add(label);
    disabled.add(button);
    w.commit(std::move(disabled));
    w.dispatch({Kind::down, 10, 10});
    w.dispatch({Kind::up, 10, 10});
    require(!w.focus && clicks == 1 && !wrong && !w.on_a11y_action(2, AccessibleAction::invoke, 0),
            "label cannot enable a disabled control");
  }
  Scene tree;
  Element hidden{1, {}, "", Role::label};
  hidden.visible = false;
  tree.add(hidden);
  tree.add({1, {}, "parent", Role::group});
  Element child{2, {}, "child", Role::button};
  child.parent = 1;
  tree.add(child);
  tree.prepare();
  require(tree.nodes.size() == 2 && tree.ancestor(1, 2), "hidden decoration does not hide a control's children");
}

void shared_contracts() {
  WrapCache<int> wraps;
  const WrapKey key{"abc", 40, 1};
  bool rejected = false;
  try {
    wraps.get(key, [&](auto& k) {
      wraps.get(k, [](auto&) {
        return 7;
      });
      return 42;
    });
  } catch (const std::logic_error&) {
    rejected = true;
  }
  require(rejected && wraps.get(key,
                                [](auto&) {
                                  return 0;
                                }) == 7,
          "nested wrapping result survives");
  require(wraps.get({"x", 20, 1},
                    [&](auto&) {
                      return wraps.get({"y", 20, 1}, [](auto&) {
                        return 4;
                      }) + 1;
                    }) == 5,
          "distinct wrap keys");
  FrameImages frames;
  Rect r{0, 0, 10, 10};
  auto make = []() -> Bitmap {
    return std::make_shared<Image>(1, 1, std::vector<unsigned char>{10, 20, 30, 255});
  };
  Bitmap inner;
  rejected = false;
  try {
    frames.paint(1, r, r, [&] {
      inner = frames.paint(1, r, r, make);
      return make();
    });
  } catch (const std::logic_error&) {
    rejected = true;
  }
  require(rejected && inner && frames.paint(1, r, r, make) == inner, "nested frame result survives");
  inner.reset();
  require(bool(frames.paint(1, r, r, make)), "replace expired weak image");
  ApplicationHandle owner;
  HeadlessWindows windows(owner);
  auto handle = windows.open(7);
  owner.update([&](App& app) {
    bool caught = false;
    try {
      handle.read_with(app, [&](int n, const Window&) {
        require(n == 7 && !handle.with_window_in(app, [](Window&) {}), "nested window borrow rejected");
        throw std::logic_error("callback");
      });
    } catch (const std::logic_error& e) {
      caught = std::string_view(e.what()) == "callback";
    }
    require(caught, "original window error");
    handle.update_in(app, [](int& n, Window&, App&) {
      ++n;
    });
    handle.read_with(app, [](int n, const Window&) {
      require(n == 8, "borrow released");
    });
  });
}
void checked_text_and_caches() {
  struct Engine final : TextSystem {
    NoopTextSystem base;
    bool fail = true;
    std::function<void()> nested;
    std::unique_ptr<TextLayout> shape(const std::string& text, float width, bool wrap, float size, bool rtl) override {
      if (fail)
        return {};
      if (auto callback = std::exchange(nested, {}))
        callback();
      return base.shape(text, width, wrap, size, rtl);
    }
  } engine;
  LayoutCache cached(engine, 2), bypass(engine, 0);
  TextFrames frames(engine);
  StyledText styled;
  styled.text = "hello";
  auto rejects = [](auto fn) {
    try {
      fn();
    } catch (const std::logic_error&) {
      return true;
    }
    return false;
  };
  require(rejects([&] {
            engine.layout_width("x");
          }) &&
              rejects([&] {
                styled.layout(engine, 80);
              }) &&
              rejects([&] {
                truncate_text(engine, "hello", 80, TruncateFrom::end);
              }) &&
              rejects([&] {
                clamp_text(engine, "hello", 80, 1);
              }),
          "reject missing layouts before measurement");
  require(rejects([&] {
            cached.shape("hello", 80);
          }) &&
              rejects([&] {
                bypass.shape("hello", 80);
              }) &&
              rejects([&] {
                frames.get("hello", 80);
              }) &&
              !frames.measurements && !cached.size(),
          "null layouts never enter the caches");
  engine.fail = false;
  LayoutCache::Value inner;
  engine.nested = [&] {
    inner = cached.shape("hello", 80);
  };
  require(rejects([&] {
            cached.shape("hello", 80);
          }) &&
              inner && cached.size() == 1 && cached.shape("hello", 80) == inner,
          "nested layout publication survives");
  engine.nested = [&] {
    frames.get("hello", 80);
  };
  require(rejects([&] {
            frames.get("hello", 80);
          }) &&
              frames.get("hello", 80).layout && frames.measurements == 1,
          "one valid text frame after a failed outer load");
  RasterCache<int, int> raster(2);
  raster.get(1, [] {
    return 11;
  });
  require(rejects([&] {
            raster.get(2, [&] {
              raster.get(2, [] {
                return 22;
              });
              return 33;
            });
          }) &&
              raster.size() == 2 &&
              raster.get(1,
                         [] {
                           return 0;
                         }) == 11 &&
              raster.get(2,
                         [] {
                           return 0;
                         }) == 22,
          "nested raster load cannot evict an unrelated key");
}

void failed_control_edits() {
  App app;
  Entity<int> value(app, 1);
  app.set_global(1);
  int entitySeen = 0, globalSeen = 0;
  auto observer = value.observe(app, [&] {
    value.read(app, [&](int n) {
      entitySeen += n;
    });
  });
  auto watcher = app.observe_global<int>([&] {
    globalSeen += app.global<int>();
  });
  auto edit = [](int& n) {
    n += 2;
    if (n == 3)
      throw std::runtime_error("edit");
    return n;
  };
  int caught = 0;
  try {
    value.update(app, edit);
  } catch (const std::runtime_error&) {
    ++caught;
  }
  try {
    app.update_global<int>(edit);
  } catch (const std::runtime_error&) {
    ++caught;
  }
  require(caught == 2 && !entitySeen && !globalSeen, "failed edits propagate before notification");
  app.pump();
  require(entitySeen == 3 && globalSeen == 3 && app.idle(), "partial control edits reach observers once");
  value.update(app, edit);
  require(app.update_global<int>(edit) == 5, "edit after failure");
  app.pump();
  require(entitySeen == 8 && globalSeen == 8 && app.idle(), "successful edits still reach observers");
}

void ime_active_end() {
  struct LayoutProbe final : TextLayout {
    std::vector<size_t> indices{0, 1, 3, 4};
    Rect bounds() const override { return {0, 0, 40, 10}; }
    float baseline() const override { return 8; }
    const std::vector<size_t>& stops() const override { return indices; }
    Rect caret(size_t offset) const override { return {float(offset) * 10, 0, 1, 10}; }
    size_t hit(float, float) const override { return 0; }
    std::vector<Rect> selection(size_t, size_t) const override { return {}; }
  };
  struct System final : TextSystem {
    std::unique_ptr<TextLayout> shape(const std::string&, float, bool, float, bool) override {
      return std::make_unique<LayoutProbe>();
    }
  } system;
  App app;
  Entity<TextClient> model(app, TextClient(system, 100, "a\xc3\xa9z"));
  EntityInputHandler<TextClient> handler(model, [](TextClient& c) -> TextClient& {
    return c;
  });
  model.update(app, [](TextClient& c) {
    c.select({3, 3});
    c.move_caret(false, true);
    require(c.caret().x == 10, "backwards caret uses active end");
  });
  auto bounds = handler.ime_candidate_bounds(app);
  require(bounds && bounds->x == 10 && handler.selected_text_range(app) == TextRange{1, 2},
          "IME follows the active caret and preserves sorted UTF-16 selection");
  model.update(app, [](TextClient& c) {
    c.select({1, 3});
  });
  bounds = handler.ime_candidate_bounds(app);
  require(bounds && bounds->x == 30, "forward IME placement after explicit selection");
}

void text_edits() {
  struct Engine final : TextSystem {
    NoopTextSystem base;
    float lastWidth = 0;
    std::unique_ptr<TextLayout> shape(const std::string& text, float width, bool wrap, float size, bool rtl) override {
      lastWidth = width;
      if (width == 99)
        return {};
      return base.shape(text, width, wrap, size, rtl);
    }
  } engine;
  TextClient client(engine, 100, "a\xc3\xa9z");
  client.select({1, 1});
  client.move_caret(true, true);
  require(client.selection() == TextRange{1, 3}, "extend across a multibyte character");
  client.move_caret(false, true);
  require(client.selection() == TextRange{1, 1}, "reverse to selection anchor");
  client.move_caret(false, true);
  require(client.selected_text() == "a" && client.selection_reversed(), "extend past the anchor");
  const auto* before = &client.shaped();
  bool rejected = false;
  try {
    client.resize(99);
  } catch (const std::logic_error&) {
    rejected = true;
  }
  require(rejected && &client.shaped() == before && client.selected_text() == "a", "failed resize preserves layout");
  client.commit("X");
  require(engine.lastWidth == 100 && client.text() == "X\xc3\xa9z", "failed resize preserves width");
  require(client.undo(), "restore backwards selection");
  client.mark("Y");
  client.cancel();
  client.move_caret(true, true);
  require(client.selection() == TextRange{1, 1}, "undo and cancelled composition preserve active end");
  client.resize(120);
  client.select_with_anchor(3, 1);
  require(client.selection() == TextRange{1, 3} && client.selection_head() == 1 && client.selection_anchor() == 3,
          "control-supplied selection retains both endpoints");
  bool invalid = false;
  try {
    client.select_with_anchor(2, 3);
  } catch (const std::out_of_range&) {
    invalid = true;
  }
  require(invalid && client.selection_head() == 1 && client.selection_anchor() == 3,
          "invalid UTF-8 endpoint does not change direction");
  client.select({1, 3});
  client.move_caret(false, true);
  require(client.selection() == TextRange{1, 1} && engine.lastWidth == 120, "explicit selection resets direction");
}

void global_removal() {
  App app;
  app.set_global(3);
  app.set_global(true);
  int numbers = 0, flags = 0, unwanted = 0;
  auto number = app.observe_global<int>([&] {
    require(!app.has_global<int>() && !app.has_global<bool>(), "clear completes before delivery");
    ++numbers;
  });
  auto flag = app.observe_global<bool>([&] {
    ++flags;
  });
  auto absent = app.observe_global<float>([&] {
    ++unwanted;
  });
  auto cancelled = app.observe_global<int>([&] {
    ++unwanted;
  });
  app.clear_globals();
  app.clear_globals();
  cancelled.reset();
  require(!numbers && !flags, "defer clear notifications");
  app.pump();
  require(numbers == 1 && flags == 1 && !unwanted, "notify only live observers of removed globals once");
}

void nested_image_load() {
  ImageCache cache(8);
  auto make = [] {
    return std::make_shared<Image>(1, 1, std::vector<unsigned char>{0, 0, 0, 255});
  };
  Bitmap inner;
  bool rejected = false;
  try {
    cache.use_asset("icon", [&] {
      inner = cache.use_asset("icon", make);
      return make();
    });
  } catch (const std::logic_error&) {
    rejected = true;
  }
  require(rejected && inner && cache.get_asset("icon") == inner && cache.len() == 1 && cache.texture_bytes() == 4,
          "recursive load preserves the first published image and byte count");
  cache.clear();
  cache.use_asset("outer", [&] {
    cache.use_asset("inner", make);
    return make();
  });
  require(cache.len() == 2 && cache.texture_bytes() == 8, "nested distinct keys");
  cache.use_asset("third", make);
  require(!cache.contains("inner") && cache.contains("outer") && cache.contains("third"), "nested load eviction order");
}

void exception_unwinding() {
#if defined(_WIN32) && defined(__clang__)
#if __has_feature(address_sanitizer)
  char local[32]{};
  require(!__asan_address_is_poisoned(local) && __asan_address_is_poisoned(local + sizeof(local)),
          "ASan stack redzone");
#endif
#endif
  bool caught = false;
  try {
    try {
      throw std::logic_error("original");
    } catch (const std::logic_error&) {
      require(std::string_view(gpui::detail::caught<std::logic_error>().what()) == "original", "typed exception");
      throw;
    }
  } catch (const std::logic_error&) {
    caught = std::string_view(gpui::detail::caught<std::logic_error>().what()) == "original";
  }
  require(caught, "exception survived rethrow");
}
void control_review() {
  KeyDispatch keys;
  keys.context = "edit";
  keys.bindings.bind("edit", {{'J'}, {'K'}}, 7);
  keys.bindings.bind("edit", {{'Q', false, false, false, true}}, 8);
  std::string text;
  std::vector<Id> invoked;
  keys.insert = [&](std::string value) {
    text += value;
  };
  keys.invoke = [&](Id action) {
    invoked.push_back(action);
  };
  Event e{Kind::key_down};
  e.code = 'J';
  e.text = "j";
  require(keys.send(e, 0ms) && keys.send(e, 1ms) && text == "j", "overlapping prefix replays once");
  e.code = 'K';
  e.text = "k";
  require(keys.send(e, 2ms) && text == "j" && invoked == std::vector<Id>{7}, "second chord still matches");
  e.code = 'Q';
  e.text.clear();
  require(!keys.send(e, 3ms), "plain Q does not match Win+Q");
  e.win = true;
  require(keys.send(e, 4ms) && invoked == std::vector<Id>{7, 8}, "platform key dispatch");
  require(matches_context("(a > b) && c", "a > b c") && !matches_context("(a > b) && c", "b c") &&
              !matches_context("(a > b) && c", "") && matches_context("a || (b > c)", "b > c"),
          "nested shortcut context");
  VirtualList list;
  auto height = [](Id) {
    return 10.f;
  };
  list.replace({1, 2, 3, 4, 5}, height);
  list.scroll = 21.5f;
  list.replace({1, 2, 4, 5}, height);
  require(list.scroll == 21.5f && list.anchor()->first == 4, "successor at same fractional position");
  list.scroll = 32.f;
  list.replace({2, 1, 4}, height);
  require(list.scroll == 22.f && list.anchor()->first == 4, "deleted final row");
  Layout parent;
  parent.display = Display::column;
  parent.fixedHeight = 400.f;
  auto& column = parent.children.emplace_back();
  column.display = Display::column;
  column.style.grow = 1;
  auto& leaf = column.children.emplace_back();
  leaf.style.height = 20;
  leaf.style.grow = 1;
  parent.compute(200);
  require(column.bounds.h == 400 && leaf.bounds.h == 400 && !column.fixedHeight, "nested column growth");
  parent.fixedHeight = 80.f;
  parent.compute(200);
  require(leaf.bounds.h == 80, "nested column shrinks again");
  Layout grid;
  grid.display = Display::grid;
  grid.tracks = {{80, 0}, {30, 1}, {15, 0}};
  grid.gap = 5;
  require(grid.intrinsic(AvailableSpace::Kind::minContent) == 135, "empty fixed tracks and gaps");
  auto& cell = grid.children.emplace_back();
  cell.gridColumn = 1;
  cell.style.width = 60;
  require(grid.intrinsic(AvailableSpace::Kind::maxContent) == 165, "mixed intrinsic tracks");
  ElementTree tree{Element{1, {}, "", Role::label}};
  auto* branch = &tree;
  for (Id i = 2; i <= 701; ++i) {
    branch->children.push_back(ElementTree{Element{i, {}, "", Role::label}});
    branch = &branch->children.back();
  }
  Scene painted;
  tree.paint(painted, 702);
  require(painted.nodes.size() == 701 && painted.nodes.back().parent == 702, "deep label paint preserves parent");
  // A query forces the general path. Compare the batched solver against
  // that path with wrapping, mixed heights, percentages and flex limits.
  for (bool wrap : {false, true}) {
    Layout row;
    row.display = Display::row;
    row.padding = 3;
    row.wrap = wrap;
    for (int i = 0; i < 70; ++i) {
      auto& item = row.children.emplace_back();
      item.style = {i % 2 ? .2f : 19.f, float(10 + i % 5), float(i % 3), 1, 8, i % 2 != 0, 45};
      item.padding = float(i % 3);
      if (i % 4 == 0)
        item.fixedHeight = 14.f;
    }
    auto reference = row;
    reference.query = [](float) {
      return Arrangement{Display::row, {}};
    };
    for (float width : {56.f, 286.f, 2600.f}) {
      row.compute(width);
      reference.compute(width);
      require(row.bounds == reference.bounds && row.ascent == reference.ascent, "batch row dimensions");
      for (size_t i = 0; i < row.children.size(); ++i)
        require(row.children[i].bounds == reference.children[i].bounds &&
                    row.children[i].ascent == reference.children[i].ascent,
                "batch child geometry");
    }
  }
  Layout deep;
  auto* node = &deep;
  deep.element.emplace(Element{91, {}, "parent", Role::button});
  deep.foreground = 0x55aaff;
  std::vector<int> callbacks;
  constexpr int levels = 700;
  for (int i = 0; i < levels; ++i) {
    node->display = i % 3 == 1 ? Display::grid : Display::column;
    node->padding = .125f;
    if (i == 20 || i == 600) {
      node->childrenPrepainted = [&, i](std::span<const Rect> bounds) {
        require(bounds.size() == 1 && bounds.front().x == (i + 1) * .125f, "deep child world coordinate");
        callbacks.push_back(i);
      };
    }
    if (i == 400)
      node->prepaintOrder = [](size_t) {
        return std::vector<size_t>{0};
      };
    node = &node->children.emplace_back();
  }
  node->element.emplace(Element{92, {}, "leaf", Role::label});
  node->style.width = 25;
  node->style.height = 11;
  require(deep.intrinsic(AvailableSpace::Kind::minContent) == 200 &&
              deep.intrinsic(AvailableSpace::Kind::maxContent) == 200,
          "deep grid and column intrinsic reduction");
  bool failed = false;
  node->measure = [](float) -> Metrics {
    throw std::logic_error("measurement");
  };
  try {
    deep.compute(200);
  } catch (const std::logic_error&) {
    failed = true;
  }
  require(failed, "deep measurement exception");
  node->measure = [](float width) {
    return Metrics{width - 14, 8};
  };
  auto drawn = deep.compose(200, 200);
  require(drawn.nodes.size() == 2 && drawn.nodes.back().parent == 91 && drawn.nodes.back().foreground == 0x55aaffu &&
              drawn.nodes.back().bounds == Rect{87.5f, 87.5f, 25, 11} && deep.bounds.h == 186 &&
              callbacks == std::vector<int>{600, 20},
          "deep layout, inheritance and postorder");
  callbacks.clear();
  auto moved = std::move(deep).compose_bounds(200, 200);
  require(moved.nodes.size() == 2 && moved.nodes.back().text == "leaf" && callbacks == std::vector<int>{600, 20},
          "deep moved scene");
  Layout layers;
  auto* target = &layers;
  for (int i = 0; i < 180; ++i) {
    target->display = i % 2 ? Display::row : Display::block;
    target = &target->children.emplace_back();
    target->absolute = Rect{1, 2, 80, 50};
  }
  target->element.emplace(Element{93, {}, "absolute", Role::label});
  auto absolute = layers.compose(500, 600);
  require(absolute.nodes.at(0).bounds == Rect{180, 360, 80, 50}, "deep positioned descendants");
  auto image = Image(3840, 2160, std::vector<unsigned char>(3840 * 2160 * 4));
  require(image.bgra.size() == 33177600, "4K BGRA ingestion");
}
void fractional_anchor() {
  VirtualList list;
  auto height = [](Id) {
    return 10.f;
  };
  list.replace({1, 2, 3, 4}, height);
  require(list.restore(2, 9.75f, 10), "restore fractional position");
  list.remeasure(1, 10, 10);
  require(list.scroll == 19.75f, "unchanged height preserves fractional position");
  list.replace({2, 1, 3, 4}, height);
  require(list.scroll == 9.75f, "fractional anchor follows reordered key");
  list.remeasure(0, .5f, 10);
  require(list.scroll == std::nextafter(.5f, 0.f) && list.anchor()->first == 2, "clamp within subpixel row");
  list.remeasure(0, 0, 10);
  require(list.scroll == 0 && list.anchor()->first == 1, "skip collapsed anchor");
}

void lists() {
  {
    ListViewport view;
    view.uniform(4, 10, 40);
    const Rect viewport{0, 0, 50, 40};
    std::array<float, 4> sizes{100, 80, 100, 60};
    auto measure = [&](Id key, float) {
      return Rect{0, 0, sizes.at(key - 1), 10};
    };
    view.measure_all(viewport, measure);
    view.overflowX = true;
    require(view.max_offset().x == 50, "overflow enabled after measurement");
    view.remeasure_items(0, 1);
    require(view.max_offset().x == 50, "another row shares maximum width");
    sizes[0] = 70;
    view.splice(2, 1, {}, 10);
    require(view.max_offset().x == 30, "removed widest row");
    auto items = view.arrange(viewport, measure);
    require(items.size() == 3 && items.front().bounds.w == 80, "new maximum after remeasurement");
    sizes[1] = 140;
    view.arrange({0, 0, 60, 40}, measure);
    require(view.max_offset().x == 80, "width change invalidates all rows");
    view.invalidate();
    require(view.max_offset().x == 0, "width reset");
  }
  RowOffsets edges;
  edges.append(4);
  edges.append(8);
  edges.resize_row(0, 6);
  for (auto row : {size_t(2), size_t(99), std::numeric_limits<size_t>::max()}) {
    bool rejected = false;
    try {
      edges.resize_row(row, 1);
    } catch (const std::out_of_range&) {
      rejected = true;
    }
    require(rejected && edges.back() == 14, "bad index preserves row shift");
  }
  for (float h : {-1.f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
    bool rejected = false;
    try {
      edges.resize_row(1, h);
    } catch (const std::invalid_argument&) {
      rejected = true;
    }
    require(rejected && edges[1] == 6 && edges.back() == 14, "bad height");
  }
  edges.resize_row(1, 0);
  require(edges.back() == 6, "valid zero height after rejection");
  RowOffsets blocks;
  for (unsigned i = 0; i < 2047; ++i)
    blocks.append(1);
  blocks.resize_row(0, 5);
  blocks.resize_row(2046, 3);
  blocks.append(4);
  blocks.resize_row(255, 0);
  blocks.resize_row(1792, 8);
  require(blocks[256] == 259 && blocks[1793] == 1803 && blocks.back() == 2063, "row blocks and append");
  require(blocks.before(259) == 255 && blocks.through(259) == 257, "collapsed boundary");
  // Compare the shared shift with plain prefix sums for arbitrary updates.
  VirtualList list;
  std::vector<Id> keys(4097);
  for (size_t i = 0; i < keys.size(); ++i)
    keys[i] = Id(i + 1);
  std::vector<float> heights(keys.size(), 8);
  list.replace(keys, [](Id) {
    return 8.f;
  });
  unsigned seed = 1;
  auto next = [&](unsigned limit) {
    seed = seed * 1664525u + 1013904223u;
    return (seed >> 8) % limit;
  };
  for (int step = 0; step < 4000; ++step) {
    auto row = step % 5 ? size_t(step) % keys.size() : next(4097);
    auto height = float(next(40)) * .5f;
    heights[row] = height;
    list.remeasure(row, height, 100);
    float y = 0;
    if (step % 97 == 0) {
      for (size_t i = 0; i < heights.size(); ++i) {
        require(list.rows.offsets[i] == y, "row offset");
        y += heights[i];
      }
      require(list.rows.offsets.back() == y, "content height");
      auto probe = float(next(unsigned(y) + 1));
      auto first = list.rows.first(probe);
      require(list.rows.offsets[first] <= probe &&
                  (first + 1 >= list.rows.offsets.size() || list.rows.offsets[first + 1] > probe),
              "row at an offset");
    }
  }
  // Quadratic measurement takes minutes at this size.
  constexpr size_t count = 400000;
  ListViewport large;
  large.uniform(count, 20, 600);
  auto begin = Clock::now();
  large.measure_all({0, 0, 300, 600}, [](Id id, float width) {
    return Rect{0, 0, width, 10.f + float(id % 3)};
  });
  require(large.list.rows.offsets.back() > 4.3e6f, "measured heights");
  for (int i = 0; i < 2000; ++i) {
    large.invalidate();
    large.scroll_to(float(i) * 2000, 600);
    large.arrange({0, 0, 300, 600}, [](Id id, float width) {
      return Rect{0, 0, width, 11.f + float(id % 3)};
    });
  }
  require(Clock::now() - begin < 20s, "list measurement scales");
}
void keys() {
  for (unsigned count : {8u, 9u, 33u}) {
    Keymap crowded;
    for (unsigned i = 0; i < count; ++i)
      crowded.bind("Pane", {{'K'}}, i + 1);
    require(crowded.press("Pane", {'K'}, {}) == count, "newest shortcut wins");
    crowded.bind("Pane", {{'K'}}, 0);
    require(crowded.press("Pane", {'K'}, {}) == 0, "disabled crowded shortcut");
  }
  Keymap edited;
  edited.bind("one", {{'X'}}, 42);
  auto initial = edited.version();
  auto& retained = edited.bindings.front();
  require(edited.version() == initial, "reading leaves revision unchanged");
  retained.context = "two";
  require(edited.press("two", {'X'}, {}) == 42, "changed via reference");
  retained.context = "three";
  require(!edited.press("two", {'X'}, {}) && edited.press("three", {'X'}, {}) == 42,
          "retained reference invalidates cache");
  edited.bindings.erase(edited.bindings.begin());
  require(!edited.press("three", {'X'}, {}), "erased final binding");
  Keymap map;
  Stroke a{'A'}, b{'B'};
  map.bind("Workspace > !Pane", {a}, 2);
  map.bind("Editor && mode == full", {a}, 1);
  map.bind("", {a}, 3);
  map.bind("Editor", {b, a}, 4);
  require(map.press("Workspace > Editor mode=full", a, {}) == 1, "latest of the deepest");
  require(map.press("Workspace > Editor", a, {}) == 2, "negated ancestor");
  require(map.press("Pane", a, {}) == 3, "global");
  // The public list may change without going through bind().
  map.bindings[1].context = "Pane";
  require(map.press("Pane", a, {}) == 1, "edited context");
  Keymap copy = map;
  copy.bindings.erase(copy.bindings.begin() + 1);
  require(copy.press("Pane", a, {}) == 3 && map.press("Pane", a, {}) == 1, "copied keymap");
  // An empty action hides matching bindings, by first stroke only.
  map.bind("Editor", {a}, 0);
  require(map.press("Editor", a, {}) == 0, "blocked stroke");
  require(map.press("Editor", b, {}) == 0 && map.pending() && map.press("Editor", a, {}) == 4,
          "sequence with an unrelated rule");
  require(map.available("Editor", {}, 4).size() == 1, "action filter");
  // A press looks only at bindings with its first stroke, and must notice every
  // way that stroke can change.
  Keymap many;
  for (unsigned i = 0; i < 200; ++i)
    many.bind("", {{'A' + i % 20, i % 2 == 0}}, i + 1);
  require(many.press("", {'C', true}, {}) == 183 && !many.press("", {'C'}, {}), "latest binding of a stroke");
  many.bindings[182].first = {'Z'};
  require(many.press("", {'C', true}, {}) == 163 && many.press("", {'Z'}, {}) == 183, "moved to another stroke");
  many.bindings[2].priority = 1;
  require(many.press("", {'C', true}, {}) == 3, "priority before order");
  many.bind("", {{'Z'}}, 500);
  require(many.press("", {'Z'}, {}) == 500, "bound after a press");
  many.bindings.clear();
  require(!many.press("", {'Z'}, {}), "cleared bindings");
  for (auto text : {"a &&", "(a", "a >", "> a", "a b", "a > > b", "!", "a =="}) {
    bool rejected = false;
    try {
      (void)matches_context(text, "a");
    } catch (const std::invalid_argument&) {
      rejected = true;
    }
    require(rejected, std::string("malformed context ") + text);
  }
  bool rejected = false;
  try {
    map.bind("(a > b", {a}, 9);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  require(rejected, "a malformed ancestor is rejected when bound");
  std::string nested = std::string(63, '(') + "a" + std::string(63, ')');
  require(matches_context(nested, "a") && !matches_context(nested, "b"), "deepest group");
  std::string right = "a";
  for (int i = 0; i < 63; ++i)
    right = "z || a && (" + right + ")";
  require(matches_context(right, "a") && !matches_context(right, "b"), "deepest pending operands");
  require(!matches_context("* != x", "a") && matches_context("*", ""), "wildcard");
}
template <class T>
concept BorrowsTemporaryName = requires(T value) { std::move(value).file_name(); };
static_assert(!BorrowsTemporaryName<ElementSource>);
static_assert(std::is_same_v<decltype(std::declval<const Element&>().source_location()), const ElementSource&>);
static_assert(std::is_same_v<decltype(std::declval<Element&&>().source_location()), ElementSource>);
void holders() {
  static_assert(sizeof(Callback<void()>) == sizeof(void*) && sizeof(RareString) == sizeof(void*) &&
                sizeof(Boxed<AccessibleRange>) == sizeof(void*));
  static_assert(std::is_nothrow_move_constructible_v<Element> && std::is_nothrow_move_assignable_v<Element> &&
                std::is_nothrow_move_constructible_v<Layout>);
  // An empty function stays empty, and calling it is an error.
  Callback<int()> none = std::function<int()>{};
  require(!none && !Callback<int()>(nullptr), "empty callback");
  bool rejected = false;
  try {
    none();
  } catch (const std::bad_function_call&) {
    rejected = true;
  }
  require(rejected, "calling an empty callback");
  // Copies are independent, like copies of std::function.
  Callback<int()> counter = [n = 0]() mutable {
    return ++n;
  };
  counter();
  auto copy = counter;
  require(counter() == 2 && counter() == 3 && copy() == 2, "callback state");
  auto moved = std::move(copy);
  require(moved() == 3 && !copy, "moved callback");
  moved = nullptr;
  require(!moved, "cleared callback");
  Callback<size_t(std::unique_ptr<int>, const std::string&)> forwards = [](std::unique_ptr<int> p,
                                                                           const std::string& t) {
    return *p + t.size();
  };
  require(forwards(std::make_unique<int>(2), "abc") == 5, "arguments");
  RareString text = "label", other = text;
  other = std::string("changed");
  const std::string& view = text;
  require(text == "label" && view == "label" && other == "changed" && text != other && text.size() == 5, "text");
  text = "";
  require(text.empty() && text == RareString() && text.str().empty(), "empty text");
  Boxed<AccessibleRange> range = AccessibleRange{1, 0, 5};
  auto second = range;
  second->value = 4;
  require(range->value == 1 && (*second).value == 4, "boxed copy");
  range.reset();
  require(!range && second.has_value(), "boxed reset");
  range.emplace(3., 0., 5.);
  require(range.value().value == 3, "emplaced range");
  range = std::nullopt;
  require(range == std::nullopt && range.value_or(AccessibleRange{2, 0, 5}).value == 2, "optional fallback");
  bool missing = false;
  try {
    (void)range.value();
  } catch (const std::bad_optional_access&) {
    missing = true;
  }
  require(missing, "checked optional access");
  text.append("more") += " text";
  text[0] = 'M';
  require(text == "More text" && text.find("text") == 5 && text.substr(0, 4) == "More", "mutable compact string");
  require(moved == nullptr && counter.target_type() != typeid(void), "callback inspection");
  Element original{1, {}, "a"};
  original.aria_label("name").aria_numeric_value(3);
  original.clickHandler = [](const Event&) {};
  auto duplicate = original;
  duplicate.aria_label("other").aria_numeric_value(4);
  require(original.accessibleName == "name" && original.range->value == 3 && duplicate.clickHandler &&
              duplicate.range->value == 4,
          "copied element");
  const auto line = std::source_location::current().line() + 1;
  Element located{2, {}, "b"};
  const auto* borrowed = located.source_location().file_name();
  require(borrowed == located.source.name.data() && std::string_view(borrowed) == "regressions.cpp",
          "borrowed name belongs to element");
  const auto owned = Element{4, {}, "saved"}.source_location();
  require(std::string_view(owned.file_name()) == "regressions.cpp", "source survives temporary element");
  require(located.source.file_name() == std::string("regressions.cpp") && located.source.line() == line,
          "element source");
  // Only the file name may reach the program, never the folder it was built in.
#line 1 "C:/private/build/a_source_file_with_a_name_longer_than_the_space_kept_for_it.cpp"
  Element distant{3, {}, "c"};
#line 600 "regressions.cpp"
  const std::string kept = distant.source.file_name();
  require(kept.size() == ElementSource::capacity - 1 &&
              std::string("a_source_file_with_a_name_longer_than_the_space_"
                          "kept_for_it.cpp")
                  .ends_with(kept) &&
              distant.source.line() == 1,
          "long element source");
  // 42 bytes follow the multibyte character. The raw 43-byte suffix
  // would begin with its last continuation byte.
#line 1 "C:\\private\\build\\雪12345678901234567890123456789012345678.cpp"
  Element utf8{5, {}, "utf8"};
#line 612 "regressions.cpp"
  require(std::string_view(utf8.source_location().file_name()) == "12345678901234567890123456789012345678.cpp",
          "truncate at UTF-8 boundary");
}
void scenes() {
  int clicks = 0;
  auto build = [&] {
    Layout root;
    root.display = Display::column;
    root.element = Element{1, {}, "a root label longer than a short string"};
    for (Id row = 0; row < 40; ++row) {
      Layout line;
      line.display = Display::row;
      line.gap = 2;
      line.clipChildren = row % 3 == 0;
      line.element = Element{10 + row * 10, {}, "row"};
      line.element->opacity = .5f;
      line.element->foreground = uint32_t(row);
      for (Id cell = 1; cell < 5; ++cell) {
        Layout leaf;
        leaf.style.width = leaf.style.height = 20;
        leaf.element = Element{10 + row * 10 + cell, {}, "cell " + std::to_string(row)};
        leaf.element->clickHandler = [&](const Event&) {
          ++clicks;
        };
        leaf.element->visible = cell != 3;
        leaf.hidden = cell == 4 && row % 2;
        line.children.push_back(std::move(leaf));
      }
      if (row % 5 == 0)
        line.prepaintOrder = [](size_t count) {
          std::vector<size_t> order(count);
          for (size_t i = 0; i < count; ++i)
            order[i] = count - 1 - i;
          return order;
        };
      root.children.push_back(std::move(line));
    }
    return root;
  };
  auto same = [](const Scene& a, const Scene& b) {
    return std::ranges::equal(a.nodes, b.nodes, [](const Element& x, const Element& y) {
      return x.id == y.id && x.text == y.text && x.bounds == y.bounds && x.clip == y.clip && x.parent == y.parent &&
             x.opacity == y.opacity && x.foreground == y.foreground && bool(x.clickHandler) == bool(y.clickHandler);
    });
  };
  auto tree = build();
  auto first = tree.compose(300, 400);
  require(first.nodes.size() == 1 + 40 * 4 - 20 && first.nodes[1].parent == 1 && first.nodes[2].opacity == .5f,
          "scene contents");
  require(same(first, tree.compose(300, 400)), "a layout composes repeatedly");
  require(same(first, build().compose(300, 400)), "a temporary layout");
  auto moved = std::move(tree).compose(300, 400);
  require(same(first, moved), "a moved layout");
  moved.nodes[2].clickHandler({});
  require(clicks == 1, "a moved handler");
}
void frames() {
  struct Shown final : View {
    Scene scene;
    Scene render(float, float, Id) override { return scene; }
    void event(const Event&, Id) override {}
  } view;
  Frame frame;
  const Surface surface{200, 200, 1, {}, {}};
  auto node = [](Id id, Id parent, Role role = Role::button) {
    Element e{id, {0, 0, 10, 10}, "", role};
    e.parent = parent;
    e.color = 1;
    return e;
  };
  auto error = [&](std::vector<Element> nodes) -> std::string {
    view.scene = {};
    for (auto& n : nodes)
      view.scene.add(std::move(n));
    try {
      frame.draw(view, surface);
    } catch (const std::logic_error&) {
      const auto& e = gpui::detail::caught<std::logic_error>();
      return e.what();
    }
    return {};
  };
  const std::string key = "invalid or duplicate interactive key", path = "invalid element parent path";
  require(error({node(9, 0), node(3, 9), node(5, 3)}).empty(), "unordered ids");
  require(error({node(9, 0), node(9, 0, Role::label), node(0, 9, Role::label)}).empty(), "labels share ids");
  require(error({node(9, 0), node(3, 0), node(9, 0)}) == key, "duplicate id");
  require(error({node(0, 0)}) == key, "missing id");
  require(error({node(1, 2), node(2, 3), node(3, 1)}) == path, "parent cycle");
  require(error({node(1, 1)}) == path, "own parent");
  require(error({node(1, 0), node(2, 7)}) == path, "unknown parent");
  require(error({node(1, 0), node(7, 0, Role::label), node(2, 7)}) == path, "label as a parent");
  require(error({node(1, 0), node(4, 8, Role::label)}) == path, "unknown parent of a label");
  // Hovering reaches ancestors only where their style asks for descendants.
  std::vector<Element> nested{node(1, 0), node(2, 1), node(3, 2), node(4, 0)};
  for (auto& n : nested)
    n.hoverColor = 2;
  nested[0].hoverMode = nested[3].hoverMode = HoverMode::descendants;
  nested[3].bounds.x = 50;
  require(error(nested).empty(), "hover tree");
  Event move{Kind::move};
  move.x = move.y = 5;
  frame.window.dispatch(move);
  require(error(nested).empty(), "hovered tree");
  std::vector<uint32_t> colors;
  for (auto& n : frame.window.scene.nodes)
    colors.push_back(n.color);
  require(colors == std::vector<uint32_t>{2, 1, 2, 1}, "hovered ancestors");
  // A frame of many deep chains is checked in one pass over its elements.
  std::vector<Element> large;
  for (Id id = 1; id <= 20000; ++id)
    large.push_back(node(id, id - 1));
  auto begin = Clock::now();
  require(error(std::move(large)).empty(), "deep frame");
  require(Clock::now() - begin < patience, "deep frame takes too long");
}
void notifications() {
  App app;
  std::string log;
  std::optional<Entity<int>> model(std::in_place, app, 0);
  auto note = [&](char c) {
    return [&log, c] {
      log += c;
    };
  };
  model->notify(app);
  require(app.idle(), "no work without observers");
  auto first = model->observe(app, note('1'));
  auto remaining = model->observe(app, note('2'));
  first.reset();
  model->notify(app);
  require(app.pump({}, 1) && log == "2" && app.idle(), "one surviving observer");
  log.clear();
  remaining.reset();
  model->notify(app);
  require(app.idle(), "no work with expired observers");
  std::vector<std::shared_ptr<Job>> subs;
  for (char c : {'a', 'b', 'c', 'd'})
    subs.push_back(model->observe(app, note(c)));
  auto drain = [&] {
    while (app.pump({}, 1)) {}
    return std::exchange(log, {});
  };
  // Jobs keep their place around a notification, and each observer is a step.
  app.defer(note('1'));
  model->notify(app);
  app.defer(note('2'));
  model->notify(app);
  require(app.pump({}, 3) && log == "1ab", "one observer for each step");
  app.defer(note('0'), Tick(-1));
  require(drain() == "1ab0cd2abcd", "notification order");
  // An observer removed after the notification was posted does not run.
  model->notify(app);
  subs.erase(subs.begin() + 1);
  require(app.pump({}, 1), "first observer");
  subs.pop_back();
  require(drain() == "ac", "removed observers");
  // A throwing observer leaves the rest in the queue.
  subs.insert(subs.begin() + 1, model->observe(app, [] {
    throw std::runtime_error("observer");
  }));
  subs.push_back(model->observe(app, note('e')));
  model->notify(app);
  bool thrown = false;
  try {
    app.pump();
  } catch (const std::runtime_error&) {
    thrown = true;
  }
  require(thrown && drain() == "ace", "observers after an exception");
  // A nested pump continues the same notification.
  subs.clear();
  subs.push_back(model->observe(app, [&] {
    log += '(';
    app.pump({}, 1);
    log += ')';
  }));
  subs.push_back(model->observe(app, note('x')));
  subs.push_back(model->observe(app, note('y')));
  model->notify(app);
  require(drain() == "(x)y", "nested pump");
  // Nothing runs once the entity is gone.
  model->notify(app);
  require(app.pump({}, 1), "live entity");
  log.clear();
  model->notify(app);
  model.reset();
  require(drain().empty() && app.idle(), "released entity");
}
void flex_helpers() {
  using Edit = std::function<void(Styled&)>;
  auto box = [](const Edit& edit, float content = 0) {
    Layout node;
    node.measure = [content](float) {
      return Metrics{content, content};
    };
    Styled style(node, {400, 300});
    edit(style);
    return node;
  };
  auto arrange = [](bool column, std::vector<Layout> children, std::optional<float> height = 300.f) {
    Layout root;
    root.display = column ? Display::column : Display::row;
    root.fixedHeight = height;
    root.children = std::move(children);
    root.compute(400);
    std::vector<Rect> bounds;
    for (auto& child : root.children)
      bounds.push_back(child.bounds);
    return bounds;
  };
  using Boxes = std::vector<Rect>;
  auto fill = [](Styled& s) {
    s.flex_1();
  };
  auto second = [](Styled& s) {
    s.w(px(50)).h(px(20));
  };
  // The basis is a height in a column and leaves the width alone.
  require(arrange(true,
                  {box([](Styled& s) {
                     s.h(px(40));
                   }),
                   box(fill)}) == Boxes{{0, 0, 400, 40}, {0, 40, 400, 260}},
          "flex_1 fills a column");
  require(arrange(true, {box([](Styled& s) {
                    s.w(px(100)).flex_1();
                  })}) == Boxes{{0, 0, 100, 300}},
          "flex_1 keeps the column width");
  require(arrange(true, {box([](Styled& s) {
                    s.flex_basis(px(50));
                  })}) == Boxes{{0, 0, 400, 50}},
          "column basis");
  require(arrange(true, {box([](Styled& s) {
                    s.flex_basis(relative(.5f));
                  })}) == Boxes{{0, 0, 400, 150}},
          "relative column basis");
  require(arrange(true, {box(fill, 10), box(fill, 50)}) == Boxes{{0, 0, 400, 150}, {0, 150, 400, 150}},
          "equal column shares");
  require(arrange(true, {box(fill, 10), box(fill, 250)}) == Boxes{{0, 0, 400, 50}, {0, 50, 400, 250}},
          "content is the automatic minimum");
  require(arrange(true, {box(fill, 10), box(fill, 50)}, {}) == Boxes{{0, 0, 400, 10}, {0, 10, 400, 50}},
          "automatic column height");
  auto clipped = [](Styled& s) {
    s.flex_1().overflow_hidden();
  };
  require(arrange(true, {box(second), box(clipped, 900)}) == Boxes{{0, 0, 50, 20}, {0, 20, 400, 280}},
          "clipped content does not stretch the column");
  require(arrange(true, {box([](Styled& s) {
                    s.h(px(40)).flex_1();
                  })}) == Boxes{{0, 0, 400, 300}},
          "the basis replaces a column height");
  // A row still sizes from the basis, or from the width without one.
  for (auto [name, edit] :
       {std::pair<std::string, Edit>{"flex_none", &Styled::flex_none}, {"flex_initial", &Styled::flex_initial}}) {
    auto sized = [&](Styled& s) {
      s.w(px(100)).h(px(20));
      edit(s);
    };
    auto reversed = [&](Styled& s) {
      edit(s);
      s.w(px(100)).h(px(20));
    };
    const Boxes expected{{0, 0, 100, 20}, {100, 0, 50, 20}};
    require(arrange(false, {box(sized), box(second)}) == expected, name + " after the width");
    require(arrange(false, {box(reversed), box(second)}) == expected, name + " before the width");
  }
  auto automatic = arrange(false,
                           {box([](Styled& s) {
                              s.w(px(100)).h(px(20)).flex_auto();
                            }),
                            box(second)});
  require(automatic == Boxes{{0, 0, 350, 20}, {350, 0, 50, 20}}, "flex_auto grows from the width");
  auto halves = [](Styled& s) {
    s.w(px(90)).h(px(20)).flex_1();
  };
  require(arrange(false, {box(halves), box(halves)}) == Boxes{{0, 0, 200, 20}, {200, 0, 200, 20}},
          "flex_1 ignores the width in a row");
  bool rejected = false;
  try {
    auto bad = box(second);
    bad.flexBasis = Size{-1, 0};
    arrange(false, {bad});
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  require(rejected, "negative basis");
}
void row_sharing() {
  using Widths = std::vector<float>;
  auto item = [](float width, float grow, float minimum = 0, float maximum = std::numeric_limits<float>::infinity()) {
    Style style;
    style.width = width;
    style.grow = grow;
    style.minWidth = minimum;
    style.maxWidth = maximum;
    return style;
  };
  auto share = [](float width, const std::vector<Style>& items) {
    Widths widths;
    float x = 0;
    for (auto& box : layout(width, Flow::row, items)) {
      require(box.x == x, "adjacent items");
      x += box.w;
      widths.push_back(box.w);
    }
    return widths;
  };
  require(share(300, {item(0, 1), item(0, 1, 50)}) == Widths{150, 150}, "a satisfied minimum changes nothing");
  require(share(300, {item(0, 1), item(0, 1, 250)}) == Widths{50, 250}, "a large minimum takes its share first");
  require(share(300, {item(0, 1, 20), item(0, 1, 120), item(0, 1, 90)}) == Widths{90, 120, 90}, "repeated sharing");
  require(share(300, {item(0, 1), item(0, 2, 50)}) == Widths{100, 200}, "weighted shares");
  require(share(300, {item(0, 1, 0, 40), item(0, 1, 50)}) == Widths{40, 260}, "a maximum passes its share on");
  require(share(300, {item(0, 1, 200), item(0, 1, 0, 60), item(0, 1)}) == Widths{200, 50, 50},
          "minimum and maximum together");
  require(share(300, {item(90, 0), item(0, 1), item(0, 1, 50)}) == Widths{90, 105, 105}, "a fixed neighbour");
  require(share(100, {item(0, 1, 80), item(0, 1, 60)}) == Widths{80, 60}, "minimums that overflow");
  require(share(300, {item(200, 0), item(200, 0, 180)}) == Widths{120, 180}, "shrinking stops at a minimum");
  require(share(300, {item(100, 0), item(300, 0)}) == Widths{75, 225}, "shrinking follows the width");
  // The same through elements, with a gap, margins and content minimums.
  Layout root;
  root.display = Display::row;
  root.gap = 10;
  for (float content : {0.f, 50.f, 80.f}) {
    Layout child;
    Styled(child, {320, 100}).flex_1();
    child.minContent = [content] {
      return content;
    };
    root.children.push_back(std::move(child));
  }
  root.compute(320);
  for (size_t i = 0; i < 3; ++i)
    require(root.children[i].bounds.w == 100 && root.children[i].bounds.x == 110 * float(i), "equal flex_1 children");
  root.children[2].margin.left = 30;
  root.compute(320);
  require(root.children[0].bounds.w == 90 && root.children[1].bounds.w == 90 && root.children[2].bounds.w == 90,
          "margins are not part of a share");
}
void absolute_percent() {
  Layout child;
  child.positioned = child.explicitWidth = true;
  child.style.width = .5f;
  child.style.percent = true;
  child.offsets.right = 10.f;
  Layout root;
  root.display = Display::block;
  root.children.push_back(child);
  root.compute(200);
  require(root.children[0].bounds.w == 100 && root.children[0].bounds.x == 90, "percentage of the parent");
}
void highlight_size() {
  Highlight bold{{0, 3}, true, {}, {}, {}, {}};
  auto runs = combine_highlights("one two", std::span(&bold, 1));
  require(runs.size() == 1 && runs[0].bold && runs[0].size == 0, "a highlight inherits the text size");
  ShapingRequest{"one two", 100, true, 40, false, runs}.validate();
  bold.size = 9.f;
  require(combine_highlights("one two", std::span(&bold, 1))[0].size == 9, "an explicit size");
  StyledText text;
  text.text = "one two";
  const StyledText::FontOverride family{{4, 7}, "Consolas"};
  text.with_font_family_overrides(std::span(&family, 1));
  require(text.runs.size() == 2 && !text.runs[0].size && !text.runs[1].size && text.runs[1].family == "Consolas",
          "a font override inherits the text size");
}
void plain_bitmaps() {
  auto decode = [](std::string_view text) {
    return decode_image(std::span(reinterpret_cast<const unsigned char*>(text.data()), text.size()));
  };
  auto spaced = decode("P1\n3 2\n1 0 1\n0 1 0\n");
  require(spaced->bgra[0] == 0 && spaced->bgra[4] == 255, "separated samples");
  require(decode("P1\n3 2\n101010")->bgra == spaced->bgra, "packed samples");
  require(decode("P1\n3 2\n10#note 1\n1\n0 10")->bgra == spaced->bgra, "comments between samples");
  for (auto text : {"P1\n2 1\n12", "P1\n2 1\n1", "P1\n2 1\n1-"}) {
    bool rejected = false;
    try {
      decode(text);
    } catch (const std::invalid_argument&) {
      rejected = true;
    }
    require(rejected, "damaged bitmap");
  }
}
void failed_update() {
  ApplicationHandle handle;
  std::vector<int> seen;
  std::shared_ptr<Entity<int>> model;
  std::shared_ptr<Job> first, second;
  int current = 1;
  bool fail = false;
  handle.update([&](App& app) {
    model = std::make_shared<Entity<int>>(app, 1);
    first = model->observe(app, [&] {
      seen.push_back(current);
      if (std::exchange(fail, false))
        throw std::runtime_error("observer");
    });
    second = model->observe(app, [&] {
      seen.push_back(-current);
    });
  });
  auto attempt = [&](int value, bool abort) {
    try {
      handle.update([&](App& app) {
        model->write(app, current = value);
        if (abort)
          throw std::runtime_error("update");
      });
    } catch (const std::runtime_error&) {
      return true;
    }
    return false;
  };
  auto pump = [&] {
    handle.update([](App& app) {
      app.pump();
    });
  };
  require(!attempt(2, false) && seen == std::vector{2, -2}, "ordinary update");
  require(attempt(3, true) && seen.size() == 2, "a failed update runs no observers itself");
  pump();
  require(seen == std::vector{2, -2, 3, -3}, "a failed update still notifies");
  fail = true;
  require(attempt(4, false) && seen.size() == 5, "a failed observer");
  pump();
  require(seen == std::vector{2, -2, 3, -3, 4, -4}, "a failed observer does not silence the others");
  pump();
  require(seen.size() == 6, "delivered once");
}
void nested_reads() {
  App app;
  Entity<int> outer(app, 1), inner(app, 2), leaf(app, 3), other(app, 4);
  SceneCache cache;
  int paints = 0;
  auto draw = [&](bool withInner = true) {
    auto frame = [&](Id mount, const Entity<int>& model, auto body) {
      SceneCache::Context context;
      context.model = model.id().as_u64();
      return cache.draw_view(mount, context, app, [&](Scene& scene, auto&) {
        ++paints;
        model.read(app, [](int) {});
        body(scene);
      });
    };
    frame(1, outer, [&](Scene&) {
      if (withInner)
        frame(2, inner, [&](Scene&) {
          leaf.read(app, [](int) {});
        });
    });
    frame(3, other, [](Scene&) {});
    cache.commit();
  };
  auto expected = [&](const std::string& name) {
    require(app.is_read_without_view(leaf.id()), name + ": nested read");
    for (auto id : {outer.id(), inner.id(), other.id()})
      require(!app.is_read_without_view(id), name + ": rendered");
  };
  draw();
  require(paints == 3, "first frame");
  expected("first frame");
  for (int repeat = 0; repeat < 2; ++repeat) {
    draw();
    require(paints == 3, "reused frame");
    expected("reused frame");
  }
  other.write(app, 5);
  draw();
  require(paints == 4, "sibling update");
  expected("sibling update");
  outer.write(app, 6);
  draw(false);
  require(!app.is_read_without_view(leaf.id()), "a removed view forgets its reads");
}
void refresh() {
  // Instantiates a member that Clang once rejected.
  auto member = &AsyncApp::refresh;
  require(member != nullptr, "refresh");
}
}  // namespace
int main() try {
  for (auto [name, run] : {std::pair{"shutdown", shutdown},
                           {"executors", executors},
                           {"timers", timers},
                           {"tasks", tasks},
                           {"layouts", layouts},
                           {"lists", lists},
                           {"exception unwinding", exception_unwinding},
                           {"control review", control_review},
                           {"fractional anchor", fractional_anchor},
                           {"text edits", text_edits},
                           {"IME active end", ime_active_end},
                           {"control identity", shared_control_ids},
                           {"shared contracts", shared_contracts},
                           {"checked text and caches", checked_text_and_caches},
                           {"failed control edits", failed_control_edits},
                           {"nested image load", nested_image_load},
                           {"global removal", global_removal},
                           {"keys", keys},
                           {"holders", holders},
                           {"scenes", scenes},
                           {"frames", frames},
                           {"notifications", notifications},
                           {"refresh", refresh},
                           {"flex helpers", flex_helpers},
                           {"row sharing", row_sharing},
                           {"absolute percent", absolute_percent},
                           {"highlight size", highlight_size},
                           {"plain bitmaps", plain_bitmaps},
                           {"failed update", failed_update},
                           {"nested reads", nested_reads}}) {
    auto begin = Clock::now();
    run();
    std::cout << name << " passed in "
              << std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - begin).count() << " ms\n";
  }
  return 0;
} catch (const std::exception& e) {
  std::cerr << e.what() << "\n";
  return 1;
}
