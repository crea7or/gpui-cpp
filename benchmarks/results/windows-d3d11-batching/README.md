# Windows D3D11 batching benchmark

This sample compares the C++ renderer in the commit that introduced this directory with [Rust GPUI b3503fcd](https://github.com/zed-industries/gpui/tree/b3503fcd910f715554969a4750b737d0d81e1654). Both clients ran on Windows x64 with Intel Arc 130V graphics, driver 32.0.101.8991, the High performance power plan and CPU affinity mask 4. C++ used clang-cl Release and Rust used the locked Cargo release profile.

Each scenario ran 48 times per client, with each client first in 24 pairs. Each process drew two 640 × 500 targets, then ran 30 warmup and 900 timed frames on the first. Timings include GPU readback and exclude signature verification. The [benchmark guide](../../README.md) describes the workloads and how to run them with `-Rounds 48`.

## Results

C++ and Rust columns show medians across processes. The difference column takes the median of `100 × (C++ / Rust − 1)` within pairs. Negative values favor C++. Peak MiB measures process peak working set, including runtime and driver allocations. The last column counts pairs with a lower C++ measurement.

| Scenario | Metric | C++ | Rust | Median paired C++ difference | C++ lower |
|---|---|---:|---:|---:|---:|
| Scroll | P50 ms | 1.445 | 2.090 | -30.8% | 48/48 |
| Scroll | P95 ms | 2.076 | 3.194 | -36.2% | 48/48 |
| Scroll | P99 ms | 3.335 | 5.836 | -42.9% | 43/48 |
| Scroll | Maximum ms | 14.265 | 18.135 | -19.4% | 34/48 |
| Scroll | Peak MiB | 111.340 | 110.182 | +1.1% | 0/48 |
| Dashboard | P50 ms | 2.003 | 2.464 | -17.6% | 47/48 |
| Dashboard | P95 ms | 2.895 | 3.542 | -20.4% | 44/48 |
| Dashboard | P99 ms | 4.664 | 6.066 | -30.8% | 39/48 |
| Dashboard | Maximum ms | 17.528 | 18.619 | -13.8% | 28/48 |
| Dashboard | Peak MiB | 114.326 | 110.109 | +3.9% | 0/48 |
| Split | P50 ms | 1.071 | 2.073 | -48.6% | 48/48 |
| Split | P95 ms | 1.560 | 3.216 | -52.9% | 48/48 |
| Split | P99 ms | 2.496 | 5.332 | -51.4% | 48/48 |
| Split | Maximum ms | 14.424 | 21.604 | -22.7% | 35/48 |
| Split | Peak MiB | 66.799 | 101.750 | -34.3% | 48/48 |

## Verify the results

Run this command from the repository root to validate the [measurements](runs.csv) against the [raw timings and signatures](raw.txt) and regenerate the table.

```powershell
python benchmarks/performance/q01/summarize.py benchmarks/results/windows-d3d11-batching 48
```
