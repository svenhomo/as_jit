#!/usr/bin/env python3
"""Parse asjit_bench outputs from multiple platforms and render a Markdown summary."""

import glob
import os
import re
import sys


PLATFORM_ORDER = [
    "Linux x64",
    "Linux x86",
    "Linux arm64",
    "Linux-Bionic x86_64",
    "Linux-Bionic arm64-v8a",
    "Windows x64",
    "Windows x86",
    "Windows arm64",
]


def parse_bench_log(text: str) -> dict:
    data = {
        "micro_geo": "-",
        "micro_tot": "-",
        "work_geo": "-",
        "work_tot": "-",
        "osr": "-",
        "pgo_tiered": "-",
        "pgo_eager": "-",
        "cold_kb": "-",
    }

    totals = re.findall(
        r"TOTAL / GEOMEAN\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+x)\s+([\d.]+x)",
        text,
    )
    if len(totals) >= 1:
        interp, _base, tiered, _eager, geo_t, _geo_e = totals[0]
        tot_sp = float(interp) / max(float(tiered), 1e-6)
        data["micro_geo"] = geo_t
        data["micro_tot"] = f"{tot_sp:.2f}x"
    if len(totals) >= 2:
        interp, _base, tiered, _eager, geo_t, _geo_e = totals[1]
        tot_sp = float(interp) / max(float(tiered), 1e-6)
        data["work_geo"] = geo_t
        data["work_tot"] = f"{tot_sp:.2f}x"

    current_scenario = None
    for line in text.splitlines():
        m = re.match(r"\[Hotspot Scenario:\s*([^\]]+)\]", line.strip())
        if m:
            current_scenario = m.group(1).strip()
            continue
        if not current_scenario:
            continue
        parts = line.split()
        if len(parts) < 8:
            continue
        mode = parts[0]
        code_kb = parts[5]
        speedup = parts[7]
        if current_scenario.startswith("osr_single_call") and mode == "Tiered":
            data["osr"] = speedup
        elif current_scenario.startswith("pgo_monomorphic_intf") and mode == "Tiered":
            data["pgo_tiered"] = speedup
        elif current_scenario.startswith("pgo_monomorphic_intf") and mode == "Eager":
            data["pgo_eager"] = speedup
        elif current_scenario.startswith("cold_200") and mode == "Tiered":
            data["cold_kb"] = f"{code_kb} KB"

    return data


def main() -> int:
    results_dir = sys.argv[1] if len(sys.argv) > 1 else "bench-results"
    files = glob.glob(os.path.join(results_dir, "**", "*.txt"), recursive=True)

    parsed = {}
    for path in files:
        name = os.path.splitext(os.path.basename(path))[0]
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            parsed[name] = parse_bench_log(f.read())

    ordered = [p for p in PLATFORM_ORDER if p in parsed] + sorted(
        p for p in parsed if p not in PLATFORM_ORDER
    )

    lines = [
        "## Benchmark Summary (`Tiered` vs Interpreter)",
        "",
        "| Platform | Micro Geomean / Total | Workload Geomean / Total | `osr_single_call` | `pgo_monomorphic_intf` (Tiered vs Eager) | `cold_200` CodeGen |",
        "|---|---|---|---|---|---|",
    ]

    for plat in ordered:
        d = parsed[plat]
        lines.append(
            f"| **{plat}** | **{d['micro_geo']}** / {d['micro_tot']} | "
            f"**{d['work_geo']}** / {d['work_tot']} | **{d['osr']}** | "
            f"**{d['pgo_tiered']}** vs {d['pgo_eager']} | `{d['cold_kb']}` |"
        )

    output = "\n".join(lines) + "\n"
    print(output)

    summary_file = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary_file:
        with open(summary_file, "a", encoding="utf-8") as f:
            f.write(output)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
