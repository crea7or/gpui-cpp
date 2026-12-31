"""Validate a compare.ps1 run and print paired latency and memory results."""
from pathlib import Path
from statistics import median
import csv
import math
import sys


def signatures():
    # Fold each expected bit stream with the probes' wrapping 64-bit hash.
    mask = (1 << 64) - 1
    scroll = dashboard = split = 0
    for frame in range(1, 931):
        for y in range(336):
            offset = (frame * 126 + y) % 430
            row = offset % 42 < 36 if offset < 378 else offset < 424
            scroll = (31 * scroll + row) & mask
        for i in range(24):
            dashboard = (31 * dashboard + (frame + i) % 2) & mask
        phase = frame % 96
        left = 96 + 4 * min(phase, 96 - phase)
        stripe = (640 - left) // 4
        # Fold a pair of opposite scanlines, then apply that pair ten times.
        line = [0] * left + ([1] * stripe + [0] * stripe) * 2
        pair = 0
        for bit in line + [1 - b for b in line]:
            pair = (31 * pair + bit) & mask
        factor = pow(31, 1280, 1 << 64)
        for _ in range(10):
            split = (factor * split + pair) & mask
    return dict(scroll=f"rows={scroll}", dashboard=f"signature={dashboard}",
                split=f"signature={split}")


def summarize(directory, rounds):
    expected = signatures()
    with (directory / "runs.csv").open(encoding="utf-8-sig", newline="") as f:
        rows = list(csv.DictReader(f))
    raw = (directory / "raw.txt").read_text(encoding="utf-8-sig").splitlines()
    if len(rows) != len(raw) or len(rows) != rounds * 6:
        raise ValueError("Incomplete set of paired runs")
    data = {}
    for k, (row, text) in enumerate(zip(rows, raw)):
        n = k // 6 + 1
        case = list(expected)[(n - 1 + k % 6 // 2) % 3]
        order = ("cpp", "rust") if n % 4 in (0, 1) else ("rust", "cpp")
        lang = order[k % 2]
        if ((row["round"], row["workload"], row["program"], row["first"])
                != (str(n), case, lang, order[0]) or
                text.split()[:4] != [str(n), case, lang, expected[case]]):
            raise ValueError(f"Bad signature or order at run {k + 1}")
        values = [float(row[field].replace(",", "."))
                  for field in ("p50", "p95", "p99", "maximum", "peak_MiB")]
        recorded = dict(item.split("=", 1) for item in text.split()[4:])
        if any(not math.isclose(float(recorded[field]), value, rel_tol=1e-10)
               for field, value in zip(("p50", "p95", "p99", "max"), values)):
            raise ValueError(f"Raw timings and CSV differ at run {k + 1}")
        if (not all(math.isfinite(x) and x > 0 for x in values)
                or values[:4] != sorted(values[:4])):
            raise ValueError(f"Invalid measurements at run {k + 1}")
        data[n, case, lang] = values
    print("| Scenario | Metric | C++ | Rust | Median paired C++ difference | C++ lower |")
    print("|---|---|---:|---:|---:|---:|")
    for case in expected:
        for i, metric in enumerate(("P50 ms", "P95 ms", "P99 ms", "Maximum ms", "Peak MiB")):
            cpp, rust = [[data[n, case, lang][i] for n in range(1, rounds + 1)]
                         for lang in ("cpp", "rust")]
            diff = median(c / r - 1 for c, r in zip(cpp, rust))
            wins = sum(c < r for c, r in zip(cpp, rust))
            print(f"| {case.title()} | {metric} | {median(cpp):.3f} | {median(rust):.3f} "
                  f"| {diff:+.1%} | {wins}/{rounds} |")


if __name__ == "__main__":
    summarize(Path(sys.argv[1]), int(sys.argv[2]) if len(sys.argv) > 2 else 12)
