#pragma once
#include <gpui/runtime.h>
namespace gpui {
namespace shortcutKeys {
inline constexpr auto escape = 27;
inline constexpr auto shift = 16;
inline constexpr auto control = 17;
inline constexpr auto prefixTimeoutMs = 1000;
}  // namespace shortcutKeys
enum class Command { pass, prefix, search, refresh, cancel, open };
struct Shortcuts {
  Tick deadline{};
  bool pending = false;
  void reset() { pending = false; }
  // Only explicit shortcuts consume keydown before TranslateMessage.
  // AltGr, IME and ordinary text continue through the native layout.
  Command key(unsigned key,
              bool control,
              bool shift,
              bool alt,
              bool editing,
              bool composing,
              Tick now,
              bool files = false,
              bool repeat = false) {
    if (pending && now >= deadline)
      reset();
    if (composing || alt || editing) {
      reset();
      return Command::pass;
    }
    if (key == shortcutKeys::escape && pending) {
      reset();
      return Command::cancel;
    }
    if (key == shortcutKeys::shift || key == shortcutKeys::control)
      return Command::pass;
    // Auto-repeat must not extend the chord timeout or reopen a modal dialog.
    if (repeat && control && !shift && (key == 'K' || key == 'F' || (files && key == 'O')))
      return Command::cancel;
    bool chord = std::exchange(pending, false);
    if (!control || shift)
      return Command::pass;
    if (chord && key == 'R')
      return Command::refresh;
    if (files && key == 'O')
      return Command::open;
    if (key == 'F')
      return Command::search;
    if (key == 'K') {
      pending = true;
      deadline = now + Tick(shortcutKeys::prefixTimeoutMs);
      return Command::prefix;
    }
    return Command::pass;
  }
};
}  // namespace gpui
