"""Compare the local GPUI checkout to the public compatibility register. No Cargo required."""
import argparse
import csv
import hashlib
import html
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
PIN = "941d56ef9da5ae21a2b4b3fb03d7d41d0e530c7f"
MARK = re.compile(r"(?m)^([ \t]*)#\[(?:gpui::test|gpui::property_test|test|crate::test)(?:\(|\])")
FUNCTION = re.compile(r"(?m)^\s*(?:pub(?:\(crate\))?\s+)?(?:async\s+)?fn\s+(\w+)")
CRATES = ("gpui", "gpui_platform_windows", "gpui_renderer_d3d11", "gpui_scheduler",
          "gpui_shared_string", "gpui_platform", "gpui_util", "gpui_visual_tests")


def scan(tree):
    result = {}
    for crate in CRATES:
        for file in sorted((tree / "crates" / crate).rglob("*.rs")):
            source = file.read_text(encoding="utf8")
            for mark in MARK.finditer(source):
                fn = FUNCTION.search(source, mark.end())
                if not fn:
                    raise ValueError(f"Unrecognized test in {file}")
                end = re.search(r"(?m)^" + re.escape(mark[1]) + r"\}", source[fn.start():])
                stop = fn.start() + end.end() if end else len(source)
                body = source[mark.start():stop]
                key = file.relative_to(tree / "crates").as_posix(), fn[1]
                if key in result:
                    raise ValueError(f"Ambiguous test {key}")
                result[key] = (str(source.count("\n", 0, mark.start()) + 1),
                               hashlib.sha256(body.encode()).hexdigest(), body)
    return result


def ports():
    result = {}
    for file in sorted((ROOT / "tests/g4").glob("*.cpp")):
        text = file.read_text(encoding="utf8")
        for match in re.finditer(r"(?m)^(PORT|PART)\((\d+)\)\s*\{", text):
            ident = "T%04d" % int(match[2])
            if ident in result:
                raise ValueError(f"Duplicate {ident}")
            end = re.search(r"(?m)^\}", text[match.end():])
            first = text[match.start():].split("\n", 1)[0]
            if first.rstrip().endswith("}"):
                body = first
            elif end:
                body = text[match.start():match.end()+end.end()]
            else:
                raise ValueError(f"Unterminated C++ test {ident}")
            result[ident] = (file.relative_to(ROOT).as_posix(), match[1], body)
    return result


def runtime_checks(path, cases):
    counts = {}
    for test in ET.parse(path).iter("testcase"):
        case = re.fullmatch(r"g4-(\d+)", test.get("name", ""))
        if not case:
            continue
        number = case[1]
        ident = f"T{int(number):04d}"
        if ident in counts or ident not in cases:
            raise ValueError(f"Duplicate or unexpected CTest case {ident}")
        result = re.search(rf"(?m)^PASS {number} checks=([1-9]\d*)\s*$",
                           test.findtext("system-out") or "")
        if test.get("status") != "run" or any(test.find(k) is not None
                for k in ("failure", "error", "skipped")) or not result:
            print("Missing passing assertions", ident)
            counts[ident] = 0
        else:
            counts[ident] = int(result[1])
    for ident in cases.keys() - counts.keys():
        print("Missing CTest case", ident)
        counts[ident] = 0
    print(f"{sum(bool(n) for n in counts.values())}/{len(cases)} cases passed with "
          f"{sum(counts.values())} runtime checks")
    return counts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("checkout", nargs="?", type=Path, default=ROOT / "build" / ("gpui-" + PIN))
    parser.add_argument("--review", type=Path, help="write a side-by-side source review to a new HTML file")
    parser.add_argument("--junit", type=Path, help="require a passing CTest report with checks for every numbered case")
    args = parser.parse_args()
    with (ROOT / "tests/g4/upstream.tsv").open(encoding="utf8", newline="") as f:
        rows = list(csv.DictReader(f, delimiter="\t"))
    actual = scan(args.checkout)
    if not actual:
        sys.exit("Missing upstream checkout")
    cases = ports()
    counts = runtime_checks(args.junit, cases) if args.junit else {}
    if args.review:
        with args.review.open("x", encoding="utf8") as out:
            out.write('<meta charset=utf-8><title>GPUI test review</title>'
                      '<style>body{font:16px system-ui}section{display:grid;grid-template-columns:1fr 1fr;gap:1em}'
                      'pre{background:#f1f4f7;white-space:pre-wrap;overflow-wrap:anywhere;padding:1em}</style>'
                      '<h1>GPUI test review</h1>Rust on the left, C++ on the right. '
                      'Check helper functions separately. Counts of assertions do not establish equivalence.')
            for row in rows:
                ident = row["ID"]
                source = row["Source"], row["Function"]
                rust = actual.get(source)
                port = cases.get(ident)
                heading = " · ".join(row[k] for k in ("ID", "Function", "Change", "Status"))
                paths = " · ".join(row[k] for k in ("Source", "Line", "Port", "Evidence"))
                if ident in counts:
                    paths += f" · {counts[ident]} passing runtime checks"
                out.write(f'<h2 id="{html.escape(ident)}">{html.escape(heading)}</h2>{html.escape(paths)}'
                          f'<section><pre>{html.escape(rust[2]) if rust else "Absent from checkout"}</pre>'
                          f'<pre>{html.escape(port[2]) if port else "No numbered port"}</pre></section>')
    seen = set()
    errors = sum(n == 0 for n in counts.values())
    for row in rows:
        ident = row["ID"]
        key = row["Source"], row["Function"]
        if ident in seen:
            raise ValueError(f"Duplicate {ident}")
        seen.add(ident)
        case = cases.pop(ident, None)
        if (case[0] if case else "") != row["Port"] or (
                bool(case) != (row["Status"] in {"adapted", "partial"})) or (
                case and (case[1] == "PART") != (row["Status"] == "partial")):
            print("C++ mapping changed", ident)
            errors += 1
        if row["Change"] == "retired":
            continue
        match = actual.pop(key, None)
        if not match or match[1] != row["SHA256"]:
            print("changed" if match else "removed", ident, *key)
            errors += 1
    for ident in cases:
        print("unmapped C++ case", ident)
    for key in actual:
        print("new", *key)
    print(f"{len(rows)} register entries, {len(actual)} additions, {errors} changes, {len(cases)} unregistered ports")
    return int(bool(errors or actual or cases))


if __name__ == "__main__":
    sys.exit(main())
