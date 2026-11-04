#!/usr/bin/env python3
"""figures/fig_phase_split.pdf: load vs analysis time for both engines.

Source: release-2 summary.json, which records the median of each phase per
engine over the 30 measured pairs. Phase boundaries are defined in
docs/benchmark-methods.md: `load` is the public load call (parse, subcircuit
expansion, setup), `analysis` runs the analysis and materializes results,
`cleanup` frees the circuit. Total = load + analysis + cleanup per sample.

(a) Each workload contributes one point per phase: x = ngspice 47 median,
    y = neospice median, on log-log axes. Points below the diagonal favour
    neospice; dotted guides mark 2x and 4x.
(b) Per-workload phase speedup (ngspice/neospice median) for load and
    analysis, sorted like fig_speedup.
"""
import csv
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402


def main():
    workloads, cases, meta, _ = common.load_release2()
    rows = []
    for cid in meta["population"]:
        ph = cases[cid]["phases"]
        rows.append(dict(
            id=cid, group=common.analysis_group(workloads[cid]["command"]),
            **{f"{eng}_{p}": ph[f"{p}_us"][eng]["median_us"]
               for eng in ("neo", "reference") for p in ("load", "analysis", "cleanup", "total")}))
    for r in rows:
        r["load_ratio"] = r["reference_load"] / r["neo_load"]
        r["analysis_ratio"] = r["reference_analysis"] / r["neo_analysis"]
        r["total_ratio"] = r["reference_total"] / r["neo_total"]
        r["neo_load_share"] = r["neo_load"] / r["neo_total"]
        r["ref_load_share"] = r["reference_load"] / r["reference_total"]

    gm_load = common.geomean([r["load_ratio"] for r in rows])
    gm_an = common.geomean([r["analysis_ratio"] for r in rows])
    print(f"geomean load ratio      = {gm_load:.4f}  (min {min(r['load_ratio'] for r in rows):.3f}, "
          f"max {max(r['load_ratio'] for r in rows):.3f})")
    print(f"geomean analysis ratio  = {gm_an:.4f}  (min {min(r['analysis_ratio'] for r in rows):.3f}, "
          f"max {max(r['analysis_ratio'] for r in rows):.3f})")
    print(f"workloads where load > 50% of neospice total: {sum(r['neo_load_share'] > 0.5 for r in rows)}")
    print(f"workloads where load > 50% of ngspice total:  {sum(r['ref_load_share'] > 0.5 for r in rows)}")

    side = common.FIGURES / "fig_phase_split_data.csv"
    common.FIGURES.mkdir(parents=True, exist_ok=True)
    keys = ["id", "group", "neo_load", "neo_analysis", "neo_cleanup", "neo_total",
            "reference_load", "reference_analysis", "reference_cleanup", "reference_total",
            "load_ratio", "analysis_ratio", "total_ratio", "neo_load_share", "ref_load_share"]
    with open(side, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=keys, extrasaction="ignore")
        w.writeheader()
        w.writerows(rows)
    common.log_output(side)

    plt = common.setup_matplotlib()
    from matplotlib.ticker import FixedLocator, FixedFormatter, NullFormatter, LogLocator
    fig, (ax, bx) = plt.subplots(2, 1, figsize=(common.COLUMN_WIDTH_IN, 6.6),
                                 gridspec_kw=dict(height_ratios=[1.0, 1.75], hspace=0.30))

    # (a) scatter of phase medians.
    lo, hi = 2e-3, 1e4  # milliseconds
    ax.plot([lo, hi], [lo, hi], color="black", lw=0.6, label="equal time")
    ax.plot([lo, hi], [lo / 2, hi / 2], color="#666666", lw=0.6, ls=(0, (3, 2)),
            label="neospice 2$\\times$ faster")
    ax.plot([lo, hi], [lo / 4, hi / 4], color="#666666", lw=0.6, ls=(0, (1, 1.5)),
            label="neospice 4$\\times$ faster")
    ax.scatter([r["reference_load"] / 1e3 for r in rows], [r["neo_load"] / 1e3 for r in rows],
               s=11, marker="o", facecolor=common.OI["blue"], edgecolor="black", linewidth=0.35,
               label="load (parse + setup)", zorder=3)
    ax.scatter([r["reference_analysis"] / 1e3 for r in rows], [r["neo_analysis"] / 1e3 for r in rows],
               s=13, marker="^", facecolor="white", edgecolor=common.OI["vermillion"], linewidth=0.8,
               label="analysis", zorder=3)
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.set_xlim(lo, hi)
    ax.set_ylim(lo, hi)
    ax.xaxis.set_major_locator(LogLocator(base=10, numticks=10))
    ax.yaxis.set_major_locator(LogLocator(base=10, numticks=10))
    ax.set_xlabel("ngspice 47 median phase time (ms)")
    ax.set_ylabel("neospice median phase time (ms)")
    ax.legend(loc="upper left", handletextpad=0.3, borderaxespad=0.2, handlelength=2.2,
              labelspacing=0.25, fontsize=6.3)
    ax.grid(which="major", color="#e5e5e5", lw=0.4)
    ax.set_axisbelow(True)
    ax.set_title("(a) Median phase time per workload", loc="left", fontsize=7.5)

    # (b) per-workload phase ratios, sorted by total speedup (as fig_speedup).
    rows.sort(key=lambda r: r["total_ratio"])
    n = len(rows)
    for i, r in enumerate(rows):
        bx.plot([r["load_ratio"], r["analysis_ratio"]], [i, i], color="#bbbbbb", lw=0.6, zorder=1)
    bx.plot([r["load_ratio"] for r in rows], range(n), linestyle="none", marker="o", ms=3.2,
            mfc=common.OI["blue"], mec="black", mew=0.35, label="load", zorder=3)
    bx.plot([r["analysis_ratio"] for r in rows], range(n), linestyle="none", marker="^", ms=3.6,
            mfc="white", mec=common.OI["vermillion"], mew=0.8, label="analysis", zorder=3)
    bx.axvline(1.0, color="black", lw=0.6)
    bx.set_xscale("log")
    bx.set_xlim(0.8, 30)
    ticks = [1, 2, 5, 10, 20]
    bx.xaxis.set_major_locator(FixedLocator(ticks))
    bx.xaxis.set_major_formatter(FixedFormatter([f"{t}$\\times$" for t in ticks]))
    bx.xaxis.set_minor_formatter(NullFormatter())
    bx.set_yticks(range(n))
    bx.set_yticklabels([r["id"] for r in rows], fontsize=5.2, family="monospace")
    bx.set_ylim(-0.7, n - 0.3)
    bx.tick_params(axis="y", length=0, pad=2)
    bx.grid(axis="x", which="both", color="#e5e5e5", lw=0.4)
    bx.set_axisbelow(True)
    bx.set_xlabel("Phase speedup: ngspice 47 median / neospice median")
    bx.legend(loc="lower right", handletextpad=0.2, borderaxespad=0.2)
    bx.set_title("(b) Phase speedup (sorted by total speedup)", loc="left", fontsize=7.5)
    for a in (ax, bx):
        a.spines["top"].set_visible(False)
        a.spines["right"].set_visible(False)
    common.save_figure(fig, "fig_phase_split.pdf")


if __name__ == "__main__":
    main()
