# gpui-cpp development guide

This guide applies to the whole repository. Run commands from the repository root. Start with [README.md](README.md) for the user-facing API and [CHANGELOG.md](CHANGELOG.md) for compatibility notes.

## Project commitments

- Build an independent, MIT-licensed C++20 implementation of [Zed's GPUI](https://github.com/zed-industries/gpui). Preserve upstream behavior where applicable and use idiomatic C++ ownership and error handling.
- Keep the static library and public headers free of required third-party dependencies. Use the standard library and platform SDKs. Rust and Cargo are optional tools for reference benchmarks only.
- Preserve source compatibility, including Windows entry points, the `gpui` namespace, `<gpui/...>` headers and the exported `gpui::gpui` target. Document unavoidable breaking changes and migration steps.
- Follow the C++ Core Guidelines and the repository's `.clang-tidy` configuration. Format changed C++ files with `clang-format --style=file -i <files>`. Avoid unrelated formatting churn.

## Architecture

| Area | Responsibility |
| --- | --- |
| `include/gpui` | Public API. Keep headers independently compilable. |
| `src/core`, `src/layout`, `src/graphics`, `src/text` | Shared runtime, interaction, layout, scenes, assets and text behavior. |
| `src/platform/common` | Window lifetime, notifications, close handling, input filters and frame requests. |
| `src/platform/windows`, `src/platform/headless` | Host loops, private window state and platform services. |
| `src/renderer` | Recording and D3D11 rendering, device resources and shaders. |
| `cmake` | Backend selection, private SDK dependencies and platform source lists. |

Use `gpui::application()`, `current_platform()`, `create_renderer()` and `platform_capabilities()` in portable code. Each configuration links one `default_backend()`. Preserve host and text-system injection. Keep native types and SDK headers out of shared interfaces. Guard Windows-specific extensions with `GPUI_HAS_WINDOWS`.

- **Windows x64** is the first native target. Use Win32, DirectWrite, WIC and Direct3D 11. Automatic mode tries hardware and falls back to WARP. Explicit hardware and WARP modes must honor the requested device.
- **Headless** runs on Windows, Linux and macOS. It records scenes, drains queued work until idle and uses a private clipboard per app. It cannot validate native input, font shaping, pixel output or GPU performance. The Windows runtime `headless()` option still uses the Windows backend.
- **Future native targets** use Vulkan on Linux and Android, Metal on macOS and iOS. Follow [the backend guide](docs/backends.md). Keep platform-specific shader tools and dependencies private. Reject unsupported backend combinations at configure time.

### Ownership and rendering

- Create shared models as `Entity<T>` in their owning `App`. Use `read` and `update` on the app thread. Capture weak handles in long-lived callbacks and check `lock()` before use. Test destruction, stale handles and slot reuse.
- Use RAII for native resources and subscription lifetimes. Tasks detach by default. For borrowed inputs, use `Task::Shutdown::join` or `cancel_and_wait()` before replacement or destruction.
- Keep window and GPU resources on their owning thread. Invalidate window handles before close notifications. Preserve callback order and guard against reentrant close and queued work after destruction.
- Use stable element IDs. Keep scene coordinates logical and render targets in pixels. Translate native pointer, wheel, keyboard and IME events at the platform boundary. Track UTF-8 byte offsets and UTF-16 code units explicitly.

## Development workflow

1. Inspect the working tree and relevant implementation, tests and documentation. Preserve unrelated changes. Respect the requested scope and order of work.
2. For a coordinated change, finish the implementation and regression tests before building. Use focused Debug builds during development. Run the complete affected suites after changes to shared headers, backends, packaging or repository structure.
3. Automate locally reproducible cases. Continue independent checks when native hardware or interactive access is unavailable. Report skipped cases, manual observations and unverified platforms separately.
4. Keep user and contributor documentation current. Public examples belong in `examples`, test infrastructure in `tests`, reusable tooling in `tools` and reproducible benchmarks in `benchmarks`. Keep private plans, reports and audits in ignored `plans/`, local dashboards and experiments in ignored `internal/`, and generated outputs in `build/`. Public builds must work from a clean checkout without private files.

## Build and test

Use CMake 3.25 or newer and a C++20 compiler. For native Windows builds, use a Visual Studio 2022 x64 developer shell with Ninja and the Windows SDK, including FXC. Use separate build directories for different backends, toolchains and configurations.

Portable Debug suite

```sh
cmake -S . -B build/core -G Ninja -DCMAKE_BUILD_TYPE=Debug -DGPUI_BACKEND=HEADLESS -DBUILD_TESTING=ON
cmake --build build/core --parallel 4
ctest --test-dir build/core --parallel 2 --output-on-failure --no-tests=error
```

Native Windows Debug suite

```powershell
cmake -S . -B build/windows -G Ninja -DCMAKE_BUILD_TYPE=Debug -DGPUI_BACKEND=WINDOWS -DBUILD_TESTING=ON
cmake --build build/windows --parallel 4
ctest --test-dir build/windows --parallel 2 --output-on-failure --no-tests=error
```

`GPUI_BACKEND=AUTO` follows the legacy `GPUI_WINDOWS` option. Explicit selection wins. `GPUI_RENDERER=AUTO` selects D3D11 or RECORDING to match the platform.

- For a focused check, build the corresponding executable first, e.g. `cmake --build build/core --target runtime_checks`, then run `ctest --test-dir build/core -R "^runtime$" --output-on-failure --no-tests=error`. List registered cases with `ctest --test-dir build/core -N`.
- Add behavioral assertions for concrete inputs, outputs, state transitions and failure paths. Use `tests/core` for portable behavior, `tests/contracts` for shared backend contracts and `tests/windows` for native integration. Test hardware and WARP where applicable.
- Follow [the test guide](tests/README.md) for fixtures and desktop prerequisites. Use `GPUI_ISOLATED_DESKTOP_TESTS=ON` for isolated services. Reserve visible desktop and live clipboard probes for suitable disposable sessions. Use the `lifecycle-stress` target for extended resource checks. Investigate sustained growth before changing thresholds.
- Keep coverage opt-in via the separate `coverage` target. Review uncovered behavior and assertion quality alongside line and branch coverage.
- For public API and package changes, install to a clean prefix, configure `tests/consumer` separately against that prefix, then build and run it. See [package checks](docs/windows-package.md). Linux and macOS CI exercise the headless suite, portable example and installed consumer. Check actual job logs before claiming success.

## Upstream compatibility

Follow [the G4 procedure](tests/g4/README.md). Compare against a recorded upstream revision and keep [the register](tests/g4/upstream.tsv) synchronized. Preserve IDs across moves and retirements. Record the reason for exclusions and the exact missing behavior for partial ports.

Use `PORT(n)` for adapted behavior and `PART(n)` for partial cases, starting at column one for CMake discovery. Register new source files in `tests/g4/CMakeLists.txt`. Keep portable groups runnable without native services. Preserve native fixtures where they exercise additional behavior. Passing cases establish only what their assertions check.

## Performance

Keep performance tests separate from normal builds, CTest and coverage. For optimization work, capture a baseline before editing and compare equivalent Release builds afterward. Retain changes with measurable benefits while preserving correctness and public API compatibility.

Follow [the benchmark guide](benchmarks/README.md). Alternate baseline and candidate runs on the same adapter and power settings without concurrent builds. Verify output signatures before comparing frame-time percentiles and peak memory. Cover variable-height scrolling, changing dashboard text and split-view resizing. Report regressions and variability per workload. Keep the Rust benchmark reference pinned independently of the compatibility inventory.

## Releases

- Define SemVer in `project(gpui VERSION ...)` with optional `GPUI_PRERELEASE` and `GPUI_BUILD_METADATA`. CMake generates `<gpui/version.h>` and `gpui-version.txt`. Verify the installed consumer sees the intended version.
- Update the README, changelog, supported platforms and known limitations. Preserve the MIT license, upstream attribution and third-party notices.
- Publish source releases from a verified `vMAJOR.MINOR.PATCH` tag when requested. Omit additional ZIP and binary artifacts. Keep published tags fixed unless explicitly instructed to change them. Verify the release points to the intended commit.

## Component integration

Keep component libraries downstream. Exercise supplied bounds, focus,
styled text, editing and capture through installed public headers. Keep
renderer internals and shader compilation in GPUI. Verify the standalone
package with tests/consumer after public interface changes.
