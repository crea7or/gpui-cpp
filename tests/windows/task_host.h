#pragma once

#include <array>
#define NOMINMAX
#include <windows.h>

// The following Windows SDK headers depend on windows.h.
#include <commctrl.h>
#include <gpui/ui.h>
#include <psapi.h>
namespace workload {
inline constexpr size_t classCapacity = 64;
inline constexpr auto bytesPerKiB = 1024;
}  // namespace workload
inline BOOL CALLBACK collect(HWND h, LPARAM context) {
  std::array<wchar_t, workload::classCapacity> name{};
  GetClassNameW(h, name.data(), int(name.size()));
  if (std::wstring_view(name.data()) == L"GPUI.Host")
    reinterpret_cast<std::vector<HWND>*>(context)->push_back(h);
  return TRUE;
}
inline size_t memory() {
  PROCESS_MEMORY_COUNTERS_EX data{};
  if (!GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&data), sizeof data))
    throw std::runtime_error("process memory");
  return data.PrivateUsage / workload::bytesPerKiB;
}
