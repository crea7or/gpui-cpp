# Testing gpui-cpp

Run the commands below from the repository root in an x64 Visual Studio developer shell with Ninja and the Windows SDK on PATH. Tests use CTest names independently of the source directory layout.

| Directory | Contents |
| --- | --- |
| [contracts](contracts) | Shared backend API, recording lifecycle and WARP pixel output |
| [core](core) | Portable layout, input, frame, runtime and ownership tests |
| [fixtures](fixtures) | Recorded input traces, layout expectations, image pixels and their source manifest |
| [windows](windows) | Rendering, text, native controls, accessibility, host and desktop services |
| [consumer](consumer) | Standalone application built against an installed CMake package |
| [embed](embed) | Parent project that embeds the source tree with `add_subdirectory` |
| [g4](g4/README.md) | Numbered behavior tests adapted from upstream GPUI |

## Portable tests

The headless configuration runs the core tests, backend contracts and portable G4 groups without a window system or graphics driver. Use `-DGPUI_BACKEND=HEADLESS` to explicitly select it on any platform.

~~~powershell
cmake -S . -B build/core -G Ninja -DCMAKE_BUILD_TYPE=Debug -DGPUI_WINDOWS=OFF -DBUILD_TESTING=ON
cmake --build build/core --target checks nested runtime_checks frame_checks interaction guidelines_checks public_api_checks regressions retention_checks --parallel 2
ctest --test-dir build/core --output-on-failure
~~~

Run a single test with `ctest --test-dir build/core -R "^runtime$" --output-on-failure`. Keep recorded inputs under [fixtures](fixtures). See [reproducing the reference data](fixtures/README.md) before changing expected output.

## Windows tests

~~~powershell
cmake -S . -B build/windows -G Ninja -DCMAKE_BUILD_TYPE=Debug -DGPUI_WINDOWS=ON -DBUILD_TESTING=ON
cmake --build build/windows --target text_checks images windows_parity gallery_checks task_checks --parallel 2
ctest --test-dir build/windows -R "^(text-layout|images|parity-core|task-views|x01-gallery-warp)$" --output-on-failure
~~~

Use `ctest --test-dir build/windows -N` to list registered cases. Build each required executable before running its tests. Hardware cases require a working D3D11 adapter. Some font and compatibility cases need the [pinned upstream checkout](g4/README.md). Use [package checks](../docs/windows-package.md#deployment-checks) to verify an installed consumer separately.

The `gallery_checks` and `task_checks` targets exercise the same views as the [public examples](../README.md#explore-the-examples). Use `ctest` to run their checks. The task UI Automation tests launch `tasks.exe` itself, so build the `tasks` target for those tests too.

Visible desktop tests are opt-in. Configure with `-DGPUI_DESKTOP_TESTS=ON` only on a suitable interactive desktop. They can open windows and dialogs and exercise system services. Use a disposable session for clipboard and other system integration probes. Keep manual observations separate from automated results.

Set `GPUI_ISOLATED_DESKTOP_TESTS=ON` to add `services-isolated` and
`malformed-clipboard`. The latter writes to the clipboard of a private window
station, never to yours. `services-isolated` needs
permission to create a separate Win32 desktop. The test checks activation,
window placement, cursor changes and attention requests without switching the
interactive desktop.

## Window lifecycle stress

`close-active` alternates hardware and WARP for 100 window lifecycles. It
samples GDI objects, USER objects and total process handles every 20 cycles
after closing the host and releasing the view. Cycle 20 remains the baseline.
Growth above 2 GDI objects, 2 USER objects or 8 process handles, or four
successively increasing samples at cycle 100, extends the run to 200 cycles.
If the result still indicates growth at 200 cycles, the test collects four
more samples through cycle 280 using the original baseline and ceilings.
An isolated rise that settles produces a warning. Persistent growth or an
unconfirmed plateau fails. Absolute limits of 64 GDI objects, 128 USER
objects and 1,024 handles apply at every sample. These are test limits for
this small host, not Windows quotas. `lifecycle-resource-policy` checks the
decisions against synthetic traces.

Run the separate 1,000-cycle check from a configured Windows test build.
It uses the same resource checks and prints every sample. Ordinary builds
and CTest runs skip this extended target.

~~~powershell
cmake --build build/windows --target lifecycle-stress
~~~

## AddressSanitizer

Use a separate build directory and add `-DGPUI_ASAN=ON` to the configure
command. On Windows, prefer MSVC x64 and `-DCMAKE_BUILD_TYPE=RelWithDebInfo`
to avoid incompatible Debug runtime checks. Run CTest in that directory.

The GNU-style Clang and GCC drivers receive sanitizer flags during both
compilation and linking. Windows `clang++` uses the static CRT in this
configuration to match its sanitizer library. On Windows, Clang ASan
uses fixed stack allocations to avoid an exception unwinding bug
([LLVM #215376](https://github.com/llvm/llvm-project/issues/215376)).
The regression suite checks a stack redzone and inspects an exception
before and after a rethrow. Keep stack instrumentation enabled.

Clang 19.1.5 on Windows can still report a stack-use-after-return in
`__DestructExceptionObject` when explicitly setting
`ASAN_OPTIONS=detect_stack_use_after_return=1`. This was reproduced in
a standalone `std::jthread` that caught a worker exception and saved
`std::current_exception()`. Record this opt-in run separately from the
default Windows ASan configuration.

## Code coverage

With `BUILD_TESTING=ON`, use the explicit `coverage` target from a normal Windows x64 build directory.

~~~powershell
cmake --build build/windows --target coverage
~~~

The target starts a separate clang-cl Debug build under `build/coverage`. Leave `GPUI_COVERAGE` off in the normal build. Neither the default build nor CTest launches the coverage target. The `coverage_windows` executable runs functional checks for geometry, input, accessibility and rendering and stays in the normal suite.

You can also run `tools\coverage.cmd` directly from the repository root. Install the Visual Studio C++ and CMake tools, LLVM support for MSBuild with clang-cl, LLVM profiling tools (`llvm-profdata` and `llvm-cov`), the Windows SDK, Windows Graphics Tools and Python 3.10 or newer. Set `GPUI_PYTHON` to the full interpreter path if needed. The target runs the public unattended tests, including hardware and WARP. The same [upstream fixture requirements](g4/README.md) apply.

Each run creates a separate `build/coverage/reports/<timestamp>/` directory. The command prints the path. Open `html/index.html` to browse uncovered source lines, with the files missing the most lines first. Use `summary.csv` for file totals, `coverage.info` for LCOV, `tests.xml` for CTest results and `assertions.csv` for the number of runtime checks in each numbered case. Check for failed and skipped tests before comparing reports.

The report counts LLVM LCOV line records and branch outcomes from `src/` and `include/gpui/`. It excludes examples, test implementations, dependencies and the generated version header. Only instrumented C++ code present in the test binaries is measurable. The runner exports each executable separately because an unused inline definition in one binary can hide a covered definition in another. It merges by source location, taking the largest count per record. Treat counts as evidence of execution, not a frequency measurement. LLVM diagnostics are stored in `llvm.log`. Unused inline definitions may have zero-hash records. Nonzero mismatches fail the report.

The default run excludes interactive desktop tests. Hardware, optional fixtures and template instantiations can change the denominator. Compare runs made with the same compiler and configuration. For a custom Clang build configured with `GPUI_COVERAGE=ON`, the same target builds its required test programs and writes reports inside that build directory. When adding an unattended test executable, list it in `coverage_programs` in the root CMake file.

## Adding tests

Register new executables and fixtures in the [root CMake file](../CMakeLists.txt). Add numbered GPUI cases in [g4](g4/README.md), where registration is automatic. Keep generated reports under the build directory.
