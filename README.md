# gpui-cpp

[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C.svg)](#build-and-run)

Build native Windows applications with GPU-accelerated text, images, controls and scrollable lists. Describe the visible elements in a C++ view and handle input using stable element IDs.

gpui-cpp is an independent C++20 port of concepts and APIs from [Zed's GPUI](https://github.com/zed-industries/gpui). The static library uses Win32, Direct3D 11 and DirectWrite. Automatic rendering tries hardware adapters first and falls back to WARP. Building an app requires no Rust toolchain or Vulkan SDK.

**Windows x64 developer preview 0.0.2** · [Release notes and known limitations](CHANGELOG.md)

Build from source with Visual Studio 2022. You can [install the SDK locally](#use-gpui-in-your-app) and run the [consumer smoke test](CHANGELOG.md#try-it). The public API and ABI may change.

[Build](#build-and-run) · [Integrate](#use-gpui-in-your-app) · [Examples](#explore-the-examples) · [Versioning](#versioning) · [Testing](#tests-and-coverage) · [Contributing](#development-rules)

## Build and run

Use **CMake 3.25+**, **Ninja**, a **C++20 compiler** and the **Windows SDK** with the FXC shader compiler. Open an x64 Visual Studio 2022 developer shell in the checkout. The commands below use MSVC. Substitute `clang-cl` for `cl` to use Clang with the Microsoft runtime.

```powershell
cmake -S . -B build/release -G Ninja -DCMAKE_CXX_COMPILER=cl -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build/release --target gallery tasks toggle_headless --parallel 2
.\build\release\gallery.exe
```

Open the task browser with `.\build\release\tasks.exe`. Its two windows share a model with 10,000 rows. Scroll, select a task and watch the other window update. Pass `--warp` to try software rendering.

### Build options

| Option | Default | Use |
| --- | --- | --- |
| `GPUI_BACKEND` | AUTO | WINDOWS for native Windows apps or HEADLESS for scene recording. AUTO follows GPUI_WINDOWS. |
| `GPUI_RENDERER` | AUTO | D3D11 on Windows, RECORDING for headless. Incompatible pairs fail at configure time. |
| `GPUI_WINDOWS` | On for Windows | Build the native renderer, host and samples. Turn it off for the portable core. |
| `BUILD_TESTING` | On | Build tests and register them with CTest. |
| `GPUI_BUILD_TESTS` | On at top level | Allow the tests. Off when another project embeds the library. |
| `GPUI_BUILD_EXAMPLES` | On at top level | Build the examples. The tests also need them. |
| `GPUI_WARNINGS_AS_ERRORS` | On at top level | Treat compiler warnings as errors. |
| `GPUI_D3D_DIAGNOSTICS` | Off | Enable additional renderer checks. |
| `GPUI_DESKTOP_TESTS` | Off | Exercise visible windows on an interactive desktop. |
| `GPUI_ISOLATED_DESKTOP_TESTS` | Off | Exercise window commands and malformed clipboard data on a separate Win32 desktop without switching desktops. |
| `GPUI_COVERAGE` | Off | Instrument a Clang test build with LLVM source coverage. |
| `GPUI_BENCHMARKS` | Off | Build the [Windows performance suite](benchmarks/README.md) separately from CTest. |
| `GPUI_ASAN` | Off | Enable AddressSanitizer with MSVC, Clang or GCC. See [toolchain notes](tests/README.md#addresssanitizer). |

### Windows helper scripts

Run these from the repository root with Visual Studio 2022 Professional and the Windows SDK installed.

| Command | Purpose |
| --- | --- |
| `tools\debug.cmd` | Build the Debug gallery. Pass target names such as `tasks` or `checks` for a focused build. |
| `tools\build.cmd cl Debug headless` | Build, test and install the portable core and run its consumer. Omit `headless` for the Windows suite. |
| `tools\stage-debug.cmd` | Stage and verify a separate Debug SDK. |
| `tools\stage-package.cmd Release cl` | Build an isolated Release SDK, run `verify-package.ps1` and exercise both renderers. |
| `tools\coverage.cmd` | [Measure library line and branch coverage](tests/README.md#code-coverage) with clang-cl in Debug. |
| `tools\stress-debug.cmd` | Run AddressSanitizer and stress checks on an interactive Windows desktop. This opens windows and requires hardware and WARP. |

## Use GPUI in your app

Use `gpui` for the CMake package, header directory and C++ namespace. Link to `gpui::gpui`. When upgrading from a previous snapshot, use a fresh build directory and SDK prefix to avoid mixing headers and libraries.

Install the SDK from the build above. The installation includes headers, a static library, CMake package files and a [standalone consumer](tests/consumer).

```powershell
cmake --install build/release --prefix build/sdk
```

Create a separate folder with these two files. For `CMakeLists.txt`, use the imported target to get the C++20 requirement and Windows link dependencies.

```cmake
cmake_minimum_required(VERSION 3.25)
project(counter LANGUAGES CXX)
find_package(gpui 0.0.2 CONFIG REQUIRED)
add_executable(counter main.cpp)
target_link_libraries(counter PRIVATE gpui::gpui)
```

### Handle a button click

In `main.cpp`, give the button a stable ID so the host can route activation events back to the view.

```cpp
#include <gpui/application.h>
#include <gpui/version.h>
#include <iostream>
#include <memory>
#include <string>

class Counter final : public gpui::View {
  static constexpr gpui::Id button = 1;
  unsigned clicks = 0;

 public:
  gpui::Scene render(float, float, gpui::Id) override {
    gpui::Scene scene;
    scene.add({button, {24, 24, 200, 48},
               "Clicks " + std::to_string(clicks), gpui::Role::button});
    return scene;
  }

  void event(const gpui::Event& event, gpui::Id target) override {
    if (target == button && event.kind == gpui::Kind::activate) ++clicks;
  }
};

int main() {
  std::cout << "GPUI " << gpui::version << '\n';
  gpui::App app;
  return gpui::current_platform()->run(
      app, {std::make_shared<Counter>()}, gpui::Mode::automatic);
}
```

From the new folder, point CMake at the installed SDK. Replace the example path with your installation prefix. Keep the SDK and application build configurations consistent.

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:/src/gpui-cpp/build/sdk
cmake --build build
.\build\counter.exe
```

### Choose a rendering mode

| Mode | Behavior |
| --- | --- |
| `gpui::Mode::automatic` | Try hardware and fall back to WARP. |
| `gpui::Mode::hardware` | Require an available D3D11 hardware device. |
| `gpui::Mode::warp` | Use the Windows software rasterizer. |

## Explore the examples

| Example | What to look for |
| --- | --- |
| [Gallery](examples/gallery.cpp) | [Gallery pages](examples/gallery_view.h) covering layout, graphics, text and input. Try `gallery.exe --page 13` for grid placement and scrolling. |
| [Tasks](examples/tasks.cpp) | Virtual lists, background work and shared state. |
| [Portable view](examples/portable.cpp) | Build target `portable` to run one view with either backend. See [backend selection](docs/backends.md). |
| [Headless toggle](examples/toggle_headless.cpp) | Run `toggle_headless.exe` and type `create Learn GPUI`, `open`, `close`, then `ls`. The console keeps your tasks when the window closes. |

A view can store local state directly. For shared state, create an `Entity<T>` in the owning `App`. Pass handles to the views, use `read` and `update` on the app thread, and use a weak handle for callbacks that may outlive the model. See the [runtime](include/gpui/runtime.h) and [task view](examples/task_view.h).

## Versioning

The numeric version lives in `project(gpui VERSION ...)` in [CMakeLists.txt](CMakeLists.txt). CMake generates `<gpui/version.h>` and `gpui-version.txt`. The installed text file is under `share/doc/gpui`.

Use `gpui::version` for the full SemVer string. The constants `version_major`, `version_minor`, `version_patch`, `version_prerelease` and `version_build_metadata` are also in the `gpui` namespace. Version 0.0.2 defaults to empty prerelease and build metadata fields. Use a fresh build directory when switching versions because CMake caches these values.

CMake package selection requires the exact numeric version, because preview releases are not binary compatible with each other. Raise the version whenever public headers change after a release. `python tools/check-version.py` checks this against the release tags. Inspect the full string to distinguish prerelease builds.

## Tests and coverage

For a fast check, build the core and runtime tests in a separate Debug directory.

```powershell
cmake -S . -B build/debug -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/debug --target checks runtime_checks interaction --parallel 2
ctest --test-dir build/debug -R "^(core|runtime|interaction)$" --output-on-failure
```

Coverage is opt-in. On Windows x64, run `cmake --build build/debug --target coverage` to [generate a report](tests/README.md#code-coverage) in a separate clang-cl Debug build. Ordinary builds and CTest runs do not start the coverage workflow.

The [test guide](tests/README.md) lists the suites, fixtures and desktop requirements. See the [Windows package guide](docs/windows-package.md) for installation and deployment checks and the [fixture guide](tests/fixtures/README.md) for reproducing fixture data.

### Compatibility

The [GPUI test inventory](tests/g4/upstream.tsv) links upstream cases to their C++ checks and records outstanding differences. See [the compatibility guide](tests/g4/README.md) for fixture setup, the upstream revision and the drift check. A passing adaptation covers only the assertions it runs.

### Frame and cache architecture

The default `ImageCache` grows on demand up to 4,096 entries and a 64 MiB budget for keys and pixel storage. Repeated use of a smaller working set releases older images. Evicted bitmaps remain valid in caller-owned handles. Use `ImageCache::retain_all()` when entries must stay until explicit removal, or pass a byte budget for strict pixel LRU eviction. The [Windows cache probe](benchmarks/README.md#cache-retention-on-windows) measures reuse and retained memory.

The [Mermaid diagram](docs/architecture.mmd) traces input, layout, rendering and capture. Cached views track revisions of entities read during rendering, including nested cached views. Invalidate the cache explicitly for changes outside GPUI's entity system.

Use `SceneCache::draw_into` to reuse a mutable scene snapshot or `D3D11Renderer::render_into` to reuse a BGRA output vector. Same-device resizes retain compatible labels and images. Call `trim()` on the renderer's owning thread to release reconstructible target resources. See [downstream integration notes](docs/component-integration.md) for GPUI Kit and GPUIcn.

### Windows performance compared with Rust GPUI

On one Windows x64 machine with Intel Arc 130V graphics, gpui-cpp recorded lower median frame times than [Rust GPUI b3503fcd](https://github.com/zed-industries/gpui/tree/b3503fcd910f715554969a4750b737d0d81e1654) in **142 of 144 paired runs**.

| Workload | C++ p50 | Rust p50 | Paired p50 change | Paired p99 change | Peak MiB (C++ / Rust) |
|---|---:|---:|---:|---:|---:|
| Variable-height list scrolling | 1.119 ms | 1.618 ms | -32.0% | -32.8% | 111.3 / 110.1 |
| Live dashboard text updates | 1.537 ms | 1.975 ms | -15.9% | -21.8% | 114.2 / 110.0 |
| Split-view resizing | 0.812 ms | 1.618 ms | -49.8% | -53.3% | 66.7 / 101.7 |

Each row summarizes 48 paired runs of the two Release builds. Changes are medians of the percentages calculated within each pair. Negative values mean shorter C++ frame times. Peak memory is the median process peak working set.

These offscreen measurements include rendering and GPU readback. They exclude onscreen presentation and input latency. See the [full results and raw data](benchmarks/results/windows-cache-reuse/README.md) or [run the benchmarks](benchmarks/README.md). Rust is required only for the comparison programs.

## Development rules

- Repository builds treat C++ and Windows shader compiler warnings as errors. Linking to `gpui::gpui` leaves your application's warning policy unchanged.
- Format C++ sources and headers with the repository's [.clang-format](.clang-format) using `clang-format --style=file -i <files>`.

- Keep the core portable and isolate Win32 and Direct3D implementation details.
- Add a focused regression test for behavior changes. Check public headers through an installed consumer.
- Keep performance measurements separate from compilation and desktop testing.
- Follow the [GPUI test procedure](tests/g4/README.md) when adding support for upstream behavior.

## License and credits

gpui-cpp is released under the [MIT License](LICENSE). Thanks to the Zed team for [GPUI](https://github.com/zed-industries/gpui). Reference projects and test data retain their own terms. See the [dependency inventory](docs/windows-package.md#dependency-and-notice-inventory).
