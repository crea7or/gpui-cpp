# GPUI compatibility tests

The [test register](upstream.tsv) tracks test functions at [941d56ef](https://github.com/zed-industries/gpui/tree/941d56ef9da5ae21a2b4b3fb03d7d41d0e530c7f). The original inventory covers gpui and gpui_platform_windows. The expanded inventory also scans the D3D11 renderer, scheduler, shared string, platform, utility and visual test crates. These are source-level Rust test attributes, including conditional cases and `gpui::property_test` functions. The C++ suite exercises deterministic input sets and seeded replays. See the register for limits on shrinking and rendering coverage. Macro-generated or parameterized executions may differ.

Each ID stays stable across upstream moves. Retired rows retain the old source path and digest. Adapted means there is a numbered C++ behavioral test. Partial denotes known narrower coverage. Related points to a nearby check or implementation for review. Unmapped entries remain open. An exclusion describes a platform or language boundary. No status asserts identical semantics automatically.

Portable groups in [CMakeLists.txt](CMakeLists.txt) run under both backends with the same IDs. Groups requiring Windows services, native rendering or desktop fixtures are added only to Windows builds.

### Windows 0.0.1 snapshot

| Scope | Adapted | Partial | Related | Unmapped | Excluded |
| --- | ---: | ---: | ---: | ---: | ---: |
| GPUI and Windows platform | 1,120 | 12 | 33 | 30 | 44 |
| Six supporting crates | 83 | 1 | 60 | 95 | 12 |
| All current tests | 1,203 | 13 | 93 | 125 | 56 |

The C++ suite also retains seven regression checks for removed upstream tests. An eighth retired entry is an exclusion. The table counts source functions. It does not measure line coverage or API parity. The largest open group is scheduler behavior, especially Rust futures, cancellation and wake ordering.

Run `python tools/upstream-tests.py path/to/gpui` to check a checkout. Add `--review build/review.html` to generate a side-by-side source review at a new path. The report uses the supplied checkout and links each case by its stable ID, for example `#T0937`. Inspect any shared helpers in the listed files as well. The weekly GitHub workflow compares upstream HEAD without running Rust code. When adding a case, preserve existing IDs, append new IDs, update source line numbers and SHA-256 digests using the scanner in [upstream-tests.py](../../tools/upstream-tests.py), and compare inputs, effects, errors and final state before marking a port adapted.

### Fixtures

Run `./tools/gpui-fixtures.ps1` from the repository root to obtain the pinned checkout and CJK font. The helper validates the files used by the suite against [SHA-256 digests](../../tools/fixture-sha256.txt). It leaves existing files in place on mismatch. Fonts remain subject to their upstream licenses.

The original case numbers and external fixtures come from GPUI revision `b3503fcd910f715554969a4750b737d0d81e1654`. For cases that read upstream assets, place a checkout of that revision in `build/gpui-b3503fcd910f715554969a4750b737d0d81e1654` beneath the repository root. Building the tests does not require Cargo.

Without that checkout, CTest reports cases 86, 88, 652, 657, 685, 688, 689 and 951
as skipped. Individual missing or damaged assets in an existing checkout still
fail the corresponding test. The separate `contracts-fonts` case also requires
`build/NotoSansCJKsc-Regular.otf`.

## Build and run

The platform suite runs its `PORT` cases in child processes started on
private desktops. Each case shares one desktop across its windows. The
parent closes the desktop after the child exits, including helper threads.
The opt-in clipboard case uses its own isolated window station.

From an x64 Visual Studio developer shell, build the test executable and run a single case or the whole G4 label.

~~~powershell
cmake -S . -B build/windows -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON -DGPUI_WINDOWS=ON
cmake --build build/windows --target g4_cases --parallel 2
ctest --test-dir build/windows -R "^g4-26$" --output-on-failure
ctest --test-dir build/windows -L "^G4$" --no-tests=error --output-on-failure --output-junit g4.xml
~~~

For a complete audit, run `python tools/upstream-tests.py path/to/gpui --junit build/windows/g4.xml --review build/windows/review.html`. Use the checkout at the inventory revision for this comparison. The optional JUnit check rejects missing, skipped or failed numbered cases and requires a positive runtime assertion count per case. The optional live clipboard run is separate.

CTest starts each case in a separate process. Use `PORT(n)` for the adapted behavior or `PART(n)` for partial coverage. Keep the declaration at the beginning of a line for CMake discovery. When adding a source file, include it in [CMakeLists.txt](CMakeLists.txt). Keep existing case numbers stable.

A passing case must execute at least one `REQUIRE` or expected exception check. The runner also fails a case if an assertion was caught inside a callback. Each case prints its runtime check count. A count alone cannot establish correctness. Compare output with an independently known value, verify that deferred handlers ran the expected number of times, and check state after rejection. Use `reject<std::invalid_argument>(...)` or another specific exception type when the failure mode is part of the contract.

Clipboard tests use the production Win32 packet encoder and decoder with private HGLOBALs. T0937 also has an opt-in live path on a separate noninteractive window station. T0973 and T0974 create GUID-named session credentials and delete their own fixtures. Native cases create a desktop without switching the interactive desktop. A denied setup fails the case. The suite does not invoke Cargo, modify the reference checkout or run performance tests.

## Boundaries

The suite covers several levels. Numeric, geometry, text and input cases exercise the library directly. TestHost provides an in-process model of shutdown, window requests, notifications and prompts. It does not call Windows shell services. NativeView sends messages through the installed WARP host on a private desktop. DirectWrite and WIC tests use system codecs and fonts. The standalone helpers for frame scheduling, scene caching, gesture offers and dialogs have API-level checks. They do not establish complete host integration.

T0026 drops the last owning C++ entity while callbacks are pending. The queue stores weak references. The test requires both a failed weak lock and zero calls after dispatch. T0040 and T0041 check slot reuse and weak upgrade independently.

T0932–T0936 and T1040 exercise native memory blocks in the same format used by DesktopWindow. T0937 checks CRLF conversion, embedded NUL handling, Unicode, paths and DIB pixels. Configure with `-DGPUI_PRIVATE_CLIPBOARD_TEST=ON` to register `isolated-clipboard` or set GPUI_TEST_PRIVATE_CLIPBOARD=1 for the additional live transfer when running g4-937 on a disposable Windows runner. It refuses an interactive station or pre-existing content. No automatic fallback opens the desktop clipboard. A passing default run leaves the live transfer partial.
