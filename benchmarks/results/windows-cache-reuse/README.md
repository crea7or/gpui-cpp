# Windows cache reuse benchmark

The C++20 client in this revision uses clang-cl Release. The Rust client uses the locked Cargo release profile and [GPUI b3503fcd](https://github.com/zed-industries/gpui/tree/b3503fcd910f715554969a4750b737d0d81e1654). We used Windows x64, Intel Arc 130V graphics with driver 32.0.101.8991, the High performance power plan and processor affinity mask 4.

The [paired runner](../../performance/q01/compare.ps1) ran 48 rounds with 24 starts per language per scenario. Before each round a local wrapper waited for three consecutive samples of aggregate CPU usage at or below 25% and summed 3D engine use below 20%. Background activity could still change during a round. All 288 measurements are included. Each process drew two 640 × 500 targets, then ran 30 warmup and 900 timed frames on the first. Rendering and synchronous readback are timed. Signature checks run outside the timer.

Each metric is the median across processes. The paired difference is the median of 100 × (C++ / Rust − 1) across pairs. Peak MiB is the process peak working set sampled during execution. A lower C++ measurement counts in the last column. These results describe one machine. Compare languages within this run, as system load differed from the [earlier sample](../windows-d3d11-batching/README.md).

| Scenario | Metric | C++ | Rust | Median paired C++ difference | C++ lower |
|---|---|---:|---:|---:|---:|
| Scroll | P50 ms | 1.119 | 1.618 | -32.0% | 48/48 |
| Scroll | P95 ms | 1.324 | 1.922 | -30.8% | 45/48 |
| Scroll | P99 ms | 1.757 | 3.173 | -32.8% | 40/48 |
| Scroll | Maximum ms | 7.343 | 9.899 | -11.1% | 30/48 |
| Scroll | Peak MiB | 111.279 | 110.059 | +1.1% | 3/48 |
| Dashboard | P50 ms | 1.537 | 1.975 | -15.9% | 46/48 |
| Dashboard | P95 ms | 1.828 | 2.407 | -16.9% | 42/48 |
| Dashboard | P99 ms | 2.448 | 3.509 | -21.8% | 35/48 |
| Dashboard | Maximum ms | 7.214 | 12.082 | -18.3% | 36/48 |
| Dashboard | Peak MiB | 114.229 | 110.039 | +3.9% | 0/48 |
| Split | P50 ms | 0.812 | 1.618 | -49.8% | 48/48 |
| Split | P95 ms | 0.895 | 1.932 | -52.4% | 48/48 |
| Split | P99 ms | 1.228 | 2.736 | -53.3% | 47/48 |
| Split | Maximum ms | 7.554 | 11.511 | -33.8% | 36/48 |
| Split | Peak MiB | 66.738 | 101.668 | -34.4% | 48/48 |

## Reproduce the table

From the repository root, validate the [measurements](runs.csv) against the [timings and output signatures](raw.txt).

~~~powershell
python benchmarks/performance/q01/summarize.py benchmarks/results/windows-cache-reuse 48
~~~

To collect a new sample, follow the [benchmark guide](../../README.md) with `-Rounds 48`.
