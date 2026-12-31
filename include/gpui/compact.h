#pragma once
#include <concepts>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
namespace gpui {
// Pointer-sized holders for members that most elements leave unset. Elements
// and layouts are created and moved in large numbers, so their size matters.
// Every copy owns its value, as it would without the holder.

// An optional value. An unset one is a null pointer.
template <class T>
class Boxed {
  std::unique_ptr<T> item;

 public:
  Boxed() = default;
  Boxed(std::nullopt_t) noexcept {}
  Boxed(const std::optional<T>& value) : item(value ? std::make_unique<T>(*value) : nullptr) {}
  Boxed(T value) : item(std::make_unique<T>(std::move(value))) {}
  Boxed(const Boxed& other) : item(other.item ? std::make_unique<T>(*other.item) : nullptr) {}
  Boxed(Boxed&&) noexcept = default;
  Boxed& operator=(const Boxed& other) {
    if (this != &other)
      *this = Boxed(other);
    return *this;
  }
  Boxed& operator=(Boxed&&) noexcept = default;
  ~Boxed() = default;
  explicit operator bool() const noexcept { return item != nullptr; }
  bool has_value() const noexcept { return item != nullptr; }
  void reset() noexcept { item.reset(); }
  friend bool operator==(const Boxed& self, std::nullopt_t) noexcept { return !self.item; }
  template <class... Args>
  T& emplace(Args&&... args) {
    item = std::make_unique<T>(std::forward<Args>(args)...);
    return *item;
  }
  T& value() & {
    if (!item)
      throw std::bad_optional_access();
    return *item;
  }
  const T& value() const& {
    if (!item)
      throw std::bad_optional_access();
    return *item;
  }
  T&& value() && { return std::move(value()); }
  template <class U>
  T value_or(U&& fallback) const& {
    return item ? *item : static_cast<T>(std::forward<U>(fallback));
  }
  template <class U>
  T value_or(U&& fallback) && {
    return item ? std::move(*item) : static_cast<T>(std::forward<U>(fallback));
  }
  void swap(Boxed& other) noexcept { item.swap(other.item); }
  // As with std::optional, these need a value.
  T& operator*() noexcept { return *item; }
  const T& operator*() const noexcept { return *item; }
  T* operator->() noexcept { return item.get(); }
  const T* operator->() const noexcept { return item.get(); }
  bool operator==(const Boxed& other) const
    requires std::equality_comparable<T>
  {
    return item && other.item ? *item == *other.item : !item && !other.item;
  }
};

// Empty text needs no allocation until a mutable buffer is requested.
class RareString {
  std::unique_ptr<std::string> item;
  std::string& edit() {
    if (!item)
      item = std::make_unique<std::string>();
    return *item;
  }
  static const std::string& none() {
    static const std::string empty;
    return empty;
  }

 public:
  RareString() = default;
  RareString(std::string value) : item(value.empty() ? nullptr : std::make_unique<std::string>(std::move(value))) {}
  RareString(const char* value) : RareString(std::string(value)) {}
  explicit RareString(std::string_view value) : RareString(std::string(value)) {}
  RareString(const RareString& other) : item(other.item ? std::make_unique<std::string>(*other.item) : nullptr) {}
  RareString(RareString&&) noexcept = default;
  RareString& operator=(const RareString& other) {
    if (this != &other)
      *this = RareString(other);
    return *this;
  }
  RareString& operator=(RareString&&) noexcept = default;
  ~RareString() = default;
  const std::string& str() const noexcept { return item ? *item : none(); }
  operator const std::string&() const noexcept { return str(); }
  bool empty() const noexcept { return !item || item->empty(); }
  size_t size() const noexcept { return item ? item->size() : 0; }
  size_t length() const noexcept { return size(); }
  const char* data() const noexcept { return str().data(); }
  char* data() { return edit().data(); }
  const char& operator[](size_t i) const { return str()[i]; }
  char& operator[](size_t i) { return edit()[i]; }
  void reserve(size_t n) {
    if (n)
      edit().reserve(n);
  }
  RareString& append(std::string_view text) {
    if (!text.empty())
      edit().append(text);
    return *this;
  }
  RareString& operator+=(std::string_view text) { return append(text); }
  RareString& operator+=(char c) {
    push_back(c);
    return *this;
  }
  void push_back(char c) { edit().push_back(c); }
  std::string substr(size_t pos = 0, size_t count = std::string::npos) const { return str().substr(pos, count); }
  size_t find(std::string_view text, size_t pos = 0) const noexcept { return str().find(text, pos); }
  void swap(RareString& other) noexcept { item.swap(other.item); }
  const char* c_str() const noexcept { return str().c_str(); }
  void clear() noexcept { item.reset(); }
  friend bool operator==(const RareString& a, const RareString& b) noexcept { return a.str() == b.str(); }
  friend bool operator==(const RareString& a, std::string_view b) noexcept { return a.str() == b; }
  // Exact matches, so that these arguments need no conversion.
  friend bool operator==(const RareString& a, const std::string& b) noexcept { return a.str() == b; }
  friend bool operator==(const RareString& a, const char* b) noexcept { return a.str() == b; }
};

// A std::function that is usually empty. Test it before wrapping it in another
// callable: a std::function made from an empty Callback is not itself empty.
template <class Signature>
class Callback;
template <class R, class... Args>
class Callback<R(Args...)> {
  using Function = std::function<R(Args...)>;
  std::unique_ptr<Function> item;

 public:
  Callback() = default;
  Callback(std::nullptr_t) {}
  template <class F>
    requires(!std::is_same_v<std::remove_cvref_t<F>, Callback> && std::is_constructible_v<Function, F>)
  Callback(F&& callable) {
    Function function(std::forward<F>(callable));
    if (function)
      item = std::make_unique<Function>(std::move(function));
  }
  Callback(const Callback& other) : item(other.item ? std::make_unique<Function>(*other.item) : nullptr) {}
  Callback(Callback&&) noexcept = default;
  Callback& operator=(const Callback& other) {
    if (this != &other)
      *this = Callback(other);
    return *this;
  }
  Callback& operator=(Callback&&) noexcept = default;
  ~Callback() = default;
  friend bool operator==(const Callback& fn, std::nullptr_t) noexcept { return !fn.item; }
  void swap(Callback& other) noexcept { item.swap(other.item); }
  const std::type_info& target_type() const noexcept { return item ? item->target_type() : typeid(void); }
  template <class T>
  T* target() noexcept {
    return item ? item->template target<T>() : nullptr;
  }
  template <class T>
  const T* target() const noexcept {
    return item ? item->template target<T>() : nullptr;
  }
  explicit operator bool() const noexcept { return item != nullptr; }
  R operator()(Args... args) const {
    if (!item)
      throw std::bad_function_call();
    return (*item)(std::forward<Args>(args)...);
  }
};
}  // namespace gpui
