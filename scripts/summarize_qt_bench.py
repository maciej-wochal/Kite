#!/usr/bin/env python3
import re
import sys
from pathlib import Path


def parse_report(path: Path):
    text = path.read_text(encoding="utf-8", errors="replace")
    meta = {}
    for line in text.splitlines():
        if line.startswith("Variant     :"):
            meta["variant"] = line.split(":", 1)[1].strip()
        elif line.startswith("Compiler    :"):
            meta["compiler"] = line.split(":", 1)[1].strip()
        elif line.startswith("Target ISA  :"):
            meta["isa"] = line.split(":", 1)[1].strip()
        elif line.startswith("Qt Runtime  :"):
            meta["qt"] = line.split(":", 1)[1].strip()

    rows = {}
    row_re = re.compile(
        r"^(.{32})(.{34})\s+([0-9.]+)\s+ms\s+([0-9.]+)\s+ms\s+([0-9.]+)\s+ms\s+([0-9.]+)x\s+(?:([0-9.]+)x|n/a)\s+(\d+)\s+allocs"
    )
    for line in text.splitlines():
        m = row_re.match(line)
        if m:
            scenario = m.group(1).strip()
            variant = m.group(2).strip()
            median_ms = float(m.group(3))
            vs_qt = float(m.group(6))
            allocs = int(m.group(8))
            rows.setdefault(scenario, {})[variant] = {
                "median_ms": median_ms,
                "vs_qt": vs_qt,
                "allocs": allocs,
            }
    return meta, rows


def main():
    if len(sys.argv) < 2:
        print("Usage: summarize_qt_bench.py <variant_a.txt> [variant_b.txt] [variant_c.txt]", file=sys.stderr)
        return 1

    reports = []
    for arg in sys.argv[1:]:
        p = Path(arg)
        if p.is_file():
            reports.append((p.stem, *parse_report(p)))

    if not reports:
        print("No valid benchmark reports found.", file=sys.stderr)
        return 1

    print("\n" + "=" * 110)
    print("FAIR BENCHMARK COMPARISON SUMMARY (Kite vs Qt)")
    print("=" * 110)
    for stem, meta, _ in reports:
        print(f"[{stem}] {meta.get('variant', stem)}")
        print(f"    ISA: {meta.get('isa', '?')} | Qt: {meta.get('qt', '?')}")

    scenarios = []
    seen = set()
    for _, _, rows in reports:
        for sc in rows:
            if sc not in seen:
                seen.add(sc)
                scenarios.append(sc)

    headers = ["Scenario"] + [meta.get("variant", stem).split(":")[0] + " (Kite [best]/Qt)" for stem, meta, _ in reports]
    print("\n" + " | ".join(f"{h:<32}" if i == 0 else f"{h:>29}" for i, h in enumerate(headers)))
    print("-" * (32 + 32 * len(reports)))

    for sc in scenarios:
        cells = [f"{sc:<32}"]
        for _, _, rows in reports:
            sc_data = rows.get(sc, {})
            qt_entry = next((val for vname, val in sc_data.items() if vname.startswith("Qt ")), None)
            kite_items = [(vname, val) for vname, val in sc_data.items() if vname.startswith("Kite") or "Stage " in vname]
            if kite_items and qt_entry:
                if sc.startswith("8c."):
                    e2e = sc_data.get("Self-join Stage 3: End-to-End")
                    em = sc_data.get("Self-join Stage 2: SQL emit")
                    if e2e and em:
                        sp = qt_entry["median_ms"] / e2e["median_ms"]
                        cell = f"{e2e['median_ms']:.2f} [emit {em['median_ms']:.2f}]/{qt_entry['median_ms']:.2f}ms ({sp:.2f}x)"
                    else:
                        p_name, p_val = kite_items[-1]
                        sp = qt_entry["median_ms"] / p_val["median_ms"]
                        cell = f"{p_val['median_ms']:.2f}/{qt_entry['median_ms']:.2f}ms ({sp:.2f}x)"
                else:
                    p_name, p_val = next(((n, v) for n, v in kite_items if "(funcs)" in n), kite_items[0])
                    _, b_val = min(kite_items, key=lambda kv: kv[1]["median_ms"])
                    if b_val["median_ms"] < p_val["median_ms"] * 0.92:
                        sp = qt_entry["median_ms"] / b_val["median_ms"]
                        cell = f"{p_val['median_ms']:.2f} ({b_val['median_ms']:.2f})/{qt_entry['median_ms']:.2f}ms ({sp:.2f}x)"
                    else:
                        sp = qt_entry["median_ms"] / p_val["median_ms"]
                        cell = f"{p_val['median_ms']:.2f}/{qt_entry['median_ms']:.2f}ms ({sp:.2f}x)"
            elif kite_items:
                s1 = sc_data.get("Stage 1: AST build only")
                s2 = sc_data.get("Stage 2: SQL emit only")
                if s1 and s2:
                    cell = f"AST {s1['median_ms']:.1f} / emit {s2['median_ms']:.1f}ms"
                else:
                    cell = f"{kite_items[0][1]['median_ms']:.2f} ms"
            else:
                cell = "n/a"
            cells.append(f"{cell:>29}")
        print(" | ".join(cells))

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
