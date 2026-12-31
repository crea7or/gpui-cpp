#pragma once
#include <gpui/runtime.h>

#include <atomic>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <future>
#include <locale>
#include <set>
#include <source_location>
#include <span>
#include <sstream>
#include <string>
namespace gpui::profiling {
// Timestamps use one monotonic domain. Callers supply either recorded ticks or
// the frame clock.
using Time = std::int64_t;
inline constexpr Time pollIntervalMs = 100, activeWindowMs = 60000;
struct Counter {
  std::vector<Time> values;
  void add(Time v) {
    if (v >= 0)
      values.push_back(v);
  }
  Time percentile(double q) const {
    if (!(q > 0 && q <= 1))
      throw std::invalid_argument("quantile");
    if (values.empty())
      return 0;
    auto sorted = values;
    std::sort(sorted.begin(), sorted.end());
    return sorted.at(size_t(std::ceil(q * static_cast<double>(sorted.size()))) - 1);
  }
  double per_iteration(size_t count) const {
    if (!count)
      throw std::invalid_argument("empty trial");
    double total = 0;
    for (auto v : values)
      total += static_cast<double>(v);
    return total / static_cast<double>(count);
  }
};
struct Overlay {
  Counter durations;
  uint64_t frames = 0;
  bool visible = false;
  Time last = 0;
  void record(Time dt) {
    last = dt;
    if (frames < UINT64_MAX)
      ++frames;
    if (visible)
      durations.add(dt);
  }
  void reset() { durations.values.clear(); }
  std::string label(size_t digits) const {
    auto value = std::to_string(frames);
    return "FRAMES " + (value.size() > digits ? std::string("LOTS") : std::string(digits - value.size(), ' ') + value);
  }
};
struct FrameTiming;
enum class Kind { task, blocking, input, draw, view, signal, skip, fold, present, idle };
struct Event {
  Time start{}, end{};
  Kind kind{};
  unsigned depth = 0;
  std::source_location site = std::source_location::current();
  std::shared_ptr<const FrameTiming> frame = {};
  Time start_time() const { return start; }
  Time end_time() const { return end; }
  Time duration() const { return end - start; }
  Time length() const { return duration(); }
};
struct Snapshot {
  std::vector<Event> events;
  Time end = 0;
  std::string boundary;
  size_t lost = 0;
  Time interval_end() const { return end; }
  Time occupancy(Time from = 0) const { return occupancy_within(from, end); }
  Time occupancy_within(Time from, Time until) const {
    if (until <= from)
      return 0;
    auto sorted = events;
    std::sort(sorted.begin(), sorted.end(), [](auto& a, auto& b) {
      return a.start < b.start;
    });
    Time total = 0, last = from;
    for (auto& e : sorted)
      if (e.kind != Kind::signal && e.kind != Kind::skip) {
        auto hi = std::min({e.end, end, until});
        if (hi > std::max(last, e.start))
          total += hi - std::max(last, e.start);
        last = std::max(last, hi);
      }
    return total;
  }
  double busy(Time from = 0) const { return end <= from ? 0 : double(occupancy(from)) / double(end - from); }
  auto blocking(Time budget) const {
    std::vector<Event> work;
    for (auto e : events)
      if (e.kind != Kind::signal && e.kind != Kind::skip && e.kind != Kind::fold && e.length() > budget)
        work.push_back(e);
    std::stable_sort(work.begin(), work.end(), [](auto& a, auto& b) {
      return a.start < b.start;
    });
    return work;
  }
  bool incident(Time threshold, Time budget) const {
    for (auto& e : blocking(budget))
      if (e.length() >= threshold)
        return true;
    constexpr double busyThreshold = .5;
    return !lost && occupancy() > budget && busy() >= busyThreshold;
  }
};
class JournalCollector;
class Journal {
  mutable std::mutex lock;
  std::deque<Event> entries;
  size_t capacity, total = 0;

 public:
  static constexpr size_t defaultLimit = 1024;
  JournalCollector collector() const&;
  JournalCollector collector() const&& = delete;
  explicit Journal(size_t limit = defaultLimit) : capacity(limit) {}
  void append(Event e) {
    std::scoped_lock guard(lock);
    entries.push_back(e);
    ++total;
    if (entries.size() > capacity)
      entries.pop_front();
  }
  Snapshot collect(size_t& cursor) const {
    std::scoped_lock guard(lock);
    if (cursor > total)
      throw std::invalid_argument("cursor");
    size_t first = total - entries.size();
    Snapshot result;
    result.lost = cursor < first ? first - cursor : 0;
    result.events.assign(entries.begin() + static_cast<std::ptrdiff_t>(std::max(first, cursor) - first), entries.end());
    for (const auto& e : result.events)
      result.end = std::max(result.end, e.end);
    cursor = total;
    return result;
  }
};
enum class DebugFrameOverlayMode { off, duration, inputLatency };
inline DebugFrameOverlayMode next(DebugFrameOverlayMode value) {
  return value == DebugFrameOverlayMode::off        ? DebugFrameOverlayMode::duration
         : value == DebugFrameOverlayMode::duration ? DebugFrameOverlayMode::inputLatency
                                                    : DebugFrameOverlayMode::off;
}
class JournalCollector {
  size_t cursor = 0;
  const Journal& journal;

 public:
  JournalCollector(Journal&&) = delete;
  explicit JournalCollector(const Journal& log) : journal(log) {}
  Snapshot collect_unseen() { return journal.collect(cursor); }
  void reset() { cursor = 0; }
};
inline JournalCollector Journal::collector() const& {
  return JournalCollector(*this);
}
struct FrameTiming {
  // Frame timestamps and refresh intervals are in nanoseconds.
  std::optional<Time> signal, dirty;
  Time start, drawn, presented;
  std::optional<Time> interval;
  Time budget() const { return std::max<Time>(8333333, interval.value_or(16666667)); }
  Time draw_duration() const { return drawn - start; }
  Time present_duration() const { return presented - drawn; }
  std::optional<Time> dirty_to_draw_duration() const {
    if (!dirty)
      return {};
    return std::max<Time>(0, drawn - *dirty);
  }
  std::optional<Time> work_start() const {
    if (!signal)
      return {};
    return std::max(*signal, dirty.value_or(*signal));
  }
  std::optional<Time> work(Time submitted) const {
    auto from = work_start();
    if (!from)
      return {};
    return std::max<Time>(0, submitted - *from);
  }
  std::optional<Time> work() const { return work(drawn); }
  std::optional<bool> is_late(Time submitted) const {
    if (auto elapsed = work(submitted))
      return *elapsed > budget();
    return {};
  }
  std::optional<bool> is_late() const { return is_late(drawn); }
  std::optional<Time> missed_refreshes(Time submitted) const {
    auto elapsed = work(submitted);
    if (!interval || !elapsed)
      return {};
    if (*interval <= 0)
      throw std::invalid_argument("refresh interval");
    return *elapsed > 0 ? (*elapsed - 1) / *interval : 0;
  }
  std::optional<Time> missed_refreshes() const { return missed_refreshes(drawn); }
};
struct ActionTiming {
  std::string name;
  Time start, end, poll;
  Time duration() const { return end - start; }
  Time runtime() const { return poll; }
};
class ActionStatistics {
  std::vector<ActionTiming> actions;
  std::optional<std::pair<std::string, Time>> running;

 public:
  bool is_empty() const { return actions.empty(); }
  void update_running_action(std::string action, Time started) { running.emplace(std::move(action), started); }
  void save_action_timing(Time ended) {
    if (!running)
      return;
    save_action_timing({running->first, running->second, ended, ended - running->second});
    running.reset();
  }
  void save_action_timing(ActionTiming value) {
    if (value.end < value.start || value.poll < 0)
      throw std::invalid_argument("action timing");
    actions.push_back(std::move(value));
  }
  auto longest_runtimes(size_t count) const {
    auto result = actions;
    std::stable_sort(result.begin(), result.end(), [](auto& a, auto& b) {
      return a.runtime() > b.runtime();
    });
    if (result.size() > count)
      result.resize(count);
    return result;
  }
  auto take() { return std::exchange(actions, {}); }
};
class RecorderState {
  std::atomic_bool tracing = false;
  ActionStatistics actions;
  std::map<std::thread::id, Event> running;
  std::mutex guard;
  std::map<std::thread::id, std::vector<Event>> log;

 public:
  void set_trace_enabled(bool enabled) { tracing.store(enabled); }
  bool trace_enabled() const { return tracing.load(); }
  void save_task_timing(Event event) {
    if (!trace_enabled())
      return;
    std::lock_guard lock(guard);
    log[std::this_thread::get_id()].push_back(event);
  }
  void record_frame_event(Event event) { save_task_timing(event); }
  void update_running_task(Time start, std::source_location loc = std::source_location::current()) {
    std::lock_guard lock(guard);
    running[std::this_thread::get_id()] = {start, start, Kind::task, 0, loc};
  }
  void finish_task(Time end) {
    std::lock_guard lock(guard);
    auto it = running.find(std::this_thread::get_id());
    if (it == running.end() || end < it->second.start)
      throw std::logic_error("unpaired task");
    it->second.end = end;
    if (trace_enabled())
      log[it->first].push_back(it->second);
    running.erase(it);
  }
  auto get_current_thread_task_timings(std::optional<Time> at = {}) {
    std::lock_guard lock(guard);
    auto id = std::this_thread::get_id();
    auto result = log[id];
    auto it = running.find(id);
    if (at && it != running.end()) {
      result.push_back(it->second);
      result.back().end = std::max(*at, it->second.start);
    }
    return result;
  }
  void save_action_timing(ActionTiming action) {
    std::lock_guard lock(guard);
    actions.save_action_timing(std::move(action));
  }
  ActionStatistics take_action_stats() {
    std::lock_guard lock(guard);
    return std::exchange(actions, {});
  }
  auto get_current_thread_timings() {
    std::lock_guard lock(guard);
    return log[std::this_thread::get_id()];
  }
  auto get_all_timings() {
    std::lock_guard lock(guard);
    return log;
  }
  auto take_all_stats() {
    std::lock_guard lock(guard);
    return std::exchange(log, {});
  }
};
struct Trace {
  unsigned scopes = 0;
  unsigned depth = 0;
  std::thread::id owner = std::this_thread::get_id();
  Counter work, gpu, vertices, frameTimes;
  struct Stats {
    Time duration, vertices, fragments;
  };
  template <class F>
  void timed_task(F workItem) {
    auto now = [] {
      return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
          .count();
    };
    poll([&] {
      auto start = now();
      workItem();
      append({start, now(), Kind::task});
    });
  }
  void frame(Time start, Time end, std::optional<Stats> stats) {
    append({start, end, Kind::draw}, stats ? std::optional<Time>(stats->fragments) : std::nullopt);
    if (scopes && owner == std::this_thread::get_id() && stats) {
      vertices.add(stats->vertices);
      frameTimes.add(stats->duration);
    }
  }
  std::vector<Event> log;
  struct Scope {
    Trace& trace;
    explicit Scope(Trace& t) : trace(t) { ++trace.scopes; }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
    Scope(Scope&&) = delete;
    Scope& operator=(Scope&&) = delete;
    ~Scope() { --trace.scopes; }
  };
  void reset() {
    if (scopes)
      throw std::logic_error("active trace");
    work = {};
    gpu = {};
    vertices = {};
    frameTimes = {};
    log.clear();
  }
  std::vector<Event> longest(bool pollsOnly) const {
    auto tasks = log;
    std::erase_if(tasks, [&](auto& e) {
      return e.kind != Kind::task && (pollsOnly || e.kind != Kind::blocking);
    });
    std::stable_sort(tasks.begin(), tasks.end(), [](auto& a, auto& b) {
      return a.length() > b.length();
    });
    return tasks;
  }
  void append(Event e, std::optional<Time> fragments = {}) {
    if (std::this_thread::get_id() != owner || !scopes)
      return;
    e.depth = depth;
    log.push_back(e);
    work.add(e.length());
    if (fragments)
      gpu.add(*fragments);
  }
  template <class F>
  void poll(F fn) {
    detail::ScopeExit restore{[this] {
      --depth;
    }};
    ++depth;
    fn();
  }
};
struct WindowTiming {
  Counter draws, presents, latencies, dirty;
  std::optional<Time> last, first;
  unsigned dropped = 0;
  static Time missed(Time signal, Time invalidated, Time finish, Time interval) {
    if (interval <= 0)
      throw std::invalid_argument("interval");
    return std::max<Time>(0, finish - std::max(signal, invalidated) - 1) / interval;
  }
  void present(Time invalidated,
               Time start,
               Time done,
               Time end,
               bool animated,
               bool visible,
               std::optional<Time> input = {},
               bool interrupted = false) {
    if (!(invalidated <= start && start <= done && done <= end))
      throw std::invalid_argument("frame order");
    if (!first)
      first = end;
    if (done > start)
      draws.add(done - start);
    if (interrupted || !visible) {
      last.reset();
      return;
    }
    dirty.add(end - invalidated);
    if (animated) {
      if (last)
        presents.add(end - *last);
      last = end;
    }
    if (input) {
      if (*input <= start)
        latencies.add(end - *input);
      else
        ++dropped;
    }
  }
};
class WindowProfiler {
  WindowTiming samples;
  std::vector<Event> pending;
  Journal journal;
  std::optional<Time> interval;
  std::optional<Time> signal, input, begin, drawn;
  DebugFrameOverlayMode mode = DebugFrameOverlayMode::off;
  void start(Kind kind, Time at) { pending.push_back({at, at, kind, static_cast<unsigned>(pending.size())}); }
  void finish(Kind kind, Time at) {
    if (pending.empty() || pending.back().kind != kind || at < pending.back().start)
      throw std::logic_error("unbalanced profiling events");
    auto entry = pending.back();
    pending.pop_back();
    entry.end = at;
    journal.append(entry);
  }

 public:
  Journal& foreground_journal() { return journal; }
  void set_refresh_interval(Time value) {
    if (value <= 0)
      throw std::invalid_argument("refresh interval");
    interval = value;
  }
  void record_frame_signal(Time at) {
    signal = at;
    journal.append({at, at, Kind::signal});
  }
  void record_frame_throttled(Time at) { journal.append({at, at, Kind::skip}); }
  void begin_input(Time at) {
    if (!input)
      input = at;
    start(Kind::input, at);
  }
  void end_input(Time at) { finish(Kind::input, at); }
  void begin_view(Time at) { start(Kind::view, at); }
  void end_view(Time at) { finish(Kind::view, at); }
  void begin_action_handler(Time at) { start(Kind::task, at); }
  void end_action_handler(Time at) { finish(Kind::task, at); }
  void begin_draw(Time at) {
    begin = at;
    drawn.reset();
    start(Kind::draw, at);
  }
  void end_draw(Time at) {
    finish(Kind::draw, at);
    drawn = at;
  }
  void record_draw_phases(std::span<const Event> events) {
    for (auto& event : events)
      journal.append(event);
  }
  FrameTiming record_present(Time dirty, Time end, bool animated, bool visible) {
    if (!begin || !drawn)
      throw std::logic_error("missing draw");
    FrameTiming result{signal, dirty, *begin, *drawn, end, interval};
    samples.present(dirty, *begin, *drawn, end, animated, visible, input);
    Event boundary{end, end, Kind::present};
    boundary.frame = std::make_shared<FrameTiming>(result);
    journal.append(std::move(boundary));
    begin.reset();
    drawn.reset();
    input.reset();
    signal.reset();
    return result;
  }
  auto frame_duration_snapshot() const { return samples.presents.values; }
  auto input_latency_snapshot() const { return samples.latencies.values; }
  void reset_debug_frame_overlay_stats() { samples = WindowTiming{}; }
  void set_debug_frame_overlay_mode(DebugFrameOverlayMode value) { mode = value; }
  DebugFrameOverlayMode debug_frame_overlay_mode() const { return mode; }
  void cycle_debug_frame_overlay_mode() { mode = next(mode); }
};
struct Incident {
  Time start, active, stall;
  double busy;
  std::string boundary;
  std::optional<Time> dirty;
  size_t lost, elided;
  std::vector<Event> contributors;
  static Incident from(const Snapshot& snapshot, size_t cap, std::optional<Time> invalidation = {}) {
    auto events = snapshot.events;
    std::erase_if(events, [](auto& e) {
      return e.kind == Kind::signal || e.kind == Kind::skip;
    });
    Time start = snapshot.end;
    for (auto& e : events)
      start = std::min(start, e.start);
    if (invalidation)
      start = std::min(start, *invalidation);
    std::stable_sort(events.begin(), events.end(), [](auto& a, auto& b) {
      return a.length() > b.length();
    });
    auto count = std::min(cap, events.size());
    auto elided = events.size() - count;
    Time stall = events.empty() ? 0 : events.front().length();
    events.resize(count);
    std::stable_sort(events.begin(), events.end(), [](auto& a, auto& b) {
      return std::tie(a.start, a.depth) < std::tie(b.start, b.depth);
    });
    Incident result{start,
                    snapshot.end - start,
                    stall,
                    snapshot.busy(start),
                    snapshot.boundary,
                    {},
                    snapshot.lost,
                    elided,
                    std::move(events)};
    if (invalidation && snapshot.boundary == "present")
      result.dirty = snapshot.end - *invalidation;
    return result;
  }
  std::string json() const {
    std::ostringstream s;
    s.imbue(std::locale::classic());
    auto reason = boundary == "skip" ? "frame_skipped" : boundary == "present" ? "presented" : "idle";
    s << R"({"sealed_by":")" << reason << R"(","start_ms":)" << start << R"(,"active_ms":)" << active
      << R"(,"stall_ms":)" << stall << R"(,"busy_fraction":)" << busy << R"(,"dirty_to_present_ms":)"
      << (dirty ? std::to_string(*dirty) : "null") << R"(,"journal_discontinuous":)" << (lost ? "true" : "false")
      << R"(,"dropped_events":)" << lost << R"(,"contributors_elided":)" << elided << R"(,"contributors":[)";
    bool first = true;
    for (auto& e : contributors) {
      if (!first)
        s << ',';
      first = false;
      s << R"({"kind":)" << int(e.kind) << R"(,"start_ms":)" << e.start << R"(,"duration_ms":)" << e.length()
        << R"(,"depth":)" << e.depth << '}';
    }
    return s.str() + "]}";
  }
};
struct RefreshStats {
  struct Bucket {
    Time drawn = 0, onTime = 0, late = 0, missed = 0;
    Counter durations;
    Bucket since(const Bucket& old) const {
      Bucket r{std::max<Time>(0, drawn - old.drawn),
               std::max<Time>(0, onTime - old.onTime),
               std::max<Time>(0, late - old.late),
               std::max<Time>(0, missed - old.missed),
               {}};
      std::map<Time, size_t> pending;
      for (auto v : old.durations.values)
        ++pending[v];
      for (auto v : durations.values) {
        if (auto found = pending.find(v); found != pending.end()) {
          if (!--found->second)
            pending.erase(found);
        } else
          r.durations.add(v);
      }
      if (!pending.empty())
        r.durations = durations;
      return r;
    }
  };
  std::map<Time, Bucket> intervals;
  void frame(Time interval, Time draw, Time latency) {
    auto& row = intervals[interval];
    ++row.drawn;
    row.durations.add(draw);
    if (interval <= 0)
      return;
    auto missed = WindowTiming::missed(0, 0, latency, interval);
    if (missed)
      ++row.late;
    else
      ++row.onTime;
    row.missed += missed;
  }
};

class Monitor {
  std::mutex mutex;
  std::condition_variable changed;
  bool closing = false;
  size_t requests = 0, completed = 0;
  std::exception_ptr error;
  std::thread worker;

 public:
  Monitor(const Monitor&) = delete;
  Monitor& operator=(const Monitor&) = delete;
  Monitor(Monitor&&) = delete;
  Monitor& operator=(Monitor&&) = delete;
  explicit Monitor(std::function<void(bool)> sample,
                   std::chrono::milliseconds interval = std::chrono::milliseconds(pollIntervalMs)) {
    if (interval.count() <= 0 || !sample)
      throw std::invalid_argument("monitor parameters");
    worker = std::thread([this, interval, sample = std::move(sample)] {
      std::unique_lock guard(mutex);
      while (!closing) {
        changed.wait_for(guard, interval, [&] {
          return closing || requests > completed;
        });
        if (closing)
          break;
        auto pending = requests;
        bool flush = pending > completed;
        guard.unlock();
        try {
          sample(flush);
        } catch (...) {
          guard.lock();
          error = std::current_exception();
          changed.notify_all();
          return;
        }
        guard.lock();
        completed = pending;
        changed.notify_all();
      }
    });
  }
  void flush() {
    if (worker.get_id() == std::this_thread::get_id())
      throw std::logic_error("recursive flush");
    std::unique_lock guard(mutex);
    auto ticket = ++requests;
    changed.notify_all();
    changed.wait(guard, [&] {
      return completed >= ticket || error;
    });
    if (error)
      std::rethrow_exception(error);
  }
  ~Monitor() {
    {
      std::lock_guard guard(mutex);
      closing = true;
    }
    changed.notify_all();
    worker.join();
  }
};
struct Detector {
  Detector() = default;
  Detector(const Detector&) = delete;
  Detector& operator=(const Detector&) = delete;
  Detector(Detector&&) = delete;
  Detector& operator=(Detector&&) = delete;
  std::optional<Time> input, firstPresent;
  bool started = false;
  Time lastPoll = 0;
  std::function<void(bool)> callback;
  void start(std::function<void(bool)> fn) {
    if (started)
      throw std::logic_error("monitor already started");
    callback = std::move(fn);
    started = true;
  }
  void poll(Time now, bool flush = false) {
    if (started && (flush || now - lastPoll >= pollIntervalMs)) {
      lastPoll = now;
      callback(flush);
    }
  }
  void stop() {
    poll(lastPoll, true);
    started = false;
  }
  ~Detector() {
    if (started)
      try {
        stop();
      } catch (...) {}
  }
  bool active(Time at) const { return input && at >= *input && at - *input <= activeWindowMs; }
  void presented(Time at) {
    if (!firstPresent)
      firstPresent = at;
  }
};
struct Timeline {
  std::map<unsigned, Time> pending;
  unsigned depth = 0;
  bool runnable = false, visible = true;
  Snapshot live;
  std::optional<Event> small;
  std::vector<Snapshot> sealed;
  static constexpr size_t defaultCapacity = 256;
  size_t capacity = defaultCapacity;
  void push(Event e) {
    if (live.events.size() < capacity)
      live.events.push_back(e);
    else
      ++live.lost;
  }
  void flush() {
    if (small) {
      push(*small);
      small.reset();
    }
  }
  size_t transitions = 0;
  void wake(std::function<bool()> nativeVisible) { visibility(nativeVisible()); }
  void view(Time start, Time end, Time nested) {
    if (nested < 0 || nested > end - start)
      throw std::invalid_argument("nested view duration");
    record({start, end - nested, Kind::view});
  }
  void record(Event e, bool power = false, Time suspended = 0) {
    constexpr Time suspensionThreshold = 1000;
    if (power || suspended > suspensionThreshold) {
      ++transitions;
      small.reset();
      pending.clear();
      return;
    }
    if (e.end < e.start)
      throw std::invalid_argument("negative event");
    if (e.kind == Kind::view && e.length() < 2)
      return;
    if (e.kind == Kind::task && e.length() < 2) {
      if (small && small->end == e.start)
        small->end = e.end;
      else {
        flush();
        small = Event{e.start, e.end, Kind::fold};
      }
      return;
    }
    flush();
    push(e);
  }
  struct Signal {
    unsigned id;
    Time at;
    bool skipped;
  };
  std::vector<Signal> signals;
  void frame_request(unsigned id, Time at, Time deadline) {
    request(id, deadline);
    signals.push_back({id, at, false});
  }
  void no_render(unsigned id, Time at) {
    if (pending.erase(id)) {
      signals.push_back({id, at, true});
      skip(at);
    }
  }
  void request(unsigned id, Time deadline) {
    flush();
    pending[id] = deadline;
  }
  void seal(Time at, std::string cause) {
    flush();
    if (!live.lost && live.events.empty())
      return;
    live.end = at;
    live.boundary = std::move(cause);
    sealed.push_back(std::exchange(live, Snapshot{}));
  }
  void present(unsigned id, Time at) {
    pending.erase(id);
    seal(at, "present");
  }
  void skip(Time at) {
    if (!depth)
      seal(at, "skip");
  }
  void visibility(bool shown) {
    visible = shown;
    if (!shown)
      pending.clear();
  }
  void idle(Time at) {
    std::erase_if(pending, [&](auto& item) {
      return item.second <= at;
    });
    if (depth || runnable || !pending.empty())
      return;
    if (live.events.empty() && small && small->length() < 2)
      small.reset();
    if (!live.lost && !small && std::all_of(live.events.begin(), live.events.end(), [](auto& e) {
          return e.kind == Kind::signal;
        })) {
      live.events.clear();
      return;
    }
    seal(at, "idle");
  }
};

// Thread snapshots carry the total number of completed polls, including
// records evicted from a bounded buffer. Reading a running poll never commits it.
struct TaskTiming {
  Time spawned{}, start{}, end{};
  std::source_location location = std::source_location::current();
  static TaskTiming placeholder() { return {}; }
  Time poll_duration() const { return std::max<Time>(0, end - start); }
};
struct ThreadTaskTimings {
  std::thread::id id;
  std::string name;
  std::vector<TaskTiming> timings;
  uint64_t totalPushed = 0;
  bool includesRunning = false;
};
struct SerializedTaskTiming {
  Time start, duration;
  std::string file;
  uint_least32_t line;
  static SerializedTaskTiming from(Time anchor, const TaskTiming& item) {
    return {
        std::max<Time>(0, item.start - anchor), item.poll_duration(), item.location.file_name(), item.location.line()};
  }
  static auto convert(Time anchor, std::span<const TaskTiming> entries) {
    std::vector<SerializedTaskTiming> result;
    for (const auto& item : entries)
      result.push_back(from(anchor, item));
    return result;
  }
};
struct SerializedThreadTaskTimings {
  std::thread::id id;
  std::string name;
  std::vector<SerializedTaskTiming> timings;
  static SerializedThreadTaskTimings convert(Time anchor, const ThreadTaskTimings& thread) {
    return {thread.id, thread.name, SerializedTaskTiming::convert(anchor, thread.timings)};
  }
};
class ThreadTimings {
  std::thread::id id;
  std::string name;
  size_t capacity;
  std::deque<TaskTiming> polls;
  std::optional<TaskTiming> running;
  uint64_t pushed = 0;

 public:
  explicit ThreadTimings(std::string label = {},
                         std::thread::id thread = std::this_thread::get_id(),
                         size_t limit = 1024)
      : id(thread), name(std::move(label)), capacity(limit) {}
  void update_running_task(Time spawned, Time start, std::source_location site = std::source_location::current()) {
    if (start < spawned)
      throw std::invalid_argument("poll before spawn");
    running = TaskTiming{spawned, start, start, site};
  }
  TaskTiming save_task_timing(Time end) {
    if (!running || end < running->start)
      throw std::logic_error("missing or unfinished poll");
    auto poll = *running;
    poll.end = end;
    polls.push_back(poll);
    if (polls.size() > capacity)
      polls.pop_front();
    ++pushed;
    running.reset();
    return poll;
  }
  ThreadTaskTimings get_thread_task_timings(std::optional<Time> now = {}) const {
    ThreadTaskTimings result{id, name, {polls.begin(), polls.end()}, pushed};
    if (now && running) {
      result.includesRunning = true;
      auto item = *running;
      item.end = std::max(item.start, *now);
      result.timings.push_back(item);
    }
    return result;
  }
  ThreadTaskTimings collect_and_reset(std::optional<Time> now = {}) {
    auto result = get_thread_task_timings(now);
    polls.clear();
    return result;
  }
};
class ProfilingCollector {
  Time anchor;
  std::map<std::thread::id, uint64_t> cursors;

 public:
  explicit ProfilingCollector(Time start) : anchor(start) {}
  Time startup_time() const { return anchor; }
  void reset() { cursors.clear(); }
  std::vector<SerializedThreadTaskTimings> collect_unseen(std::span<const ThreadTaskTimings> threads) {
    std::vector<SerializedThreadTaskTimings> result;
    for (auto& thread : threads) {
      auto& cursor = cursors[thread.id];
      auto count = thread.totalPushed;
      auto unseen = count < cursor ? count : count - cursor;
      // Incremental consumers supply completed snapshots only.
      if (thread.includesRunning || thread.timings.size() > count)
        throw std::invalid_argument("running poll in completed snapshot");
      auto tail =
          std::span(thread.timings).last(static_cast<size_t>(std::min<uint64_t>(unseen, thread.timings.size())));
      if (!tail.empty())
        result.push_back({thread.id, thread.name, SerializedTaskTiming::convert(anchor, tail)});
      cursor = count;
    }
    return result;
  }
};
inline std::vector<size_t> histogram_bucket_counts(const Counter& samples, std::span<const Time> limits) {
  auto sorted = samples.values;
  std::sort(sorted.begin(), sorted.end());
  std::vector<size_t> counts;
  auto first = sorted.begin();
  for (Time upper : limits) {
    auto last = std::upper_bound(first, sorted.end(), upper);
    counts.push_back(static_cast<size_t>(last - first));
    first = last;
  }
  counts.push_back(static_cast<size_t>(sorted.end() - first));
  return counts;
}
enum class ViewPhase { requestLayout, prepaint, paint };
inline std::string_view as_str(ViewPhase phase) {
  switch (phase) {
    case ViewPhase::requestLayout:
      return "request_layout";
    case ViewPhase::prepaint:
      return "prepaint";
    case ViewPhase::paint:
      return "paint";
  }
  throw std::invalid_argument("view phase");
}
class FrameTimingCollector {
  JournalCollector cursor;

 public:
  FrameTimingCollector(Journal&&) = delete;
  explicit FrameTimingCollector(const Journal& log) : cursor(log) {}
  auto collect_unseen() {
    std::vector<FrameTiming> result;
    for (auto& event : cursor.collect_unseen().events)
      if (event.frame)
        result.push_back(*event.frame);
    return result;
  }
};
struct FrameSnapshot {
  Time start;
  Snapshot data;
  std::shared_ptr<const FrameTiming> frame;
  std::optional<Time> dirty_at() const { return frame ? frame->dirty : std::nullopt; }
  Time end_time() const { return data.end; }
  std::optional<Time> dirty_to_present_duration() const {
    if (auto dirty = dirty_at())
      return std::max<Time>(0, data.end - *dirty);
    return {};
  }
  Counter small_poll_summary() const {
    Counter result;
    for (auto& e : data.events)
      if (e.kind == Kind::fold)
        result.add(e.duration());
    return result;
  }
};
class IntervalSealer {
  Time start;
  Snapshot pending;

 public:
  explicit IntervalSealer(Time at) : start(at) {}
  void note_lost(size_t count) { pending.lost += count; }
  std::vector<FrameSnapshot> push_entries(std::span<const Event> entries) {
    std::vector<FrameSnapshot> result;
    for (auto& item : entries) {
      if (item.kind != Kind::present && item.kind != Kind::idle) {
        pending.events.push_back(item);
        continue;
      }
      if (item.end < start)
        throw std::invalid_argument("reversed interval");
      pending.end = item.end;
      pending.boundary = item.kind == Kind::present ? "present" : "idle";
      result.push_back({start, std::exchange(pending, {}), item.frame});
      start = item.end;
    }
    return result;
  }
};
enum class HangTrigger { threshold, lateFrame, blockingWork };
inline std::string_view as_str(HangTrigger value) {
  switch (value) {
    case HangTrigger::threshold:
      return "threshold";
    case HangTrigger::lateFrame:
      return "late_frame";
    case HangTrigger::blockingWork:
      return "blocking_work";
  }
  throw std::invalid_argument("hang trigger");
}
struct HangIncident {
  FrameSnapshot snapshot;
  HangTrigger trigger;
  std::vector<Event> contributors;
  std::pair<Time, Time> active_window() const {
    auto first = snapshot.dirty_at();
    for (auto& event : contributors)
      if (!first || event.start < *first)
        first = event.start;
    return {first.value_or(snapshot.start), snapshot.end_time()};
  }
  static std::optional<HangIncident> detect(FrameSnapshot snapshot, Time threshold, Time frameBudget) {
    if (threshold <= 0 || frameBudget <= 0)
      throw std::invalid_argument("invalid detector threshold");
    auto& events = snapshot.data.events;
    std::vector<Event> work;
    auto select = [&](auto predicate) {
      for (auto& e : events)
        if (e.kind != Kind::fold && e.kind != Kind::signal && e.kind != Kind::skip && predicate(e))
          work.push_back(e);
    };
    select([&](auto& e) {
      return e.duration() >= threshold;
    });
    HangTrigger trigger = HangTrigger::threshold;
    if (work.empty()) {
      if (snapshot.frame && snapshot.frame->work_start()) {
        if (snapshot.data.lost || !snapshot.frame->is_late().value_or(false))
          return {};
        trigger = HangTrigger::lateFrame;
        select([&](auto& e) {
          return e.end > *snapshot.frame->work_start() && e.start < snapshot.frame->drawn;
        });
      } else {
        select([&](auto& e) {
          return e.duration() >= frameBudget;
        });
        if (work.empty())
          return {};
        trigger = HangTrigger::blockingWork;
      }
    }
    std::stable_sort(work.begin(), work.end(), [](auto& a, auto& b) {
      return a.duration() > b.duration();
    });
    return HangIncident{std::move(snapshot), trigger, std::move(work)};
  }
  Incident convert(Time anchor, size_t cap) const {
    auto copy = snapshot.data;
    copy.events = contributors;
    copy.end = std::max<Time>(0, copy.end - anchor);
    for (auto& e : copy.events) {
      e.start = std::max<Time>(0, e.start - anchor);
      e.end = std::max<Time>(0, e.end - anchor);
    }
    auto dirty = snapshot.dirty_at();
    if (dirty)
      *dirty = std::max<Time>(0, *dirty - anchor);
    return Incident::from(copy, cap, dirty);
  }
};
class HangDetector {
  JournalCollector reader;
  IntervalSealer sealer;
  Time threshold, budget, lastSample;
  std::optional<Time> first, lastInput;

 public:
  HangDetector(const Journal& journal, Time start, Time limit, Time frameBudget)
      : reader(journal), sealer(start), threshold(limit), budget(frameBudget), lastSample(start) {
    if (limit <= 0 || frameBudget <= 0)
      throw std::invalid_argument("invalid detector threshold");
    reader.collect_unseen();
  }
  std::optional<Time> first_present_at() const { return first; }
  std::vector<HangIncident> poll() {
    auto delta = reader.collect_unseen();
    for (auto& e : delta.events)
      if (e.kind == Kind::input)
        lastInput = e.end;
    sealer.note_lost(delta.lost);
    std::vector<HangIncident> result;
    for (auto& snapshot : sealer.push_entries(delta.events)) {
      if (snapshot.frame && !first)
        first = snapshot.end_time();
      if (auto issue = HangIncident::detect(std::move(snapshot), threshold, budget))
        result.push_back(std::move(*issue));
    }
    return result;
  }
  Time take_active_time(Time now, Time maxElapsed) {
    if (now < lastSample || maxElapsed < 0)
      throw std::invalid_argument("invalid sampling interval");
    auto previous = std::exchange(lastSample, now);
    if (!lastInput || *lastInput > now)
      return 0;
    constexpr Time activePeriod = activeWindowMs * 1000000;
    auto until = *lastInput > std::numeric_limits<Time>::max() - activePeriod ? std::numeric_limits<Time>::max()
                                                                              : *lastInput + activePeriod;
    return std::clamp<Time>(std::min(now, until) - std::max(previous, *lastInput), 0, maxElapsed);
  }
};
}  // namespace gpui::profiling
