#pragma once
#include <gpui/styled.h>

#include <span>

namespace gpui::styled_reflection {
struct Method {
  std::string_view name;
  Styled& (Styled::*apply)();
  Styled& invoke(Styled& builder) const { return (builder.*apply)(); }
};
std::span<const Method> methods();
inline const Method* find_method(std::string_view name) {
  for (auto& method : methods())
    if (method.name == name)
      return &method;
  return nullptr;
}
}  // namespace gpui::styled_reflection
