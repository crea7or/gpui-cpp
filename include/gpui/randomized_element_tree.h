#pragma once
#include <gpui/testing.h>

#include <unordered_set>

namespace gpui {
enum class TreeTopology { wide, deep, mixed, narrow };
inline bool is_tall(TreeTopology t) {
  return t == TreeTopology::deep || t == TreeTopology::narrow;
}
enum class TreePaint { plain, paths, controls, workspace, oracle };
struct RandomizedElementTreeConfig {
  uint64_t seed;
  size_t element_count;
  TreeTopology topology;
  double entity_density = 0, handler_density = 0, animation_density = 0;
  bool cached = false, deferred = false, hover = false;
  TreePaint paint = TreePaint::paths;
  RandomizedElementTreeConfig(uint64_t n, size_t count)
      : seed(n), element_count(count), topology(static_cast<TreeTopology>(n % 4)) {}
  static double density(double value) {
    if (!(value >= 0 && value <= 1))
      throw std::invalid_argument("invalid tree density");
    return value;
  }
  RandomizedElementTreeConfig& with_entity_density(double v) {
    entity_density = density(v);
    return *this;
  }
  RandomizedElementTreeConfig& with_handler_density(double v) {
    handler_density = density(v);
    return *this;
  }
  RandomizedElementTreeConfig& with_animation_density(double v) {
    animation_density = density(v);
    return *this;
  }
  RandomizedElementTreeConfig& with_cached_views(bool v) {
    cached = v;
    return *this;
  }
  RandomizedElementTreeConfig& with_deferred_views(bool v) {
    deferred = v;
    return *this;
  }
  RandomizedElementTreeConfig& with_hover_styles(bool v) {
    hover = v;
    return *this;
  }
  RandomizedElementTreeConfig& with_paint(TreePaint v) {
    paint = v;
    return *this;
  }
  RandomizedElementTreeConfig& with_paths(bool v) { return with_paint(v ? TreePaint::paths : TreePaint::plain); }
  RandomizedElementTreeConfig& with_topology(TreeTopology v) {
    topology = v;
    return *this;
  }
  static RandomizedElementTreeConfig controls(uint64_t seed, size_t count) {
    return RandomizedElementTreeConfig(seed, count)
        .with_topology(TreeTopology::mixed)
        .with_entity_density(.25)
        .with_handler_density(.2)
        .with_hover_styles(true)
        .with_paint(TreePaint::controls);
  }
  static RandomizedElementTreeConfig workspace(uint64_t seed, size_t count) {
    return RandomizedElementTreeConfig(seed, count)
        .with_topology(TreeTopology::wide)
        .with_entity_density(.25)
        .with_handler_density(.35)
        .with_hover_styles(true)
        .with_paint(TreePaint::workspace);
  }
  static RandomizedElementTreeConfig oracle(uint64_t seed) {
    return RandomizedElementTreeConfig(seed, 16)
        .with_paint(TreePaint::oracle)
        .with_deferred_views(true)
        .with_entity_density(.6)
        .with_handler_density(.3)
        .with_hover_styles(true);
  }
};
class RandomizedElementTreeBounds {
  size_t low, high;
  std::vector<TreeTopology> shapes{TreeTopology::wide, TreeTopology::deep, TreeTopology::mixed, TreeTopology::narrow};
  std::pair<double, double> entities{}, handlers{};
  static auto range(double a, double b) {
    if (a > b)
      throw std::invalid_argument("reversed density interval");
    return std::pair{RandomizedElementTreeConfig::density(a), RandomizedElementTreeConfig::density(b)};
  }

 public:
  RandomizedElementTreeBounds(size_t first, size_t last) : low(first), high(last) {
    if (low > high)
      throw std::invalid_argument("reversed tree bounds");
  }
  auto& with_entity_density(double a, double b) {
    entities = range(a, b);
    return *this;
  }
  auto& with_handler_density(double a, double b) {
    handlers = range(a, b);
    return *this;
  }
  auto& with_topologies(std::vector<TreeTopology> values) {
    if (values.empty())
      throw std::invalid_argument("empty topology selection");
    shapes = std::move(values);
    return *this;
  }
  template <class R>
  RandomizedElementTreeConfig sample(R& rng) const {
    auto seed = std::uniform_int_distribution<uint64_t>{}(rng);
    RandomizedElementTreeConfig config(seed, std::uniform_int_distribution<size_t>(low, high)(rng));
    config.topology = shapes[std::uniform_int_distribution<size_t>(0, shapes.size() - 1)(rng)];
    config.entity_density = std::uniform_real_distribution<double>(entities.first, entities.second)(rng);
    config.handler_density = std::uniform_real_distribution<double>(handlers.first, handlers.second)(rng);
    return config;
  }
};
struct RandomizedElementTreeSnapshot {
  struct Node {
    Element element;
    bool entity, handler, animated;
    size_t depth;
  };
  RandomizedElementTreeConfig config;
  std::mt19937_64 rng;
  std::vector<Node> nodes;
  Id next = 2;
  bool shared = false;
  size_t descendant_count() const { return nodes.size(); }
  size_t entity_count() const {
    return std::count_if(nodes.begin(), nodes.end(), [](auto& n) {
      return n.entity;
    });
  }
  size_t handler_count() const {
    return std::count_if(nodes.begin(), nodes.end(), [](auto& n) {
      return n.handler;
    });
  }
  std::vector<Id> element_ids() const {
    std::vector<Id> result;
    for (auto& n : nodes)
      result.push_back(n.element.id);
    return result;
  }
  size_t max_depth() const {
    size_t depth = 0;
    for (auto& n : nodes)
      depth = std::max(depth, n.depth);
    return depth;
  }
};
class RandomizedElementTree : public View {
  using Snapshot = RandomizedElementTreeSnapshot;
  Snapshot state;
  std::map<Id, Entity<Id>> entities;
  std::shared_ptr<size_t> clicks = std::make_shared<size_t>(0);
  std::optional<Scene> cache;
  Size lastSize{};
  bool phase = false;
  size_t pick(size_t count) { return std::uniform_int_distribution<size_t>(0, count - 1)(state.rng); }
  bool chance(double fraction) { return std::bernoulli_distribution(fraction)(state.rng); }
  explicit RandomizedElementTree(Snapshot s) : state(std::move(s)) {
    std::map<Id, size_t> seen{{1, 0}};
    for (const auto& node : state.nodes) {
      auto id = node.element.id;
      auto parent = node.element.parent;
      if (!id || id >= state.next || !seen.contains(parent) || node.depth != seen.at(parent) + 1 ||
          !seen.emplace(id, node.depth).second)
        throw std::invalid_argument("invalid tree snapshot");
    }
  }

 public:
  explicit RandomizedElementTree(RandomizedElementTreeConfig config) : state{config, std::mt19937_64(config.seed), {}} {
    state.nodes.reserve(config.element_count);
    for (size_t i = 0; i < config.element_count; ++i)
      insert_child();
  }
  RandomizedElementTree(uint64_t seed, size_t count)
      : RandomizedElementTree(RandomizedElementTreeConfig(seed, count)) {}
  static RandomizedElementTree from_snapshot(Snapshot snapshot) { return RandomizedElementTree(std::move(snapshot)); }
  static RandomizedElementTree from_snapshot_with_entities(Snapshot snapshot, App& app) {
    auto tree = from_snapshot(std::move(snapshot));
    tree.bind_entities(app);
    return tree;
  }
  void bind_entities(App& app) {
    for (auto& n : state.nodes)
      if (n.entity && !entities.contains(n.element.id))
        entities.try_emplace(n.element.id, app, n.element.id);
  }
  Snapshot snapshot() const { return state; }
  size_t click_count() const { return *clicks; }
  Id insert_child() {
    cache.reset();
    auto& nodes = state.nodes;
    auto& cfg = state.config;
    size_t parent = 0;
    if (cfg.topology == TreeTopology::mixed)
      parent = pick(nodes.size() + 1);
    else if (cfg.topology == TreeTopology::deep || (cfg.topology == TreeTopology::narrow && chance(.9)))
      parent = nodes.size();
    if (state.next == UINT64_MAX)
      throw std::overflow_error("tree id");
    Element e{state.next++, {0, 0, 22, 18}, ""};
    e.parent = parent ? nodes[parent - 1].element.id : 1;
    e.color = static_cast<uint32_t>(state.rng() & 0xffffff);
    if (cfg.hover)
      e.hoverColor = e.color ^ 0xffffff;
    if (cfg.paint == TreePaint::controls || cfg.paint == TreePaint::workspace)
      e.text = std::to_string(e.id);
    if (cfg.paint == TreePaint::paths)
      e.corners = Corners{2, 6, 1, 4};
    if (cfg.paint == TreePaint::oracle)
      e.borderWidth = 1;
    size_t depth = parent ? nodes[parent - 1].depth + 1 : 1;
    nodes.push_back(
        {std::move(e), chance(cfg.entity_density), chance(cfg.handler_density), chance(cfg.animation_density), depth});
    cfg.element_count = nodes.size();
    return nodes.back().element.id;
  }
  std::optional<Id> random_element_id() {
    if (state.nodes.empty())
      return {};
    return state.nodes[pick(state.nodes.size())].element.id;
  }
  std::optional<Id> remove_child() {
    auto selected = random_element_id();
    if (!selected)
      return {};
    cache.reset();
    std::unordered_set<Id> removed{*selected};
    for (auto& n : state.nodes)
      if (removed.contains(n.element.parent))
        removed.insert(n.element.id);
    std::erase_if(state.nodes, [&](auto& n) {
      return removed.contains(n.element.id);
    });
    for (auto id : removed)
      entities.erase(id);
    state.config.element_count = state.nodes.size();
    return selected;
  }
  void alternate_element_color(Id id) {
    for (auto& n : state.nodes)
      if (n.element.id == id) {
        n.element.color ^= 0xffffff;
        cache.reset();
        return;
      }
    throw std::out_of_range("tree element");
  }
  void toggle_shared_style() {
    state.shared = !state.shared;
    cache.reset();
  }
  void resize_control() {
    if (state.nodes.empty())
      return;
    auto& box = state.nodes[pick(state.nodes.size())].element.bounds;
    box.w = box.w == 22 ? 36.f : 22.f;
    cache.reset();
  }
  void churn_element_ids() {
    if (UINT64_MAX - state.next < state.nodes.size())
      throw std::overflow_error("tree id");
    std::map<Id, Id> ids{{1, 1}};
    for (auto& node : state.nodes) {
      auto& e = node.element;
      e.parent = ids.at(e.parent);
      ids.emplace(e.id, state.next);
      e.id = state.next++;
    }
    cache.reset();
    entities.clear();
  }
  void recolor_children(size_t count, bool contiguous = true) {
    count = std::min(count, state.nodes.size());
    if (!count)
      return;
    auto first = pick(state.nodes.size() - count + 1);
    std::vector<Id> ids;
    if (!contiguous) {
      ids = state.element_ids();
      std::shuffle(ids.begin(), ids.end(), state.rng);
    }
    for (size_t i = 0; i < count; ++i) {
      if (contiguous)
        state.nodes[first + i].element.color ^= 0xffffff;
      else
        alternate_element_color(ids[i]);
    }
    cache.reset();
  }
  enum class Mutation { insert, remove, color, resize, style, churn };
  void apply_mutation(Mutation m) {
    switch (m) {
      case Mutation::insert:
        insert_child();
        break;
      case Mutation::remove:
        remove_child();
        break;
      case Mutation::color:
        recolor_children(1);
        break;
      case Mutation::resize:
        resize_control();
        break;
      case Mutation::style:
        toggle_shared_style();
        break;
      case Mutation::churn:
        churn_element_ids();
        break;
    }
  }
  Mutation apply_random_mutation() {
    auto kind = static_cast<Mutation>(pick(6));
    apply_mutation(kind);
    return kind;
  }
  Mutation mutate() { return apply_random_mutation(); }
  void control_update(size_t step) {
    if (step % 2)
      resize_control();
    else
      recolor_children(1);
  }
  void workspace_update(size_t step) { recolor_children(4, step % 2 == 0); }
  bool animating() const override {
    return std::any_of(state.nodes.begin(), state.nodes.end(), [](auto& n) {
      return n.animated;
    });
  }
  void tick(Tick time) override {
    bool next = (time.count() / 100) % 2 != 0;
    if (phase != next) {
      phase = next;
      cache.reset();
    }
  }
  Scene render(float w, float h, Id) override {
    if (cache && lastSize == Size{w, h})
      return *cache;
    Scene result;
    result.add({1, {0, 0, w, h}, ""});
    size_t i = 0;
    for (auto& n : state.nodes) {
      auto e = n.element;
      const float columns = std::max(1.f, std::floor(w / 40));
      e.bounds.x = 40 * std::fmod(float(i), columns);
      e.bounds.y = 20 * std::floor(float(i) / columns);
      ++i;
      if (state.shared)
        e.borderWidth += 2;
      if (n.animated && phase)
        e.opacity = .5f;
      if (n.handler)
        e.on_click([count = clicks](const Event&) {
          ++*count;
        });
      if (state.config.deferred && n.entity)
        result.defer(std::move(e));
      else
        result.add(std::move(e));
    }
    if (state.config.cached) {
      cache = result;
      lastSize = {w, h};
    }
    return result;
  }
  void event(const Event&, Id) override {}
};
}  // namespace gpui
