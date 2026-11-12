#!/usr/bin/env python3
"""figures/fig_speedup_2026-11-11.pdf: per-workload speedup at the evidence tag.

Source: docs/evidence/ieee-access/2026-11-11-benchmark/{sparse,klu}/ measured at
ieee-access-evidence-2026-11-11 (cf883ba) on an Apple M3 Ultra: 42 workloads,
3 warmups and 30 measured pairs each, ngspice 47 on one thread.

  * filled point: median(ngspice Sparse total) / median(neospice total), with
    the 95 % paired percentile-bootstrap interval of the 30 pairs as a bar;
  * open point: the same ratio against ngspice 47 with `option klu`, for the
    38 workloads that qualify under KLU (no point where KLU is rejected);
  * dashed lines: the equal-weight geometric means of each column.
"""
import csv
import gzip
import json
import statistics
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402

TAG = common.IEEE_EVIDENCE / "2026-11-11-benchmark"


def load(column):
    base = TAG / column
    manifest = json.load(open(common.log_input(base / "manifest.json")))
    summary = json.load(open(common.log_input(base / "summary.json")))
    assert manifest["complete"] and manifest["evidence_valid"], column
    workloads = {w["id"]: w for w in manifest["description"]["workloads"]}
    cases = {c["id"]: c for c in summary["cases"]}
    samples = {}
    with gzip.open(common.log_input(base / f"{column}-timings.jsonl.gz"), "rt") as f:
        for line in f:
            r = json.loads(line)
            samples.setdefault(r["id"], []).append(r)
    accepted = {}
    for cid in summary["metadata"]["population"]:
        case = cases.get(cid)
        if not case or "total_us" not in case.get("phases", {}):
            continue
        t = case["phases"]["total_us"]
        pairs = samples.get(cid, [])
        assert statistics.median(p["neo"]["total_us"] for p in pairs) == t["neo"]["median_us"], cid
        accepted[cid] = dict(ratio=t["reference"]["median_us"] / t["neo"]["median_us"], pairs=pairs)
    return workloads, accepted


def main():
    workloads, sparse = load("sparse")
    _, klu = load("klu")
    gm_s = common.geomean([v["ratio"] for v in sparse.values()])
    gm_k = common.geomean([v["ratio"] for v in klu.values()])
    print(f"sparse: {len(sparse)} workloads, geomean {gm_s:.12f}, wins {sum(v['ratio'] > 1 for v in sparse.values())}")
    print(f"klu:    {len(klu)} workloads, geomean {gm_k:.12f}, wins {sum(v['ratio'] > 1 for v in klu.values())}")
    rows = []
    for cid, v in sparse.items():
        lo, hi = common.bootstrap_ratio_ci(v["pairs"])
        rows.append(dict(id=cid, group=common.analysis_group(workloads[cid]["command"]),
                         ratio=v["ratio"], lo=lo, hi=hi,
                         klu=klu[cid]["ratio"] if cid in klu else None))
    side = common.FIGURES / "fig_speedup_2026-11-11_data.csv"
    common.FIGURES.mkdir(parents=True, exist_ok=True)
    with open(side, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["id", "group", "sparse_ratio", "ci95_lo", "ci95_hi", "klu_ratio"])
        for r in rows:
            w.writerow([r["id"], r["group"], f"{r['ratio']:.6f}", f"{r['lo']:.6f}", f"{r['hi']:.6f}",
                        "" if r["klu"] is None else f"{r['klu']:.6f}"])
    common.log_output(side)

    plt = common.setup_matplotlib()
    from matplotlib.ticker import FixedLocator, FixedFormatter, NullFormatter
    rows.sort(key=lambda r: r["ratio"])
    n = len(rows)
    fig, ax = plt.subplots(figsize=(common.COLUMN_WIDTH_IN, 5.6))
    for i, r in enumerate(rows):
        st = common.GROUP_STYLE[r["group"]]
        ax.plot([r["lo"], r["hi"]], [i, i], color=st["color"], lw=1.1, solid_capstyle="butt", zorder=2)
        ax.plot(r["ratio"], i, linestyle="none", marker=st["marker"], ms=3.6,
                mfc=st["color"], mec="black", mew=0.4, zorder=3)
        if r["klu"] is not None:
            ax.plot(r["klu"], i, linestyle="none", marker="|", ms=5, mec="black", mew=0.8, zorder=3)
    ax.axvline(1.0, color="black", lw=0.6, zorder=1)
    ax.axvline(gm_s, color=common.OI["vermillion"], lw=0.9, ls=(0, (4, 2)), zorder=1)
    ax.axvline(gm_k, color="#555555", lw=0.8, ls=(0, (1.5, 1.5)), zorder=1)
    ax.set_xscale("log")
    ax.set_xlim(0.4, 30)
    ticks = [0.5, 1, 2, 5, 10, 20]
    ax.xaxis.set_major_locator(FixedLocator(ticks))
    ax.xaxis.set_major_formatter(FixedFormatter([f"{t:g}$\\times$" for t in ticks]))
    ax.xaxis.set_minor_formatter(NullFormatter())
    ax.set_yticks(range(n))
    ax.set_yticklabels([r["id"] for r in rows], fontsize=5.2, family="monospace")
    ax.set_ylim(-0.7, n - 0.3)
    ax.tick_params(axis="y", length=0, pad=2)
    ax.grid(axis="x", which="both", color="#dddddd", lw=0.4, zorder=0)
    ax.set_axisbelow(True)
    ax.set_xlabel("ngspice 47 median / neospice median (total time)")
    for s in ("top", "right"):
        ax.spines[s].set_visible(False)
    handles = [plt.Line2D([], [], linestyle="none", marker=common.GROUP_STYLE[g]["marker"],
                          mfc=common.GROUP_STYLE[g]["color"], mec="black", mew=0.4, ms=3.6,
                          label=f"{g} (Sparse)") for g in common.GROUPS]
    handles.append(plt.Line2D([], [], linestyle="none", marker="|", ms=5, mec="black", mew=0.8,
                              label="ngspice with KLU"))
    handles.append(plt.Line2D([], [], color=common.OI["vermillion"], lw=0.9, ls=(0, (4, 2)),
                              label="geometric mean, Sparse"))
    handles.append(plt.Line2D([], [], color="#555555", lw=0.8, ls=(0, (1.5, 1.5)),
                              label="geometric mean, KLU"))
    ax.legend(handles=handles, loc="lower right", handletextpad=0.3, borderaxespad=0.2,
              labelspacing=0.3, fontsize=6.0)
    common.save_figure(fig, "fig_speedup_2026-11-11.pdf")


if __name__ == "__main__":
    main()
