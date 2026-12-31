"""Run unattended CTest cases and combine LLVM coverage of production sources."""
import csv
import datetime
import html
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]


def collect(build, report):
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
    if "GPUI_COVERAGE:BOOL=ON" not in cache.splitlines():
        raise SystemExit("Configure with -DGPUI_COVERAGE=ON first.")
    selection = ["ctest", "--test-dir", build, "-LE", "^(desktop|internal)$"]
    tests = json.loads(subprocess.check_output(selection + ["--show-only=json-v1"]))["tests"]
    objects = sorted({Path(test["command"][0]).resolve(strict=True) for test in tests})
    if not objects:
        raise SystemExit("No test programs found.")
    raw = report / "raw"
    raw.mkdir(parents=True)
    # %m merges repeated invocations of the same binary, including 1,006 G4 cases.
    env = dict(os.environ, LLVM_PROFILE_FILE=str(raw / "%m.profraw"))
    status = subprocess.run(selection + ["--no-tests=error", "--output-on-failure",
                                        "--output-junit", report / "tests.xml"], env=env)
    if not list(raw.glob("*.profraw")):
        raise SystemExit("No profiles were written.")
    subprocess.run(["llvm-profdata", "merge", raw, "-o", report / "tests.profdata"], check=True)
    return objects, status.returncode


def merge(objects, report):
    # A single multi-object llvm-cov invocation can select an unused inline
    # definition ahead of a live definition from a different test executable.
    # Export each binary against the shared profile. Count each source location
    # once, taking the maximum rather than adding the same counter repeatedly.
    files = {}
    with (report / "llvm.log").open("w", encoding="utf-8") as log:
        for obj in objects:
            result = subprocess.run([
                "llvm-cov", "export", obj, "-format=lcov", "-dump", "-num-threads=1",
                f"-instr-profile={report / 'tests.profdata'}", "--sources",
                ROOT / "src", ROOT / "include/gpui"
            ], capture_output=True, text=True, encoding="utf-8", errors="replace")
            print(obj, result.stderr, file=log)
            mismatches = [line for line in result.stderr.splitlines()
                          if "hash-mismatch:" in line]
            # LLVM emits zero-hash placeholders for unused inline definitions.
            if (result.returncode or any(not s.endswith("hash = 0x0") for s in mismatches)
                    or ("mismatched data" in result.stderr and not mismatches)):
                raise SystemExit(f"Invalid profile for {obj}. See {log.name}")
            if "SF:" not in result.stdout:
                raise SystemExit(f"No production sources mapped for {obj}")
            for record in result.stdout.splitlines():
                tag, _, value = record.partition(":")
                if tag == "SF":
                    path = Path(value).relative_to(ROOT).as_posix()
                    lines, branches = files.setdefault(path, ({}, {}))
                elif tag == "DA":
                    line, hits = map(int, value.split(",")[:2])
                    lines[line] = max(lines.get(line, 0), hits)
                elif tag == "BRDA":
                    line, block, edge, hits = value.split(",")
                    key = (int(line), int(block), int(edge))
                    branches[key] = max(branches.get(key, 0), 0 if hits == "-" else int(hits))
    if not files or not any(lines for lines, _ in files.values()):
        raise SystemExit("No production lines exported.")
    return files


def ratio(covered, total):
    return f"{covered}/{total} ({covered / total:.2%})" if total else "-"


def render(files, report):
    out = report / "html"
    out.mkdir(exist_ok=True)
    header = """<!doctype html><meta charset=utf-8><title>gpui-cpp coverage</title>
<style>body{font:16px system-ui;color:#18384a;margin:2em}a{color:#046399}
table{border-collapse:collapse}td,th{padding:.4em 1em;border-bottom:1px solid #ddd;text-align:right}
td:first-child,th:first-child{text-align:left}pre{font:14px/1.6 monospace}
pre span{display:block;width:max-content;min-width:100%}.miss{background:#ffe3e0}
.hit{background:#e8f6ef}.partial{background:#fff1c4}span:target{outline:2px solid #046399}</style>"""
    rows = []
    totals = [0] * 4
    with (report / "coverage.info").open("w", encoding="utf-8") as lcov:
        for path, (lines, branches) in sorted(files.items()):
            hit = sum(n > 0 for n in lines.values())
            taken = sum(n > 0 for n in branches.values())
            stats = [hit, len(lines), taken, len(branches)]
            totals = [a + b for a, b in zip(totals, stats)]
            print("SF:" + path, file=lcov)
            for number, n in sorted(lines.items()):
                print(f"DA:{number},{n}", file=lcov)
            per_line = {}
            for (number, block, edge), n in sorted(branches.items()):
                print(f"BRDA:{number},{block},{edge},{n}", file=lcov)
                per_line.setdefault(number, []).append(n > 0)
            print(f"BRF:{len(branches)}\nBRH:{taken}\nLF:{len(lines)}\nLH:{hit}\nend_of_record", file=lcov)
            name = path.replace("/", "-") + ".html"
            rows.append((path, *stats, name))
            with (out / name).open("w", encoding="utf-8") as page:
                print(header, '<a href="index.html">All files</a>', f"<h2>{html.escape(path)}</h2>",
                      "Line &middot; hits &middot; branches taken/total<pre>", file=page)
                for i, source in enumerate((ROOT / path).read_text(encoding="utf-8").splitlines(), 1):
                    edges = per_line.get(i, [])
                    label = f"{sum(edges)}/{len(edges)}" if edges else ""
                    style = "" if i not in lines else ("miss" if not lines[i] else
                             "partial" if not all(edges) else "hit")
                    page.write(f'<span id="L{i}" class="{style}"><a href="#L{i}">{i:5}</a>'
                               f' {lines.get(i, ""):9} {label:7} {html.escape(source)}</span>')
                page.write("</pre>")
    rows.sort(key=lambda row: row[1] - row[2])
    with (report / "summary.csv").open("w", newline="", encoding="utf-8") as summary:
        writer = csv.writer(summary)
        writer.writerow(["File", "Lines hit", "Lines", "Branches taken", "Branches"])
        writer.writerows(row[:5] for row in rows)
        writer.writerow(["Total", *totals])
    with (out / "index.html").open("w", encoding="utf-8") as page:
        print(header, "<h1>gpui-cpp coverage</h1>", file=page)
        counts = ET.parse(report / "tests.xml").getroot().attrib
        print(f'<p>Tests {counts["tests"]} &middot; Failed {counts["failures"]} &middot; Skipped {counts["skipped"]}</p>',
              "<p>Library sources and headers &middot; Green covered &middot; Amber partial branches &middot; Red missed</p>",
              "<table><tr><th>File</th><th>Lines</th><th>Branches</th><th>Missed lines</th></tr>", file=page)
        for path, hit, total, taken, edges, name in [("Total", *totals, "")] + rows:
            link = f'<a href="{name}">{html.escape(path)}</a>' if name else "<b>Total</b>"
            print(f"<tr><td>{link}</td><td>{ratio(hit, total)}</td>"
                  f"<td>{ratio(taken, edges)}</td><td>{total-hit}</td></tr>", file=page)
        print("</table>", file=page)
    print("Lines", ratio(*totals[:2]), "Branches", ratio(*totals[2:]), out / "index.html")


def main():
    build = Path(sys.argv[1] if len(sys.argv) > 1 else "build/coverage").resolve()
    report = build / "reports" / datetime.datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    objects, status = collect(build, report)
    with (report / "assertions.csv").open("w", newline="", encoding="utf-8") as log:
        writer = csv.writer(log)
        writer.writerow(["G4 case", "Checks executed"])
        for test in ET.parse(report / "tests.xml").iter("testcase"):
            name = test.attrib["name"]
            if not name.startswith("g4-"):
                continue
            match = re.search(r"PASS (\d+) checks=(\d+)", test.findtext("system-out") or "")
            if match and name == "g4-" + match[1] and int(match[2]):
                writer.writerow([name, match[2]])
            else:
                print(f"Missing successful assertion record for {name}", file=sys.stderr)
                status = 1
    render(merge(objects, report), report)
    return status


if __name__ == "__main__":
    sys.exit(main())
