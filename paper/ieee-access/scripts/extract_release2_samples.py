#!/usr/bin/env python3
"""Extract the measured per-pair timings of the release-2 benchmark.

The release-2 evidence directory keeps only per-workload medians and min/max.
The raw `pairs.jsonl` (518 MB, with waveforms) stayed in scratch space; its
SHA-256 is recorded in docs/evidence/performance/2026-10-15-release-2/
manifest.json and README.md. This script reads that raw file, refuses it
unless its SHA-256 matches the manifest, keeps the measured pairs only
(phase == "sample"), drops the waveforms, and writes

    paper/ieee-access/scripts/data/release2-timings.jsonl.gz

with one row per measured pair (the same row format as
docs/evidence/ieee-access/scripts/summarize_paired_jsonl.py). It then checks
that the extract reproduces every median, minimum and maximum in summary.json
exactly, so the extract cannot disagree with the archived summary.

Usage:
    extract_release2_samples.py [PATH/TO/pairs.jsonl]

The default path is the one recorded in the manifest. The figure and table
scripts only read the extract, so this script needs to run once.
"""
import gzip
import io
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402


def main():
    manifest_path = common.log_input(common.RELEASE2 / "manifest.json")
    manifest = json.load(open(manifest_path))
    art = manifest["artifacts"]["pairs.jsonl"]
    raw = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(art["path"])
    if not raw.exists():
        common.log_missing(raw, "raw release-2 pairs.jsonl")
        print("The raw file is not on this machine; the existing extract (if any) is kept.")
        return 1
    digest = common.sha256(raw)
    print(f"INPUT  {raw}  bytes={raw.stat().st_size}  sha256={digest}")
    if digest != art["sha256"] or raw.stat().st_size != art["bytes"]:
        raise SystemExit(f"raw file does not match the manifest hash {art['sha256']}")

    rows, accepted = [], {}
    with open(raw) as f:
        for line in f:
            r = json.loads(line)
            t = r.get("type")
            if t == "metadata":
                samples, warmup = r["samples"], r["warmup"]
            elif t == "pair" and r.get("phase") == "sample":
                assert r["comparison"]["passed"] is True
                rows.append({"id": r["id"], "iteration": r["iteration"],
                             "neo_first": r["neo_first"], "neo": r["neo"],
                             "reference": r["reference"]})
            elif t == "case_end":
                accepted[r["id"]] = r["accepted"]
    assert all(accepted.values()) and len(accepted) == 34
    assert len(rows) == 34 * samples, (len(rows), samples)

    common.DATA.mkdir(parents=True, exist_ok=True)
    buf = io.BytesIO()
    # mtime=0 and a fixed filename keep the gzip bytes reproducible.
    with gzip.GzipFile(filename="release2-timings.jsonl", mode="wb", fileobj=buf, mtime=0) as g:
        for r in rows:
            g.write((json.dumps(r, sort_keys=True) + "\n").encode())
    common.RELEASE2_SAMPLES.write_bytes(buf.getvalue())
    common.log_output(common.RELEASE2_SAMPLES)

    _, cases, _, _ = common.load_release2()
    samples_by_id = common.load_release2_samples()
    common.check_samples_against_summary(samples_by_id, cases)
    print(f"OK: {len(rows)} measured pairs ({samples} per workload, {warmup} warmups excluded); "
          "all summary.json medians/min/max reproduced exactly.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
