#pragma once
#include <gpui/ui.h>

namespace gpui {
namespace detail {
struct DisplayFlagNames {
  static constexpr std::array<std::string_view, 2> names{"BOUNDS", "REFRESH_INTERVAL"};
};
struct PopupFlagNames {
  static constexpr std::array<std::string_view, 6> names{
      "SLIDE_X", "SLIDE_Y", "FLIP_X", "FLIP_Y", "RESIZE_X", "RESIZE_Y"};
};
template <class Descriptor>
class FlagSet {
  static constexpr unsigned mask = (1u << Descriptor::names.size()) - 1;
  uint8_t value = 0;
  explicit constexpr FlagSet(unsigned bits) : value(static_cast<uint8_t>(bits)) {}

 public:
  constexpr FlagSet() = default;
  static constexpr FlagSet all() { return FlagSet(mask); }
  static constexpr FlagSet empty() { return {}; }
  static constexpr std::optional<FlagSet> from_bits(uint8_t bits) {
    if (bits & ~mask)
      return {};
    return FlagSet(bits);
  }
  static constexpr FlagSet from_bits_truncate(uint8_t bits) { return FlagSet(bits & mask); }
  static constexpr FlagSet from_bits_retain(uint8_t bits) { return FlagSet(bits); }
  static constexpr std::optional<FlagSet> from_name(std::string_view name) {
    for (size_t i = 0; i < Descriptor::names.size(); ++i)
      if (name == Descriptor::names[i])
        return FlagSet(1u << i);
    return {};
  }
  constexpr uint8_t bits() const { return value; }
  constexpr bool is_empty() const { return !value; }
  constexpr bool is_all() const { return (value & mask) == mask; }
  constexpr bool contains(FlagSet b) const { return (value & b.value) == b.value; }
  constexpr bool intersects(FlagSet b) const { return (value & b.value) != 0; }
  constexpr FlagSet complement() const { return FlagSet(~unsigned(value) & mask); }
  constexpr FlagSet difference(FlagSet b) const { return FlagSet(value & ~b.value); }
  constexpr FlagSet intersection(FlagSet b) const { return FlagSet(value & b.value); }
  constexpr FlagSet symmetric_difference(FlagSet b) const { return FlagSet(value ^ b.value); }
  constexpr FlagSet operator|(FlagSet b) const { return FlagSet(value | b.value); }
  constexpr bool operator==(const FlagSet&) const = default;
  constexpr void insert(FlagSet b) { value |= b.value; }
  constexpr void remove(FlagSet b) { value = static_cast<uint8_t>(value & ~b.value); }
  constexpr void toggle(FlagSet b) { value ^= b.value; }
  constexpr void set(FlagSet b, bool enabled) {
    if (enabled)
      insert(b);
    else
      remove(b);
  }
  auto iter_names() const {
    std::vector<std::pair<std::string_view, FlagSet>> result;
    for (size_t i = 0; i < Descriptor::names.size(); ++i)
      if (value & (1u << i))
        result.emplace_back(Descriptor::names[i], FlagSet(1u << i));
    return result;
  }
  auto iter() const {
    std::vector<FlagSet> result;
    for (auto [name, flag] : iter_names())
      result.push_back(flag);
    if (value & ~mask)
      result.push_back(difference(all()));
    return result;
  }
};
}  // namespace detail
using DisplayChanges = detail::FlagSet<detail::DisplayFlagNames>;
using PopupConstraintAdjustment = detail::FlagSet<detail::PopupFlagNames>;
inline DisplayChanges display_changes(const Desktop& previous, const Desktop& current) {
  DisplayChanges result;
  if (previous.bounds != current.bounds || previous.work != current.work)
    result.insert(*DisplayChanges::from_name("BOUNDS"));
  if (previous.refreshHz != current.refreshHz)
    result.insert(*DisplayChanges::from_name("REFRESH_INTERVAL"));
  return result;
}
}  // namespace gpui
