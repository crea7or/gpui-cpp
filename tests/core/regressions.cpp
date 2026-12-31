// Regressions for application shutdown, executors, timers and the caches and
// data structures behind layout, lists and key matching.
#include <gpui/application.h>
#include <gpui/elements.h>
#include <gpui/frame.h>
#include <gpui/interaction.h>
#include <gpui/layout.h>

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
    } catch (const std::logic_error& e) {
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
                           {"keys", keys},
                           {"holders", holders},
                           {"scenes", scenes},
                           {"frames", frames},
                           {"notifications", notifications},
                           {"refresh", refresh}}) {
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
