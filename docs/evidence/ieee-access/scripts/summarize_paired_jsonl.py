#!/usr/bin/env python3
"""Summarize raw bench_comprehensive JSONL records (development runs).

Reads one or more raw `pairs` JSONL files written by
`tests/bench/bench_comprehensive --output`, keeps only measured samples
(phase == "sample"), and writes:

  * a timings-only JSONL (no waveforms) with one row per measured pair,
  * a per-case CSV of medians for every *_us phase and both engines,
  * the equal-weight geometric mean of ngspice/neospice total-time ratios
    over accepted cases.

A case counts as accepted only if the raw file's `case_end` record says so.
This is the same rule as tools/report_paired_benchmark.py. The script does
not reclassify or drop anything else.

Usage:
  summarize_paired_jsonl.py OUT_DIR TAG=raw.jsonl [TAG=raw.jsonl ...]
"""
import csv
import gzip
import hashlib
import json
import statistics
import sys
from pathlib import Path


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def load(path):
    meta, samples, accepted, order = None, {}, {}, []
    for line in open(path):
        d = json.loads(line)
        t = d.get("type")
        if t == "metadata":
            meta = d
        elif t == "workload":
            order.append(d["id"])
        elif t == "pair" and d.get("phase") == "sample":
            samples.setdefault(d["id"], []).append(d)
        elif t == "case_end":
            accepted[d["id"]] = bool(d.get("accepted"))
    return meta, samples, accepted, order


def main():
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    runs = {}
    for arg in sys.argv[2:]:
        tag, path = arg.split("=", 1)
        runs[tag] = (Path(path), *load(path))
    report = {"runs": {}}
    for tag, (path, meta, samples, accepted, order) in runs.items():
        with gzip.open(out / f"{tag}-timings.jsonl.gz", "wt") as g:
            for case in order:
                for s in samples.get(case, []):
                    g.write(json.dumps({
                        "id": case, "iteration": s.get("iteration"),
                        "neo_first": s.get("neo_first"),
                        "neo": {k: v for k, v in s["neo"].items() if k.endswith("_us")},
                        "reference": {k: v for k, v in s["reference"].items() if k.endswith("_us")},
                    }) + "\n")
        rows, ratios = [], []
        for case in order:
            ss = samples.get(case, [])
            row = {"id": case, "accepted": accepted.get(case, False), "n": len(ss)}
            for eng in ("neo", "reference"):
                keys = sorted({k for s in ss for k in s[eng] if k.endswith("_us")})
                for k in keys:
                    row[f"{eng}_median_{k}"] = statistics.median(s[eng][k] for s in ss)
            if row["accepted"] and ss:
                r = row["reference_median_total_us"] / row["neo_median_total_us"]
                row["reference_over_neo_total"] = r
                ratios.append(r)
            rows.append(row)
        keys = []
        for r in rows:
            for k in r:
                if k not in keys:
                    keys.append(k)
        with open(out / f"{tag}-medians.csv", "w", newline="") as f:
            w = csv.DictWriter(f, fieldnames=keys)
            w.writeheader()
            w.writerows(rows)
        report["runs"][tag] = {
            "raw_file": str(path), "raw_sha256": sha256(path),
            "raw_bytes": path.stat().st_size,
            "samples": meta.get("samples"), "warmup": meta.get("warmup"),
            "reference_version_line": next(
                (l for l in meta.get("reference_version", "").splitlines() if "ngspice-" in l), None),
            "cases": len(order), "accepted": len(ratios),
            "rejected": [c for c in order if not accepted.get(c)],
            "geomean_reference_over_neo_total": statistics.geometric_mean(ratios) if ratios else None,
            "neospice_wins": sum(r > 1 for r in ratios),
        }
    (out / "summary.json").write_text(json.dumps(report, indent=1) + "\n")
    print(json.dumps(report, indent=1))


if __name__ == "__main__":
    main()
