#pragma once
#include <gpui/runtime.h>

#include <atomic>
#include <random>
#include <stop_token>
namespace gpui {
struct TestScheduler {
  TestScheduler() = default;
  TestScheduler(const TestScheduler&) = delete;
  TestScheduler& operator=(const TestScheduler&) = delete;
  struct Session {
    TestScheduler* scheduler = nullptr;
    size_t id = 0;
    std::weak_ptr<int> lifetime;
    bool valid() const { return scheduler && !lifetime.expired(); }
    TestScheduler& checked() const {
      if (!valid())
        throw std::logic_error("released scheduler session");
      return *scheduler;
    }
    void post(Job job, Tick delay = {}) const { checked().post(id, std::move(job), delay); }
    bool foreground() const { return valid() && id && scheduler->running == id; }
    std::optional<Tick> remaining() const {
      if (!valid() || scheduler->blocked.contains(id))
        return {};
      for (auto& [at, entry] : scheduler->jobs)
        if (entry.session == id)
          return std::max(Tick{}, at - scheduler->now);
      return {};
    }
  };
  struct Entry {
    size_t session;
    Job job;
    bool idle = false;
  };
  Tick now{};
  size_t next = 0, running = 0;
  unsigned cpus = 1;
  std::map<size_t, bool> blocked;
  std::multimap<Tick, Entry> jobs;
  std::map<size_t, std::shared_ptr<int>> sessions{{0, std::make_shared<int>(0)}};
  size_t allocate_session_id() {
    auto id = ++next;
    sessions.emplace(id, std::make_shared<int>(0));
    return id;
  }
  Session session() {
    auto id = allocate_session_id();
    return {this, id, sessions.at(id)};
  }
  TestScheduler& clock() { return *this; }
  Tick elapsed() const { return now; }
  void set_block_on_ticks(unsigned count) { set_timeout_ticks(count); }
  void run_until_parked() { run(); }
  std::chrono::system_clock::time_point epoch{};
  std::mt19937 random{0};
  bool parking = true, blocking = true;
  unsigned limit = 10000;
  void set_timeout_ticks(unsigned n) {
    if (!n)
      throw std::invalid_argument("empty scheduler budget");
    limit = n;
  }
  void allow_parking() { parking = true; }
  void forbid_parking() { parking = false; }
  bool parking_allowed() const { return parking; }
  void allow_blocking_threads() { blocking = true; }
  void forbid_blocking_threads() { blocking = false; }
  void set_num_cpus(unsigned n) {
    if (!n)
      throw std::invalid_argument("zero processors");
    cpus = n;
  }
  unsigned num_cpus_override() const { return cpus; }
  auto& rng() { return random; }
  Session background() { return {this, 0, sessions.at(0)}; }
  Session foreground() { return session(); }
  bool is_main_thread() const { return !inJob || running != 0; }
  auto utc() const { return epoch + now; }
  void set_utc_now(std::chrono::system_clock::time_point t) { epoch = t - now; }
  bool has_pending_tasks() const { return !jobs.empty(); }
  std::map<size_t, size_t> pending_task_counts() const {
    std::map<size_t, size_t> result;
    for (const auto& item : jobs)
      ++result[item.second.session];
    return result;
  }
  bool inJob = false;
  bool tick(bool onlyBackground = false, std::optional<size_t> sessionId = {}) {
    for (bool idle : {false, true})
      for (auto it = jobs.begin(); it != jobs.end() && it->first <= now; ++it) {
        if (it->second.idle != idle)
          continue;
        auto id = it->second.session;
        if (blocked.contains(id) || (onlyBackground && id) || (sessionId && *sessionId != id))
          continue;
        auto node = jobs.extract(it);
        auto previous = std::exchange(running, id);
        bool wasRunning = std::exchange(inJob, true);
        detail::ScopeExit guard{[&] {
          running = previous;
          inJob = wasRunning;
        }};
        node.mapped().job();
        return true;
      }
    return false;
  }
  void drain(Session current) {
    if (current.scheduler != this)
      throw std::invalid_argument("foreign session");
    current.checked();
    for (unsigned i = 0; i < limit; ++i)
      if (!tick(false, current.id))
        return;
    if (current.remaining() == Tick{})
      throw std::runtime_error("session failed to settle");
  }
  void release(Session current) {
    if (current.scheduler != this)
      throw std::invalid_argument("foreign session");
    if (current.id)
      sessions.erase(current.id);
    blocked.erase(current.id);
    // Destroy captures only after unlinking the entire session. A capture's
    // destructor can release another session on the same scheduler.
    decltype(jobs) detached;
    for (auto it = jobs.begin(); it != jobs.end();) {
      if (it->second.session != current.id) {
        ++it;
        continue;
      }
      detached.insert(jobs.extract(it++));
    }
  }
  void elapse(Tick delta) {
    if (delta.count() < 0 || delta > Tick::max() - now)
      throw std::invalid_argument("elapsed");
    now += delta;
  }
  bool tick_background_only() { return tick(true); }
  bool simulate_random_delay() { return yield_random(); }
  bool yield_random() { return (random() & 1u) && tick(); }
  bool advance_clock_to_next_timer() {
    for (auto& [when, entry] : jobs)
      if (when > now && !blocked.contains(entry.session)) {
        now = when;
        return true;
      }
    return false;
  }
  void advance_clock(Tick delta) { advance(delta); }
  TestScheduler& with_seed(uint32_t seed) {
    random.seed(seed);
    return *this;
  }
  void run() { advance({}); }
  template <class F>
  static auto once(F fn) {
    TestScheduler session;
    return std::invoke(fn, session);
  }
  template <class F>
  static auto many(unsigned iterations, F fn) {
    using R = std::invoke_result_t<F&, TestScheduler&>;
    std::vector<std::conditional_t<std::is_void_v<R>, bool, R>> result;
    for (unsigned i = 0; i < iterations; ++i) {
      TestScheduler instance;
      instance.with_seed(i);
      if constexpr (std::is_void_v<R>)
        std::invoke(fn, instance);
      else
        result.push_back(std::invoke(fn, instance));
    }
    if constexpr (!std::is_void_v<R>)
      return result;
  }
  void run_with_clock_advancement() {
    for (unsigned i = 0; i < limit; ++i)
      if (!tick() && !advance_clock_to_next_timer())
        return;
    for (const auto& entry : jobs)
      if (!blocked.contains(entry.second.session))
        throw std::runtime_error("scheduler failed to settle");
  }
  void post(size_t id, Job job, Tick delay) {
    if (!sessions.contains(id))
      throw std::logic_error("released scheduler session");
    if (delay.count() < 0 || delay > Tick::max() - now)
      throw std::invalid_argument("delay");
    jobs.emplace(now + delay, Entry{id, std::move(job)});
  }
  size_t cancel_timers() {
    return std::erase_if(jobs, [&](auto& p) {
      return p.first > now;
    });
  }
  void advance(Tick dt) {
    if (dt.count() < 0 || dt > Tick::max() - now)
      throw std::invalid_argument("elapsed");
    now += dt;
    for (unsigned count = 0; count < limit; ++count)
      if (!tick())
        return;
    for (const auto& [when, entry] : jobs)
      if (when <= now && !blocked.contains(entry.session))
        throw std::runtime_error("scheduler failed to settle");
  }
};
class SharedRng {
  mutable std::mutex mutex;
  std::mt19937_64 engine;

 public:
  explicit SharedRng(uint64_t seed) : engine(seed) {}
  template <class F>
  auto lock(F&& fn) {
    std::lock_guard guard(mutex);
    return std::invoke(std::forward<F>(fn), engine);
  }
  uint64_t random() {
    return lock([](auto& rng) {
      return rng();
    });
  }
  bool random_bool(double probability) {
    if (!(probability >= 0 && probability <= 1))
      throw std::invalid_argument("probability");
    return lock([&](auto& rng) {
      return std::bernoulli_distribution(probability)(rng);
    });
  }
  uint64_t random_range(uint64_t start, uint64_t end) {
    if (start >= end)
      throw std::invalid_argument("empty random range");
    return lock([&](auto& rng) {
      return std::uniform_int_distribution<uint64_t>(start, end - 1)(rng);
    });
  }
  bool random_ratio(unsigned numerator, unsigned denominator) {
    if (!denominator || numerator > denominator)
      throw std::invalid_argument("ratio");
    return random_range(0, denominator) < numerator;
  }
};
// One app owns each run queue. A sender holds a weak queue and can be copied
// to workers without retaining the application or borrowing its entities.
class ForegroundExecutor {
  struct RunQueue {
    std::mutex mutex;
    std::map<int, std::queue<Job>, std::greater<int>> pending;
    void next() {
      Job work;
      {
        std::lock_guard guard(mutex);
        if (pending.empty())
          return;
        auto it = pending.begin();
        work = std::move(it->second.front());
        it->second.pop();
        if (it->second.empty())
          pending.erase(it);
      }
      work();
    }
  };
  Dispatcher dispatcher;
  std::weak_ptr<RunQueue> queue;
  std::thread::id owner = std::this_thread::get_id();
  struct Owner {
    std::shared_ptr<RunQueue> tasks = std::make_shared<RunQueue>();
    std::shared_ptr<int> lifetime = std::make_shared<int>(0);
    explicit Owner(App&) {}
  };
  template <class F>
  static auto package(F fn) {
    std::packaged_task<std::invoke_result_t<F&>()> task(std::move(fn));
    auto result = task.get_future();
    return std::pair{Job([task = std::move(task)]() mutable {
                       task();
                     }),
                     std::move(result)};
  }

 public:
  explicit ForegroundExecutor(App& app)
      : dispatcher(app),
        queue(app.service<Owner>().tasks),
        application(&app),
        lifetime(app.service<Owner>().lifetime) {}

 private:
  App* application;
  std::weak_ptr<int> lifetime;
  App& live() const {
    // Owner is an app service. Only the UI thread may enter the pump.
    if (!is_main_thread() || lifetime.expired())
      throw std::logic_error("inactive foreground executor");
    return *application;
  }

 public:
  Tick idle_time_remaining() const { return live().timeout(monotonic_now()); }
  template <class T>
  bool block_with_timeout(std::future<T>& result, Tick timeout) const {
    live();
    auto start = monotonic_now();
    if (timeout.count() < 0 || timeout > Tick::max() - start)
      throw std::invalid_argument("timeout");
    auto deadline = start + timeout;
    while (result.wait_for(Tick{}) == std::future_status::timeout) {
      auto current = monotonic_now();
      if (current >= deadline)
        return false;
      if (!live().pump(current, 1))
        result.wait_for(std::min(Tick{1}, deadline - current));
    }
    return true;
  }
  template <class T>
  T block_on(std::future<T>& result) const {
    live();
    while (result.wait_for(Tick{}) == std::future_status::timeout)
      if (!live().pump(monotonic_now(), 1))
        result.wait_for(Tick{1});
    return result.get();
  }
  bool is_main_thread() const { return owner == std::this_thread::get_id(); }
  ForegroundExecutor scheduler_executor() const { return *this; }
  ForegroundExecutor to_send() const { return *this; }
  template <class F>
  auto spawn_with_priority(int priority, F fn) const {
    auto tasks = queue.lock();
    if (!tasks)
      throw std::logic_error("closed foreground queue");
    auto [job, result] = package(std::move(fn));
    {
      std::lock_guard guard(tasks->mutex);
      auto [it, created] = tasks->pending.try_emplace(priority);
      try {
        it->second.push(std::move(job));
      } catch (...) {
        if (created)
          tasks->pending.erase(it);
        throw;
      }
    }
    if (!dispatcher.post([weak = queue] {
          if (auto q = weak.lock())
            q->next();
        }))
      throw std::logic_error("closed foreground dispatcher");
    return std::move(result);
  }
  template <class F>
  auto spawn(F fn) const {
    return spawn_with_priority(0, std::move(fn));
  }
  template <class F>
  auto spawn_when_idle(F fn) const {
    auto [job, future] = package(std::move(fn));
    if (!dispatcher.when_idle(std::move(job)))
      throw std::logic_error("closed foreground dispatcher");
    return std::move(future);
  }
  template <class F>
  auto dispatch_after(Tick delay, F fn, Tick now = monotonic_now()) const {
    if (delay.count() < 0 || now.count() < 0 || delay > Tick::max() - now)
      throw std::invalid_argument("timer delay");
    auto [job, future] = package(std::move(fn));
    if (!dispatcher.post(std::move(job), now + delay))
      throw std::logic_error("closed timer dispatcher");
    return std::move(future);
  }
  auto timer(Tick delay, Tick now = monotonic_now()) const {
    return dispatch_after(delay, [] {}, now);
  }
};
struct DedicatedOptions {
  std::string name;
  ThreadPriority priority = ThreadPriority::normal;
};
class Scheduler {
  App& owner;
  ForegroundExecutor main;
  BackgroundExecutor pool;

 public:
  explicit Scheduler(App& app, unsigned count = 2) : owner(app), main(app), pool(count) {}
  DedicatedExecutor start_dedicated_session(DedicatedOptions options = {}) const {
    static std::atomic<uint64_t> nextSession{1};
    if (options.name.empty())
      options.name = "gpui-session-" + std::to_string(nextSession.fetch_add(1));
    auto executor = std::make_shared<DedicatedExecutor>();
#ifdef GPUI_HAS_WINDOWS
    executor
        ->submit([label = std::move(options.name)] {
          name_current_thread(label);
        })
        .get();
#endif
    return DedicatedExecutor::from_dispatch(
        [executor = std::move(executor), priority = options.priority](Job work, int rank) {
          (void)executor->submit(
              [job = std::move(work), priority]() mutable {
#ifdef GPUI_HAS_WINDOWS
                ScopedPriority guard(priority);
#else
                (void)priority;
#endif
                job();
              },
              rank);
          return true;
        });
  }
  ForegroundExecutor foreground_executor() const { return main; }
  BackgroundExecutor& background_executor() { return pool; }
  bool is_main_thread() const { return main.is_main_thread(); }
  unsigned num_cpus() const { return pool.num_cpus(); }
  Tick now() const { return monotonic_now(); }
  auto utc_now() const { return std::chrono::system_clock::now(); }
  auto timer(Tick delay) const { return main.timer(delay); }
  Tick idle_time_remaining() const { return owner.timeout(now()); }
  template <class F>
  auto schedule_local(F fn) {
    return main.spawn(std::move(fn));
  }
  template <class F>
  auto schedule_background(F fn) {
    return pool.submit(std::move(fn));
  }
  template <class F>
  auto schedule_background_with_priority(ThreadPriority p, F fn) {
    return pool.submit(std::move(fn), p);
  }
  template <class F>
  auto schedule_blocking(F fn) {
    return pool.spawn_blocking(std::move(fn));
  }
  const Scheduler& clock() const { return *this; }
  const TestScheduler* as_test() const { return nullptr; }
  template <class T>
  bool block_with_timeout(std::future<T>& result, Tick timeout) {
    return main.block_with_timeout(result, timeout);
  }
  template <class T>
  T block_on(std::future<T>& result) {
    return main.block_on(result);
  }
};
class ThreadedDispatcher {
  App& app;
  struct State {
    std::map<uint64_t, Job> timers;
    uint64_t sequence = 0;
  };
  std::shared_ptr<State> state = std::make_shared<State>();
  Dispatcher ui;

 public:
  explicit ThreadedDispatcher(App& a) : app(a), ui(a) { app.check(); }
  ThreadedDispatcher(const ThreadedDispatcher&) = delete;
  ThreadedDispatcher& operator=(const ThreadedDispatcher&) = delete;
  bool dispatch(Job fn) const { return ui.post(std::move(fn)); }
  bool dispatch_on_main_thread(Job fn) const { return ui.post(std::move(fn)); }
  bool dispatch_on_main_thread_when_idle(Job fn) const { return ui.when_idle(std::move(fn)); }
  template <class F>
  auto dispatch_blocking(F fn) const {
    return std::async(std::launch::async, std::move(fn));
  }
  template <class F>
  auto spawn_dedicated_thread(F fn) const {
    return DedicatedBuilder{}.spawn(std::move(fn));
  }
  uint64_t timer(Tick delay, Job fn, Tick now = monotonic_now()) {
    app.check();
    if (delay.count() < 0 || now.count() < 0 || delay > Tick::max() - now)
      throw std::invalid_argument("timer range");
    auto key = ++state->sequence;
    state->timers.emplace(key, std::move(fn));
    try {
      app.defer(
          [weak = std::weak_ptr(state), key] {
            if (auto shared = weak.lock()) {
              auto task = shared->timers.extract(key);
              if (!task.empty())
                task.mapped()();
            }
          },
          now + delay);
    } catch (...) {
      state->timers.erase(key);
      throw;
    }
    return key;
  }
  bool cancel(uint64_t key) {
    app.check();
    return state->timers.erase(key) > 0;
  }
  void cancel_pending_timers() {
    app.check();
    state->timers.clear();
  }
  size_t debug_state() const {
    app.check();
    return state->timers.size();
  }
  bool run_ready_main_tasks(Tick now = monotonic_now()) { return app.pump(now); }
  void run_until_idle(Tick now = monotonic_now()) {
    for (unsigned i = 0; i < 10000; ++i)
      if (!app.pump(now, 1))
        return;
    throw std::runtime_error("dispatcher did not become idle");
  }
};
namespace executor {
enum class Priority { high, medium, low, realtimeAudio };
constexpr unsigned weight(Priority priority) {
  switch (priority) {
    case Priority::high:
      return 60;
    case Priority::medium:
      return 30;
    case Priority::low:
      return 10;
    case Priority::realtimeAudio:
      return 0;
  }
  return 0;
}
struct RunnableMeta {
  std::source_location site;
  static RunnableMeta new_with_callers_location(std::source_location site = std::source_location::current()) {
    return {site};
  }
};
template <class T>
class Task {
  std::future<T> future;

 public:
  explicit Task(std::future<T> value) : future(std::move(value)) {}
  static Task from_async_task(std::future<T> value) { return Task(std::move(value)); }
  template <class U = T>
  static Task ready(U value)
    requires(!std::is_void_v<T>)
  {
    std::promise<T> result;
    result.set_value(std::move(value));
    return Task(result.get_future());
  }
  static Task ready()
    requires std::is_void_v<T>
  {
    std::promise<void> result;
    result.set_value();
    return Task(result.get_future());
  }
  bool is_ready() const { return future.valid() && future.wait_for(Tick{}) == std::future_status::ready; }
  bool with_timeout(Tick timeout) {
    if (timeout < Tick{})
      throw std::invalid_argument("negative timeout");
    return future.wait_for(timeout) == std::future_status::ready;
  }
  T get() { return future.get(); }
  std::future<T> fallible() && { return std::move(future); }
  void detach_and_log_err(std::function<void(std::exception_ptr)> logger) && {
    if (!future.valid())
      throw std::logic_error("task already consumed");
    std::thread([pending = std::move(future), report = std::move(logger)]() mutable {
      try {
        pending.get();
      } catch (...) {
        if (report)
          try {
            report(std::current_exception());
          } catch (...) {}
      }
    }).detach();
  }
  void detach_and_log_err_with_backtrace(std::function<void(std::exception_ptr, std::source_location)> logger,
                                         std::source_location site = std::source_location::current()) && {
    std::move(*this).detach_and_log_err([logger = std::move(logger), site](std::exception_ptr error) {
      logger(error, site);
    });
  }
  void detach() && { std::move(*this).detach_and_log_err({}); }
};
class LocalExecutor {
  std::function<bool(Job)> post;
  size_t session = 0;
  bool test = false;
  std::optional<ForegroundExecutor> native;
  TestScheduler::Session targetSession;

 public:
  explicit LocalExecutor(App& app)
      : post([ui = Dispatcher(app)](Job job) {
          return ui.post(std::move(job));
        }),
        native(std::in_place, app) {}
  explicit LocalExecutor(TestScheduler::Session target)
      : post([target](Job job) {
          target.post(std::move(job));
          return true;
        }),
        session(target.id),
        test(true),
        targetSession(target) {}
  LocalExecutor to_send() const {
    if (test)
      throw std::logic_error("test session is thread confined");
    return *this;
  }
  LocalExecutor scheduler() const { return *this; }
  static LocalExecutor for_session(TestScheduler::Session s) { return LocalExecutor(s); }
  template <class F>
  auto spawn_dedicated(F fn) const {
    return Task<std::invoke_result_t<F&>>(dedicated().spawn(std::move(fn)));
  }
  bool is_test() const { return test; }
  size_t session_id() const { return session; }
  DedicatedBuilder dedicated() const { return {}; }
  template <class F, class D>
  static auto spawn_with_dispatch(F fn, D dispatch) {
    using R = std::invoke_result_t<F&>;
    std::packaged_task<R()> task(std::move(fn));
    auto result = task.get_future();
    if (!dispatch(Job([task = std::move(task)]() mutable {
          task();
        })))
      throw std::logic_error("closed executor");
    return Task<R>(std::move(result));
  }
  template <class F>
  auto spawn(F fn) const {
    return spawn_with_dispatch(std::move(fn), post);
  }
  Tick now() const { return test ? targetSession.checked().now : monotonic_now(); }
  Task<void> timer(Tick delay) const {
    if (native)
      return Task<void>(native->timer(delay));
    return spawn_with_dispatch([] {},
                               [&](Job job) {
                                 targetSession.post(std::move(job), delay);
                                 return true;
                               });
  }
  template <class F>
  auto spawn_when_idle(F fn) const {
    using R = std::invoke_result_t<F&>;
    if (native)
      return Task<R>(native->spawn_when_idle(std::move(fn)));
    return spawn_with_dispatch(std::move(fn), [&](Job job) {
      auto& clock = targetSession.checked();
      clock.jobs.emplace(clock.now, TestScheduler::Entry{session, std::move(job), true});
      return true;
    });
  }
  template <class T>
  bool block_with_timeout(std::future<T>& result, Tick timeout) const {
    if (native)
      return native->block_with_timeout(result, timeout);
    auto& clock = targetSession.checked();
    if (timeout < Tick{} || timeout > Tick::max() - clock.now)
      throw std::invalid_argument("timeout");
    const auto deadline = clock.now + timeout;
    unsigned executed = 0;
    while (result.wait_for(Tick{}) == std::future_status::timeout) {
      auto next = targetSession.remaining();
      if (clock.now >= deadline)
        return false;
      if (!next || *next > deadline - clock.now) {
        clock.elapse(deadline - clock.now);
        return false;
      }
      if (executed++ >= clock.limit)
        throw std::runtime_error("local executor failed to settle");
      clock.elapse(*next);
      clock.tick(false, session);
      targetSession.checked();
    }
    return true;
  }
  template <class T>
  T block_on(std::future<T>& result) const {
    if (native)
      return native->block_on(result);
    auto limit = targetSession.checked().limit;
    for (unsigned step = 0; result.wait_for(Tick{}) == std::future_status::timeout; ++step) {
      auto next = targetSession.remaining();
      if (!next)
        throw std::logic_error("no work for pending test future");
      if (step >= limit)
        throw std::runtime_error("local executor failed to settle");
      auto& clock = targetSession.checked();
      clock.elapse(*next);
      clock.tick(false, session);
    }
    return result.get();
  }
};
}  // namespace executor
class BlockingPool {
  std::shared_ptr<std::atomic<unsigned>> active = std::make_shared<std::atomic<unsigned>>(0);
  BackgroundExecutor pool;

 public:
  bool idle() const { return active->load() == 0; }
  template <class F>
  auto submit(F fn) {
    ++*active;
    try {
      return pool.submit([count = active, job = std::move(fn)]() mutable {
        detail::ScopeExit guard{[&count] {
          --*count;
        }};
        return job();
      });
    } catch (...) {
      --*active;
      throw;
    }
  }
};
template <class T>
struct ChannelSender {
  std::shared_ptr<PriorityChannel<T>> channel;
  explicit ChannelSender(std::shared_ptr<PriorityChannel<T>> q) : channel(std::move(q)) {
    if (!channel)
      throw std::invalid_argument("null channel");
  }
  ChannelSender(const ChannelSender&) = delete;
  ChannelSender& operator=(const ChannelSender&) = delete;
  ChannelSender(ChannelSender&&) = delete;
  ChannelSender& operator=(ChannelSender&&) = delete;
  ~ChannelSender() { channel->close(); }
};
}  // namespace gpui