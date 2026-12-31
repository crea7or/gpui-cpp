#pragma once
#include <gpui/key_dispatch.h>

#include <cctype>
#include <sstream>
namespace gpui {
class KeyContext {
 public:
  struct Entry {
    std::string key;
    std::optional<std::string> value;
    bool operator==(const Entry&) const = default;
  };

 private:
  std::vector<Entry> entries;

 public:
  static KeyContext new_with_defaults(std::string os) {
    KeyContext result;
    result.set("os", std::move(os));
    return result;
  }
  const Entry* primary() const {
    for (const auto& e : entries)
      if (!e.value)
        return &e;
    return nullptr;
  }
  std::vector<Entry> secondary() const {
    auto first = primary();
    std::vector<Entry> result;
    for (auto& e : entries)
      if (&e != first)
        result.push_back(e);
    return result;
  }
  bool is_empty() const { return entries.empty(); }
  void clear() { entries.clear(); }
  bool contains(std::string_view key) const {
    return std::any_of(entries.begin(), entries.end(), [&](auto& e) {
      return e.key == key;
    });
  }
  std::optional<std::string> get(std::string_view key) const {
    for (auto& e : entries)
      if (e.key == key)
        return e.value;
    return {};
  }
  void add(std::string key) {
    if (!contains(key))
      entries.push_back({std::move(key), {}});
  }
  void set(std::string key, std::string value) {
    if (!contains(key))
      entries.push_back({std::move(key), std::move(value)});
  }
  void extend(const KeyContext& other) {
    for (auto& e : other.entries)
      if (!contains(e.key))
        entries.push_back(e);
  }
  static KeyContext parse(std::string_view s) {
    KeyContext result;
    auto skip = [&] {
      while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())))
        s.remove_prefix(1);
    };
    auto id = [&] {
      size_t i = 0;
      for (unsigned char c : s) {
        if (c < 128 && !std::isalnum(c) && c != '-' && c != '_')
          break;
        ++i;
      }
      if (!i)
        throw std::invalid_argument("expected key context identifier");
      std::string word(s.substr(0, i));
      s.remove_prefix(i);
      skip();
      return word;
    };
    skip();
    while (!s.empty()) {
      auto key = id();
      if (s.starts_with('=')) {
        s.remove_prefix(1);
        skip();
        result.set(std::move(key), id());
      } else
        result.add(std::move(key));
    }
    return result;
  }
  std::string tags() const {
    std::string result;
    for (auto& e : entries) {
      if (!result.empty())
        result += ' ';
      result += e.key;
      if (e.value)
        result += '=' + *e.value;
    }
    return result;
  }
};
struct ContextTerm {
  std::string op, value;
  std::vector<ContextTerm> nodes;
  bool operator==(const ContextTerm&) const = default;
  std::string display() const {
    if (op.empty())
      return value;
    std::string out;
    for (auto& n : nodes) {
      if (op == "!")
        out += "!";
      else if (!out.empty())
        out += " " + op + " ";
      bool parens = (n.op != op && (n.op == "&&" || n.op == "||" || n.op == ">")) ||
                    (op == ">" && n.op == ">" && &n != &nodes.front());
      out += parens ? "(" + n.display() + ")" : n.display();
    }
    return out;
  }
  static ContextTerm parse(std::string_view s, unsigned depth = 0) {
    constexpr unsigned maxDepth = 64, maxLength = 4096;
    if (depth > maxDepth || s.size() > maxLength)
      throw std::invalid_argument("context depth");
    while (!s.empty() && s.front() == ' ')
      s.remove_prefix(1);
    while (!s.empty() && s.back() == ' ')
      s.remove_suffix(1);
    if (s.empty())
      throw std::invalid_argument("missing term");
    for (std::string_view op : {"||", "&&", ">", "==", "!="}) {
      int level = 0;
      size_t pos = 0;
      ContextTerm node{std::string(op), {}, {}};
      for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '(')
          ++level;
        if (s[i] == ')' && --level < 0)
          throw std::invalid_argument("context parentheses");
        if (!level && s.substr(i).starts_with(op)) {
          node.nodes.push_back(parse(s.substr(pos, i - pos), depth + 1));
          pos = i + op.size();
          i = pos - 1;
        }
      }
      if (level)
        throw std::invalid_argument("context parentheses");
      if (pos) {
        node.nodes.push_back(parse(s.substr(pos), depth + 1));
        return node;
      }
    }
    if (s.front() == '!')
      return {"!", {}, {parse(s.substr(1), depth + 1)}};
    if (s.front() == '(' && s.back() == ')')
      return parse(s.substr(1, s.size() - 2), depth + 1);
    if (s.find_first_of(" ()&|=!") != s.npos)
      throw std::invalid_argument("bad identifier");
    return {{}, std::string(s), {}};
  }
  bool covers(const ContextTerm& b) const {
    auto any = [](auto& list, auto f) {
      return std::any_of(list.begin(), list.end(), f);
    };
    if (*this == b)
      return true;
    if (b.op == "||")
      return !any(b.nodes, [&](auto& t) {
        return !covers(t);
      });
    if (op == "&&")
      return !any(nodes, [&](auto& t) {
        return !t.covers(b);
      });
    if (op == "||")
      return any(nodes, [&](auto& t) {
        return t.covers(b);
      });
    if (b.op == "&&")
      return any(b.nodes, [&](auto& t) {
        return covers(t);
      });
    if (b.op == ">" && op != ">")
      return covers(b.nodes.back());
    return false;
  }
};
class KeyBindingContextPredicate {
  std::string expression;
  explicit KeyBindingContextPredicate(std::string value) : expression(std::move(value)) {}

 public:
  static KeyBindingContextPredicate parse(std::string text) {
    if (text.empty())
      throw std::invalid_argument("empty predicate");
    (void)matches_context(text, {});
    return KeyBindingContextPredicate(std::move(text));
  }
  bool eval(std::span<const KeyContext> contexts) const {
    std::string tags;
    for (auto& context : contexts) {
      if (!tags.empty())
        tags += " > ";
      tags += context.tags();
    }
    return matches_context(expression, tags);
  }
  std::optional<size_t> depth_of(std::span<const KeyContext> contexts) const {
    for (;;) {
      if (eval(contexts))
        return contexts.size();
      if (contexts.empty())
        return {};
      contexts = contexts.first(contexts.size() - 1);
    }
  }
  bool is_superset(const KeyBindingContextPredicate& other) const {
    return ContextTerm::parse(expression).covers(ContextTerm::parse(other.expression));
  }
};
inline std::string context_tags(std::string_view input) {
  std::vector<std::string> tags;
  std::istringstream stream{std::string(input)};
  std::string key;
  while (stream >> key) {
    stream >> std::ws;
    if (stream.peek() == '=') {
      stream.get();
      std::string value;
      if (!(stream >> value))
        throw std::invalid_argument("context value");
      key += "=" + value;
    } else if (key.ends_with('=')) {
      std::string value;
      if (!(stream >> value))
        throw std::invalid_argument("context value");
      key += value;
    }
    if (std::find(tags.begin(), tags.end(), key) == tags.end())
      tags.push_back(key);
  }
  std::string result;
  for (auto& t : tags) {
    if (!result.empty())
      result += ' ';
    result += t;
  }
  return result;
}
struct ShortcutQuery {
  std::vector<Id> exact, longer;
  ShortcutQuery(const Keymap& map, std::string_view context, std::initializer_list<Stroke> keys) {
    for (size_t index : map.available(context, {keys.begin(), keys.size()})) {
      auto& b = map.bindings[index];
      auto count = b.second ? 2 + b.tail.size() : 1;
      (count == keys.size() ? exact : longer).push_back(b.action);
    }
  }
};
struct ModifierDispatcher : KeyDispatch {
  ModifierTap tap;
  bool active = true;
  std::function<void(unsigned)> observe;
  void activate(bool value) {
    if (active != value)
      tap.cancel();
    active = value;
  }
  void drag() {
    tap.cancel();
    keyboard = false;
  }
  bool modifiers(unsigned mask, Tick time = {}) {
    if (!active)
      return false;
    auto released = tap.update(mask);
    if (!released)
      return false;
    constexpr unsigned shiftKey = 16, controlKey = 17, altKey = 18;
    unsigned key = *released == 1 ? shiftKey : *released == 2 ? controlKey : altKey;
    Event e{Kind::key_down};
    e.code = key;
    bool taken = send(e, time);
    if (observe)
      observe(key);
    return taken;
  }
};
}  // namespace gpui