#pragma once
#include <gpui/desktop.h>
#include <gpui/input.h>
namespace gpui {
#ifdef GPUI_HAS_WINDOWS
class WindowsKeyboardMapper {
  std::map<std::pair<unsigned, bool>, std::string> equivalents;

 public:
  WindowsKeyboardMapper();
  auto& get_key_equivalents() const& { return equivalents; }
  KeybindingKeystroke map_key_equivalent(Stroke stroke, bool enabled = true) const {
    if (enabled) {
      auto value = equivalents.find({stroke.key, stroke.shift});
      if (value != equivalents.end())
        return KeybindingKeystroke(stroke, value->second);
    }
    return KeybindingKeystroke(stroke);
  }
};
struct WindowsKeyboardLayout {
  std::string id, name;
  WindowsKeyboardMapper mapper;
  static WindowsKeyboardLayout current();
};
#endif
namespace inputLimits {
inline constexpr auto maxCommandUnits = 32767;
inline constexpr auto clickIntervalMs = 500;
inline constexpr auto clickTolerance = 4;
inline constexpr auto microsPerSecond = 1000000;
inline constexpr auto minRefreshMicros = 1000;
inline constexpr auto defaultRefreshMicros = 16666;
}  // namespace inputLimits
struct RestartCommand {
  std::wstring executable;
  std::vector<std::wstring> args;
  std::wstring encode() const {
    if (executable.empty() || executable.find(L'"') != executable.npos || executable.find(L'\0') != executable.npos)
      throw std::invalid_argument("invalid executable");
    std::wstring result = L"\"" + executable + L"\"";
    for (auto& arg : args) {
      result += L" \"";
      size_t pending = 0;
      for (wchar_t c : arg) {
        if (!c)
          throw std::invalid_argument("invalid argument");
        if (c == L'\\') {
          ++pending;
          continue;
        }
        result.append(c == L'"' ? 2 * pending + 1 : pending, L'\\');
        pending = 0;
        result += c;
      }
      result.append(2 * pending, L'\\');
      result += L'"';
    }
    if (result.size() >= inputLimits::maxCommandUnits)
      throw std::length_error("command line");
    return result;
  }
};
class ClickState {
  unsigned previous = 0, count = 0;
  int left = 0, top = 0;
  Tick last{};

 public:
  Tick interval{inputLimits::clickIntervalMs};
  int toleranceX = inputLimits::clickTolerance, toleranceY = inputLimits::clickTolerance;
  unsigned update(unsigned button, int x, int y, Tick now) {
    if (count && previous == button && now >= last && now - last <= interval &&
        std::abs(int64_t(x) - left) <= toleranceX && std::abs(int64_t(y) - top) <= toleranceY)
      ++count;
    else
      count = 1;
    previous = button;
    left = x;
    top = y;
    last = now;
    return count;
  }
};
inline std::chrono::microseconds compositor_interval(uint64_t period,
                                                     uint64_t frequency,
                                                     uint32_t numerator,
                                                     uint32_t denominator) {
  auto micros = [](uint64_t ticks, uint64_t hz) -> uint64_t {
    if (!hz || ticks > hz)
      return 0;
    if (ticks <= UINT64_MAX / inputLimits::microsPerSecond)
      return ticks * inputLimits::microsPerSecond / hz;
    return uint64_t((static_cast<long double>(ticks) * inputLimits::microsPerSecond) / static_cast<long double>(hz));
  };
  auto result = micros(period, frequency);
  if (result < inputLimits::minRefreshMicros)
    result = micros(denominator, numerator);
  return std::chrono::microseconds(result < inputLimits::minRefreshMicros ? inputLimits::defaultRefreshMicros : result);
}
}  // namespace gpui
