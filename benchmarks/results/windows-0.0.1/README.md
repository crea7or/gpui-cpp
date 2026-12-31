# Windows 0.0.1 benchmark sample

These measurements compare the C++20 and Rust clients on one Windows x64 machine with Intel Arc 130V graphics, driver 32.0.101.8991, and the High performance power plan. The C++ client uses MSVC 19.44 Release. The Rust client uses the locked Cargo release profile and [GPUI b3503fcd](https://github.com/zed-industries/gpui/tree/b3503fcd910f715554969a4750b737d0d81e1654). This older baseline maintains continuity with earlier runs. It differs from the revision used for the compatibility inventory.

Each workload has 12 paired runs and 900 timed frames per program per run. Each table value in the C++ and Rust columns is the median of 12 process-level statistics. A negative paired difference means a lower C++ value. Peak MiB is the process peak working set sampled during the run. It includes runtime and driver memory.

| Scenario | Metric | C++ | Rust | Median paired C++ difference | C++ lower |
|---|---|---:|---:|---:|---:|
| Scroll | P50 ms | 3.004 | 2.871 | +1.3% | 4/12 |
| Scroll | P95 ms | 3.667 | 3.335 | +4.2% | 4/12 |
| Scroll | P99 ms | 4.156 | 3.683 | +3.1% | 4/12 |
| Scroll | Maximum ms | 9.610 | 9.246 | +1.5% | 6/12 |
| Scroll | Peak MiB | 116.062 | 110.590 | +5.0% | 1/12 |
| Dashboard | P50 ms | 2.961 | 3.404 | -12.7% | 12/12 |
| Dashboard | P95 ms | 4.103 | 3.924 | +1.9% | 6/12 |
| Dashboard | P99 ms | 5.213 | 4.391 | +14.9% | 3/12 |
| Dashboard | Maximum ms | 9.291 | 9.692 | -3.0% | 6/12 |
| Dashboard | Peak MiB | 151.539 | 110.424 | +37.3% | 0/12 |
| Split | P50 ms | 2.492 | 2.948 | -12.0% | 12/12 |
| Split | P95 ms | 2.947 | 3.492 | -13.9% | 12/12 |
| Split | P99 ms | 3.299 | 3.950 | -13.4% | 12/12 |
| Split | Maximum ms | 9.047 | 9.113 | -1.1% | 7/12 |
| Split | Peak MiB | 133.520 | 102.158 | +30.8% | 0/12 |

The [method and workload differences](../../README.md) matter when interpreting this table. Offscreen frame time includes GPU readback. In the scroll scenario the C++ client processes a wheel event while the Rust client directly advances the offset. The results characterize these clients on this machine. They do not predict interactive latency, other drivers or application performance.

Recompute the table from [runs.csv](runs.csv) and [raw.txt](raw.txt) in the repository root with the following command.

```powershell
python benchmarks/performance/q01/summarize.py benchmarks/results/windows-0.0.1
```
