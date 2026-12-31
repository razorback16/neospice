#!/usr/bin/env python3
"""Study throughput at one worker count: the parallel rows of tools/run_study_benchmark.py.

ngspice transient runs slow down about tenfold on macOS when more than 8 processes run at
once, so the 24-process rows of study.json are not a fair baseline for that workload. This
script repeats ngspice `alter` sessions and neospice studies at a lower count.

Usage: python study_parallel.py REPO BENCH NGSPICE KICAD_MODELS OUT_DIR WORKERS [SAMPLES] [REPS]
"""
import json, os, platform, shutil, statistics, sys
from pathlib import Path
from types import SimpleNamespace

repo, bench, ng, models, out = map(Path, sys.argv[1:6])
par = int(sys.argv[6]); n = int(sys.argv[7]) if len(sys.argv) > 7 else 10000
reps = int(sys.argv[8]) if len(sys.argv) > 8 else 5
sys.path.insert(0, str(repo / "tools"))
import run_study_benchmark as sb  # noqa: E402

out = out.resolve(); out.mkdir(parents=True)
for name, text in sb.netlists(models.resolve()).items():
    (out / name).write_text(text)
shutil.copy(repo / "tests/circuits/ths4131.lib", out)
r = sb.Runner(SimpleNamespace(ngspice=str(ng.resolve()), bench=str(bench.resolve())), out)
rep = {"samples": n, "repetitions": reps, "parallelism": par, "platform": platform.platform(),
       "load_before": os.getloadavg(), "workloads": []}
for w in sb.WORKLOADS:
    vals = [w[4] + (w[5] - w[4]) * i / (n - 1) for i in range(n)]
    rows, ref = {}, None
    for key, fn in ((f"ngspice_{par}_sessions", lambda: r.sessions(w, vals, par, "ap")),
                    (f"neospice_device_{par}_workers", lambda: r.neospice(w, n, "device", par))):
        walls = []
        for _ in range(reps):
            wall, res = fn(); walls.append(wall)
        ref = ref or res
        rows[key] = {"median_s": statistics.median(walls), "walls_s": walls,
                     "failed": sum(x != x for x in res), "max_rel_vs_ngspice": sb.max_rel(res, ref)}
        print(w[0], key, json.dumps(rows[key]), flush=True)
    rep["workloads"].append({"id": w[0], "results": rows})
rep["load_after"] = os.getloadavg()
(out / "study-parallel.json").write_text(json.dumps(rep, indent=1))
