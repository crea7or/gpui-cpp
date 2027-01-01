// Checks that timers, subscriptions, atlas tiles and undo steps release what
// they no longer need. Counts live bytes through the global allocator.
#include <gpui/graphics.h>
#include <gpui/runtime.h>
#include <gpui/text.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <new>
#include <random>
#include <string>
using namespace gpui;
namespace {
std::atomic<size_t> liveBytes = 0;
// malloc returns this alignment too. Keep it after the size header.
constexpr size_t prefix = __STDCPP_DEFAULT_NEW_ALIGNMENT__;
static_assert(prefix >= sizeof(size_t));
void* allocate(size_t bytes) {
  auto* block = static_cast<std::byte*>(std::malloc(bytes + prefix));
  if (!block)
    throw std::bad_alloc();
  *reinterpret_cast<size_t*>(block) = bytes;
  liveBytes += bytes;
  return block + prefix;
}
void release(void* memory) noexcept {
  if (!memory)
    return;
  auto* block = static_cast<std::byte*>(memory) - prefix;
  liveBytes -= *reinterpret_cast<size_t*>(block);
  std::free(block);
}
}  // namespace
void* operator new(size_t bytes) {
  return allocate(bytes);
}
void* operator new[](size_t bytes) {
  return allocate(bytes);
}
void operator delete(void* memory) noexcept {
  release(memory);
}
void operator delete[](void* memory) noexcept {
  release(memory);
}
void operator delete(void* memory, size_t) noexcept {
  release(memory);
}
void operator delete[](void* memory, size_t) noexcept {
  release(memory);
}
namespace {
void require(bool ok, const std::string& message) {
  if (!ok)
    throw std::runtime_error(message);
}
// Bytes added since construction. Negative growth counts as zero.
struct Growth {
  size_t start = liveBytes;
  size_t bytes() const {
    const size_t now = liveBytes;
    return now > start ? now - start : 0;
  }
};
void alignment() {
  for (size_t bytes : {size_t(1), sizeof(size_t), size_t(100)}) {
    auto* memory = operator new(bytes);
    const auto address = reinterpret_cast<std::uintptr_t>(memory);
    operator delete(memory);
    require(address % __STDCPP_DEFAULT_NEW_ALIGNMENT__ == 0, "misaligned allocation");
  }
}
void timers() {
  constexpr auto hour = Tick(3600000);
  App app;
  auto payload = [](std::weak_ptr<int>& seen) {
    auto value = std::make_shared<int>(1);
    seen = value;
    return [value] {};
  };
  std::weak_ptr<int> first, second;
  Timer timer;
  timer.schedule(app, hour, payload(first));
  require(!first.expired() && app.timeout({}) == hour, "waiting timer keeps its callback");
  timer.cancel();
  require(first.expired(), "cancelled timer releases its callback");
  require(app.timeout({}) == Tick::max(), "cancelled timer leaves nothing to wake for");
  timer.cancel();
  {
    Timer scoped;
    scoped.schedule(app, hour, payload(first));
    timer.schedule(app, hour, payload(second));
  }
  require(first.expired() && !second.expired(), "destroyed timer releases only its own callback");
  timer.schedule(app, Tick(5), payload(first));
  require(second.expired() && !first.expired(), "restarted timer releases the earlier callback");
  timer.cancel();

  Growth growth;
  for (int i = 0; i < 1000; ++i)
    timer.schedule(app, hour, [data = std::vector<char>(10000)] {
      (void)data;
    });
  require(growth.bytes() < 20000, "restarted timer holds one callback");
  timer.cancel();

  // Timers with the same due time still run in the order they were scheduled.
  std::string order;
  Timer a, b, c;
  a.schedule(app, Tick(10), [&] {
    order += 'a';
  });
  b.schedule(app, Tick(10), [&] {
    order += 'b';
  });
  c.schedule(app, Tick(10), [&] {
    order += 'c';
  });
  b.cancel();
  app.defer(
      [&] {
        order += 'd';
      },
      Tick(10));
  require(!app.pump(Tick(9)) && app.pump(Tick(10)) && order == "acd", "timer order");

  // A callback may restart, cancel or destroy the timer that runs it.
  int runs = 0;
  std::function<void()> again = [&] {
    if (++runs < 3)
      timer.schedule(app, Tick(10), [&] {
        again();
      });
    else
      timer.cancel();
  };
  timer.schedule(app, Tick(10), [&] {
    again();
  });
  app.pump(Tick(10));
  require(runs == 3 && app.timeout({}) == Tick::max(), "timer restarted by its callback");
  auto owned = std::make_unique<Timer>();
  owned->schedule(app, Tick(10), [&, text = std::string(100, 'x')] {
    owned.reset();
    require(text.size() == 100, "running callback stays alive");
  });
  app.pump(Tick(10));
  require(!owned, "timer destroyed by its callback");

  // A callback may also own the timer that waits to run it.
  auto loop = [&](std::weak_ptr<Timer>& seen) {
    auto self = std::make_shared<Timer>();
    seen = self;
    auto* raw = self.get();
    raw->schedule(app, hour, [self] {});
    return raw;
  };
  std::weak_ptr<Timer> cycle;
  loop(cycle)->cancel();
  require(cycle.expired(), "cancel destroys a timer owned by its callback");
  std::weak_ptr<int> replaced;
  loop(cycle)->schedule(app, hour, payload(replaced));
  require(cycle.expired() && replaced.expired(), "restart destroys a timer owned by its callback");

  // The timer may outlive the application and its queue.
  Timer survivor;
  {
    App closing;
    survivor.schedule(closing, hour, payload(first));
  }
  require(first.expired(), "application releases waiting timers");
  survivor.cancel();
  survivor.schedule(app, Tick(10), payload(first));
  require(!first.expired(), "timer moves to another application");
}
void subscriptions() {
  App app;
  std::string order;
  std::vector<std::shared_ptr<Job>> kept;
  {
    Entity<int> entity(app, 1);
    Growth growth;
    for (int i = 0; i < 100000; ++i) {
      auto dropped = entity.on_release(app, [&]() noexcept {
        order += '!';
      });
      if (i % 20000 == 0)
        kept.push_back(entity.on_release(app, [&order, name = char('a' + i / 20000)]() noexcept {
          order += name;
        }));
    }
    require(growth.bytes() < 10000, "dropped release subscriptions are reclaimed");
    // Many active subscriptions must not make each new one rescan the list.
    for (int i = 0; i < 100000; ++i)
      kept.push_back(entity.on_release(app, []() noexcept {}));
  }
  require(order == "abcde", "active release subscriptions run in order");
}
void atlas() {
  constexpr size_t tileBytes = 4 * 4 * 4;
  auto tile = [](unsigned char value) {
    return [value]() -> Bitmap {
      return std::make_shared<Image>(4, 4, std::vector<unsigned char>(tileBytes, value));
    };
  };
  auto name = [](int i) {
    return "tile " + std::to_string(i);
  };
  SpriteAtlas atlas(4);
  std::vector<AtlasTile> tiles;
  for (int i = 0; i <= 50; ++i)
    tiles.push_back(atlas.insert(name(i), TextureKind::mask, tile(static_cast<unsigned char>(i))));
  require(!atlas.overflow_limit() && atlas.overflow_bytes() == 50 * tileBytes, "tiles are unlimited by default");
  for (int i = 0; i <= 50; ++i)
    require(atlas.extract(tiles[size_t(i)])->bgra[0] == i, "unlimited tiles stay valid");

  // Tile 0 lives on the page, so the limit never drops it.
  atlas.take_glyphs_invalidated();
  require(atlas.insert(name(7), TextureKind::mask, {}).id == tiles[7].id, "request an old tile");
  atlas.set_overflow_limit(3 * tileBytes);
  require(atlas.overflow_bytes() == 3 * tileBytes && atlas.texture_bytes() == 4 * tileBytes, "limit applies at once");
  for (int i = 0; i <= 50; ++i)
    require(atlas.valid(tiles[size_t(i)]) == (i == 0 || i == 7 || i >= 49), "limit drops the oldest requests");
  require(atlas.take_glyphs_invalidated() && !atlas.contains(name(20)), "dropped glyphs are reported");
  bool expired = false;
  try {
    atlas.extract(tiles[20]);
  } catch (const std::out_of_range&) {
    expired = true;
  }
  require(expired, "dropped tile is expired");
  auto again = atlas.insert(name(20), TextureKind::mask, tile(99));
  require(atlas.extract(again)->bgra[0] == 99 && atlas.extract(tiles[0])->bgra[0] == 0, "dropped tile loads again");
  require(!atlas.valid(tiles[49]) && atlas.valid(tiles[50]) && atlas.valid(tiles[7]), "insertion keeps the limit");

  require(atlas.remove(name(20)) && atlas.overflow_bytes() == 2 * tileBytes, "removal updates the total");
  auto large = atlas.insert("large", TextureKind::color, [] {
    return std::make_shared<Image>(16, 16, std::vector<unsigned char>(1024, 5));
  });
  require(atlas.valid(large) && atlas.overflow_bytes() == 1024, "latest tile stays even above the limit");
  atlas.set_overflow_limit({});
  for (int i = 100; i < 110; ++i)
    atlas.insert(name(i), TextureKind::color, tile(1));
  require(atlas.valid(large) && atlas.overflow_bytes() == 1024 + 10 * tileBytes, "limit can be removed");
  atlas.clear();
  require(!atlas.overflow_bytes() && !atlas.valid(large), "clear releases every tile");

  SpriteAtlas bounded(4);
  bounded.set_overflow_limit(64 * 1024);
  Growth growth;
  for (int i = 0; i < 5000; ++i)
    bounded.insert(name(i), TextureKind::color, [] {
      return std::make_shared<Image>(32, 32, std::vector<unsigned char>(4096));
    });
  require(growth.bytes() < 128 * 1024, "limited atlas stays small");
}
// Supports insertion into its active layout, like an incremental text engine.
struct Engine final : TextSystem {
  struct Live final : TextLayout {
    std::unique_ptr<TextLayout> value;
    explicit Live(std::unique_ptr<TextLayout> next) : value(std::move(next)) {}
    Rect bounds() const override { return value->bounds(); }
    float baseline() const override { return value->baseline(); }
    std::string_view original_text() const override { return value->original_text(); }
    const std::vector<size_t>& stops() const override { return value->stops(); }
    Rect caret(size_t offset) const override { return value->caret(offset); }
    size_t hit(float x, float y) const override { return value->hit(x, y); }
    std::vector<Rect> selection(size_t first, size_t last) const override { return value->selection(first, last); }
  };
  struct Insertion final : PreparedInsertion {
    Live& target;
    std::unique_ptr<TextLayout> next;
    Insertion(Live& layout, std::unique_ptr<TextLayout> value, size_t end) : target(layout), next(std::move(value)) {
      caret = end;
    }
    void publish() noexcept override { target.value.swap(next); }
  };
  NoopTextSystem base;
  bool incremental = false, fail = false;
  size_t inserted = 0;
  std::unique_ptr<TextLayout> shape(const std::string& text, float width, bool wrap, float size, bool rtl) override {
    if (fail)
      throw std::runtime_error("shape failed");
    return std::make_unique<Live>(base.shape(text, width, wrap, size, rtl));
  }
  std::unique_ptr<PreparedInsertion> prepare_insert(TextLayout& layout, size_t at, const std::string& text) override {
    if (!incremental)
      return {};
    ++inserted;
    auto next = std::string(layout.original_text()).insert(at, text);
    return std::make_unique<Insertion>(static_cast<Live&>(layout), base.shape(next, 1, true), at + text.size());
  }
};
void undo_memory() {
  const std::string text(100000, 'a');
  for (bool incremental : {false, true}) {
    Engine engine;
    engine.incremental = incremental;
    TextClient client(engine, 100, text);
    client.select({5, 5});
    Growth growth;
    for (int i = 0; i < 100; ++i)
      client.commit("b");
    require(growth.bytes() < 2000000, "undo steps keep only the change");
    int steps = 0;
    while (client.undo())
      ++steps;
    require(steps == 100 && client.text() == text && client.selection() == TextRange{5, 5}, "undo every step");
    require(growth.bytes() < 2000000, "redo steps keep only the change");
    while (client.redo())
      --steps;
    require(!steps && client.text() == std::string(5, 'a') + std::string(100, 'b') + text.substr(5), "redo every step");
  }
}
// Runs random edits beside a model that stores a full copy for every step.
struct History {
  struct Snapshot {
    std::string text;
    TextRange selected;
    bool reversed = false;
    bool operator==(const Snapshot&) const = default;
  };
  Engine engine;
  TextClient client;
  std::vector<Snapshot> undo, redo;
  std::optional<Snapshot> original;
  bool grouping = false, grouped = false;
  std::mt19937 random;
  History(unsigned seed, size_t length, bool incremental)
      : client(engine, 100, std::string(length, '-')), random(seed) {
    engine.incremental = incremental;
  }
  Snapshot now() const { return {client.text(), client.selection(), client.selection_reversed()}; }
  size_t pick(size_t count) { return random() % count; }
  size_t boundary() {
    // Stay near the start, so edits often touch or overlap earlier ones.
    auto& stops = client.shaped().stops();
    return stops[pick(std::min<size_t>(stops.size(), 24))];
  }
  TextRange range() {
    auto a = boundary(), b = boundary();
    return {std::min(a, b), std::max(a, b)};
  }
  std::string input() {
    constexpr std::array<const char*, 7> samples{
        "x", "yz", "\xc3\xa9", "\xe6\xbc\xa2\xe5\xad\x97", "", "line\n", "\xf0\x9f\x9a\x80"};
    return samples.at(pick(samples.size()));
  }
  void end_group() { grouping = grouped = false; }
  void edited(Snapshot before, bool merge) {
    if (!merge) {
      if (undo.size() == 100)
        undo.erase(undo.begin());
      undo.push_back(original ? std::move(*original) : std::move(before));
    }
    grouped = grouping;
    redo.clear();
    original.reset();
  }
  void restored(std::vector<Snapshot>& from, std::vector<Snapshot>& to, Snapshot before) {
    to.push_back(std::move(before));
    require(now() == from.back(), "restored text and selection");
    from.pop_back();
    end_group();
  }
  void cancelled() {
    require(now() == *original, "cancelled composition");
    original.reset();
  }
  void step() {
    auto before = now();
    switch (pick(16)) {
      case 0:
      case 1:
      case 2:
      case 3: {
        const bool merge = grouping && grouped && !original;
        client.commit(input());
        edited(std::move(before), merge);
        break;
      }
      case 4:
        if (!original) {
          auto a = boundary(), b = boundary();
          client.select_with_anchor(a, b);
          end_group();
        }
        break;
      case 5:
        client.begin_edit_group();
        grouping = true;
        grouped = false;
        break;
      case 6:
        client.end_edit_group();
        end_group();
        break;
      case 7:
      case 8:
        client.mark(input());
        if (!original)
          original = std::move(before);
        end_group();
        break;
      case 9:
        if (client.composition()) {
          client.unmark();
          edited(std::move(before), false);
          end_group();
        }
        break;
      case 10:
        client.cancel();
        if (original)
          cancelled();
        break;
      case 11:
      case 12: {
        require(client.can_undo() == (original || !undo.empty()), "can undo");
        const bool changed = client.undo();
        require(changed == (original || !undo.empty()), "undo result");
        if (original)
          cancelled();
        else if (changed)
          restored(undo, redo, std::move(before));
        break;
      }
      case 13: {
        require(client.can_redo() == (!original && !redo.empty()), "can redo");
        if (client.redo())
          restored(redo, undo, std::move(before));
        break;
      }
      case 14:
        if (original) {
          client.backspace();
          cancelled();
        } else {
          const bool forward = pick(2) == 1;
          forward ? client.delete_forward() : client.backspace();
          const bool nothing = before.selected.first == before.selected.last &&
                               before.selected.first == (forward ? before.text.size() : 0);
          if (!nothing)
            edited(std::move(before), false);
        }
        break;
      default:
        if (!original) {
          auto target = range();
          client.replace_utf16(client.to_utf16(target), input());
          edited(std::move(before), false);
          end_group();
        } else {
          // A failed edit must leave the history as it was.
          engine.fail = true;
          bool failed = false;
          try {
            client.commit("lost");
          } catch (const std::runtime_error&) {
            failed = true;
          }
          engine.fail = false;
          require(failed && now() == before, "failed edit");
        }
    }
  }
  void run(int count) {
    for (int i = 0; i < count; ++i)
      step();
    if (original) {
      client.cancel();
      cancelled();
    }
    while (!undo.empty()) {
      auto before = now();
      require(client.undo(), "drain undo");
      restored(undo, redo, std::move(before));
    }
    while (!redo.empty()) {
      auto before = now();
      require(client.redo(), "drain redo");
      restored(redo, undo, std::move(before));
    }
  }
};
void undo_history() {
  for (unsigned seed = 1; seed <= 4; ++seed)
    History(seed, 0, false).run(4000);
  size_t inserted = 0;
  for (unsigned seed = 1; seed <= 2; ++seed) {
    History history(seed, 5000, true);
    history.run(1000);
    inserted += history.engine.inserted;
  }
  require(inserted > 50, "incremental insertion was exercised");
}
}  // namespace
int main() try {
  for (auto [name, run] : {std::pair{"alignment", alignment},
                           {"timers", timers},
                           {"subscriptions", subscriptions},
                           {"atlas", atlas},
                           {"undo memory", undo_memory},
                           {"undo history", undo_history}}) {
    run();
    std::cout << name << " passed\n";
  }
  return 0;
} catch (const std::exception& e) {
  std::cerr << e.what() << "\n";
  return 1;
}
