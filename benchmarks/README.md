# Windows performance benchmarks

Use a Visual Studio 2022 x64 developer shell with CMake, Ninja and the Windows SDK. These targets are optional and independent of CTest. Use a Release build, connect AC power and avoid running other benchmarks or builds at the same time.

```powershell
cmake -S . -B build/bench -G Ninja -DCMAKE_BUILD_TYPE=Release -DGPUI_BENCHMARKS=ON -DBUILD_TESTING=OFF
cmake --build build/bench --target benchmarks --parallel 4
./build/bench/container_cost.exe
./build/bench/g4_cost.exe
./build/bench/guidelines_cost.exe
./build/bench/review_cost.exe
./build/bench/task_benchmark.exe --reference-scroll
./build/bench/task_benchmark.exe --reference-dashboard
./build/bench/task_benchmark.exe --reference-split
```

## Cache retention on Windows

Build `cache_cost` with the Release options above. Each invocation starts with a fresh process. The CPU probe uses Windows text, image and font services. The two graphics probes require the indicated adapter.

```powershell
cmake --build build/bench --target cache_cost --parallel 4
foreach ($mode in 'cpu','hardware','warp') {
    ./build/bench/cache_cost.exe $mode > "build/bench/cache-$mode.csv"
    if ($LASTEXITCODE) { throw $mode }
}
```

The probe uses production defaults. It varies working sets and request order, including scans, decreasing keys, zoom changes, inactive frames, invalidation and regrowth. GPU workloads include variable-height scrolling, changing dashboard text and split-view resizing. Replayed dense scenes must match their original pixels across reuse and trim.

- `hits` and `misses` count requests in that phase, using internal lookups or observed loader calls. A zero denominator means no lookup was measured. Prepared draws count valid within-frame bindings, including freshly uploaded tiles. Count those separately from cross-frame label hits.
- `entries` records the final occupancy or the number of live logical keys. For the label atlas the count is labels and the byte figure covers their shared pages.
- `payload_bytes` is the known logical payload or capacity in bytes. Zero may indicate opaque storage. Texture sizes exclude pitch, driver overhead and deferred release. Some payloads are shared with callers.
- `group_live_delta` is the live CRT block-size change from the start of the enclosing scenario, measured through the executable's replacement C++ allocation operators. This includes harness state created inside that scope. Related rows share the same value. For example, layouts can share DirectWrite objects and plans share a scope with frame text. Compare phases within a scenario, never sum rows.
- `process_private` is the current process commit in bytes, including SDKs, other live allocations and allocator reserves. It can stay elevated after logical eviction. Run timing benchmarks separately.

The optional `architecture_cost` executable takes one scenario per process. Run it from the same Release tree.

```powershell
foreach ($case in 'static-workspace','workspace-reuse','interactive-tree','random-list','sequential-list',
                  'surface-resize','text-pressure','image-scroll','capture-4k','capture-reuse') {
    ./build/bench/architecture_cost.exe $case
    if ($LASTEXITCODE) { throw $case }
}
```

The first two cases copy a 2,000-element cached scene and change one label. The interactive tree exercises hover and focus in a 1,000-element scene. Each list sample updates and locates 64 rows in a 100,000-row list. The GPU cases resize the actual surface, change 40 of 160 labels, rotate 48 icons beside 16 fixed icons, or read back a 3840 × 2160 frame. The two reuse cases keep the output buffer between calls. Compare their checksums with `static-workspace` and `capture-4k` respectively.

Each run warms up 12 times and measures 100 iterations. Columns are scenario, p50/p95/p99 in microseconds, calling-thread C++ allocation count and bytes, DirectWrite layout creations, instrumented texture allocations, peak process working set in bytes, checksum, label lookups, atlas hits, preloaded tiles consumed, sprite hits, sprite uploads and draw calls. Counters cover measured iterations. GPU cases include synchronous readback and a sampled pixel checksum. The checksum is a workload guard only. Use the capture tests for pixel equivalence.

For a separate native check, `task_benchmark.exe --measure --hardware` exercises two Windows targets without pixel readback. It reports three batches including presentation. Use the foreground qualification modes below for actual foreground latency.

The standalone cost probes exercise allocation, scene construction, layout, dispatch and other library operations. The task benchmark uses hardware D3D11 offscreen rendering. Its separate `--qualify --hardware` and `--qualify --warp` modes open windows and require uninterrupted foreground access.

## Optional comparison with Rust GPUI

The [cache reuse comparison](results/windows-cache-reuse/README.md), [D3D11 batching comparison](results/windows-d3d11-batching/README.md) and [Windows 0.0.1 sample](results/windows-0.0.1/README.md) include paired measurements, raw workload signatures and commands to reproduce each table.

Rust and Cargo are only needed for the comparison programs. The fixture helper fetches GPUI at `b3503fcd910f715554969a4750b737d0d81e1654`, the historical benchmark reference. This intentionally stays fixed across changes to the [compatibility inventory](../tests/g4/README.md). The first Cargo build may download dependencies. Use `--offline` with a populated Cargo cache. The comparison runner needs PowerShell and the summary uses Python 3.10 or newer.

```powershell
./tools/gpui-fixtures.ps1 -SkipFont
New-Item -ItemType Directory -Force build/gpui-reference | Out-Null
Copy-Item benchmarks/rust/* build/gpui-reference -Recurse -Force
cargo build --locked --release --jobs 4 --manifest-path build/gpui-reference/Cargo.toml --bins
$results = "build/paired-$(Get-Date -Format yyyyMMdd-HHmmss)"
./benchmarks/performance/q01/compare.ps1 -Destination $results
python ./benchmarks/performance/q01/summarize.py $results
```

For a short check, pass `-Rounds 1` to the runner and `1` after the results directory to Python. The default runs each scenario 12 times per language. Program order alternates in balanced blocks. Each fresh process opens two 640 × 500 windows, draws both once, then runs 30 warmup and 900 timed frames in the first window. Measurements include rendering and GPU readback. Verification runs outside the frame timer. Neither onscreen presentation nor end-to-end input latency is measured.

| Workload | Input | Output check |
|---|---|---|
| Scroll | Move 126 pixels across a 10,000-item variable-height list | Sample row coverage in one vertical scanline. C++ dispatches a wheel event and Rust changes the offset. |
| Dashboard | Update one of two columns of 12 labels on every frame | Check visible ink and the per-cell change pattern using pixel hashes. This does not recognize individual digits. |
| Split | Move the divider from 96 to 288 pixels and back in steps of four | Check all 640 pixels across the center of each of 20 flex rows. The target size stays fixed. |

The runner records raw timings, process working set, binary hashes and device logs. The summary independently computes the expected signatures and rejects missing pairs or inconsistent results. Medians of paired percentages can differ from ratios of medians. Compare workloads independently and keep reports with their hardware and driver details. Matching signatures do not imply identical font rasterization.

The examples under `rust/` are standalone GPUI clients. The pinned upstream sources, external fonts and compiled Rust dependencies are not part of the C++ SDK.
