#pragma once

namespace gpui::detail {
// Use only within the corresponding typed handler. A bare rethrow refers to
// the same exception until the outer handler exits. Older Windows Clang
// instruments the catch parameter itself, moving the slot expected by SEH
// (LLVM #159618). Give the binding its own frame, with ASan still enabled.
template <class Exception>
#if defined(_WIN32) && defined(__clang__) && __clang_major__ < 22
[[clang::noinline]]
#endif
const Exception& caught() {
  try {
    throw;
  } catch (const Exception& value) {
    return value;
  }
}
}  // namespace gpui::detail
